#include "TextureManager.hpp"
#include "AssetExtraction/Wad/WadReader.hpp"
#include "Core/NiFile.hpp"
#include "Core/SceneTypes.hpp"
#include "Blocks/Data/NiPixelData.hpp"
#include "Blocks/Data/NiPersistentSrcTextureRendererData.hpp"

#include <iostream>
#include <filesystem>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <thread>
#include <unordered_set>

namespace fs = std::filesystem;

#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

TextureManager::TextureManager() = default;

TextureManager::~TextureManager() {
    clear();
    if (defaultWhiteTexture != 0) {
        glDeleteTextures(1, &defaultWhiteTexture);
        defaultWhiteTexture = 0;
    }
    if (defaultCheckerTexture != 0) {
        glDeleteTextures(1, &defaultCheckerTexture);
        defaultCheckerTexture = 0;
    }
}

void TextureManager::init() {
    if (defaultWhiteTexture == 0) {
        glGenTextures(1, &defaultWhiteTexture);
        glBindTexture(GL_TEXTURE_2D, defaultWhiteTexture);
        uint32_t white = 0xFFFFFFFF;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    if (defaultCheckerTexture == 0) {
        glGenTextures(1, &defaultCheckerTexture);
        glBindTexture(GL_TEXTURE_2D, defaultCheckerTexture);
        uint32_t checker[16] = {
            0xFFE0E0E0, 0xFFB0B0B0, 0xFFE0E0E0, 0xFFB0B0B0,
            0xFFB0B0B0, 0xFFE0E0E0, 0xFFB0B0B0, 0xFFE0E0E0,
            0xFFE0E0E0, 0xFFB0B0B0, 0xFFE0E0E0, 0xFFB0B0B0,
            0xFFB0B0B0, 0xFFE0E0E0, 0xFFB0B0B0, 0xFFE0E0E0,
        };
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, checker);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    GLfloat aniso = 1.0f;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &aniso);
    maxAnisotropy = std::min(std::max(aniso, 1.0f), 8.0f);
}

void TextureManager::invalidateDirectoryIndex() {
    dirIndexBuilt = false;
    indexedModelDir.clear();
    indexedCustomDir.clear();
    indexedSearchDirs.clear();
    fileByNameLower.clear();
    fileByStemLower.clear();
    fileByBaseStemLower.clear();
}

void TextureManager::clear() {
    for (auto& [path, id] : textureCache) {
        if (id != 0) {
            glDeleteTextures(1, &id);
        }
    }
    textureCache.clear();

    for (auto& [idx, id] : embeddedCache) {
        if (id != 0) {
            glDeleteTextures(1, &id);
        }
    }
    embeddedCache.clear();

    for (auto& [idx, id] : cubeMapCache) {
        if (id != 0) {
            glDeleteTextures(1, &id);
        }
    }
    cubeMapCache.clear();
    loadedTextures.clear();
    missingTextures.clear();
}

static std::string toLowerCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

static bool isSupportedTextureExtLower(std::string_view ext) {
    return ext == ".nif" || ext == ".dds" || ext == ".tga" || ext == ".png";
}

