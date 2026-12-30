#include "AssetExtraction/Wad/WadReader.hpp"
#include <zlib.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

namespace fs = std::filesystem;

namespace
{
std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string normalizePath(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    while (!s.empty() && s.back() == '\0') s.pop_back();
    while (!s.empty() && s.front() == '/') s.erase(s.begin());
    return s;
}

bool readU32LE(std::ifstream& in, uint32_t& out) {
    uint8_t b[4];
    if (!in.read(reinterpret_cast<char*>(b), 4)) return false;
    out = static_cast<uint32_t>(b[0]) |
          (static_cast<uint32_t>(b[1]) << 8) |
          (static_cast<uint32_t>(b[2]) << 16) |
          (static_cast<uint32_t>(b[3]) << 24);
    return true;
}

void sortTreeRecursive(WadTreeNode& node) {
    std::sort(node.children.begin(), node.children.end(),
              [](const WadTreeNode& a, const WadTreeNode& b) {
                  if (a.isDir != b.isDir) return a.isDir > b.isDir;
                  return toLowerAscii(a.name) < toLowerAscii(b.name);
              });
    for (auto& ch : node.children) {
        if (ch.isDir) sortTreeRecursive(ch);
    }
}

void insertIntoTree(WadTreeNode& root, const std::string& path, int recordIdx) {
    WadTreeNode* cur = &root;
    size_t start = 0;
    while (start < path.size()) {
        size_t slash = path.find('/', start);
        if (slash == std::string::npos) {
            WadTreeNode leaf;
            leaf.name = path.substr(start);
            leaf.fullPath = path;
            leaf.isDir = false;
            leaf.recordIndex = recordIdx;
            cur->children.push_back(std::move(leaf));
            return;
        }
        std::string dirName = path.substr(start, slash - start);
        start = slash + 1;
        if (dirName.empty()) continue;

        WadTreeNode* found = nullptr;
        for (auto& ch : cur->children) {
            if (ch.isDir && ch.name == dirName) {
                found = &ch;
                break;
            }
        }
        if (!found) {
            WadTreeNode dir;
            dir.name = dirName;
            dir.fullPath = cur->fullPath.empty() ? dirName : (cur->fullPath + "/" + dirName);
            dir.isDir = true;
            dir.recordIndex = -1;
            cur->children.push_back(std::move(dir));
            found = &cur->children.back();
        }
        cur = found;
    }
}

bool isAllZeros(const std::vector<uint8_t>& buf) {
    for (uint8_t b : buf) {
        if (b != 0) return false;
    }
    return true;
}
} // namespace

bool WadReader::isSupportedExtension(const std::string& path) {
    std::string ext = toLowerAscii(fs::path(path).extension().string());
    return ext == ".nif" || ext == ".kf" || ext == ".kfm";
}

void WadReader::clear() {
    std::lock_guard<std::mutex> lock(m_ioMutex);
    m_wadPath.clear();
    m_version = 0;
    m_records.clear();
    m_pathToIndexLower.clear();
    m_nameToIndexLower.clear();
    m_supportedTree = WadTreeNode{};
    m_allTree = WadTreeNode{};
    m_supportedCount = 0;
}

