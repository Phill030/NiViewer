#include "FbxExporter.hpp"
#include <glad/gl.h>
#include <glm/gtc/matrix_transform.hpp>
#include <zlib.h>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <memory>

namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------------------
// PNG encoding (in-memory RGBA8 -> PNG bytes using zlib)
// ---------------------------------------------------------------------------
void writeBE32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

void writePngChunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data, size_t len) {
    writeBE32(out, static_cast<uint32_t>(len));
    size_t typeOffset = out.size();
    out.insert(out.end(), type, type + 4);
    if (len > 0 && data) {
        out.insert(out.end(), data, data + len);
    }
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, out.data() + typeOffset, static_cast<uInt>(4 + len));
    writeBE32(out, static_cast<uint32_t>(crc));
}

bool encodePngRGBA(int width, int height, const uint8_t* rgba, std::vector<uint8_t>& outPng) {
    outPng.clear();
    if (width <= 0 || height <= 0 || !rgba) return false;

    const size_t stride = static_cast<size_t>(width) * 4;
    std::vector<uint8_t> raw;
    raw.reserve(static_cast<size_t>(height) * (1 + stride));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0); // Filter type 0 (None)
        const uint8_t* row = rgba + static_cast<size_t>(y) * stride;
        raw.insert(raw.end(), row, row + stride);
    }

    uLongf compSize = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> compressed(compSize);
    if (compress2(compressed.data(), &compSize, raw.data(), static_cast<uLong>(raw.size()), Z_DEFAULT_COMPRESSION) != Z_OK) {
        return false;
    }
    compressed.resize(compSize);

    outPng.reserve(64 + compressed.size());
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    outPng.insert(outPng.end(), sig, sig + 8);

    std::vector<uint8_t> ihdr;
    ihdr.reserve(13);
    writeBE32(ihdr, static_cast<uint32_t>(width));
    writeBE32(ihdr, static_cast<uint32_t>(height));
    ihdr.push_back(8); // Bit depth
    ihdr.push_back(6); // Color type: RGBA
    ihdr.push_back(0); // Compression
    ihdr.push_back(0); // Filter
    ihdr.push_back(0); // Interlace
    writePngChunk(outPng, "IHDR", ihdr.data(), ihdr.size());
    writePngChunk(outPng, "IDAT", compressed.data(), compressed.size());
    writePngChunk(outPng, "IEND", nullptr, 0);
    return true;
}

bool readGlTextureAsPng(GLuint texId,
                        const glm::vec4& colorTint,
                        bool bakeAdditiveAlpha,
                        std::vector<uint8_t>& outPng) {
    if (texId == 0) return false;
    glBindTexture(GL_TEXTURE_2D, texId);
    GLint width = 0, height = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) {
        glBindTexture(GL_TEXTURE_2D, 0);
        return false;
    }

    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::vector<uint8_t> pixels(pixelCount * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glBindTexture(GL_TEXTURE_2D, 0);

    bool needsTint = (std::abs(colorTint.r - 1.0f) > 0.01f ||
                      std::abs(colorTint.g - 1.0f) > 0.01f ||
                      std::abs(colorTint.b - 1.0f) > 0.01f ||
                      std::abs(colorTint.a - 1.0f) > 0.01f);

    if (needsTint || bakeAdditiveAlpha) {
        for (size_t i = 0; i < pixelCount; ++i) {
            uint8_t* p = &pixels[i * 4];
            float r = (p[0] / 255.0f) * colorTint.r;
            float g = (p[1] / 255.0f) * colorTint.g;
            float b = (p[2] / 255.0f) * colorTint.b;
            float a = (p[3] / 255.0f) * colorTint.a;

            if (bakeAdditiveAlpha) {
                // For additive textures (e.g. sunrays with GL_ONE, GL_ONE), the source alpha
                // channel is ignored in OpenGL (often 0). Derive alpha directly from RGB luminance
                // so black backgrounds become transparent while bright rays stay visible and glowing.
                float lum = std::max({ r, g, b });
                a = std::clamp(lum * colorTint.a, 0.0f, 1.0f);
            }

            p[0] = static_cast<uint8_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f + 0.5f);
            p[1] = static_cast<uint8_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f + 0.5f);
            p[2] = static_cast<uint8_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f + 0.5f);
            p[3] = static_cast<uint8_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }

    return encodePngRGBA(width, height, pixels.data(), outPng);
}

// ---------------------------------------------------------------------------
// Binary FBX 7.4 writer
// ---------------------------------------------------------------------------
void appendLE16(std::vector<uint8_t>& b, int16_t v) {
    uint8_t raw[2];
    std::memcpy(raw, &v, 2);
    b.insert(b.end(), raw, raw + 2);
}

void appendLE32(std::vector<uint8_t>& b, uint32_t v) {
    uint8_t raw[4];
    std::memcpy(raw, &v, 4);
    b.insert(b.end(), raw, raw + 4);
}

void appendLE64(std::vector<uint8_t>& b, int64_t v) {
    uint8_t raw[8];
    std::memcpy(raw, &v, 8);
    b.insert(b.end(), raw, raw + 8);
}

void appendDouble(std::vector<uint8_t>& b, double v) {
    uint8_t raw[8];
    std::memcpy(raw, &v, 8);
    b.insert(b.end(), raw, raw + 8);
}