void TextureManager::ensureDirectoryIndex(const std::string& modelDir, const std::string& customDir) {
    if (dirIndexBuilt && indexedModelDir == modelDir && indexedCustomDir == customDir) {
        return;
    }

    indexedModelDir = modelDir;
    indexedCustomDir = customDir;
    indexedSearchDirs.clear();
    fileByNameLower.clear();
    fileByStemLower.clear();

    std::unordered_set<std::string> visitedDirs;
    auto addCandidateDir = [&](const fs::path& dir) {
        if (dir.empty()) return;
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) return;
        std::string norm = toLowerCopy(dir.lexically_normal().string());
        if (visitedDirs.insert(norm).second) {
            indexedSearchDirs.push_back(dir.string());
        }
    };

    // High-priority: model directory & its parents' Textures folders
    if (!modelDir.empty()) {
        fs::path curr(modelDir);
        for (int depth = 0; depth < 5 && !curr.empty() && curr != curr.parent_path(); ++depth) {
            addCandidateDir(curr);
            addCandidateDir(curr / "Textures");
            addCandidateDir(curr / "textures");

            std::error_code ec;
            for (const auto& entry : fs::directory_iterator(curr, fs::directory_options::skip_permission_denied, ec)) {
                if (ec) break;
                if (entry.is_directory(ec)) {
                    const fs::path& p = entry.path();
                    addCandidateDir(p);
                    addCandidateDir(p / "Textures");
                    addCandidateDir(p / "textures");
                }
            }

            curr = curr.parent_path();
        }
    }

    if (!customDir.empty()) {
        fs::path cPath(customDir);
        addCandidateDir(cPath);
        addCandidateDir(cPath / "Textures");
        addCandidateDir(cPath / "textures");
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(cPath, fs::directory_options::skip_permission_denied, ec)) {
            if (ec) break;
            if (entry.is_directory(ec)) {
                const fs::path& p = entry.path();
                addCandidateDir(p);
                addCandidateDir(p / "Textures");
                addCandidateDir(p / "textures");
            }
        }
    }

    addCandidateDir(".");
    addCandidateDir("Textures");
    addCandidateDir("textures");
    addCandidateDir("data");
    addCandidateDir("data/Textures");
    addCandidateDir("tests/data");
    addCandidateDir("../data");
    addCandidateDir("../../data");

    // Scan each unique existing directory ONCE and index texture filenames/stems
    fileByNameLower.reserve(4096);
    fileByStemLower.reserve(4096);
    fileByBaseStemLower.reserve(4096);

    auto stripHashSuffix = [](const std::string& stemLower) -> std::string {
        size_t pos = stemLower.rfind("__");
        if (pos == std::string::npos || pos == 0 || pos + 2 >= stemLower.size()) {
            return {};
        }
        for (size_t i = pos + 2; i < stemLower.size(); ++i) {
            if (!std::isxdigit(static_cast<unsigned char>(stemLower[i]))) {
                return {};
            }
        }
        return stemLower.substr(0, pos);
    };

    for (const auto& dirStr : indexedSearchDirs) {
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(dirStr, fs::directory_options::skip_permission_denied, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            const fs::path& p = entry.path();
            std::string ext = toLowerCopy(p.extension().string());
            if (!isSupportedTextureExtLower(ext)) continue;

            std::string fullPath = p.string();
            std::string nameLower = toLowerCopy(p.filename().string());
            fileByNameLower.emplace(nameLower, fullPath);

            std::string stemLower = toLowerCopy(p.stem().string());
            auto it = fileByStemLower.find(stemLower);
            if (it == fileByStemLower.end()) {
                fileByStemLower.emplace(stemLower, fullPath);
            }
            else if (ext == ".nif") {
                // Prefer .nif over other formats if existing entry is not .nif
                if (toLowerCopy(fs::path(it->second).extension().string()) != ".nif") {
                    it->second = fullPath;
                }
            }

            std::string baseStem = stripHashSuffix(stemLower);
            if (!baseStem.empty()) {
                auto bit = fileByBaseStemLower.find(baseStem);
                if (bit == fileByBaseStemLower.end()) {
                    fileByBaseStemLower.emplace(baseStem, fullPath);
                }
                else if (ext == ".nif") {
                    if (toLowerCopy(fs::path(bit->second).extension().string()) != ".nif") {
                        bit->second = fullPath;
                    }
                }
            }
        }
    }

    dirIndexBuilt = true;
}

std::string TextureManager::resolveTextureFile(const std::string& rawPath,
                                               const std::string& modelDir,
                                               const std::string& customDir) {
    if (rawPath.empty()) return "";

    std::error_code ec;
    if (fs::is_regular_file(rawPath, ec)) return rawPath;

    ensureDirectoryIndex(modelDir, customDir);

    fs::path rawP(rawPath);
    std::string nameLower = toLowerCopy(rawP.filename().string());
    if (auto it = fileByNameLower.find(nameLower); it != fileByNameLower.end()) {
        return it->second;
    }

    std::string stemLower = toLowerCopy(rawP.stem().string());
    if (auto it = fileByStemLower.find(stemLower); it != fileByStemLower.end()) {
        return it->second;
    }

    if (allowHashFallback) {
        size_t pos = stemLower.rfind("__");
        if (pos != std::string::npos && pos > 0 && pos + 2 < stemLower.size()) {
            bool allHex = true;
            for (size_t i = pos + 2; i < stemLower.size(); ++i) {
                if (!std::isxdigit(static_cast<unsigned char>(stemLower[i]))) {
                    allHex = false;
                    break;
                }
            }
            if (allHex) {
                std::string baseStem = stemLower.substr(0, pos);
                if (auto it = fileByBaseStemLower.find(baseStem); it != fileByBaseStemLower.end()) {
                    return it->second;
                }
                if (auto it = fileByStemLower.find(baseStem); it != fileByStemLower.end()) {
                    return it->second;
                }
            }
        }
    }

    return "";
}