bool WadReader::openIndex(const std::string& wadPath,
                          std::string& outError,
                          ProgressCallback onProgress,
                          std::atomic<bool>* cancelFlag) {
    clear();

    std::ifstream in(wadPath, std::ios::binary);
    if (!in.is_open()) {
        outError = "Failed to open WAD file: " + wadPath;
        return false;
    }

    char magic[5]{};
    if (!in.read(magic, 5) || std::memcmp(magic, "KIWAD", 5) != 0) {
        outError = "Invalid WAD file: missing KIWAD signature.";
        return false;
    }

    uint32_t version = 0;
    uint32_t fileCount = 0;
    if (!readU32LE(in, version) || !readU32LE(in, fileCount)) {
        outError = "Truncated KIWAD header.";
        return false;
    }

    if (version >= 2) {
        char pad = 0;
        if (!in.read(&pad, 1)) {
            outError = "Truncated KIWAD v2+ padding byte.";
            return false;
        }
    }

    if (fileCount > 5000000u) {
        outError = "Unreasonable WAD file count: " + std::to_string(fileCount);
        return false;
    }

    std::vector<WadRecord> records;
    records.reserve(fileCount);
    std::unordered_map<std::string, int> pathMap;
    std::unordered_map<std::string, int> nameMap;
    pathMap.reserve(fileCount);
    nameMap.reserve(fileCount);

    std::string nameBuf;
    const uint32_t reportStep = std::max<uint32_t>(1u, fileCount / 60u);

    for (uint32_t i = 0; i < fileCount; ++i) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            outError = "Cancelled.";
            return false;
        }

        WadRecord rec;
        uint8_t zippedByte = 0;
        uint32_t nameLen = 0;
        if (!readU32LE(in, rec.offset) ||
            !readU32LE(in, rec.size) ||
            !readU32LE(in, rec.zipSize) ||
            !in.read(reinterpret_cast<char*>(&zippedByte), 1) ||
            !readU32LE(in, rec.crc32) ||
            !readU32LE(in, nameLen)) {
            outError = "Truncated WAD record at index " + std::to_string(i);
            return false;
        }
        rec.zipped = (zippedByte != 0);

        if (nameLen > 16384u) {
            outError = "Invalid filename length in WAD record " + std::to_string(i);
            return false;
        }
        nameBuf.resize(nameLen);
        if (nameLen > 0 && !in.read(nameBuf.data(), static_cast<std::streamsize>(nameLen))) {
            outError = "Truncated filename in WAD record " + std::to_string(i);
            return false;
        }
        rec.filename = normalizePath(nameBuf);

        std::string lowerPath = toLowerAscii(rec.filename);
        if (lowerPath.ends_with(".ogg") || lowerPath.ends_with(".mp3")) {
            rec.zipped = false;
        }

        if (!rec.filename.empty()) {
            int idx = static_cast<int>(records.size());
            pathMap.emplace(lowerPath, idx);
            size_t slash = lowerPath.rfind('/');
            std::string baseName = (slash == std::string::npos) ? lowerPath : lowerPath.substr(slash + 1);
            nameMap.emplace(std::move(baseName), idx);
            records.push_back(std::move(rec));
        }

        if (onProgress && (i % reportStep == 0 || i + 1 == fileCount)) {
            float frac = static_cast<float>(i + 1) / static_cast<float>(std::max<uint32_t>(1u, fileCount));
            onProgress(frac * 0.85f, "Reading index (" + std::to_string(i + 1) + "/" + std::to_string(fileCount) + ")");
        }
    }

    if (onProgress) {
        onProgress(0.90f, "Building file tree...");
    }

    {
        std::lock_guard<std::mutex> lock(m_ioMutex);
        m_wadPath = wadPath;
        m_version = version;
        m_records = std::move(records);
        m_pathToIndexLower = std::move(pathMap);
        m_nameToIndexLower = std::move(nameMap);
        buildTrees();
    }

    if (onProgress) {
        onProgress(1.0f, "Ready");
    }
    return true;
}

void WadReader::buildTrees() {
    m_supportedTree = WadTreeNode{};
    m_supportedTree.name = fs::path(m_wadPath).filename().string();
    m_supportedTree.isDir = true;

    m_allTree = WadTreeNode{};
    m_allTree.name = m_supportedTree.name;
    m_allTree.isDir = true;

    m_supportedCount = 0;
    for (int i = 0; i < static_cast<int>(m_records.size()); ++i) {
        const auto& rec = m_records[i];
        insertIntoTree(m_allTree, rec.filename, i);
        if (isSupportedExtension(rec.filename)) {
            insertIntoTree(m_supportedTree, rec.filename, i);
            ++m_supportedCount;
        }
    }

    sortTreeRecursive(m_supportedTree);
    sortTreeRecursive(m_allTree);
}

int WadReader::findByFilenameLower(const std::string& nameLower) const {
    auto it = m_nameToIndexLower.find(nameLower);
    return (it != m_nameToIndexLower.end()) ? it->second : -1;
}