struct FbxNode
{
    std::string name;
    std::vector<uint8_t> props;
    uint32_t propCount = 0;
    std::vector<FbxNode> children;
    bool forceNullRecord = false; // For empty container nodes like References / Properties70

    explicit FbxNode(std::string n, bool emptyContainer = false)
        : name(std::move(n)), forceNullRecord(emptyContainer) {}

    FbxNode& addBool(bool v) {
        props.push_back('C');
        props.push_back(v ? 1 : 0);
        ++propCount;
        return *this;
    }

    FbxNode& addI16(int16_t v) {
        props.push_back('Y');
        appendLE16(props, v);
        ++propCount;
        return *this;
    }

    FbxNode& addI32(int32_t v) {
        props.push_back('I');
        appendLE32(props, static_cast<uint32_t>(v));
        ++propCount;
        return *this;
    }

    FbxNode& addI64(int64_t v) {
        props.push_back('L');
        appendLE64(props, v);
        ++propCount;
        return *this;
    }

    FbxNode& addF64(double v) {
        props.push_back('D');
        appendDouble(props, v);
        ++propCount;
        return *this;
    }

    FbxNode& addStr(const std::string& s) {
        props.push_back('S');
        appendLE32(props, static_cast<uint32_t>(s.size()));
        props.insert(props.end(), s.begin(), s.end());
        ++propCount;
        return *this;
    }

    // Binary FBX object name format: "ObjectName\x00\x01ClassName"
    FbxNode& addObjName(const std::string& objName, const std::string& className) {
        std::string full;
        full.reserve(objName.size() + 2 + className.size());
        full.append(objName);
        full.push_back('\0');
        full.push_back('\x01');
        full.append(className);
        return addStr(full);
    }

    FbxNode& addRaw(const uint8_t* data, size_t len) {
        props.push_back('R');
        appendLE32(props, static_cast<uint32_t>(len));
        if (len > 0 && data) {
            props.insert(props.end(), data, data + len);
        }
        ++propCount;
        return *this;
    }

    template<typename T>
    FbxNode& addArray(char typeCode, const std::vector<T>& arr) {
        props.push_back(static_cast<uint8_t>(typeCode));
        appendLE32(props, static_cast<uint32_t>(arr.size()));
        const uint8_t* rawPtr = reinterpret_cast<const uint8_t*>(arr.data());
        const size_t rawBytes = arr.size() * sizeof(T);

        // Compress arrays larger than 128 bytes with zlib
        if (rawBytes > 128) {
            uLongf compSize = compressBound(static_cast<uLong>(rawBytes));
            std::vector<uint8_t> comp(compSize);
            if (compress2(comp.data(), &compSize, rawPtr, static_cast<uLong>(rawBytes), Z_DEFAULT_COMPRESSION) == Z_OK &&
                compSize < rawBytes) {
                appendLE32(props, 1); // encoding = 1 (zlib)
                appendLE32(props, static_cast<uint32_t>(compSize));
                props.insert(props.end(), comp.data(), comp.data() + compSize);
                ++propCount;
                return *this;
            }
        }

        appendLE32(props, 0); // encoding = 0 (uncompressed)
        appendLE32(props, static_cast<uint32_t>(rawBytes));
        if (rawBytes > 0) {
            props.insert(props.end(), rawPtr, rawPtr + rawBytes);
        }
        ++propCount;
        return *this;
    }

    FbxNode& child(FbxNode c) {
        children.push_back(std::move(c));
        return children.back();
    }

    void serialize(std::vector<uint8_t>& out) const {
        size_t headerPos = out.size();
        appendLE32(out, 0); // endOffset placeholder
        appendLE32(out, propCount);
        appendLE32(out, static_cast<uint32_t>(props.size()));
        out.push_back(static_cast<uint8_t>(name.size()));
        out.insert(out.end(), name.begin(), name.end());
        out.insert(out.end(), props.begin(), props.end());

        if (!children.empty() || forceNullRecord) {
            for (const auto& c : children) {
                c.serialize(out);
            }
            // 13-byte null record sentinel for FBX 7.4
            out.insert(out.end(), 13, 0);
        }

        uint32_t endOffset = static_cast<uint32_t>(out.size());
        std::memcpy(out.data() + headerPos, &endOffset, 4);
    }
};

// Helpers for Properties70 entries
FbxNode makeP_Int(const std::string& name, const std::string& type, const std::string& label, const std::string& flags, int32_t val) {
    FbxNode p("P");
    p.addStr(name).addStr(type).addStr(label).addStr(flags).addI32(val);
    return p;
}

FbxNode makeP_Double(const std::string& name, const std::string& type, const std::string& label, const std::string& flags, double val) {
    FbxNode p("P");
    p.addStr(name).addStr(type).addStr(label).addStr(flags).addF64(val);
    return p;
}

FbxNode makeP_Str(const std::string& name, const std::string& type, const std::string& label, const std::string& flags, const std::string& val) {
    FbxNode p("P");
    p.addStr(name).addStr(type).addStr(label).addStr(flags).addStr(val);
    return p;
}

FbxNode makeP_Vec3(const std::string& name, const std::string& type, const std::string& label, const std::string& flags, double x, double y, double z) {
    FbxNode p("P");
    p.addStr(name).addStr(type).addStr(label).addStr(flags).addF64(x).addF64(y).addF64(z);
    return p;
}

