#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct WadRecord
{
    uint32_t offset = 0;
    uint32_t size = 0;
    uint32_t zipSize = 0;
    uint32_t crc32 = 0;
    bool zipped = false;
    std::string filename; // normalized with '/'
};

struct WadTreeNode
{
    std::string name;
    std::string fullPath;
    bool isDir = false;
    int recordIndex = -1;
    std::vector<WadTreeNode> children;
};

// Streaming, index-only KIWAD reader.
// Never loads or memory-maps the whole .wad file; only reads the header/record table
// and seeks/decompresses individual entries on demand.
class WadReader
{
public:
    using ProgressCallback = std::function<void(float progress, const std::string& status)>;

    bool openIndex(const std::string& wadPath,
                   std::string& outError,
                   ProgressCallback onProgress = nullptr,
                   std::atomic<bool>* cancelFlag = nullptr);

    void clear();

    bool isOpen() const { return !m_wadPath.empty() && !m_records.empty(); }
    const std::string& getPath() const { return m_wadPath; }
    uint32_t getVersion() const { return m_version; }
    uint32_t getTotalRecordCount() const { return static_cast<uint32_t>(m_records.size()); }
    const std::vector<WadRecord>& getRecords() const { return m_records; }
    const WadTreeNode& getSupportedTree() const { return m_supportedTree; }
    const WadTreeNode& getAllFilesTree() const { return m_allTree; }
    size_t getSupportedFileCount() const { return m_supportedCount; }

    bool readEntry(int recordIndex, std::vector<uint8_t>& outData, std::string& outError) const;
    bool readEntryByPath(const std::string& path, std::vector<uint8_t>& outData, std::string& outError) const;
    int findByFilenameLower(const std::string& nameLower) const;
    int findTextureEntry(const std::string& rawPath, bool allowHashFallback = false) const;

    static bool isSupportedExtension(const std::string& path);

private:
    std::string m_wadPath;
    uint32_t m_version = 0;
    std::vector<WadRecord> m_records;
    std::unordered_map<std::string, int> m_pathToIndexLower;
    std::unordered_map<std::string, int> m_nameToIndexLower;
    WadTreeNode m_supportedTree;
    WadTreeNode m_allTree;
    size_t m_supportedCount = 0;
    mutable std::mutex m_ioMutex;

    void buildTrees();
};
