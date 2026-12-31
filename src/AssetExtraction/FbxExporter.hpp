#pragma once
#include <glad/gl.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "Core/SceneTypes.hpp"

struct FbxRawTexture
{
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};

struct FbxMeshSkinCopy
{
    std::vector<int> boneNodeIndices;
    std::vector<glm::uvec4> vertexBoneIndices;
    std::vector<glm::vec4> vertexBoneWeights;
};

struct FbxExportJob
{
    std::string outputPath;
    std::vector<RenderableMesh> meshes; // GL handles cleared, skin cleared
    std::vector<std::shared_ptr<FbxMeshSkinCopy>> skins; // aligned with meshes
    std::vector<SceneTransformNode> transformNodes;
    std::vector<std::string> blockNames;
    std::vector<SceneLight> lights;
    std::unordered_map<GLuint, FbxRawTexture> rawTextures;
    bool rotateZtoY = true;
    bool recenterToOrigin = false;
    FbxExportOptions options{};
};

class FbxExporter
{
public:
    static std::shared_ptr<FbxExportJob> prepareJob(const std::string& outputPath,
                                                    const std::vector<const RenderableMesh*>& meshes,
                                                    bool rotateZtoY,
                                                    bool recenterToOrigin,
                                                    const SceneData* sceneData,
                                                    const FbxExportOptions& options);

    static bool runJob(const FbxExportJob& job,
                       std::string& outError,
                       size_t* outTexturesExported = nullptr,
                       std::atomic<float>* outProgress = nullptr);

    static bool exportMeshes(const std::string& outputPath,
                             const std::vector<const RenderableMesh*>& meshes,
                             bool rotateZtoY,
                             bool recenterToOrigin,
                             std::string& outError,
                             size_t* outTexturesExported = nullptr,
                             const SceneData* sceneData = nullptr,
                             const FbxExportOptions& options = {});

    static bool exportTextureToPng(GLuint texId,
                                   const std::string& outputPath,
                                   std::string& outError);

    static bool saveFramebufferToPng(GLuint colorTexId,
                                     const std::string& outputPath,
                                     std::string& outError,
                                     bool preserveAlpha = false);
};