static GLuint uploadRawPixelDataToGL(PixelFormat pixelFormat,
                                     uint8_t bitsPerPixel,
                                     uint32_t numMipMaps,
                                     const std::vector<MipMap>& mipMaps,
                                     const std::vector<uint8_t>& pixelData,
                                     GLfloat maxAniso) {
    if (mipMaps.empty() || pixelData.empty()) {
        return 0;
    }

    GLuint texId = 0;
    glGenTextures(1, &texId);
    glBindTexture(GL_TEXTURE_2D, texId);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    if (maxAniso > 1.0f) {
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, maxAniso);
    }

    uint32_t levelsUploaded = 0;
    uint32_t mipCount = std::min<uint32_t>(numMipMaps, static_cast<uint32_t>(mipMaps.size()));

    for (uint32_t level = 0; level < mipCount; ++level) {
        const auto& mm = mipMaps[level];
        if (mm.offset >= pixelData.size()) break;

        const uint8_t* dataPtr = pixelData.data() + mm.offset;
        size_t availableBytes = pixelData.size() - mm.offset;

        if (pixelFormat == PixelFormat::PX_FMT_DXT1) {
            uint32_t imageSize = std::max(1u, (mm.width + 3) / 4) * std::max(1u, (mm.height + 3) / 4) * 8;
            if (imageSize <= availableBytes) {
                glCompressedTexImage2D(GL_TEXTURE_2D, level, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,
                                       mm.width, mm.height, 0, imageSize, dataPtr);
                levelsUploaded++;
            }
        }
        else if (pixelFormat == PixelFormat::PX_FMT_DXT3) {
            uint32_t imageSize = std::max(1u, (mm.width + 3) / 4) * std::max(1u, (mm.height + 3) / 4) * 16;
            if (imageSize <= availableBytes) {
                glCompressedTexImage2D(GL_TEXTURE_2D, level, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,
                                       mm.width, mm.height, 0, imageSize, dataPtr);
                levelsUploaded++;
            }
        }
        else if (pixelFormat == PixelFormat::PX_FMT_DXT5) {
            uint32_t imageSize = std::max(1u, (mm.width + 3) / 4) * std::max(1u, (mm.height + 3) / 4) * 16;
            if (imageSize <= availableBytes) {
                glCompressedTexImage2D(GL_TEXTURE_2D, level, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,
                                       mm.width, mm.height, 0, imageSize, dataPtr);
                levelsUploaded++;
            }
        }
        else if (pixelFormat == PixelFormat::PX_FMT_RGBA) {
            size_t expectedSize = static_cast<size_t>(mm.width) * mm.height * 4;
            if (expectedSize <= availableBytes) {
                glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, mm.width, mm.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, dataPtr);
                levelsUploaded++;
            }
        }
        else if (pixelFormat == PixelFormat::PX_FMT_RGB) {
            if (bitsPerPixel == 16) {
                size_t expectedSize = static_cast<size_t>(mm.width) * mm.height * 2;
                if (expectedSize <= availableBytes) {
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
                    glTexImage2D(GL_TEXTURE_2D, level, GL_RGB, mm.width, mm.height, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, dataPtr);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                    levelsUploaded++;
                }
            }
            else {
                size_t expectedSize = static_cast<size_t>(mm.width) * mm.height * 3;
                if (expectedSize <= availableBytes) {
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                    glTexImage2D(GL_TEXTURE_2D, level, GL_RGB, mm.width, mm.height, 0, GL_RGB, GL_UNSIGNED_BYTE, dataPtr);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                    levelsUploaded++;
                }
            }
        }
    }

    if (levelsUploaded == 0) {
        glBindTexture(GL_TEXTURE_2D, 0);
        glDeleteTextures(1, &texId);
        return 0;
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);

    bool isCompressed = (pixelFormat == PixelFormat::PX_FMT_DXT1 ||
                         pixelFormat == PixelFormat::PX_FMT_DXT3 ||
                         pixelFormat == PixelFormat::PX_FMT_DXT5);

    if (levelsUploaded > 1) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(levelsUploaded - 1));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    else {
        if (!isCompressed) {
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        }
        else {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        }
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    return texId;
}

