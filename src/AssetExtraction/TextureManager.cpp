#include "TextureManager.hpp"
#include "Core/NiFile.hpp"
#include "Blocks/Data/NiPixelData.hpp"
#include "Blocks/Data/NiPersistentSrcTextureRendererData.hpp"

#include <iostream>
#include <filesystem>
#include <algorithm>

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
    loadedTextures.clear();
    missingTextures.clear();
}

std::string TextureManager::resolveTextureFile(const std::string& rawPath,
                                               const std::string& modelDir,
                                               const std::string& customDir) {
    if (rawPath.empty()) return "";

    // Also check if rawPath directly exists
    if (fs::exists(rawPath)) return rawPath;

    std::string filename = fs::path(rawPath).filename().string();
    std::string stemNif = fs::path(filename).stem().string() + ".nif";
    std::string stemDds = fs::path(filename).stem().string() + ".dds";
    std::string stemTga = fs::path(filename).stem().string() + ".tga";
    std::string stemPng = fs::path(filename).stem().string() + ".png";

    std::vector<fs::path> searchDirs;
    if (!modelDir.empty()) {
        fs::path curr(modelDir);
        for (int depth = 0; depth < 5 && !curr.empty() && curr != curr.parent_path(); ++depth) {
            searchDirs.push_back(curr);
            searchDirs.push_back(curr / "Textures");
            searchDirs.push_back(curr / "textures");

            // Direct sibling directories
            try {
                if (fs::exists(curr) && fs::is_directory(curr)) {
                    for (const auto& entry : fs::directory_iterator(curr)) {
                        if (entry.is_directory()) {
                            searchDirs.push_back(entry.path());
                            searchDirs.push_back(entry.path() / "Textures");
                            searchDirs.push_back(entry.path() / "textures");
                        }
                    }
                }
            }
            catch (...) {}

            curr = curr.parent_path();
        }
    }

    if (!customDir.empty()) {
        fs::path cPath(customDir);
        searchDirs.push_back(cPath);
        searchDirs.push_back(cPath / "Textures");
        searchDirs.push_back(cPath / "textures");
        try {
            if (fs::exists(cPath) && fs::is_directory(cPath)) {
                for (const auto& entry : fs::directory_iterator(cPath)) {
                    if (entry.is_directory()) {
                        searchDirs.push_back(entry.path());
                        searchDirs.push_back(entry.path() / "Textures");
                        searchDirs.push_back(entry.path() / "textures");
                    }
                }
            }
        }
        catch (...) {}
    }

    searchDirs.push_back(".");
    searchDirs.push_back("Textures");
    searchDirs.push_back("textures");
    searchDirs.push_back("data");
    searchDirs.push_back("data/Textures");
    searchDirs.push_back("tests/data");
    searchDirs.push_back("../data");
    searchDirs.push_back("../../data");

    // Check in each directory for filename, rawPath, or alternate extensions
    for (const auto& dir : searchDirs) {
        fs::path p = dir / filename;
        if (fs::exists(p)) return p.string();

        fs::path pRaw = dir / rawPath;
        if (fs::exists(pRaw)) return pRaw.string();

        fs::path pNif = dir / stemNif;
        if (fs::exists(pNif)) return pNif.string();

        fs::path pDds = dir / stemDds;
        if (fs::exists(pDds)) return pDds.string();

        fs::path pTga = dir / stemTga;
        if (fs::exists(pTga)) return pTga.string();

        fs::path pPng = dir / stemPng;
        if (fs::exists(pPng)) return pPng.string();
    }

    return "";
}

static GLuint uploadRawPixelDataToGL(PixelFormat pixelFormat,
                                     uint32_t numMipMaps,
                                     const std::vector<MipMap>& mipMaps,
                                     const std::vector<uint8_t>& pixelData) {
    if (mipMaps.empty() || pixelData.empty()) {
        return 0;
    }

    GLuint texId = 0;
    glGenTextures(1, &texId);
    glBindTexture(GL_TEXTURE_2D, texId);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    // Anisotropic filtering if supported
    GLfloat maxAniso = 1.0f;
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxAniso);
    if (maxAniso > 1.0f) {
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(maxAniso, 8.0f));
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
            size_t expectedSize = static_cast<size_t>(mm.width) * mm.height * 3;
            if (expectedSize <= availableBytes) {
                glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                glTexImage2D(GL_TEXTURE_2D, level, GL_RGB, mm.width, mm.height, 0, GL_RGB, GL_UNSIGNED_BYTE, dataPtr);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                levelsUploaded++;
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

GLuint TextureManager::uploadPixelDataToGL(const NiPixelData& pixelData) {
    return uploadRawPixelDataToGL(pixelData.pixelFormat, pixelData.numMipMaps, pixelData.mipMaps, pixelData.pixelData);
}

GLuint TextureManager::loadFromPixelData(const NiPixelData& pixelData) {
    return uploadPixelDataToGL(pixelData);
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
            GLuint texId = uploadRawPixelDataToGL(pTex->pixelFormat, pTex->numMipMaps, pTex->mipMaps, pTex->pixelData);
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
                texId = uploadRawPixelDataToGL(pTex->pixelFormat, pTex->numMipMaps, pTex->mipMaps, pTex->pixelData);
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
