#pragma once
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct Vertex
{
    glm::vec3 position{ 0.0f };
    glm::vec3 normal{ 0.0f };
    glm::vec2 texCoords{ 0.0f };
    glm::vec4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
};

struct RenderableMesh
{
    std::string name;
    int blockIndex = -1;
    int transformNodeIdx = -1;
    int objectGroupBlockIndex = -1;
    std::string objectGroupName;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    uintptr_t sharedIndexByteOffset = 0;
    int staticTransformId = 0;
    bool bakedWorldInSharedVbo = false;
    unsigned int indexCount = 0;
    unsigned int vertexCount = 0;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    glm::mat4 transform = glm::mat4(1.0f);
    glm::mat3 normalMatrix = glm::mat3(1.0f);
    float modelMatCols[16]{ 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
    float modelMatZtoYCols[16]{ 1,0,0,0, 0,0,-1,0, 0,1,0,0, 0,0,0,1 };
    float normalMatCols[9]{ 1,0,0, 0,1,0, 0,0,1 };
    float normalMatZtoYCols[9]{ 1,0,0, 0,0,-1, 0,1,0 };
    glm::vec3 baseColor = glm::vec3(0.75f, 0.78f, 0.82f);
    glm::vec3 worldCenter{ 0.0f };
    glm::vec3 worldMin{ 1e9f };
    glm::vec3 worldMax{ -1e9f };
    bool hasValidBounds = false;
    bool visible = true;
    std::string texturePath;
    int embeddedPixelDataIndex = -1;
    bool hasTexture = false;
    GLuint textureId = 0;
    int texturingPropBlockIndex = -1;
    int materialPropBlockIndex = -1;
    bool hasBaseUvTransform = false;
    glm::vec2 baseUvTranslate{ 0.0f, 0.0f };
    glm::vec2 baseUvScale{ 1.0f, 1.0f };
    glm::vec2 baseUvCenter{ 0.5f, 0.5f };
    float baseUvRotate = 0.0f;
    int glowTexSlot = 4;

    // Glow / Emissive texture
    std::string glowTexturePath;
    int glowEmbeddedPixelDataIndex = -1;
    bool hasGlowTexture = false;
    GLuint glowTextureId = 0;
    std::string glowTextureFilename;

    // Detail / Ripple texture (slot 2)
    std::string detailTexturePath;
    int detailEmbeddedPixelDataIndex = -1;
    bool hasDetailTexture = false;
    GLuint detailTextureId = 0;
    std::string detailTextureFilename;
    glm::vec2 detailUvTranslate{ 0.0f, 0.0f };
    glm::vec2 detailUvScale{ 1.0f, 1.0f };

    bool isHidden = false;
    bool hiddenByFlag = false;
    bool hiddenByMissingProperty = false;

    // Alpha / Blending
    bool hasAlphaBlend = false;
    GLenum srcBlend = 0x0302;  // GL_SRC_ALPHA
    GLenum destBlend = 0x0303; // GL_ONE_MINUS_SRC_ALPHA
    bool hasAlphaTest = false;
    uint32_t alphaTestFunc = 0;
    float alphaTestRef = 0.0f;
    bool isAdditive = false;
    bool hasVertexColors = false;
    bool noSorter = false;
    bool isBillboard = false;
    uint8_t billboardMode = 0;
    int billboardNodeIdx = -1;

    // Depth / ZBuffer properties
    bool depthTest = true;
    bool depthWrite = true;
    GLenum depthFunc = 0x0203; // GL_LEQUAL

    // Material traits (from NiMaterialProperty)
    bool hasMaterial = false;
    bool hasSpecular = false; // Enabled only when an NiSpecularProperty with bit 0 set is attached
    glm::vec3 ambientColor{ 0.35f, 0.35f, 0.35f };
    glm::vec3 diffuseColor{ 1.0f, 1.0f, 1.0f };
    glm::vec3 specularColor{ 0.0f, 0.0f, 0.0f };
    glm::vec3 emissiveColor{ 0.0f, 0.0f, 0.0f };
    float glossiness = 10.0f;
    float materialAlpha = 1.0f;

    // Cached UI strings
    std::string textureFilename;
    std::string hiddenTag;
    std::string tooltipReason;

    // Optional GPU skeletal skinning data (only allocated for skinned NiMesh objects)
    struct MeshSkinData
    {
        int skeletonRootBlockIndex = -1;
        int skeletonRootNodeIdx = -1;
        glm::mat4 rootToSkin{ 1.0f };
        std::vector<int> boneBlockIndices;
        std::vector<int> boneNodeIndices;
        std::vector<glm::mat4> invBindPoses;
        std::vector<glm::uvec4> vertexBoneIndices;
        std::vector<glm::vec4> vertexBoneWeights;
        GLuint skinVao = 0;
        GLuint skinVbo = 0;
        GLuint skinEbo = 0;
        GLuint boneIndicesVbo = 0;
        GLuint boneWeightsVbo = 0;

        ~MeshSkinData() {
            if (skinVao != 0) { glDeleteVertexArrays(1, &skinVao); skinVao = 0; }
            if (skinVbo != 0) { glDeleteBuffers(1, &skinVbo); skinVbo = 0; }
            if (skinEbo != 0) { glDeleteBuffers(1, &skinEbo); skinEbo = 0; }
            if (boneIndicesVbo != 0) { glDeleteBuffers(1, &boneIndicesVbo); boneIndicesVbo = 0; }
            if (boneWeightsVbo != 0) { glDeleteBuffers(1, &boneWeightsVbo); boneWeightsVbo = 0; }
        }
    };
    std::shared_ptr<MeshSkinData> skin;

    void destroy() {
        if (vao != 0) { glDeleteVertexArrays(1, &vao); vao = 0; }
        if (vbo != 0) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (ebo != 0) { glDeleteBuffers(1, &ebo); ebo = 0; }
        indexCount = 0;
        vertexCount = 0;
        vertices.clear();
        indices.clear();
        blockIndex = -1;
        transformNodeIdx = -1;
        objectGroupBlockIndex = -1;
        objectGroupName.clear();
        texturePath.clear();
        textureFilename.clear();
        glowTexturePath.clear();
        glowTextureFilename.clear();
        detailTexturePath.clear();
        detailTextureFilename.clear();
        hiddenTag.clear();
        tooltipReason.clear();
        embeddedPixelDataIndex = -1;
        glowEmbeddedPixelDataIndex = -1;
        detailEmbeddedPixelDataIndex = -1;
        detailUvTranslate = glm::vec2(0.0f);
        detailUvScale = glm::vec2(1.0f);
        texturingPropBlockIndex = -1;
        materialPropBlockIndex = -1;
        hasBaseUvTransform = false;
        baseUvTranslate = glm::vec2(0.0f);
        baseUvScale = glm::vec2(1.0f);
        baseUvCenter = glm::vec2(0.5f);
        baseUvRotate = 0.0f;
        hasTexture = false;
        hasGlowTexture = false;
        hasDetailTexture = false;
        textureId = 0;
        glowTextureId = 0;
        detailTextureId = 0;
        isHidden = false;
        hiddenByFlag = false;
        hiddenByMissingProperty = false;
        hasAlphaBlend = false;
        hasAlphaTest = false;
        isAdditive = false;
        hasVertexColors = false;
        noSorter = false;
        depthTest = true;
        depthWrite = true;
        depthFunc = 0x0203;
        hasMaterial = false;
        ambientColor = glm::vec3(0.35f);
        diffuseColor = glm::vec3(1.0f);
        specularColor = glm::vec3(0.0f);
        emissiveColor = glm::vec3(0.0f);
        glossiness = 10.0f;
        materialAlpha = 1.0f;
        skin.reset();
    }
};

struct SceneNodeInfo
{
    std::string name;
    std::string typeName;
    int blockIndex = -1;
    glm::vec3 translation{ 0.0f };
    float scale = 1.0f;
    uint16_t flags = 0;
    bool isHidden = false;
    std::vector<SceneNodeInfo> children;
};

enum class AnimTrackKind : uint8_t
{
    TextKeys = 0,
    Transform = 1,
    TextureTransform = 2,
    FloatExtraData = 3,
    MorphWeights = 4,
    MaterialColor = 5,
    Flipbook = 6,
    Visibility = 7,
    LightDimmer = 8,
    Path = 9,
    MaterialAlpha = 10
};

struct AnimKeyPoint
{
    float time = 0.0f;
    float value = 0.0f;
    float forward = 0.0f;
    float backward = 0.0f;
    bool hasValue = false;
    std::string label;
};

struct SceneTransformNode
{
    int blockIndex = -1;
    int parentNodeIdx = -1;
    glm::vec3 bindPos{ 0.0f };
    glm::quat bindRot{ 1.0f, 0.0f, 0.0f, 0.0f };
    float bindScale = 1.0f;
    glm::mat4 bindLocal{ 1.0f };
    float bindLocalCols[16]{ 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
    float bindWorldCols[16]{ 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
};

struct FloatKeySample
{
    float time = 0.0f;
    float value = 0.0f;
    float forward = 0.0f;
    float backward = 0.0f;
};

struct Vec3KeySample
{
    float time = 0.0f;
    glm::vec3 value{ 0.0f };
    glm::vec3 forward{ 0.0f };
    glm::vec3 backward{ 0.0f };
};

struct TransformKeySet
{
    bool hasPosePos = false;
    bool hasPoseRot = false;
    bool hasPoseScale = false;
    glm::vec3 posePos{ 0.0f };
    glm::quat poseRot{ 1.0f, 0.0f, 0.0f, 0.0f };
    float poseScale = 1.0f;

    uint32_t rotInterp = 1;
    std::vector<std::pair<float, glm::quat>> rotKeys;
    bool hasXyzRot = false;
    uint32_t rotXInterp = 1;
    uint32_t rotYInterp = 1;
    uint32_t rotZInterp = 1;
    std::vector<FloatKeySample> rotXKeys;
    std::vector<FloatKeySample> rotYKeys;
    std::vector<FloatKeySample> rotZKeys;
    uint32_t posInterp = 1;
    std::vector<Vec3KeySample> posKeys;
    uint32_t scaleInterp = 1;
    std::vector<FloatKeySample> scaleKeys;

    bool hasAnyKeys() const {
        return !rotKeys.empty() || !rotXKeys.empty() || !rotYKeys.empty() || !rotZKeys.empty() ||
               !posKeys.empty() || !scaleKeys.empty();
    }
};

struct SceneAnimationTrack
{
    AnimTrackKind kind = AnimTrackKind::Transform;
    std::string name;
    std::string targetName;
    int blockIndex = -1;
    int targetBlockIndex = -1;
    int textureSlot = 0;
    int transformOp = 0; // TransformMember enum value
    uint32_t interpolation = 1; // KeyType::LINEAR_KEY
    float startTime = 0.0f;
    float stopTime = 0.0f;
    float frequency = 1.0f;
    float phase = 0.0f;
    uint16_t flags = 0;
    float minVal = 0.0f;
    float maxVal = 0.0f;
    std::vector<AnimKeyPoint> keys;
    TransformKeySet transformKeys;

    // MaterialColor tracks (NiMaterialColorController)
    uint16_t materialColorTarget = 0; // 0=AMBIENT, 1=DIFFUSE, 2=SPECULAR, 3=SELF_ILLUM
    bool hasColorPose = false;
    glm::vec3 colorPose{ 1.0f };
    uint32_t colorInterp = 1;
    std::vector<std::pair<float, glm::vec3>> colorKeys;

    // Flipbook tracks (NiFlipController)
    std::vector<std::string> flipSourcePaths;
    std::vector<int> flipEmbeddedIndices;
    std::vector<GLuint> flipTextureIds;

    // Path tracks (NiPathInterpolator)
    uint32_t pathInterp = 1;
    std::vector<Vec3KeySample> pathPosKeys;
    uint32_t percentInterp = 1;
    std::vector<FloatKeySample> pathPercentKeys;
    uint16_t pathFlags = 0;
    int16_t pathFollowAxis = 0;

    // FloatExtraData tracks (NiFloatExtraDataController)
    std::string extraDataName;

    // MorphWeights tracks (NiMorphWeightsController)
    std::vector<std::vector<FloatKeySample>> morphWeightKeys;
    std::vector<uint32_t> morphWeightInterps;
    std::vector<float> morphWeightPoses;
};

struct FbxExportOptions
{
    bool includeSkin = true;
    bool includeDetailTextures = true;
    bool includeLights = true;
    bool recenterSelected = true;
    bool includeHidden = false;
    bool generateBlenderScript = true;
};

struct SceneAnimationData
{
    float duration = 0.0f;
    float startTime = 0.0f;
    float stopTime = 0.0f;
    float currentTime = 0.0f;
    float playbackSpeed = 1.0f;
    bool playing = false;
    bool loop = true;
    bool hasLoopRange = false;
    float loopStart = 0.0f;
    float loopEnd = 0.0f;
    bool scrubbing = false;
    bool hasPlayed = false;
    size_t floatExtraDataControllerCount = 0;
    std::vector<SceneAnimationTrack> tracks;
    std::vector<SceneAnimationTrack> embeddedTracks;
    float embeddedDuration = 0.0f;
    float embeddedStartTime = 0.0f;
    float embeddedStopTime = 0.0f;
    bool hasExternalClip = false;
    std::string externalClipName;
    std::string externalClipPath;
    uint64_t animVersion = 0;

    bool empty() const { return tracks.empty(); }

    void clear() {
        duration = 0.0f;
        startTime = 0.0f;
        stopTime = 0.0f;
        currentTime = 0.0f;
        playing = false;
        scrubbing = false;
        hasPlayed = false;
        floatExtraDataControllerCount = 0;
        tracks.clear();
        embeddedTracks.clear();
        embeddedDuration = 0.0f;
        embeddedStartTime = 0.0f;
        embeddedStopTime = 0.0f;
        hasExternalClip = false;
        externalClipName.clear();
        externalClipPath.clear();
    }
};

enum class SceneLightType : uint8_t
{
    Directional = 0,
    Point = 1,
    Ambient = 2,
    Spot = 3
};

struct SceneLight
{
    SceneLightType type = SceneLightType::Directional;
    std::string name;
    int blockIndex = -1;
    bool switchState = true;
    bool enabled = true;
    glm::vec3 worldPosition{ 0.0f };
    glm::vec3 worldDirection{ 0.0f, 0.0f, -1.0f };
    float dimmer = 1.0f;
    glm::vec3 ambientColor{ 0.0f };
    glm::vec3 diffuseColor{ 1.0f };
    glm::vec3 specularColor{ 1.0f };
    float constantAttenuation = 1.0f;
    float linearAttenuation = 0.0f;
    float quadraticAttenuation = 0.0f;
    float outerSpotAngle = 0.0f;
    float innerSpotAngle = 0.0f;
    float spotExponent = 1.0f;
    std::vector<uint32_t> affectedNodes;
};

struct SceneParticleSystem
{
    std::string name;
    int blockIndex = -1;
    int transformNodeIdx = -1;
    glm::vec3 worldPosition{ 0.0f };
    glm::vec3 boxSize{ 10.0f, 10.0f, 10.0f };
    glm::vec3 gravityDir{ 0.0f, 0.0f, -1.0f };
    float gravityStrength = 0.0f;
    uint32_t maxParticles = 32;
    float speed = 30.0f;
    float speedVar = 10.0f;
    float lifeSpan = 2.0f;
    float lifeSpanVar = 0.5f;
    float initialSize = 12.0f;
    float sizeVar = 4.0f;
    glm::vec4 color{ 1.0f, 1.0f, 1.0f, 0.85f };
    std::string texturePath;
    int embeddedPixelDataIndex = -1;
    GLuint textureId = 0;
    bool isAdditive = true;
};

struct SceneTextureEffect
{
    int blockIndex = -1;
    bool switchState = true;
    uint32_t textureType = 0;   // 0=PROJ_LIGHT, 1=PROJ_SHADOW, 2=ENVIRONMENT_MAP, 3=FOG_MAP
    uint32_t coordGenType = 0;  // 0=WORLD_PAR, 1=WORLD_PERSP, 2=SPHERE_MAP, 3=SPEC_CUBE, 4=DIFF_CUBE
    std::string sourcePath;
    int embeddedPixelDataIndex = -1;
    bool isCubeMap = false;
    GLuint texId = 0;
    std::vector<uint32_t> affectedNodes;
};

struct NifBlockEntry
{
    int index = 0;
    std::string typeName;
    std::string name;
    std::string details;
    uint32_t sizeBytes = 0;
    uint64_t fileOffset = 0;
    bool isImplemented = false;
};

struct SelectionState
{
    int primaryMeshIndex = -1;
    int groupBlockIndex = -1;
    bool selectWholeGroup = true;
    std::string label;
    std::vector<int> meshIndices;
    glm::vec3 worldMin{ 1e9f };
    glm::vec3 worldMax{ -1e9f };
    bool hasValidBounds = false;
    bool scrollToSelectionInTree = false;

    bool hasSelection() const { return !meshIndices.empty(); }

    void clear() {
        primaryMeshIndex = -1;
        groupBlockIndex = -1;
        label.clear();
        meshIndices.clear();
        worldMin = glm::vec3(1e9f);
        worldMax = glm::vec3(-1e9f);
        hasValidBounds = false;
        scrollToSelectionInTree = false;
    }
};

struct SceneData
{
    std::vector<RenderableMesh> meshes;
    std::vector<SceneLight> lights;
    std::vector<SceneTextureEffect> textureEffects;
    std::vector<SceneParticleSystem> particleSystems;
    std::vector<SceneTransformNode> transformNodes;
    std::vector<int> blockToTransformNode;
    std::unordered_map<std::string, int> nodeNameToBlockIndex;
    SceneAnimationData animations;
    glm::vec3 minBound{ 1e9f, 1e9f, 1e9f };
    glm::vec3 maxBound{ -1e9f, -1e9f, -1e9f };
    glm::vec3 visibleMinBound{ 1e9f, 1e9f, 1e9f };
    glm::vec3 visibleMaxBound{ -1e9f, -1e9f, -1e9f };
    std::vector<SceneNodeInfo> rootNodes;
    std::vector<NifBlockEntry> allBlocks;
    SelectionState selection;
    bool isolated = false;
    std::string isolatedLabel;
    std::vector<uint8_t> isolatedMask;
    glm::vec3 isolatedMin{ 1e9f };
    glm::vec3 isolatedMax{ -1e9f };
    bool hasIsolatedBounds = false;
    unsigned int totalTriangles = 0;
    unsigned int totalVertices = 0;
    size_t hiddenMeshCount = 0;
    GLuint sharedVao = 0;
    GLuint sharedVbo = 0;
    GLuint sharedEbo = 0;
    uint64_t isolationVersion = 0;
    uint64_t version = 0;

    static uint64_t nextVersion() {
        static std::atomic<uint64_t> s_next{ 1 };
        return s_next.fetch_add(1, std::memory_order_relaxed);
    }

    void clear() {
        if (sharedVao != 0) { glDeleteVertexArrays(1, &sharedVao); sharedVao = 0; }
        if (sharedVbo != 0) { glDeleteBuffers(1, &sharedVbo); sharedVbo = 0; }
        if (sharedEbo != 0) { glDeleteBuffers(1, &sharedEbo); sharedEbo = 0; }
        for (auto& mesh : meshes) {
            mesh.destroy();
        }
        meshes.clear();
        meshes.shrink_to_fit();
        lights.clear();
        lights.shrink_to_fit();
        textureEffects.clear();
        particleSystems.clear();
        particleSystems.shrink_to_fit();
        transformNodes.clear();
        transformNodes.shrink_to_fit();
        blockToTransformNode.clear();
        blockToTransformNode.shrink_to_fit();
        nodeNameToBlockIndex.clear();
        animations.clear();
        rootNodes.clear();
        rootNodes.shrink_to_fit();
        allBlocks.clear();
        allBlocks.shrink_to_fit();
        selection.clear();
        clearIsolation();
        minBound = glm::vec3(1e9f);
        maxBound = glm::vec3(-1e9f);
        visibleMinBound = glm::vec3(1e9f);
        visibleMaxBound = glm::vec3(-1e9f);
        totalTriangles = 0;
        totalVertices = 0;
        hiddenMeshCount = 0;
        ++version;
    }

    void selectMesh(int meshIdx, bool wholeGroup = true, bool scrollInTree = false) {
        selection.clear();
        if (meshIdx < 0 || meshIdx >= static_cast<int>(meshes.size())) return;

        const auto& primary = meshes[meshIdx];
        selection.primaryMeshIndex = meshIdx;
        selection.groupBlockIndex = primary.objectGroupBlockIndex;
        selection.selectWholeGroup = wholeGroup;
        selection.scrollToSelectionInTree = scrollInTree;

        if (wholeGroup && primary.objectGroupBlockIndex >= 0) {
            for (int i = 0; i < static_cast<int>(meshes.size()); ++i) {
                if (meshes[i].objectGroupBlockIndex == primary.objectGroupBlockIndex) {
                    selection.meshIndices.push_back(i);
                }
            }
            selection.label = primary.objectGroupName.empty() ? primary.name : primary.objectGroupName;
        }
        else {
            selection.meshIndices.push_back(meshIdx);
            selection.label = primary.name;
        }

        for (int idx : selection.meshIndices) {
            const auto& m = meshes[idx];
            if (m.hasValidBounds) {
                selection.worldMin = glm::min(selection.worldMin, m.worldMin);
                selection.worldMax = glm::max(selection.worldMax, m.worldMax);
                selection.hasValidBounds = true;
            }
        }
    }

    size_t getGroupMeshCount(int groupBlockIdx) const {
        if (groupBlockIdx < 0) return 0;
        size_t count = 0;
        for (const auto& m : meshes) {
            if (m.objectGroupBlockIndex == groupBlockIdx) ++count;
        }
        return count;
    }

    static void collectSubtreeBlockIndices(const SceneNodeInfo& node, std::unordered_set<int>& outBlocks) {
        if (node.blockIndex >= 0) {
            outBlocks.insert(node.blockIndex);
        }
        for (const auto& child : node.children) {
            collectSubtreeBlockIndices(child, outBlocks);
        }
    }

    std::vector<int> getSubtreeMeshIndices(const SceneNodeInfo& node) const {
        std::unordered_set<int> subtreeBlocks;
        collectSubtreeBlockIndices(node, subtreeBlocks);
        std::vector<int> result;
        if (subtreeBlocks.empty()) return result;
        for (int i = 0; i < static_cast<int>(meshes.size()); ++i) {
            if (subtreeBlocks.count(meshes[i].blockIndex)) {
                result.push_back(i);
            }
        }
        return result;
    }

    bool selectSubtree(const SceneNodeInfo& node) {
        std::vector<int> indices = getSubtreeMeshIndices(node);
        selection.clear();
        if (indices.empty()) return false;

        selection.primaryMeshIndex = indices[0];
        selection.groupBlockIndex = node.blockIndex;
        selection.selectWholeGroup = (indices.size() > 1);
        selection.label = node.name.empty() ? meshes[indices[0]].name : node.name;
        selection.meshIndices = std::move(indices);

        for (int idx : selection.meshIndices) {
            const auto& m = meshes[idx];
            if (m.hasValidBounds) {
                selection.worldMin = glm::min(selection.worldMin, m.worldMin);
                selection.worldMax = glm::max(selection.worldMax, m.worldMax);
                selection.hasValidBounds = true;
            }
        }
        return true;
    }

    bool isMeshInIsolation(size_t meshIdx) const {
        if (!isolated) return true;
        return meshIdx < isolatedMask.size() && isolatedMask[meshIdx] != 0;
    }

    void isolateSelection() {
        if (!selection.hasSelection()) return;
        isolated = true;
        isolatedLabel = selection.label;
        isolatedMask.assign(meshes.size(), 0);
        isolatedMin = glm::vec3(1e9f);
        isolatedMax = glm::vec3(-1e9f);
        hasIsolatedBounds = false;
        for (int idx : selection.meshIndices) {
            if (idx >= 0 && idx < static_cast<int>(meshes.size())) {
                isolatedMask[idx] = 1;
                const auto& m = meshes[idx];
                if (m.hasValidBounds) {
                    isolatedMin = glm::min(isolatedMin, m.worldMin);
                    isolatedMax = glm::max(isolatedMax, m.worldMax);
                    hasIsolatedBounds = true;
                }
            }
        }
        ++isolationVersion;
    }

    void clearIsolation() {
        isolated = false;
        isolatedLabel.clear();
        isolatedMask.clear();
        isolatedMin = glm::vec3(1e9f);
        isolatedMax = glm::vec3(-1e9f);
        hasIsolatedBounds = false;
        ++isolationVersion;
    }

    glm::vec3 getEffectiveMinBound() const {
        if (visibleMinBound.x <= visibleMaxBound.x) return visibleMinBound;
        return minBound;
    }

    glm::vec3 getEffectiveMaxBound() const {
        if (visibleMinBound.x <= visibleMaxBound.x) return visibleMaxBound;
        return maxBound;
    }
};