static GLuint uploadCubeMapRawToGL(PixelFormat pixelFormat,
                                   uint32_t numMipMaps,
                                   const std::vector<MipMap>& mipMaps,
                                   const std::vector<uint8_t>& pixelData,
                                   uint32_t numFaces,
                                   GLfloat maxAnisotropy) {
    if (mipMaps.empty() || pixelData.empty() || numFaces == 0) {
        return 0;
    }

    const uint32_t faceCount = (numFaces >= 6) ? 6u : 1u;
    const size_t faceStride = pixelData.size() / numFaces;
    if (faceStride == 0) return 0;

    GLuint texId = 0;
    glGenTextures(1, &texId);
    glBindTexture(GL_TEXTURE_CUBE_MAP, texId);

    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (maxAnisotropy > 1.0f) {
        glTexParameterf(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_ANISOTROPY_EXT, maxAnisotropy);
    }

    uint32_t maxLevelsUploaded = 0;
    for (uint32_t dstFace = 0; dstFace < 6; ++dstFace) {
        const uint32_t srcFace = (faceCount == 6) ? dstFace : 0u;
        const size_t faceBase = static_cast<size_t>(srcFace) * faceStride;
        const GLenum target = GL_TEXTURE_CUBE_MAP_POSITIVE_X + dstFace;
        uint32_t levelsUploaded = 0;

        for (uint32_t level = 0; level < numMipMaps && level < mipMaps.size(); ++level) {
            const auto& mm = mipMaps[level];
            if (mm.width == 0 || mm.height == 0 || mm.offset >= faceStride) continue;
            const uint8_t* dataPtr = pixelData.data() + faceBase + mm.offset;
            const size_t availableBytes = faceStride - mm.offset;

            if (pixelFormat == PixelFormat::PX_FMT_DXT1) {
                uint32_t imageSize = std::max(1u, (mm.width + 3) / 4) * std::max(1u, (mm.height + 3) / 4) * 8;
                if (imageSize <= availableBytes) {
                    glCompressedTexImage2D(target, level, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,
                                           mm.width, mm.height, 0, imageSize, dataPtr);
                    levelsUploaded++;
                }
            }
            else if (pixelFormat == PixelFormat::PX_FMT_DXT3) {
                uint32_t imageSize = std::max(1u, (mm.width + 3) / 4) * std::max(1u, (mm.height + 3) / 4) * 16;
                if (imageSize <= availableBytes) {
                    glCompressedTexImage2D(target, level, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,
                                           mm.width, mm.height, 0, imageSize, dataPtr);
                    levelsUploaded++;
                }
            }
            else if (pixelFormat == PixelFormat::PX_FMT_DXT5) {
                uint32_t imageSize = std::max(1u, (mm.width + 3) / 4) * std::max(1u, (mm.height + 3) / 4) * 16;
                if (imageSize <= availableBytes) {
                    glCompressedTexImage2D(target, level, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,
                                           mm.width, mm.height, 0, imageSize, dataPtr);
                    levelsUploaded++;
                }
            }
            else if (pixelFormat == PixelFormat::PX_FMT_RGBA) {
                size_t expectedSize = static_cast<size_t>(mm.width) * mm.height * 4;
                if (expectedSize <= availableBytes) {
                    glTexImage2D(target, level, GL_RGBA, mm.width, mm.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, dataPtr);
                    levelsUploaded++;
                }
            }
            else if (pixelFormat == PixelFormat::PX_FMT_RGB) {
                size_t expectedSize = static_cast<size_t>(mm.width) * mm.height * 3;
                if (expectedSize <= availableBytes) {
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                    glTexImage2D(target, level, GL_RGB, mm.width, mm.height, 0, GL_RGB, GL_UNSIGNED_BYTE, dataPtr);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                    levelsUploaded++;
                }
            }
        }
        maxLevelsUploaded = std::max(maxLevelsUploaded, levelsUploaded);
    }

    if (maxLevelsUploaded == 0) {
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
        glDeleteTextures(1, &texId);
        return 0;
    }

    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
    bool isCompressed = (pixelFormat == PixelFormat::PX_FMT_DXT1 ||
                         pixelFormat == PixelFormat::PX_FMT_DXT3 ||
                         pixelFormat == PixelFormat::PX_FMT_DXT5);
    if (maxLevelsUploaded > 1) {
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(maxLevelsUploaded - 1));
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    else if (!isCompressed) {
        glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    else {
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }

    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    return texId;
}

GLuint TextureManager::uploadPixelDataToGL(const NiPixelData& pixelData) {
    return uploadRawPixelDataToGL(pixelData.pixelFormat, pixelData.bitsPerPixel, pixelData.numMipMaps, pixelData.mipMaps, pixelData.pixelData, maxAnisotropy);
}

GLuint TextureManager::loadFromPixelData(const NiPixelData& pixelData) {
    return uploadPixelDataToGL(pixelData);
}

void TextureManager::loadSceneTextures(NiFile& currentFile,
                                       SceneData& scene,
                                       const std::string& customTextureDir,
                                       const std::string& modelDirectory) {
    auto tStart = std::chrono::steady_clock::now();
    ensureDirectoryIndex(modelDirectory, customTextureDir);

    struct PendingExternalJob
    {
        std::string resolvedPath;
        std::vector<std::string> rawAliases;
        PixelFormat pixelFormat = PixelFormat::PX_FMT_UNKNOWN;
        uint8_t bitsPerPixel = 0;
        uint32_t numMipMaps = 0;
        std::vector<MipMap> mipMaps;
        std::vector<uint8_t> pixelData;
        bool ok = false;
    };

    std::vector<PendingExternalJob> jobs;
    std::unordered_map<std::string, size_t> resolvedToJobIdx;

    auto registerExternalIfNeeded = [&](const std::string& rawPath, int embeddedIdx) {
        if (embeddedIdx >= 0 && embeddedIdx < static_cast<int>(currentFile.blocks.size())) {
            // Will be resolved from embedded block directly
            return;
        }
        if (rawPath.empty()) return;
        if (textureCache.find(rawPath) != textureCache.end()) return;

        std::string resolved = resolveTextureFile(rawPath, modelDirectory, customTextureDir);
        if (resolved.empty()) {
            if (std::find(missingTextures.begin(), missingTextures.end(), rawPath) == missingTextures.end()) {
                missingTextures.push_back(rawPath);
            }
            textureCache[rawPath] = 0;
            return;
        }

        auto resCacheIt = textureCache.find(resolved);
        if (resCacheIt != textureCache.end()) {
            textureCache[rawPath] = resCacheIt->second;
            return;
        }

        auto jobIt = resolvedToJobIdx.find(resolved);
        if (jobIt != resolvedToJobIdx.end()) {
            jobs[jobIt->second].rawAliases.push_back(rawPath);
        }
        else {
            size_t idx = jobs.size();
            resolvedToJobIdx[resolved] = idx;
            PendingExternalJob job;
            job.resolvedPath = resolved;
            job.rawAliases.push_back(rawPath);
            jobs.push_back(std::move(job));
        }
    };

    // 1. Collect all unique external texture files to parse
    for (const auto& mesh : scene.meshes) {
        if (mesh.hasTexture) {
            registerExternalIfNeeded(mesh.texturePath, mesh.embeddedPixelDataIndex);
        }
        if (mesh.hasGlowTexture) {
            registerExternalIfNeeded(mesh.glowTexturePath, mesh.glowEmbeddedPixelDataIndex);
        }
        if (mesh.hasDetailTexture) {
            registerExternalIfNeeded(mesh.detailTexturePath, mesh.detailEmbeddedPixelDataIndex);
        }
    }
    for (const auto& ps : scene.particleSystems) {
        if (!ps.texturePath.empty() || ps.embeddedPixelDataIndex >= 0) {
            registerExternalIfNeeded(ps.texturePath, ps.embeddedPixelDataIndex);
        }
    }
    for (const auto& tr : scene.animations.tracks) {
        if (tr.kind != AnimTrackKind::Flipbook) continue;
        for (size_t i = 0; i < tr.flipSourcePaths.size(); ++i) {
            int emb = (i < tr.flipEmbeddedIndices.size()) ? tr.flipEmbeddedIndices[i] : -1;
            registerExternalIfNeeded(tr.flipSourcePaths[i], emb);
        }
    }

    // 2. Parse all unique external texture NIFs in parallel on worker threads
    if (!jobs.empty()) {
        unsigned int hwThreads = std::thread::hardware_concurrency();
        unsigned int workerCount = std::min<unsigned int>(static_cast<unsigned int>(jobs.size()),
                                                          std::max<unsigned int>(1u, hwThreads));
        std::atomic<size_t> nextJob{ 0 };

        auto workerFn = [&]() {
            while (true) {
                size_t idx = nextJob.fetch_add(1, std::memory_order_relaxed);
                if (idx >= jobs.size()) break;
                auto& job = jobs[idx];
                try {
                    NiFile texNif(job.resolvedPath);
                    for (const auto& block : texNif.blocks) {
                        if (auto pxData = std::dynamic_pointer_cast<NiPixelData>(block)) {
                            job.pixelFormat = pxData->pixelFormat;
                            job.bitsPerPixel = pxData->bitsPerPixel;
                            job.numMipMaps = pxData->numMipMaps;
                            job.mipMaps = std::move(pxData->mipMaps);
                            job.pixelData = std::move(pxData->pixelData);
                            job.ok = !job.mipMaps.empty() && !job.pixelData.empty();
                            if (job.ok) break;
                        }
                        else if (auto pTex = std::dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(block)) {
                            job.pixelFormat = pTex->pixelFormat;
                            job.bitsPerPixel = pTex->bitsPerPixel;
                            job.numMipMaps = pTex->numMipMaps;
                            job.mipMaps = std::move(pTex->mipMaps);
                            job.pixelData = std::move(pTex->pixelData);
                            job.ok = !job.mipMaps.empty() && !job.pixelData.empty();
                            if (job.ok) break;
                        }
                    }
                }
                catch (...) {
                    job.ok = false;
                }
            }
        };

        if (workerCount <= 1) {
            workerFn();
        }
        else {
            std::vector<std::thread> threads;
            threads.reserve(workerCount);
            for (unsigned int t = 0; t < workerCount; ++t) {
                threads.emplace_back(workerFn);
            }
            for (auto& th : threads) {
                th.join();
            }
        }

        // 3. Upload decoded textures to OpenGL on the main thread
        for (auto& job : jobs) {
            GLuint texId = 0;
            if (job.ok) {
                texId = uploadRawPixelDataToGL(job.pixelFormat, job.bitsPerPixel, job.numMipMaps, job.mipMaps, job.pixelData, maxAnisotropy);
            }
            textureCache[job.resolvedPath] = texId;
            for (const auto& alias : job.rawAliases) {
                textureCache[alias] = texId;
            }
            if (texId != 0) {
                LoadedTextureInfo info;
                info.texId = texId;
                info.name = fs::path(job.resolvedPath).filename().string();
                info.sourcePath = job.resolvedPath;
                if (!job.mipMaps.empty()) {
                    info.width = static_cast<int>(job.mipMaps[0].width);
                    info.height = static_cast<int>(job.mipMaps[0].height);
                }
                loadedTextures.push_back(std::move(info));
            }
        }
    }

    // 4. Bind all mesh textures and flipbook frames (embedded + cached external)
    for (auto& mesh : scene.meshes) {
        if (mesh.hasTexture) {
            mesh.textureId = getOrCreateTexture(currentFile, mesh.texturePath, mesh.embeddedPixelDataIndex, customTextureDir, modelDirectory);
        }
        if (mesh.hasGlowTexture) {
            mesh.glowTextureId = getOrCreateTexture(currentFile, mesh.glowTexturePath, mesh.glowEmbeddedPixelDataIndex, customTextureDir, modelDirectory);
        }
        if (mesh.hasDetailTexture) {
            mesh.detailTextureId = getOrCreateTexture(currentFile, mesh.detailTexturePath, mesh.detailEmbeddedPixelDataIndex, customTextureDir, modelDirectory);
        }
    }
    for (auto& tr : scene.animations.tracks) {
        if (tr.kind != AnimTrackKind::Flipbook) continue;
        tr.flipTextureIds.resize(tr.flipSourcePaths.size(), 0);
        for (size_t i = 0; i < tr.flipSourcePaths.size(); ++i) {
            int emb = (i < tr.flipEmbeddedIndices.size()) ? tr.flipEmbeddedIndices[i] : -1;
            tr.flipTextureIds[i] = getOrCreateTexture(currentFile, tr.flipSourcePaths[i], emb, customTextureDir, modelDirectory);
        }
    }
    for (auto& eff : scene.textureEffects) {
        if (eff.isCubeMap) {
            eff.texId = getOrCreateCubeMap(currentFile, eff.sourcePath, eff.embeddedPixelDataIndex);
        }
        else if (!eff.sourcePath.empty() || eff.embeddedPixelDataIndex >= 0) {
            eff.texId = getOrCreateTexture(currentFile, eff.sourcePath, eff.embeddedPixelDataIndex, customTextureDir, modelDirectory);
        }
    }
    for (auto& ps : scene.particleSystems) {
        if (!ps.texturePath.empty() || ps.embeddedPixelDataIndex >= 0) {
            ps.textureId = getOrCreateTexture(currentFile, ps.texturePath, ps.embeddedPixelDataIndex, customTextureDir, modelDirectory);
        }
    }
    ++scene.version;

    auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - tStart).count();
    std::cout << "Loaded " << loadedTextures.size() << " textures (" << missingTextures.size()
              << " missing) in " << elapsedMs << " ms.\n";
}