std::string sanitizeName(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|' || c == '\r' || c == '\n') {
            out.push_back('_');
        }
        else {
            out.push_back(c);
        }
    }
    return out.empty() ? "Unnamed" : out;
}

struct EmbeddedTexture
{
    GLuint glTexId = 0;
    int64_t texId = 0;
    int64_t vidId = 0;
    bool hasAlpha = false;
    std::string pngFilename;
    std::vector<uint8_t> pngBytes;
};

struct ExportedMeshEntry
{
    const RenderableMesh* mesh = nullptr;
    int64_t geomId = 0;
    int64_t modelId = 0;
    int64_t matId = 0;
    int64_t diffuseTexId = 0;
    int64_t glowTexId = 0;
    glm::vec4 avgVertexColor{ 1.0f };
    bool hasNonWhiteVertColor = false;
    std::string safeName;
};

glm::vec4 computeAverageVertexColor(const RenderableMesh& m) {
    if (!m.hasVertexColors || m.vertices.empty()) {
        return glm::vec4(1.0f);
    }
    glm::dvec4 sum(0.0);
    for (const auto& v : m.vertices) {
        sum.r += std::clamp(v.color.r, 0.0f, 1.0f);
        sum.g += std::clamp(v.color.g, 0.0f, 1.0f);
        sum.b += std::clamp(v.color.b, 0.0f, 1.0f);
        sum.a += std::clamp(v.color.a, 0.0f, 1.0f);
    }
    double inv = 1.0 / static_cast<double>(m.vertices.size());
    return glm::vec4(static_cast<float>(sum.r * inv),
                     static_cast<float>(sum.g * inv),
                     static_cast<float>(sum.b * inv),
                     static_cast<float>(sum.a * inv));
}

} // namespace

