#pragma once
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <string>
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
    int objectGroupBlockIndex = -1;
    std::string objectGroupName;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint ebo = 0;
    unsigned int indexCount = 0;
    unsigned int vertexCount = 0;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    glm::mat4 transform = glm::mat4(1.0f);
    glm::mat3 normalMatrix = glm::mat3(1.0f);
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

    // Glow / Emissive texture
    std::string glowTexturePath;
    int glowEmbeddedPixelDataIndex = -1;
    bool hasGlowTexture = false;
    GLuint glowTextureId = 0;
    std::string glowTextureFilename;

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

    // Depth / ZBuffer properties
    bool depthTest = true;
    bool depthWrite = true;
    GLenum depthFunc = 0x0203; // GL_LEQUAL

    // Material traits (from NiMaterialProperty)
    bool hasMaterial = false;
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

    void destroy() {
        if (vao != 0) { glDeleteVertexArrays(1, &vao); vao = 0; }
        if (vbo != 0) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (ebo != 0) { glDeleteBuffers(1, &ebo); ebo = 0; }
        indexCount = 0;
        vertexCount = 0;
        vertices.clear();
        indices.clear();
        blockIndex = -1;
        objectGroupBlockIndex = -1;
        objectGroupName.clear();
        texturePath.clear();
        textureFilename.clear();
        glowTexturePath.clear();
        glowTextureFilename.clear();
        hiddenTag.clear();
        tooltipReason.clear();
        embeddedPixelDataIndex = -1;
        glowEmbeddedPixelDataIndex = -1;
        hasTexture = false;
        hasGlowTexture = false;
        textureId = 0;
        glowTextureId = 0;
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

enum class SceneLightType : uint8_t
{
    Directional = 0,
    Point = 1,
    Ambient = 2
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
    uint64_t version = 0;

    void clear() {
        for (auto& mesh : meshes) {
            mesh.destroy();
        }
        meshes.clear();
        lights.clear();
        rootNodes.clear();
        allBlocks.clear();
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
    }

    void clearIsolation() {
        isolated = false;
        isolatedLabel.clear();
        isolatedMask.clear();
        isolatedMin = glm::vec3(1e9f);
        isolatedMax = glm::vec3(-1e9f);
        hasIsolatedBounds = false;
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
