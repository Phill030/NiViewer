#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct KfmBlendPair
{
    std::string startKey;
    std::string targetKey;
};

struct KfmChainInfo
{
    uint32_t sequenceId = 0;
    float duration = -1.0f;
};

struct KfmTransition
{
    int32_t targetEventCode = -1;
    int32_t storedType = 5;
    float duration = 0.0f;
    std::vector<KfmBlendPair> blendPairs;
    std::vector<KfmChainInfo> chainInfos;
};

struct KfmAnimationEntry
{
    int32_t eventCode = -1;
    std::string kfPath;
    std::string sequenceName;
    std::vector<KfmTransition> transitions;
};

struct KfmFile
{
    std::string sourcePath;
    std::string headerVersion;
    std::string nifPath;
    std::string masterNodeName;
    float defaultSyncDuration = 0.25f;
    float defaultNonSyncDuration = 0.25f;
    std::vector<KfmAnimationEntry> animations;

    bool empty() const { return animations.empty(); }
};

class KfmParser
{
public:
    static bool parse(const std::string& filePath, KfmFile& outKfm, std::string& outError);
    static std::string resolveRelativePath(const std::string& baseFilePath, const std::string& relPath);
};