bool FbxExporter::exportMeshes(const std::string& outputPath,
                               const std::vector<const RenderableMesh*>& meshes,
                               bool rotateZtoY,
                               bool recenterToOrigin,
                               std::string& outError,
                               size_t* outTexturesExported) {
    if (outTexturesExported) *outTexturesExported = 0;

    if (outputPath.empty()) {
        outError = "Output path is empty.";
        return false;
    }

    std::vector<const RenderableMesh*> validMeshes;
    validMeshes.reserve(meshes.size());
    for (const auto* m : meshes) {
        if (m && !m->vertices.empty() && m->indices.size() >= 3) {
            validMeshes.push_back(m);
        }
    }

    if (validMeshes.empty()) {
        outError = "No valid geometry to export.";
        return false;
    }

    glm::mat4 baseModel(1.0f);
    glm::mat3 baseNormalMat(1.0f);
    if (rotateZtoY) {
        baseModel = glm::rotate(baseModel, glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        baseNormalMat = glm::mat3(baseModel);
    }

    glm::vec3 recenterOffset(0.0f);
    if (recenterToOrigin) {
        glm::vec3 minB(1e9f), maxB(-1e9f);
        bool hasAny = false;
        for (const auto* m : validMeshes) {
            glm::mat4 mat = baseModel * m->transform;
            for (const auto& v : m->vertices) {
                glm::vec3 p = glm::vec3(mat * glm::vec4(v.position, 1.0f));
                if (std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)) {
                    minB = glm::min(minB, p);
                    maxB = glm::max(maxB, p);
                    hasAny = true;
                }
            }
        }
        if (hasAny) {
            recenterOffset = glm::vec3(
                0.5f * (minB.x + maxB.x),
                rotateZtoY ? minB.y : 0.5f * (minB.y + maxB.y),
                rotateZtoY ? 0.5f * (minB.z + maxB.z) : minB.z
            );
        }
    }

    // Deduplicate and encode loaded OpenGL textures to in-memory PNG bytes
    // Key includes quantized vertex color tint & additive flag so tinted water / sunrays get proper PNGs
    int64_t nextId = 1000000;
    std::unordered_map<std::string, size_t> texCacheKeyToIndex;
    std::unordered_set<std::string> usedPngNames;
    std::vector<EmbeddedTexture> embeddedTextures;

    auto getOrCreateEmbeddedTexture = [&](GLuint glTexId,
                                          const std::string& origFilename,
                                          const glm::vec4& tint,
                                          bool bakeAdditiveAlpha,
                                          bool usesAlpha) -> int64_t {
        if (glTexId == 0) return 0;

        int qr = static_cast<int>(std::clamp(tint.r, 0.0f, 1.0f) * 8.0f + 0.5f);
        int qg = static_cast<int>(std::clamp(tint.g, 0.0f, 1.0f) * 8.0f + 0.5f);
        int qb = static_cast<int>(std::clamp(tint.b, 0.0f, 1.0f) * 8.0f + 0.5f);
        int qa = static_cast<int>(std::clamp(tint.a, 0.0f, 1.0f) * 8.0f + 0.5f);
        std::string cacheKey = std::to_string(glTexId) + "_" +
                               std::to_string(qr) + "_" + std::to_string(qg) + "_" +
                               std::to_string(qb) + "_" + std::to_string(qa) + "_" +
                               (bakeAdditiveAlpha ? "1" : "0");

        auto it = texCacheKeyToIndex.find(cacheKey);
        if (it != texCacheKeyToIndex.end()) {
            if (usesAlpha) embeddedTextures[it->second].hasAlpha = true;
            return embeddedTextures[it->second].texId;
        }

        std::vector<uint8_t> pngData;
        if (!readGlTextureAsPng(glTexId, tint, bakeAdditiveAlpha, pngData) || pngData.empty()) {
            return 0;
        }

        std::string stem = sanitizeName(fs::path(origFilename).stem().string());
        std::string pngName = stem + ".png";
        int suffix = 1;
        while (usedPngNames.count(pngName)) {
            pngName = stem + "_" + std::to_string(suffix++) + ".png";
        }
        usedPngNames.insert(pngName);

        EmbeddedTexture tex;
        tex.glTexId = glTexId;
        tex.texId = nextId++;
        tex.vidId = nextId++;
        tex.hasAlpha = usesAlpha;
        tex.pngFilename = std::move(pngName);
        tex.pngBytes = std::move(pngData);

        size_t idx = embeddedTextures.size();
        texCacheKeyToIndex[cacheKey] = idx;
        embeddedTextures.push_back(std::move(tex));
        return embeddedTextures[idx].texId;
    };

    std::vector<ExportedMeshEntry> items;
    items.reserve(validMeshes.size());

    for (size_t i = 0; i < validMeshes.size(); ++i) {
        const auto* m = validMeshes[i];
        ExportedMeshEntry e;
        e.mesh = m;
        e.geomId = nextId++;
        e.modelId = nextId++;
        e.matId = nextId++;
        e.safeName = sanitizeName(m->name) + "_" + std::to_string(i);
        e.avgVertexColor = computeAverageVertexColor(*m);
        e.hasNonWhiteVertColor = (std::abs(e.avgVertexColor.r - 1.0f) > 0.02f ||
                                  std::abs(e.avgVertexColor.g - 1.0f) > 0.02f ||
                                  std::abs(e.avgVertexColor.b - 1.0f) > 0.02f ||
                                  std::abs(e.avgVertexColor.a - 1.0f) > 0.02f);

        if (m->hasTexture && m->textureId != 0) {
            std::string baseName = m->textureFilename.empty() ? ("tex_" + std::to_string(i)) : m->textureFilename;
            // Only bake vertex color tint into a separate PNG when strongly chromatic (e.g. blue water)
            // or significantly translucent; ignore neutral grayscale vertex shading to avoid duplicating PNGs.
            float cMax = std::max({ e.avgVertexColor.r, e.avgVertexColor.g, e.avgVertexColor.b });
            float cMin = std::min({ e.avgVertexColor.r, e.avgVertexColor.g, e.avgVertexColor.b });
            bool stronglyChromatic = (cMax - cMin) > 0.15f;
            bool translucentVertAlpha = m->hasAlphaBlend && (e.avgVertexColor.a < 0.92f);
            glm::vec4 tint = (stronglyChromatic || translucentVertAlpha) ? e.avgVertexColor : glm::vec4(1.0f);
            bool usesAlpha = (m->hasAlphaBlend || m->hasAlphaTest || m->isAdditive);
            e.diffuseTexId = getOrCreateEmbeddedTexture(m->textureId, baseName, tint, m->isAdditive, usesAlpha);
        }
        if (m->hasGlowTexture && m->glowTextureId != 0) {
            std::string baseName = m->glowTextureFilename.empty() ? ("glow_" + std::to_string(i)) : m->glowTextureFilename;
            e.glowTexId = getOrCreateEmbeddedTexture(m->glowTextureId, baseName, glm::vec4(1.0f), false, false);
        }
        items.push_back(std::move(e));
    }

    if (outTexturesExported) {
        *outTexturesExported = embeddedTextures.size();
    }

    // Build top-level FBX 7.4 document tree
    std::vector<FbxNode> rootNodes;

    // 1. FBXHeaderExtension
    {
        FbxNode hdr("FBXHeaderExtension");
        hdr.child(FbxNode("FBXHeaderVersion").addI32(1003));
        hdr.child(FbxNode("FBXVersion").addI32(7400));
        hdr.child(FbxNode("EncryptionType").addI32(0));
        hdr.child(FbxNode("Creator").addStr("NiViewer"));
        rootNodes.push_back(std::move(hdr));
    }

    // 2. GlobalSettings
    {
        const int32_t upAxis = rotateZtoY ? 1 : 2;
        const int32_t frontAxis = rotateZtoY ? 2 : 1;
        FbxNode gs("GlobalSettings");
        gs.child(FbxNode("Version").addI32(1000));
        auto& p70 = gs.child(FbxNode("Properties70", true));
        p70.child(makeP_Int("UpAxis", "int", "Integer", "", upAxis));
        p70.child(makeP_Int("UpAxisSign", "int", "Integer", "", 1));
        p70.child(makeP_Int("FrontAxis", "int", "Integer", "", frontAxis));
        p70.child(makeP_Int("FrontAxisSign", "int", "Integer", "", 1));
        p70.child(makeP_Int("CoordAxis", "int", "Integer", "", 0));
        p70.child(makeP_Int("CoordAxisSign", "int", "Integer", "", 1));
        p70.child(makeP_Int("OriginalUpAxis", "int", "Integer", "", upAxis));
        p70.child(makeP_Int("OriginalUpAxisSign", "int", "Integer", "", 1));
        p70.child(makeP_Double("UnitScaleFactor", "double", "Number", "", 1.0));
        p70.child(makeP_Double("OriginalUnitScaleFactor", "double", "Number", "", 1.0));
        rootNodes.push_back(std::move(gs));
    }

    // 3. Documents
    {
        FbxNode docs("Documents");
        docs.child(FbxNode("Count").addI32(1));
        auto& doc = docs.child(FbxNode("Document").addI64(100000).addStr("").addStr("Scene"));
        auto& p70 = doc.child(FbxNode("Properties70", true));
        p70.child(FbxNode("P").addStr("SourceObject").addStr("object").addStr("").addStr(""));
        p70.child(makeP_Str("ActiveAnimStackName", "KString", "", "", ""));
        doc.child(FbxNode("RootNode").addI64(0));
        rootNodes.push_back(std::move(docs));
    }

    // 4. References
    rootNodes.push_back(FbxNode("References", true));

    // 5. Definitions
    {
        size_t texCount = embeddedTextures.size();
        size_t totalDefs = 1 + items.size() * 3 + texCount * 2;
        FbxNode defs("Definitions");
        defs.child(FbxNode("Version").addI32(100));
        defs.child(FbxNode("Count").addI32(static_cast<int32_t>(totalDefs)));
        defs.child(FbxNode("ObjectType").addStr("GlobalSettings")).child(FbxNode("Count").addI32(1));
        defs.child(FbxNode("ObjectType").addStr("Geometry")).child(FbxNode("Count").addI32(static_cast<int32_t>(items.size())));
        defs.child(FbxNode("ObjectType").addStr("Model")).child(FbxNode("Count").addI32(static_cast<int32_t>(items.size())));
        defs.child(FbxNode("ObjectType").addStr("Material")).child(FbxNode("Count").addI32(static_cast<int32_t>(items.size())));
        if (texCount > 0) {
            defs.child(FbxNode("ObjectType").addStr("Texture")).child(FbxNode("Count").addI32(static_cast<int32_t>(texCount)));
            defs.child(FbxNode("ObjectType").addStr("Video")).child(FbxNode("Count").addI32(static_cast<int32_t>(texCount)));
        }
        rootNodes.push_back(std::move(defs));
    }

    // 6. Objects
    {
        FbxNode objs("Objects", true);

        for (const auto& item : items) {
            const auto& m = *item.mesh;
            const size_t vertCount = m.vertices.size();
            const size_t triCount = m.indices.size() / 3;
            glm::mat4 mat = baseModel * m.transform;
            glm::mat3 normMat = rotateZtoY ? (baseNormalMat * m.normalMatrix) : m.normalMatrix;

            // --- Geometry ---
            auto& geom = objs.child(FbxNode("Geometry").addI64(item.geomId).addObjName(item.safeName, "Geometry").addStr("Mesh"));

            std::vector<double> verts;
            verts.reserve(vertCount * 3);
            std::vector<double> norms;
            norms.reserve(vertCount * 3);
            std::vector<double> uvs;
            uvs.reserve(vertCount * 2);
            std::vector<double> colors;
            if (m.hasVertexColors) colors.reserve(vertCount * 4);

            for (size_t i = 0; i < vertCount; ++i) {
                glm::vec3 p = glm::vec3(mat * glm::vec4(m.vertices[i].position, 1.0f)) - recenterOffset;
                verts.push_back(std::isfinite(p.x) ? static_cast<double>(p.x) : 0.0);
                verts.push_back(std::isfinite(p.y) ? static_cast<double>(p.y) : 0.0);
                verts.push_back(std::isfinite(p.z) ? static_cast<double>(p.z) : 0.0);

                glm::vec3 n = normMat * m.vertices[i].normal;
                float len = glm::length(n);
                n = (len > 1e-6f && std::isfinite(len)) ? (n / len) : glm::vec3(0.0f, 1.0f, 0.0f);
                norms.push_back(static_cast<double>(n.x));
                norms.push_back(static_cast<double>(n.y));
                norms.push_back(static_cast<double>(n.z));

                float u = std::isfinite(m.vertices[i].texCoords.x) ? m.vertices[i].texCoords.x : 0.0f;
                float v = std::isfinite(m.vertices[i].texCoords.y) ? (1.0f - m.vertices[i].texCoords.y) : 0.0f;
                uvs.push_back(static_cast<double>(u));
                uvs.push_back(static_cast<double>(v));

                if (m.hasVertexColors) {
                    const auto& c = m.vertices[i].color;
                    colors.push_back(static_cast<double>(c.r));
                    colors.push_back(static_cast<double>(c.g));
                    colors.push_back(static_cast<double>(c.b));
                    colors.push_back(static_cast<double>(c.a));
                }
            }

            std::vector<int32_t> polyIdx;
            polyIdx.reserve(triCount * 3);
            for (size_t t = 0; t < triCount; ++t) {
                polyIdx.push_back(static_cast<int32_t>(m.indices[t * 3 + 0]));
                polyIdx.push_back(static_cast<int32_t>(m.indices[t * 3 + 1]));
                polyIdx.push_back(-static_cast<int32_t>(m.indices[t * 3 + 2]) - 1);
            }

            geom.child(FbxNode("Vertices").addArray('d', verts));
            geom.child(FbxNode("PolygonVertexIndex").addArray('i', polyIdx));
            geom.child(FbxNode("GeometryVersion").addI32(124));

            auto& leNorm = geom.child(FbxNode("LayerElementNormal").addI32(0));
            leNorm.child(FbxNode("Version").addI32(101));
            leNorm.child(FbxNode("Name").addStr(""));
            leNorm.child(FbxNode("MappingInformationType").addStr("ByVertice"));
            leNorm.child(FbxNode("ReferenceInformationType").addStr("Direct"));
            leNorm.child(FbxNode("Normals").addArray('d', norms));

            auto& leUv = geom.child(FbxNode("LayerElementUV").addI32(0));
            leUv.child(FbxNode("Version").addI32(101));
            leUv.child(FbxNode("Name").addStr("UVMap"));
            leUv.child(FbxNode("MappingInformationType").addStr("ByVertice"));
            leUv.child(FbxNode("ReferenceInformationType").addStr("Direct"));
            leUv.child(FbxNode("UV").addArray('d', uvs));

            if (m.hasVertexColors) {
                auto& leCol = geom.child(FbxNode("LayerElementColor").addI32(0));
                leCol.child(FbxNode("Version").addI32(101));
                leCol.child(FbxNode("Name").addStr("VertexColor"));
                leCol.child(FbxNode("MappingInformationType").addStr("ByVertice"));
                leCol.child(FbxNode("ReferenceInformationType").addStr("Direct"));
                leCol.child(FbxNode("Colors").addArray('d', colors));
            }

            auto& leMat = geom.child(FbxNode("LayerElementMaterial").addI32(0));
            leMat.child(FbxNode("Version").addI32(101));
            leMat.child(FbxNode("Name").addStr(""));
            leMat.child(FbxNode("MappingInformationType").addStr("AllSame"));
            leMat.child(FbxNode("ReferenceInformationType").addStr("IndexToDirect"));
            std::vector<int32_t> matIndices = { 0 };
            leMat.child(FbxNode("Materials").addArray('i', matIndices));

            auto& layer = geom.child(FbxNode("Layer").addI32(0));
            layer.child(FbxNode("Version").addI32(100));
            auto addLayerRef = [&](const char* typeName) {
                auto& le = layer.child(FbxNode("LayerElement"));
                le.child(FbxNode("Type").addStr(typeName));
                le.child(FbxNode("TypedIndex").addI32(0));
            };
            addLayerRef("LayerElementNormal");
            addLayerRef("LayerElementUV");
            if (m.hasVertexColors) addLayerRef("LayerElementColor");
            addLayerRef("LayerElementMaterial");

            // --- Model ---
            auto& model = objs.child(FbxNode("Model").addI64(item.modelId).addObjName(item.safeName, "Model").addStr("Mesh"));
            model.child(FbxNode("Version").addI32(232));
            auto& mp70 = model.child(FbxNode("Properties70", true));
            mp70.child(makeP_Vec3("Lcl Translation", "Lcl Translation", "", "A", 0.0, 0.0, 0.0));
            mp70.child(makeP_Vec3("Lcl Rotation", "Lcl Rotation", "", "A", 0.0, 0.0, 0.0));
            mp70.child(makeP_Vec3("Lcl Scaling", "Lcl Scaling", "", "A", 1.0, 1.0, 1.0));
            mp70.child(makeP_Int("DefaultAttributeIndex", "int", "Integer", "", 0));
            mp70.child(makeP_Int("NiBlockIndex", "int", "Integer", "U", m.blockIndex));
            mp70.child(makeP_Str("NiObjectGroup", "KString", "", "U", m.objectGroupName));
            mp70.child(makeP_Int("NiAlphaBlend", "bool", "", "U", m.hasAlphaBlend ? 1 : 0));
            mp70.child(makeP_Int("NiAlphaTest", "bool", "", "U", m.hasAlphaTest ? 1 : 0));
            mp70.child(makeP_Double("NiAlphaCutoff", "double", "Number", "U", static_cast<double>(m.alphaTestRef)));
            mp70.child(makeP_Int("NiIsAdditive", "bool", "", "U", m.isAdditive ? 1 : 0));
            mp70.child(makeP_Int("NiDepthTest", "bool", "", "U", m.depthTest ? 1 : 0));
            mp70.child(makeP_Int("NiDepthWrite", "bool", "", "U", m.depthWrite ? 1 : 0));
            if (!m.texturePath.empty()) {
                mp70.child(makeP_Str("NiTexturePath", "KString", "", "U", m.texturePath));
            }
            if (!m.glowTexturePath.empty()) {
                mp70.child(makeP_Str("NiGlowTexturePath", "KString", "", "U", m.glowTexturePath));
            }
            if (recenterToOrigin) {
                mp70.child(makeP_Vec3("NiOriginalWorldOffset", "Vector3D", "Vector", "U",
                                      recenterOffset.x, recenterOffset.y, recenterOffset.z));
            }
            model.child(FbxNode("Shading").addBool(true));
            model.child(FbxNode("Culling").addStr("CullingOff"));

            // --- Material ---
            glm::vec3 amb = m.hasMaterial ? m.ambientColor : glm::vec3(0.35f);
            glm::vec3 spec = m.hasMaterial ? m.specularColor : glm::vec3(0.0f);
            glm::vec3 emis = m.hasMaterial ? m.emissiveColor : glm::vec3(0.0f);
            double gloss = m.hasMaterial ? static_cast<double>(m.glossiness) : 10.0;
            double opacity = m.hasMaterial ? static_cast<double>(m.materialAlpha) : 1.0;

            glm::vec3 diff(1.0f);
            if (item.diffuseTexId != 0) {
                // Textured meshes carry their color (and baked vertex tint) in the texture
                diff = glm::vec3(1.0f);
            }
            else {
                // Untextured meshes: match SceneRenderer (avoid black DiffuseColor from NiMaterialProperty)
                bool hasNonBlackDiff = m.hasMaterial && (glm::length(m.diffuseColor) > 0.02f);
                diff = hasNonBlackDiff ? m.diffuseColor : m.baseColor;
                if (item.hasNonWhiteVertColor) {
                    glm::vec3 vc(item.avgVertexColor.r, item.avgVertexColor.g, item.avgVertexColor.b);
                    if (glm::length(vc) > 0.02f) {
                        diff = m.hasMaterial && hasNonBlackDiff ? (diff * vc) : vc;
                    }
                    if (m.hasAlphaBlend) {
                        opacity = std::clamp(opacity * static_cast<double>(item.avgVertexColor.a), 0.05, 1.0);
                    }
                }
                if (glm::length(diff) < 0.02f && m.hasMaterial && glm::length(emis) > 0.02f) {
                    diff = emis;
                }
            }

            if (m.isAdditive && item.diffuseTexId == 0) {
                emis = diff;
                if (item.glowTexId == 0) {
                    opacity = std::min(opacity, 0.12);
                }
            }
            // Only drive Emission when there is an actual glow map or additive effect;
            // Gamebryo NiMaterialProperty::emissiveColor on normal textured meshes washes out textures in Blender.
            bool useEmissive = (item.glowTexId != 0 || m.isAdditive);
            glm::vec3 outEmis = useEmissive ? emis : glm::vec3(0.0f);
            double emisFactor = useEmissive ? 1.0 : 0.0;

            auto& matNode = objs.child(FbxNode("Material").addI64(item.matId).addObjName("Mat_" + item.safeName, "Material").addStr(""));
            matNode.child(FbxNode("Version").addI32(102));
            matNode.child(FbxNode("ShadingModel").addStr("phong"));
            matNode.child(FbxNode("MultiLayer").addI32(0));
            auto& matP70 = matNode.child(FbxNode("Properties70", true));
            matP70.child(makeP_Vec3("AmbientColor", "Color", "", "A", amb.r, amb.g, amb.b));
            matP70.child(makeP_Vec3("DiffuseColor", "Color", "", "A", diff.r, diff.g, diff.b));
            matP70.child(makeP_Double("DiffuseFactor", "Number", "", "A", 1.0));
            matP70.child(makeP_Vec3("SpecularColor", "Color", "", "A", spec.r, spec.g, spec.b));
            matP70.child(makeP_Double("SpecularFactor", "Number", "", "A", 0.2));
            matP70.child(makeP_Vec3("EmissiveColor", "Color", "", "A", outEmis.r, outEmis.g, outEmis.b));
            matP70.child(makeP_Double("EmissiveFactor", "Number", "", "A", emisFactor));
            matP70.child(makeP_Double("ShininessExponent", "Number", "", "A", gloss));
            matP70.child(makeP_Vec3("TransparentColor", "Color", "", "A", 1.0, 1.0, 1.0));
            matP70.child(makeP_Double("TransparencyFactor", "Number", "", "A", 1.0 - opacity));
            matP70.child(makeP_Double("Opacity", "Number", "", "A", opacity));
        }

        // --- Embedded Textures & Videos ---
        for (const auto& tex : embeddedTextures) {
            auto& texNode = objs.child(FbxNode("Texture").addI64(tex.texId).addObjName(tex.pngFilename, "Texture").addStr(""));
            texNode.child(FbxNode("Type").addStr("TextureVideoClip"));
            texNode.child(FbxNode("Version").addI32(202));
            texNode.child(FbxNode("TextureName").addObjName(tex.pngFilename, "Texture"));
            auto& tp70 = texNode.child(FbxNode("Properties70", true));
            tp70.child(makeP_Int("CurrentTextureBlendMode", "enum", "", "", 0));
            tp70.child(makeP_Str("UVSet", "KString", "", "", "UVMap"));
            tp70.child(makeP_Int("UseMaterial", "bool", "", "", 1));
            texNode.child(FbxNode("Media").addObjName(tex.pngFilename, "Video"));
            texNode.child(FbxNode("FileName").addStr(tex.pngFilename));
            texNode.child(FbxNode("RelativeFilename").addStr(tex.pngFilename));
            texNode.child(FbxNode("ModelUVTranslation").addF64(0.0).addF64(0.0));
            texNode.child(FbxNode("ModelUVScaling").addF64(1.0).addF64(1.0));
            texNode.child(FbxNode("Texture_Alpha_Source").addStr(tex.hasAlpha ? "Black" : "None"));

            auto& vidNode = objs.child(FbxNode("Video").addI64(tex.vidId).addObjName(tex.pngFilename, "Video").addStr("Clip"));
            vidNode.child(FbxNode("Type").addStr("Clip"));
            auto& vp70 = vidNode.child(FbxNode("Properties70", true));
            vp70.child(makeP_Str("Path", "KString", "XRefUrl", "", tex.pngFilename));
            vidNode.child(FbxNode("UseMipMap").addI32(0));
            vidNode.child(FbxNode("Filename").addStr(tex.pngFilename));
            vidNode.child(FbxNode("RelativeFilename").addStr(tex.pngFilename));
            vidNode.child(FbxNode("Content").addRaw(tex.pngBytes.data(), tex.pngBytes.size()));
        }

        rootNodes.push_back(std::move(objs));
    }

    // 7. Connections
    {
        FbxNode conns("Connections", true);
        for (const auto& item : items) {
            conns.child(FbxNode("C").addStr("OO").addI64(item.modelId).addI64(0));
            conns.child(FbxNode("C").addStr("OO").addI64(item.geomId).addI64(item.modelId));
            conns.child(FbxNode("C").addStr("OO").addI64(item.matId).addI64(item.modelId));
            if (item.diffuseTexId != 0) {
                conns.child(FbxNode("C").addStr("OP").addI64(item.diffuseTexId).addI64(item.matId).addStr("DiffuseColor"));
                if (item.mesh->hasAlphaBlend || item.mesh->hasAlphaTest || item.mesh->isAdditive) {
                    conns.child(FbxNode("C").addStr("OP").addI64(item.diffuseTexId).addI64(item.matId).addStr("TransparencyFactor"));
                }
                if (item.mesh->isAdditive && item.glowTexId == 0) {
                    conns.child(FbxNode("C").addStr("OP").addI64(item.diffuseTexId).addI64(item.matId).addStr("EmissiveColor"));
                }
            }
            if (item.glowTexId != 0) {
                conns.child(FbxNode("C").addStr("OP").addI64(item.glowTexId).addI64(item.matId).addStr("EmissiveColor"));
            }
        }
        for (const auto& tex : embeddedTextures) {
            conns.child(FbxNode("C").addStr("OO").addI64(tex.vidId).addI64(tex.texId));
        }
        rootNodes.push_back(std::move(conns));
    }

    // Serialize binary FBX 7.4 buffer
    std::vector<uint8_t> bin;
    bin.reserve(65536);

    // 27-byte FBX binary header
    static const uint8_t magic[23] = {
        'K','a','y','d','a','r','a',' ','F','B','X',' ','B','i','n','a','r','y',' ',' ','\0',
        0x1A, 0x00
    };
    bin.insert(bin.end(), magic, magic + 23);
    appendLE32(bin, 7400);

    for (const auto& n : rootNodes) {
        n.serialize(bin);
    }

    // Top-level null sentinel (13 bytes)
    bin.insert(bin.end(), 13, 0);

    // Standard FBX 7.4 binary footer
    static const uint8_t footerId[16] = {
        0xFA, 0xBC, 0xAB, 0x09, 0xD0, 0xC8, 0xD4, 0x66,
        0xB1, 0x76, 0xFB, 0x83, 0x1C, 0xF7, 0x26, 0x7E
    };
    bin.insert(bin.end(), footerId, footerId + 16);
    // Align to 16-byte boundary (at least 1 byte of padding)
    size_t pad = 16 - (bin.size() % 16);
    bin.insert(bin.end(), pad, 0);
    appendLE32(bin, 0);
    appendLE32(bin, 7400);
    bin.insert(bin.end(), 120, 0);
    static const uint8_t footerMagic[16] = {
        0xF8, 0x5A, 0x8C, 0x6A, 0xDE, 0xF5, 0xD9, 0x7E,
        0xEC, 0xE9, 0x0C, 0xE3, 0x75, 0x8F, 0x29, 0x0B
    };
    bin.insert(bin.end(), footerMagic, footerMagic + 16);

    std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        outError = "Failed to open output file for writing: " + outputPath;
        return false;
    }
    out.write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
    out.flush();
    if (!out.good()) {
        outError = "Write error while saving FBX file: " + outputPath;
        return false;
    }

    return true;
}

bool FbxExporter::exportTextureToPng(GLuint texId,
                                     const std::string& outputPath,
                                     std::string& outError) {
    if (texId == 0) {
        outError = "Invalid OpenGL texture ID.";
        return false;
    }
    if (outputPath.empty()) {
        outError = "Output path is empty.";
        return false;
    }

    std::vector<uint8_t> pngBytes;
    if (!readGlTextureAsPng(texId, glm::vec4(1.0f), false, pngBytes) || pngBytes.empty()) {
        outError = "Failed to read or encode OpenGL texture as PNG.";
        return false;
    }

    std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        outError = "Failed to open output file for writing: " + outputPath;
        return false;
    }
    out.write(reinterpret_cast<const char*>(pngBytes.data()), static_cast<std::streamsize>(pngBytes.size()));
    out.flush();
    if (!out.good()) {
        outError = "Write error while saving PNG file: " + outputPath;
        return false;
    }
    return true;
}