int WadReader::findTextureEntry(const std::string& rawPath, bool allowHashFallback) const {
    if (rawPath.empty() || m_records.empty()) return -1;
    std::string norm = toLowerAscii(normalizePath(rawPath));
    size_t slash = norm.rfind('/');
    std::string fname = (slash == std::string::npos) ? norm : norm.substr(slash + 1);

    // 1. Exact filename match
    if (auto it = m_nameToIndexLower.find(fname); it != m_nameToIndexLower.end()) {
        return it->second;
    }

    // 2. Match by stem across common Wizard101 texture extensions (prefer .nif)
    size_t dot = fname.rfind('.');
    std::string stem = (dot == std::string::npos) ? fname : fname.substr(0, dot);
    const char* exts[] = { ".nif", ".dds", ".tga", ".png", ".bmp" };
    for (const char* ext : exts) {
        if (auto it = m_nameToIndexLower.find(stem + ext); it != m_nameToIndexLower.end()) {
            return it->second;
        }
    }

    // 3. Optional hashless fallback (strip __<hex> suffix)
    if (allowHashFallback) {
        size_t pos = stem.rfind("__");
        if (pos != std::string::npos && pos > 0 && pos + 2 < stem.size()) {
            bool allHex = true;
            for (size_t i = pos + 2; i < stem.size(); ++i) {
                if (!std::isxdigit(static_cast<unsigned char>(stem[i]))) { allHex = false; break; }
            }
            if (allHex) {
                std::string prefix = stem.substr(0, pos) + "__";
                for (int i = 0; i < static_cast<int>(m_records.size()); ++i) {
                    std::string recLower = toLowerAscii(m_records[i].filename);
                    size_t rs = recLower.rfind('/');
                    std::string rname = (rs == std::string::npos) ? recLower : recLower.substr(rs + 1);
                    if (rname.starts_with(prefix) && rname.ends_with(".nif")) {
                        return i;
                    }
                }
            }
        }
    }
    return -1;
}

bool WadReader::readEntryByPath(const std::string& path, std::vector<uint8_t>& outData, std::string& outError) const {
    std::string lower = toLowerAscii(normalizePath(path));
    auto it = m_pathToIndexLower.find(lower);
    if (it == m_pathToIndexLower.end()) {
        outError = "Entry not found in WAD: " + path;
        return false;
    }
    return readEntry(it->second, outData, outError);
}

bool WadReader::readEntry(int recordIndex, std::vector<uint8_t>& outData, std::string& outError) const {
    outData.clear();
    if (recordIndex < 0 || static_cast<size_t>(recordIndex) >= m_records.size()) {
        outError = "Invalid WAD record index.";
        return false;
    }

    const WadRecord& rec = m_records[recordIndex];
    const uint32_t readLen = rec.zipped ? rec.zipSize : rec.size;
    if (readLen == 0) {
        return true;
    }

    std::vector<uint8_t> raw(readLen);
    {
        std::lock_guard<std::mutex> lock(m_ioMutex);
        std::ifstream in(m_wadPath, std::ios::binary);
        if (!in.is_open()) {
            outError = "Failed to reopen WAD file for reading: " + m_wadPath;
            return false;
        }
        in.seekg(static_cast<std::streamoff>(rec.offset), std::ios::beg);
        if (!in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(readLen))) {
            outError = "Failed to read entry bytes from WAD: " + rec.filename;
            return false;
        }
    }

    if (!rec.zipped || isAllZeros(raw)) {
        outData = std::move(raw);
        return true;
    }

    uLongf destLen = static_cast<uLongf>(rec.size > 0 ? rec.size : raw.size() * 4u);
    outData.resize(destLen);
    int zRes = uncompress(outData.data(), &destLen, raw.data(), static_cast<uLong>(raw.size()));
    if (zRes == Z_BUF_ERROR) {
        // Grow buffer if uncompressed size header was understated
        destLen = static_cast<uLongf>(std::max<size_t>(destLen * 2, raw.size() * 8));
        outData.resize(destLen);
        zRes = uncompress(outData.data(), &destLen, raw.data(), static_cast<uLong>(raw.size()));
    }
    if (zRes != Z_OK) {
        outData.clear();
        outError = "zlib decompression failed for " + rec.filename + " (code " + std::to_string(zRes) + ")";
        return false;
    }
    outData.resize(destLen);
    return true;
}
