#include "KfmParser.hpp"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace {
class BinReader
{
public:
    BinReader(const uint8_t* ptr, size_t len) : m_data(ptr), m_size(len) {}

    bool readU8(uint8_t& out) {
        if (m_pos + 1 > m_size) return false;
        out = m_data[m_pos++];
        return true;
    }

    bool readU32(uint32_t& out) {
        if (m_pos + 4 > m_size) return false;
        std::memcpy(&out, m_data + m_pos, 4);
        m_pos += 4;
        return true;
    }

    bool readI32(int32_t& out) {
        if (m_pos + 4 > m_size) return false;
        std::memcpy(&out, m_data + m_pos, 4);
        m_pos += 4;
        return true;
    }

    bool readF32(float& out) {
        if (m_pos + 4 > m_size) return false;
        std::memcpy(&out, m_data + m_pos, 4);
        m_pos += 4;
        return true;
    }

    bool readSizedString(std::string& out) {
        uint32_t len = 0;
        if (!readU32(len)) return false;
        if (len > 16u * 1024u * 1024u || m_pos + len > m_size) return false;
        out.assign(reinterpret_cast<const char*>(m_data + m_pos), len);
        m_pos += len;
        return true;
    }

    bool readLine(std::string& out) {
        size_t start = m_pos;
        while (m_pos < m_size && m_data[m_pos] != '\n') {
            ++m_pos;
        }
        if (m_pos >= m_size) return false;
        out.assign(reinterpret_cast<const char*>(m_data + start), m_pos - start);
        if (!out.empty() && out.back() == '\r') out.pop_back();
        ++m_pos; // skip '\n'
        return true;
    }

private:
    const uint8_t* m_data = nullptr;
    size_t m_size = 0;
    size_t m_pos = 0;
};
} // namespace

std::string KfmParser::resolveRelativePath(const std::string& baseFilePath, const std::string& relPath) {
    if (relPath.empty()) return "";
    std::string norm = relPath;
    std::replace(norm.begin(), norm.end(), '\\', '/');
    fs::path p(norm);
    if (p.is_absolute()) {
        return p.lexically_normal().string();
    }
    fs::path baseDir = fs::path(baseFilePath).parent_path();
    return (baseDir / p).lexically_normal().string();
}

bool KfmParser::parse(const std::string& filePath, KfmFile& outKfm, std::string& outError) {
    outKfm = KfmFile{};
    outError.clear();

    std::ifstream file(filePath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        outError = "Failed to open KFM file: " + filePath;
        return false;
    }
    std::streamsize sz = file.tellg();
    if (sz <= 0) {
        outError = "KFM file is empty: " + filePath;
        return false;
    }
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (!file.read(reinterpret_cast<char*>(buf.data()), sz)) {
        outError = "Failed to read KFM file: " + filePath;
        return false;
    }

    BinReader r(buf.data(), buf.size());
    outKfm.sourcePath = filePath;

    if (!r.readLine(outKfm.headerVersion)) {
        outError = "Invalid KFM header line";
        return false;
    }
    if (outKfm.headerVersion.find("Gamebryo KFM File") == std::string::npos) {
        outError = "Not a valid Gamebryo KFM file: " + outKfm.headerVersion;
        return false;
    }

    uint8_t endianFlag = 0;
    int32_t unk1 = 0, unk2 = 0;
    uint32_t numAnims = 0;
    if (!r.readU8(endianFlag) ||
        !r.readSizedString(outKfm.nifPath) ||
        !r.readSizedString(outKfm.masterNodeName) ||
        !r.readI32(unk1) ||
        !r.readI32(unk2) ||
        !r.readF32(outKfm.defaultSyncDuration) ||
        !r.readF32(outKfm.defaultNonSyncDuration) ||
        !r.readU32(numAnims)) {
        outError = "Unexpected end of KFM header";
        return false;
    }
    (void)endianFlag; (void)unk1; (void)unk2;

    outKfm.animations.reserve(numAnims);
    for (uint32_t i = 0; i < numAnims; ++i) {
        KfmAnimationEntry anim;
        uint32_t numTrans = 0;
        if (!r.readI32(anim.eventCode) ||
            !r.readSizedString(anim.kfPath) ||
            !r.readSizedString(anim.sequenceName) ||
            !r.readU32(numTrans)) {
            outError = "Unexpected end of KFM animation entry " + std::to_string(i);
            return false;
        }
        anim.transitions.reserve(numTrans);
        for (uint32_t t = 0; t < numTrans; ++t) {
            KfmTransition tr;
            if (!r.readI32(tr.targetEventCode) || !r.readI32(tr.storedType)) {
                outError = "Unexpected end of KFM transition entry";
                return false;
            }
            // In Gamebryo 20.6.0.0b, both StoredType 4 and 5 omit payload
            if (tr.storedType != 4 && tr.storedType != 5) {
                uint32_t numBp = 0;
                if (!r.readF32(tr.duration) || !r.readU32(numBp)) {
                    outError = "Unexpected end of KFM transition payload";
                    return false;
                }
                tr.blendPairs.reserve(numBp);
                for (uint32_t b = 0; b < numBp; ++b) {
                    KfmBlendPair bp;
                    if (!r.readSizedString(bp.startKey) || !r.readSizedString(bp.targetKey)) {
                        outError = "Unexpected end of KFM blend pair";
                        return false;
                    }
                    tr.blendPairs.push_back(std::move(bp));
                }
                uint32_t numCi = 0;
                if (!r.readU32(numCi)) {
                    outError = "Unexpected end of KFM chain info count";
                    return false;
                }
                tr.chainInfos.reserve(numCi);
                for (uint32_t c = 0; c < numCi; ++c) {
                    KfmChainInfo ci;
                    if (!r.readU32(ci.sequenceId) || !r.readF32(ci.duration)) {
                        outError = "Unexpected end of KFM chain info";
                        return false;
                    }
                    tr.chainInfos.push_back(ci);
                }
            }
            anim.transitions.push_back(std::move(tr));
        }
        outKfm.animations.push_back(std::move(anim));
    }

    return true;
}