GLuint TextureManager::getOrCreateCubeMap(NiFile& currentFile,
                                          const std::string& texturePath,
                                          int embeddedPixelDataIndex) {
    (void)texturePath;
    if (embeddedPixelDataIndex < 0 || embeddedPixelDataIndex >= static_cast<int>(currentFile.blocks.size())) {
        return 0;
    }

    auto it = cubeMapCache.find(embeddedPixelDataIndex);
    if (it != cubeMapCache.end()) {
        return it->second;
    }

    GLuint texId = 0;
    if (auto pTex = std::dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(currentFile.blocks[embeddedPixelDataIndex])) {
        texId = uploadCubeMapRawToGL(pTex->pixelFormat, pTex->numMipMaps, pTex->mipMaps, pTex->pixelData, pTex->numFaces, maxAnisotropy);
    }
    else if (auto pxData = std::dynamic_pointer_cast<NiPixelData>(currentFile.blocks[embeddedPixelDataIndex])) {
        texId = uploadCubeMapRawToGL(pxData->pixelFormat, pxData->numMipMaps, pxData->mipMaps, pxData->pixelData, pxData->numFaces, maxAnisotropy);
    }

    cubeMapCache[embeddedPixelDataIndex] = texId;
    return texId;
}

GLuint TextureManager::getOrCreateTexture(NiFile& currentFile,
                                          const std::string& texturePath,
                                          int embeddedPixelDataIndex,
                                          const std::string& customTextureDir,
                                          const std::string& modelDirectory) {
    // 1. Check embedded NiPixelData if valid
    if (embeddedPixelDataIndex >= 0 && embeddedPixelDataIndex < (int)currentFile.blocks.size()) {
        auto it = embeddedCache.find(embeddedPixelDataIndex);
        if (it != embeddedCache.end()) {
            return it->second;
        }

        if (auto pxData = std::dynamic_pointer_cast<NiPixelData>(currentFile.blocks[embeddedPixelDataIndex])) {
            GLuint texId = uploadPixelDataToGL(*pxData);
            if (texId != 0) {
                embeddedCache[embeddedPixelDataIndex] = texId;
                LoadedTextureInfo info;
                info.texId = texId;
                info.name = texturePath.empty() ? ("PixelData_" + std::to_string(embeddedPixelDataIndex))
                                                : fs::path(texturePath).filename().string();
                info.sourcePath = texturePath.empty() ? "(embedded)" : texturePath;
                if (!pxData->mipMaps.empty()) {
                    info.width = static_cast<int>(pxData->mipMaps[0].width);
                    info.height = static_cast<int>(pxData->mipMaps[0].height);
                }
                loadedTextures.push_back(std::move(info));
                return texId;
            }
        }
        else if (auto pTex = std::dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(currentFile.blocks[embeddedPixelDataIndex])) {
            GLuint texId = uploadRawPixelDataToGL(pTex->pixelFormat, pTex->bitsPerPixel, pTex->numMipMaps, pTex->mipMaps, pTex->pixelData, maxAnisotropy);
            if (texId != 0) {
                embeddedCache[embeddedPixelDataIndex] = texId;
                LoadedTextureInfo info;
                info.texId = texId;
                info.name = texturePath.empty() ? ("PersistentTex_" + std::to_string(embeddedPixelDataIndex))
                                                : fs::path(texturePath).filename().string();
                info.sourcePath = texturePath.empty() ? "(embedded)" : texturePath;
                if (!pTex->mipMaps.empty()) {
                    info.width = static_cast<int>(pTex->mipMaps[0].width);
                    info.height = static_cast<int>(pTex->mipMaps[0].height);
                }
                loadedTextures.push_back(std::move(info));
                return texId;
            }
        }
    }

    // 2. Check external texture path
    if (texturePath.empty()) {
        return 0;
    }

    auto cacheIt = textureCache.find(texturePath);
    if (cacheIt != textureCache.end()) {
        return cacheIt->second;
    }

    std::string resolved = resolveTextureFile(texturePath, modelDirectory, customTextureDir);
    if (resolved.empty() && m_wadReader && m_wadReader->isOpen()) {
        int recIdx = m_wadReader->findTextureEntry(texturePath, allowHashFallback);
        if (recIdx >= 0) {
            std::vector<uint8_t> bytes;
            std::string wadErr;
            if (m_wadReader->readEntry(recIdx, bytes, wadErr) && !bytes.empty()) {
                try {
                    const std::string& entryName = m_wadReader->getRecords()[recIdx].filename;
                    NiFile texNif(bytes);
                    for (const auto& block : texNif.blocks) {
                        GLuint texId = 0;
                        int w = 0, h = 0;
                        if (auto pxData = std::dynamic_pointer_cast<NiPixelData>(block)) {
                            texId = uploadPixelDataToGL(*pxData);
                            if (!pxData->mipMaps.empty()) {
                                w = static_cast<int>(pxData->mipMaps[0].width);
                                h = static_cast<int>(pxData->mipMaps[0].height);
                            }
                        }
                        else if (auto pTex = std::dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(block)) {
                            texId = uploadRawPixelDataToGL(pTex->pixelFormat, pTex->bitsPerPixel, pTex->numMipMaps, pTex->mipMaps, pTex->pixelData, maxAnisotropy);
                            if (!pTex->mipMaps.empty()) {
                                w = static_cast<int>(pTex->mipMaps[0].width);
                                h = static_cast<int>(pTex->mipMaps[0].height);
                            }
                        }
                        if (texId != 0) {
                            textureCache[texturePath] = texId;
                            LoadedTextureInfo info;
                            info.texId = texId;
                            info.name = fs::path(entryName).filename().string();
                            info.sourcePath = "(WAD) " + entryName;
                            info.width = w;
                            info.height = h;
                            loadedTextures.push_back(std::move(info));
                            std::cout << "Loaded texture from WAD: " << entryName << " (ID: " << texId << ")\n";
                            return texId;
                        }
                    }
                }
                catch (const std::exception& e) {
                    std::cerr << "Failed to parse WAD texture " << texturePath << ": " << e.what() << "\n";
                }
            }
        }
    }
    if (resolved.empty()) {
        if (std::find(missingTextures.begin(), missingTextures.end(), texturePath) == missingTextures.end()) {
            missingTextures.push_back(texturePath);
        }
        textureCache[texturePath] = 0;
        return 0;
    }

    auto resIt = textureCache.find(resolved);
    if (resIt != textureCache.end()) {
        textureCache[texturePath] = resIt->second;
        return resIt->second;
    }

    // Load as texture .nif containing NiPixelData
    try {
        NiFile texNif(resolved);
        for (const auto& block : texNif.blocks) {
            GLuint texId = 0;
            int w = 0, h = 0;
            if (auto pxData = std::dynamic_pointer_cast<NiPixelData>(block)) {
                texId = uploadPixelDataToGL(*pxData);
                if (!pxData->mipMaps.empty()) {
                    w = static_cast<int>(pxData->mipMaps[0].width);
                    h = static_cast<int>(pxData->mipMaps[0].height);
                }
            }
            else if (auto pTex = std::dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(block)) {
                texId = uploadRawPixelDataToGL(pTex->pixelFormat, pTex->bitsPerPixel, pTex->numMipMaps, pTex->mipMaps, pTex->pixelData, maxAnisotropy);
                if (!pTex->mipMaps.empty()) {
                    w = static_cast<int>(pTex->mipMaps[0].width);
                    h = static_cast<int>(pTex->mipMaps[0].height);
                }
            }
            if (texId != 0) {
                textureCache[texturePath] = texId;
                textureCache[resolved] = texId;
                LoadedTextureInfo info;
                info.texId = texId;
                info.name = fs::path(resolved).filename().string();
                info.sourcePath = resolved;
                info.width = w;
                info.height = h;
                loadedTextures.push_back(std::move(info));
                std::cout << "Loaded texture from NIF: " << resolved << " (ID: " << texId << ")\n";
                return texId;
            }
        }
    }
    catch (const std::exception& e) {
        std::cerr << "Failed to parse texture NIF " << resolved << ": " << e.what() << "\n";
    }

    textureCache[texturePath] = 0;
    return 0;
}
