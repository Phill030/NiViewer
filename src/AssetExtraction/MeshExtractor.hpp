#pragma once
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <memory>

#include <unordered_set>

class NiFile;
struct NiAvObject;
struct NiNode;

struct NiAlphaProperty;
struct NiZBufferProperty;
struct NiMaterialProperty;

#include "Core/SceneTypes.hpp"

class MeshExtractor
{
public:
    static SceneData extractScene(NiFile& file, bool uploadGpu = true);
    static void uploadSharedBuffers(SceneData& scene);

private:
    static void extractAnimations(NiFile& file, SceneData& scene);
    static glm::mat4 getLocalTransform(const NiAvObject& avObj);
    static void uploadMeshToGPU(const std::string& name,
                                int blockIndex,
                                int objectGroupBlockIndex,
                                const std::string& objectGroupName,
                                const std::vector<Vertex>& vertices,
                                const std::vector<uint32_t>& indices,
                                const glm::mat4& worldTransform,
                                const std::string& texturePath,
                                int embeddedPixelDataIndex,
                                const std::string& glowTexturePath,
                                int glowEmbeddedPixelDataIndex,
                                bool isHidden,
                                bool hiddenByFlag,
                                bool hiddenByMissingProperty,
                                const NiAlphaProperty* alphaProp,
                                const NiZBufferProperty* zbufProp,
                                const NiMaterialProperty* matProp,
                                bool hasVertexColors,
                                SceneData& outScene,
                                int texturingPropBlockIndex = -1,
                                int transformNodeIdx = -1,
                                int materialPropBlockIndex = -1,
                                bool isBillboard = false,
                                uint8_t billboardMode = 0);
    static void traverseNode(NiFile& file, NiAvObject* obj, int blockIndex, const glm::mat4& parentTransform,
                             SceneData& outScene, SceneNodeInfo* parentNodeInfo,
                             std::unordered_set<const NiAvObject*>& visitedObjects,
                             int objectGroupBlockIndex = -1,
                             const std::string& objectGroupName = "",
                             const std::string& parentTexturePath = "",
                             int parentEmbeddedPixelDataIndex = -1,
                             const std::string& parentGlowTexturePath = "",
                             int parentGlowEmbeddedPixelDataIndex = -1,
                             bool parentHidden = false,
                             bool parentHasTexturingOrShaderLighting = false,
                             std::shared_ptr<NiAlphaProperty> parentAlphaProperty = nullptr,
                             std::shared_ptr<NiZBufferProperty> parentZBufferProperty = nullptr,
                             std::shared_ptr<NiMaterialProperty> parentMaterialProperty = nullptr,
                             int parentTexturingPropBlockIndex = -1,
                             int parentTransformNodeIdx = -1,
                             int parentMaterialPropBlockIndex = -1,
                             bool parentIsBillboard = false,
                             uint8_t parentBillboardMode = 0);
};
