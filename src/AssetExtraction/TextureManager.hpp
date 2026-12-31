#pragma once
#include <glad/gl.h>
#include <string>
#include <unordered_map>
#include <memory>
#include <vector>

class NiFile;
class WadReader;
struct NiPixelData;
struct SceneData;

struct LoadedTextureInfo
{
    GLuint texId = 0;
    std::string name;
    std::string sourcePath;
    int width = 0;
    int height = 0;
};

class TextureManager
{
public:
    TextureManager();
    ~TextureManager();

    void init();
    void clear();
    void invalidateDirectoryIndex();

    GLuint loadFromPixelData(const NiPixelData& pixelData);

    void loadSceneTextures(NiFile& currentFile,
                           SceneData& scene,
                           const std::string& customTextureDir,
                           const std::string& modelDirectory);

    GLuint getOrCreateTexture(NiFile& currentFile,
                              const std::string& texturePath,
                              int embeddedPixelDataIndex,
                              const std::string& customTextureDir,
                              const std::string& modelDirectory);

    GLuint getOrCreateCubeMap(NiFile& currentFile,
                              const std::string& texturePath,
                              int embeddedPixelDataIndex);

    GLuint getDefaultWhiteTexture() const { return defaultWhiteTexture; }
    GLuint getDefaultCheckerboardTexture() const { return defaultCheckerTexture; }

    void setAllowHashFallback(bool allow) { allowHashFallback = allow; }
    bool getAllowHashFallback() const { return allowHashFallback; }
    void setWadReader(const WadReader* reader) { m_wadReader = reader; }

    size_t getLoadedTextureCount() const { return loadedTextures.size(); }
    size_t getMissingTextureCount() const { return missingTextures.size(); }
    const std::vector<std::string>& getMissingTextures() const { return missingTextures; }
    const std::vector<LoadedTextureInfo>& getLoadedTextures() const { return loadedTextures; }

private:
    GLuint defaultWhiteTexture = 0;
    GLuint defaultCheckerTexture = 0;
    GLfloat maxAnisotropy = 1.0f;

    std::unordered_map<std::string, GLuint> textureCache;
    std::unordered_map<int, GLuint> embeddedCache;
    std::unordered_map<int, GLuint> cubeMapCache;
    std::vector<LoadedTextureInfo> loadedTextures;
    std::vector<std::string> missingTextures;

    // Cached directory filename index for O(1) texture path resolution
    const WadReader* m_wadReader = nullptr;
    bool allowHashFallback = false;
    bool dirIndexBuilt = false;
    std::string indexedModelDir;
    std::string indexedCustomDir;
    std::vector<std::string> indexedSearchDirs;
    std::unordered_map<std::string, std::string> fileByNameLower;
    std::unordered_map<std::string, std::string> fileByStemLower;
    std::unordered_map<std::string, std::string> fileByBaseStemLower;

    void ensureDirectoryIndex(const std::string& modelDir, const std::string& customDir);

    std::string resolveTextureFile(const std::string& rawPath,
                                   const std::string& modelDir,
                                   const std::string& customDir);

    GLuint uploadPixelDataToGL(const NiPixelData& pixelData);
};
