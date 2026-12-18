#include "MeshExtractor.hpp"
#include "Core/NiFile.hpp"
#include "Blocks/NiNode.hpp"
#include "Blocks/NiLight.hpp"
#include "Blocks/NiAmbientLight.hpp"
#include "Blocks/NiDirectionalLight.hpp"
#include "Blocks/NiPointLight.hpp"
#include "Blocks/NiTextureEffect.hpp"
#include "Blocks/NiTriShape.hpp"
#include "Blocks/NiMesh.hpp"
#include "Blocks/NiSourceTexture.hpp"
#include "Blocks/NiSourceCubeMap.hpp"
#include "Blocks/Property/NiTexturingProperty.hpp"
#include "Blocks/Property/NiMaterialProperty.hpp"
#include "Blocks/Property/NiAlphaProperty.hpp"
#include "Blocks/Property/NiZBufferProperty.hpp"
#include "Blocks/NiDataStream.hpp"
#include "Blocks/Data/NiStringExtraData.hpp"
#include "Blocks/Data/NiColorExtraData.hpp"
#include "Blocks/Data/NiTriShapeData.hpp"
#include "Blocks/DataStreamData/DataStreamPosition.hpp"
#include "Blocks/DataStreamData/DataStreamMorphPosition.hpp"
#include "Blocks/DataStreamData/DataStreamNormal.hpp"
#include "Blocks/DataStreamData/DataStreamTexCoord.hpp"
#include "Blocks/DataStreamData/DataStreamColor.hpp"
#include "Blocks/DataStreamData/DataStreamIndex.hpp"
#include "Blocks/Data/NiPixelData.hpp"
#include "Blocks/Data/NiPersistentSrcTextureRendererData.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <unordered_set>
#include <iostream>
#include <cmath>
#include <filesystem>

namespace fs = std::filesystem;

static GLenum toGLBlendFunc(AlphaFunction func) {
    switch (func) {
        case AlphaFunction::ONE: return GL_ONE;
        case AlphaFunction::ZERO: return GL_ZERO;
        case AlphaFunction::SRC_COLOR: return GL_SRC_COLOR;
        case AlphaFunction::INV_SRC_COLOR: return GL_ONE_MINUS_SRC_COLOR;
        case AlphaFunction::DEST_COLOR: return GL_DST_COLOR;
        case AlphaFunction::INV_DEST_COLOR: return GL_ONE_MINUS_DST_COLOR;
        case AlphaFunction::SRC_ALPHA: return GL_SRC_ALPHA;
        case AlphaFunction::INV_SRC_ALPHA: return GL_ONE_MINUS_SRC_ALPHA;
        case AlphaFunction::DEST_ALPHA: return GL_DST_ALPHA;
        case AlphaFunction::INV_DEST_ALPHA: return GL_ONE_MINUS_DST_ALPHA;
        case AlphaFunction::SRC_ALPHA_SATURATE: return GL_SRC_ALPHA_SATURATE;
        default: return GL_SRC_ALPHA;
    }
}

glm::mat4 MeshExtractor::getLocalTransform(const NiAvObject& avObj) {
    // Translation
    glm::mat4 T = glm::translate(glm::mat4(1.0f), glm::vec3(avObj.translation.x, avObj.translation.y, avObj.translation.z));

    // Rotation (Matrix<3,3> is column-major: m[col][row])
    glm::mat4 R(1.0f);
    for (int col = 0; col < 3; ++col) {
        for (int row = 0; row < 3; ++row) {
            R[col][row] = avObj.rotation.m[col][row];
        }
    }

    // Scale
    float s = (avObj.scale != 0.0f) ? avObj.scale : 1.0f;
    glm::mat4 S = glm::scale(glm::mat4(1.0f), glm::vec3(s));

    return T * R * S;
}

void MeshExtractor::uploadMeshToGPU(const std::string& name,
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
                                    SceneData& outScene) {
    if (vertices.empty() || indices.empty()) return;

    RenderableMesh mesh;
    mesh.name = name.empty() ? "Mesh_" + std::to_string(outScene.meshes.size()) : name;
    mesh.blockIndex = blockIndex;
    mesh.objectGroupBlockIndex = (objectGroupBlockIndex >= 0) ? objectGroupBlockIndex : blockIndex;
    mesh.objectGroupName = !objectGroupName.empty() ? objectGroupName : mesh.name;
    mesh.vertices = vertices;
    mesh.indices = indices;
    mesh.transform = worldTransform;
    glm::mat3 upper3x3(worldTransform);
    if (std::abs(glm::determinant(upper3x3)) > 1e-12f) {
        mesh.normalMatrix = glm::transpose(glm::inverse(upper3x3));
    }
    else {
        mesh.normalMatrix = glm::mat3(1.0f);
    }
    mesh.texturePath = texturePath;
    mesh.embeddedPixelDataIndex = embeddedPixelDataIndex;
    mesh.hasTexture = (!texturePath.empty() || embeddedPixelDataIndex >= 0);

    mesh.glowTexturePath = glowTexturePath;
    mesh.glowEmbeddedPixelDataIndex = glowEmbeddedPixelDataIndex;
    mesh.hasGlowTexture = (!glowTexturePath.empty() || glowEmbeddedPixelDataIndex >= 0);

    mesh.vertexCount = static_cast<unsigned int>(vertices.size());
    mesh.indexCount = static_cast<unsigned int>(indices.size());
    mesh.isHidden = isHidden;
    mesh.hiddenByFlag = hiddenByFlag;
    mesh.hiddenByMissingProperty = hiddenByMissingProperty;
    mesh.hasVertexColors = hasVertexColors;

    if (!texturePath.empty()) {
        try {
            mesh.textureFilename = fs::path(texturePath).filename().string();
        }
        catch (...) {
            mesh.textureFilename = texturePath;
        }
    }
    else if (embeddedPixelDataIndex >= 0) {
        mesh.textureFilename = "PixelData_" + std::to_string(embeddedPixelDataIndex);
    }

    if (!glowTexturePath.empty()) {
        try {
            mesh.glowTextureFilename = fs::path(glowTexturePath).filename().string();
        }
        catch (...) {
            mesh.glowTextureFilename = glowTexturePath;
        }
    }
    else if (glowEmbeddedPixelDataIndex >= 0) {
        mesh.glowTextureFilename = "PixelData_" + std::to_string(glowEmbeddedPixelDataIndex);
    }

    if (mesh.isHidden) {
        outScene.hiddenMeshCount++;
        if (mesh.hiddenByFlag && mesh.hiddenByMissingProperty) {
            mesh.hiddenTag = " [Hidden: Flag & No Tex]";
            mesh.tooltipReason = "Reason: Node flag bit 0 (Hidden) | Missing texturing/shader lighting property";
        }
        else if (mesh.hiddenByFlag) {
            mesh.hiddenTag = " [Hidden: Flag]";
            mesh.tooltipReason = "Reason: Node flag bit 0 (Hidden)";
        }
        else {
            mesh.hiddenTag = " [Hidden: No Tex]";
            mesh.tooltipReason = "Reason: Missing texturing/shader lighting property";
        }
    }

    if (alphaProp) {
        mesh.hasAlphaBlend = alphaProp->alphaBlend();
        mesh.srcBlend = toGLBlendFunc(alphaProp->srcBlend());
        mesh.destBlend = toGLBlendFunc(alphaProp->destBlend());
        mesh.hasAlphaTest = alphaProp->alphaTest();
        mesh.alphaTestFunc = static_cast<uint32_t>(alphaProp->testFunc());
        mesh.alphaTestRef = alphaProp->testThreshold();
        mesh.isAdditive = (mesh.hasAlphaBlend && (mesh.destBlend == GL_ONE || mesh.srcBlend == GL_ONE));
        mesh.noSorter = alphaProp->noSorter();
    }

    if (zbufProp) {
        uint16_t zflags = static_cast<uint16_t>(zbufProp->GetFlags());
        mesh.depthTest = (zflags & 1) != 0;
        mesh.depthWrite = (zflags & 2) != 0;
        switch (zbufProp->GetTestFunc()) {
            case ZBufferTestFunction::Always: mesh.depthFunc = GL_ALWAYS; break;
            case ZBufferTestFunction::Less: mesh.depthFunc = GL_LESS; break;
            case ZBufferTestFunction::Equal: mesh.depthFunc = GL_EQUAL; break;
            case ZBufferTestFunction::LessEqual: mesh.depthFunc = GL_LEQUAL; break;
            case ZBufferTestFunction::Greater: mesh.depthFunc = GL_GREATER; break;
            case ZBufferTestFunction::NotEqual: mesh.depthFunc = GL_NOTEQUAL; break;
            case ZBufferTestFunction::GreaterEqual: mesh.depthFunc = GL_GEQUAL; break;
            case ZBufferTestFunction::Never: mesh.depthFunc = GL_NEVER; break;
            default: mesh.depthFunc = GL_LEQUAL; break;
        }
    }

    if (matProp) {
        mesh.hasMaterial = true;
        mesh.ambientColor = glm::vec3(matProp->ambientColor.r, matProp->ambientColor.g, matProp->ambientColor.b);
        mesh.diffuseColor = glm::vec3(matProp->diffuseColor.r, matProp->diffuseColor.g, matProp->diffuseColor.b);
        mesh.specularColor = glm::vec3(matProp->specularColor.r, matProp->specularColor.g, matProp->specularColor.b);
        mesh.emissiveColor = glm::vec3(matProp->emissiveColor.r, matProp->emissiveColor.g, matProp->emissiveColor.b);
        mesh.glossiness = matProp->glossiness;
        mesh.materialAlpha = matProp->alpha;
    }

    if (mesh.hasAlphaBlend) {
        if (mesh.isAdditive) mesh.hiddenTag += " [Additive]";
        else mesh.hiddenTag += " [AlphaBlend]";
    }

    // Update scene bounding box (track both visible and total bounds)
    glm::vec3 meshMin(1e9f), meshMax(-1e9f);
    for (const auto& v : vertices) {
        if (!std::isfinite(v.position.x) || !std::isfinite(v.position.y) || !std::isfinite(v.position.z) ||
            std::abs(v.position.x) > 1e7f || std::abs(v.position.y) > 1e7f || std::abs(v.position.z) > 1e7f) {
            continue;
        }
        glm::vec4 worldPos = worldTransform * glm::vec4(v.position, 1.0f);
        if (!std::isfinite(worldPos.x) || !std::isfinite(worldPos.y) || !std::isfinite(worldPos.z) ||
            std::abs(worldPos.x) > 1e7f || std::abs(worldPos.y) > 1e7f || std::abs(worldPos.z) > 1e7f) {
            continue;
        }
        glm::vec3 wp(worldPos);
        meshMin = glm::min(meshMin, wp);
        meshMax = glm::max(meshMax, wp);

        if (!mesh.isHidden) {
            outScene.visibleMinBound = glm::min(outScene.visibleMinBound, wp);
            outScene.visibleMaxBound = glm::max(outScene.visibleMaxBound, wp);
        }
        outScene.minBound = glm::min(outScene.minBound, wp);
        outScene.maxBound = glm::max(outScene.maxBound, wp);
    }
    if (meshMin.x <= meshMax.x) {
        mesh.worldMin = meshMin;
        mesh.worldMax = meshMax;
        mesh.hasValidBounds = true;
        mesh.worldCenter = 0.5f * (meshMin + meshMax);
    }
    else {
        mesh.hasValidBounds = false;
        mesh.worldCenter = glm::vec3(worldTransform[3]);
    }

    glGenVertexArrays(1, &mesh.vao);
    glGenBuffers(1, &mesh.vbo);
    glGenBuffers(1, &mesh.ebo);

    glBindVertexArray(mesh.vao);

    glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint32_t), indices.data(), GL_STATIC_DRAW);

    // 0: Position
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, position));

    // 1: Normal
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));

    // 2: TexCoord
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, texCoords));

    // 3: Color
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, color));

    glBindVertexArray(0);

    // Vary the mesh base color slightly to distinguish submeshes
    float hue = std::fmod(outScene.meshes.size() * 0.618033988749895f, 1.0f);
    mesh.baseColor = glm::vec3(0.6f + 0.3f * std::sin(hue * 6.28f),
                               0.6f + 0.3f * std::sin((hue + 0.33f) * 6.28f),
                               0.6f + 0.3f * std::sin((hue + 0.67f) * 6.28f));

    outScene.totalVertices += mesh.vertexCount;
    outScene.totalTriangles += mesh.indexCount / 3;
    outScene.meshes.push_back(std::move(mesh));
}

void MeshExtractor::traverseNode(NiFile& file, NiAvObject* obj, int blockIndex, const glm::mat4& parentTransform,
                                 SceneData& outScene, SceneNodeInfo* parentNodeInfo,
                                 std::unordered_set<const NiAvObject*>& visitedObjects,
                                 int objectGroupBlockIndex,
                                 const std::string& objectGroupName,
                                 const std::string& parentTexturePath,
                                 int parentEmbeddedPixelDataIndex,
                                 const std::string& parentGlowTexturePath,
                                 int parentGlowEmbeddedPixelDataIndex,
                                 bool parentHidden,
                                 bool parentHasTexturingOrShaderLighting,
                                 std::shared_ptr<NiAlphaProperty> parentAlphaProperty,
                                 std::shared_ptr<NiZBufferProperty> parentZBufferProperty,
                                 std::shared_ptr<NiMaterialProperty> parentMaterialProperty) {
    if (!obj) return;
    if (!visitedObjects.insert(obj).second) {
        return;
    }

    glm::mat4 localTransform = getLocalTransform(*obj);
    glm::mat4 currentTransform = parentTransform * localTransform;

    // Node flag bit 0: Hidden (least significant bit)
    bool nodeFlagHidden = (obj->flags & 0x0001) != 0;
    bool isHiddenByFlag = parentHidden || nodeFlagHidden;

    SceneNodeInfo nodeInfo;
    nodeInfo.name = obj->name.empty() ? "(unnamed)" : obj->name;
    nodeInfo.blockIndex = blockIndex;
    nodeInfo.translation = glm::vec3(obj->translation.x, obj->translation.y, obj->translation.z);
    nodeInfo.scale = obj->scale;
    nodeInfo.flags = obj->flags;
    nodeInfo.isHidden = isHiddenByFlag;

    if (blockIndex >= 0 && blockIndex < (int)file.header.blockTypeIndex.size()) {
        uint16_t tIdx = file.header.blockTypeIndex[blockIndex];
        if (tIdx < file.header.blockTypes.size()) {
            nodeInfo.typeName = file.header.blockTypes[tIdx];
        }
    }

    // Extract texture path, embedded pixel data, alpha property, and zbuffer property
    std::string texturePath = parentTexturePath;
    int embeddedPixelDataIndex = parentEmbeddedPixelDataIndex;
    std::string glowTexturePath = parentGlowTexturePath;
    int glowEmbeddedPixelDataIndex = parentGlowEmbeddedPixelDataIndex;
    bool hasTexturingOrShaderLighting = parentHasTexturingOrShaderLighting;
    std::shared_ptr<NiAlphaProperty> alphaProperty = parentAlphaProperty;
    std::shared_ptr<NiZBufferProperty> zbufferProperty = parentZBufferProperty;
    std::shared_ptr<NiMaterialProperty> materialProperty = parentMaterialProperty;

    for (uint32_t propIdx : obj->properties) {
        if (propIdx < file.blocks.size() && file.blocks[propIdx]) {
            if (auto ap = dynamic_pointer_cast<NiAlphaProperty>(file.blocks[propIdx])) {
                alphaProperty = ap;
            }
            if (auto zb = dynamic_pointer_cast<NiZBufferProperty>(file.blocks[propIdx])) {
                zbufferProperty = zb;
            }
            if (auto mp = dynamic_pointer_cast<NiMaterialProperty>(file.blocks[propIdx])) {
                materialProperty = mp;
            }
            if (auto texProp = dynamic_pointer_cast<NiTexturingProperty>(file.blocks[propIdx])) {
                hasTexturingOrShaderLighting = true;
                const std::optional<TexDesc>* primaryTexDesc = nullptr;
                if (texProp->hasBaseTexture && texProp->baseTexture) {
                    primaryTexDesc = &texProp->baseTexture;
                }
                else if (texProp->hasDarkTexture && texProp->darkTexture) {
                    primaryTexDesc = &texProp->darkTexture;
                }
                else if (texProp->hasDetailTexture && texProp->detailTexture) {
                    primaryTexDesc = &texProp->detailTexture;
                }
                else if (texProp->hasDecal0Texture && texProp->decal0Texture) {
                    primaryTexDesc = &texProp->decal0Texture;
                }

                if (primaryTexDesc && primaryTexDesc->has_value()) {
                    int srcIdx = (*primaryTexDesc)->source.value;
                    if (srcIdx >= 0 && srcIdx < (int)file.blocks.size() && file.blocks[srcIdx]) {
                        if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(file.blocks[srcIdx])) {
                            texturePath = srcTex->filePath;
                            if (srcTex->unknownLink >= 0 && srcTex->unknownLink < (int)file.blocks.size()) {
                                if (dynamic_pointer_cast<NiPixelData>(file.blocks[srcTex->unknownLink]) ||
                                    dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(file.blocks[srcTex->unknownLink])) {
                                    embeddedPixelDataIndex = srcTex->unknownLink;
                                }
                            }
                        }
                    }
                }
                if (texProp->hasGlowTexture && texProp->glowTexture) {
                    int glowSrcIdx = texProp->glowTexture->source.value;
                    if (glowSrcIdx >= 0 && glowSrcIdx < (int)file.blocks.size() && file.blocks[glowSrcIdx]) {
                        if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(file.blocks[glowSrcIdx])) {
                            glowTexturePath = srcTex->filePath;
                            if (srcTex->unknownLink >= 0 && srcTex->unknownLink < (int)file.blocks.size()) {
                                if (dynamic_pointer_cast<NiPixelData>(file.blocks[srcTex->unknownLink]) ||
                                    dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(file.blocks[srcTex->unknownLink])) {
                                    glowEmbeddedPixelDataIndex = srcTex->unknownLink;
                                }
                            }
                        }
                    }
                }
            }
        }
        // Also check header block type name in case block type is BSShaderLightingProperty or similar
        if (propIdx < file.header.blockTypeIndex.size()) {
            uint16_t tIdx = file.header.blockTypeIndex[propIdx];
            if (tIdx < file.header.blockTypes.size()) {
                const std::string& tName = file.header.blockTypes[tIdx];
                if (tName == "NiTexturingProperty" ||
                    tName == "NiMaterialProperty" ||
                    tName == "BSShaderLightingProperty" ||
                    tName == "BSLightingShaderProperty" ||
                    tName.find("TexturingProperty") != std::string::npos ||
                    tName.find("ShaderLightingProperty") != std::string::npos ||
                    tName.find("LightingShaderProperty") != std::string::npos ||
                    tName.find("MaterialProperty") != std::string::npos) {
                    hasTexturingOrShaderLighting = true;
                }
            }
        }
    }

    if (!texturePath.empty() || embeddedPixelDataIndex >= 0 || !glowTexturePath.empty() || glowEmbeddedPixelDataIndex >= 0) {
        hasTexturingOrShaderLighting = true;
    }

    if (auto node = dynamic_cast<NiNode*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiNode";

        int nextGroupBlockIndex = objectGroupBlockIndex;
        std::string nextGroupName = objectGroupName;
        if (nextGroupBlockIndex < 0 && parentNodeInfo != nullptr && !obj->name.empty() && obj->name != "Scene Root") {
            nextGroupBlockIndex = blockIndex;
            nextGroupName = obj->name;
        }

        for (const auto& childRef : node->children) {
            auto child = childRef.getReference(file);
            if (child) {
                traverseNode(file, child, childRef.value, currentTransform, outScene, &nodeInfo, visitedObjects,
                             nextGroupBlockIndex, nextGroupName,
                             texturePath, embeddedPixelDataIndex,
                             glowTexturePath, glowEmbeddedPixelDataIndex,
                             isHiddenByFlag, hasTexturingOrShaderLighting,
                             alphaProperty, zbufferProperty, materialProperty);
            }
        }
    }
    else if (auto triShape = dynamic_cast<NiTriShape*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiTriShape";
        bool isHiddenByMissingProperty = !hasTexturingOrShaderLighting;
        bool isHidden = isHiddenByFlag || isHiddenByMissingProperty;

        auto triData = dynamic_cast<NiTriShapeData*>(triShape->data.getReference(file));
        if (triData && triData->hasVertices && triData->hasTriangles) {
            std::vector<Vertex> vertices;
            vertices.resize(triData->numVertices);

            for (size_t i = 0; i < triData->numVertices; ++i) {
                vertices[i].position = glm::vec3(triData->vertices[i].x, triData->vertices[i].y, triData->vertices[i].z);
                if (triData->hasNormals && i < triData->normals.size()) {
                    vertices[i].normal = glm::vec3(triData->normals[i].x, triData->normals[i].y, triData->normals[i].z);
                }
                else {
                    vertices[i].normal = glm::vec3(0.0f, 1.0f, 0.0f);
                }
                if (!triData->uvSets.empty() && i < triData->uvSets.size()) {
                    vertices[i].texCoords = glm::vec2(triData->uvSets[i].u, triData->uvSets[i].v);
                }
                else {
                    vertices[i].texCoords = glm::vec2(0.0f);
                }
                if (triData->hasVertexColors && i < triData->vertexColors.size()) {
                    vertices[i].color = glm::vec4(triData->vertexColors[i].r, triData->vertexColors[i].g,
                                                  triData->vertexColors[i].b, triData->vertexColors[i].a);
                }
                else {
                    vertices[i].color = glm::vec4(1.0f);
                }
            }

            // Compute missing normals from triangle faces
            if (!triData->hasNormals || triData->normals.empty()) {
                for (const auto& tri : triData->triangles) {
                    if (tri.v1 < vertices.size() && tri.v2 < vertices.size() && tri.v3 < vertices.size()) {
                        glm::vec3 edge1 = vertices[tri.v2].position - vertices[tri.v1].position;
                        glm::vec3 edge2 = vertices[tri.v3].position - vertices[tri.v1].position;
                        glm::vec3 faceNorm = glm::cross(edge1, edge2);
                        if (glm::length(faceNorm) > 1e-6f) {
                            faceNorm = glm::normalize(faceNorm);
                            vertices[tri.v1].normal += faceNorm;
                            vertices[tri.v2].normal += faceNorm;
                            vertices[tri.v3].normal += faceNorm;
                        }
                    }
                }
                for (auto& v : vertices) {
                    if (glm::length(v.normal) > 1e-6f) {
                        v.normal = glm::normalize(v.normal);
                    }
                }
            }

            std::vector<uint32_t> indices;
            indices.reserve(triData->triangles.size() * 3);
            for (const auto& tri : triData->triangles) {
                indices.push_back(tri.v1);
                indices.push_back(tri.v2);
                indices.push_back(tri.v3);
            }

            bool hasVertColors = triData->hasVertexColors && !triData->vertexColors.empty();
            uploadMeshToGPU(triShape->name, blockIndex, objectGroupBlockIndex, objectGroupName,
                            vertices, indices, currentTransform,
                            texturePath, embeddedPixelDataIndex,
                            glowTexturePath, glowEmbeddedPixelDataIndex,
                            isHidden, isHiddenByFlag, isHiddenByMissingProperty,
                            alphaProperty.get(), zbufferProperty.get(), materialProperty.get(),
                            hasVertColors, outScene);
        }
    }
    else if (auto meshObj = dynamic_cast<NiMesh*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiMesh";
        bool isHiddenByMissingProperty = !hasTexturingOrShaderLighting;
        bool isHidden = isHiddenByFlag || isHiddenByMissingProperty;

        std::vector<glm::vec3> primaryPositions;
        std::vector<glm::vec3> morphPositions;
        std::vector<glm::vec3> normals;
        std::vector<glm::vec2> uvs;
        std::vector<glm::vec4> colors;
        std::vector<uint32_t> indices;

        const DataStreamRef* idxRef = nullptr;
        const DataStreamRef* posRef = nullptr;
        NiDataStream* idxDataStream = nullptr;
        NiDataStream* posDataStream = nullptr;

        bool hasPrimaryPos = false;
        bool hasPrimaryMorph = false;
        bool hasPrimaryNorm = false;
        bool hasPrimaryUvs = false;
        bool hasPrimaryCol = false;

        for (const auto& dsRef : meshObj->dataStreams) {
            auto ds = dsRef.stream.getReference(file);
            if (!ds) continue;

            for (const auto& s : ds->semanticData) {
                if (auto posStream = dynamic_cast<DataStreamPosition*>(s.get())) {
                    if (posStream->index == 0) {
                        if (!hasPrimaryPos) {
                            primaryPositions.clear();
                            hasPrimaryPos = true;
                        }
                        for (const auto& p : posStream->values) {
                            primaryPositions.push_back(glm::vec3(p.x, p.y, p.z));
                        }
                        posRef = &dsRef;
                        posDataStream = ds;
                    }
                    else if (!hasPrimaryPos && primaryPositions.empty()) {
                        for (const auto& p : posStream->values) {
                            primaryPositions.push_back(glm::vec3(p.x, p.y, p.z));
                        }
                        posRef = &dsRef;
                        posDataStream = ds;
                    }
                }
                else if (auto morphStream = dynamic_cast<DataStreamMorphPosition*>(s.get())) {
                    if (morphStream->index == 0) {
                        if (!hasPrimaryMorph) {
                            morphPositions.clear();
                            hasPrimaryMorph = true;
                        }
                        for (const auto& p : morphStream->values) {
                            morphPositions.push_back(glm::vec3(p.x, p.y, p.z));
                        }
                    }
                    else if (!hasPrimaryMorph && morphPositions.empty()) {
                        for (const auto& p : morphStream->values) {
                            morphPositions.push_back(glm::vec3(p.x, p.y, p.z));
                        }
                    }
                }
                else if (auto normStream = dynamic_cast<DataStreamNormal*>(s.get())) {
                    if (normStream->index == 0) {
                        if (!hasPrimaryNorm) {
                            normals.clear();
                            hasPrimaryNorm = true;
                        }
                        for (const auto& n : normStream->values) {
                            normals.push_back(glm::vec3(n.x, n.y, n.z));
                        }
                    }
                    else if (!hasPrimaryNorm && normals.empty()) {
                        for (const auto& n : normStream->values) {
                            normals.push_back(glm::vec3(n.x, n.y, n.z));
                        }
                    }
                }
                else if (auto uvStream = dynamic_cast<DataStreamTexCoord*>(s.get())) {
                    if (uvStream->index == 0) {
                        if (!hasPrimaryUvs) {
                            uvs.clear();
                            hasPrimaryUvs = true;
                        }
                        for (const auto& t : uvStream->values) {
                            uvs.push_back(glm::vec2(t.u, t.v));
                        }
                    }
                    else if (!hasPrimaryUvs && uvs.empty()) {
                        for (const auto& t : uvStream->values) {
                            uvs.push_back(glm::vec2(t.u, t.v));
                        }
                    }
                }
                else if (auto colStream = dynamic_cast<DataStreamColor*>(s.get())) {
                    if (colStream->index == 0) {
                        if (!hasPrimaryCol) {
                            colors.clear();
                            hasPrimaryCol = true;
                        }
                        for (const auto& c : colStream->values) {
                            colors.push_back(glm::vec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f));
                        }
                    }
                    else if (!hasPrimaryCol && colors.empty()) {
                        for (const auto& c : colStream->values) {
                            colors.push_back(glm::vec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f));
                        }
                    }
                }
                else if (auto idxStream = dynamic_cast<DataStreamIndex*>(s.get())) {
                    if (!idxRef) {
                        idxRef = &dsRef;
                        idxDataStream = ds;
                    }
                }
            }
        }

        // Handle indices with proper region offsets when multiple submeshes are present
        if (idxRef && idxDataStream && meshObj->numSubmeshes > 1 && !idxDataStream->regions.empty()) {
            std::vector<uint32_t> rawIndices;
            for (const auto& s : idxDataStream->semanticData) {
                if (auto idxStream = dynamic_cast<DataStreamIndex*>(s.get())) {
                    rawIndices.reserve(rawIndices.size() + idxStream->values.size());
                    for (const auto& idx : idxStream->values) {
                        rawIndices.push_back(idx);
                    }
                }
            }

            for (size_t sub = 0; sub < meshObj->numSubmeshes; ++sub) {
                uint16_t rIdx = (sub < idxRef->submeshToRegionMap.size()) ? idxRef->submeshToRegionMap[sub] : 0;
                uint16_t rPos = (posRef && sub < posRef->submeshToRegionMap.size()) ? posRef->submeshToRegionMap[sub] : 0;

                uint32_t idxStart = (rIdx < idxDataStream->regions.size()) ? idxDataStream->regions[rIdx].startIndex : 0;
                uint32_t idxCount = (rIdx < idxDataStream->regions.size()) ? idxDataStream->regions[rIdx].numIndices : 0;
                uint32_t posOffset = (posDataStream && rPos < posDataStream->regions.size()) ? posDataStream->regions[rPos].startIndex : 0;

                for (uint32_t k = 0; k < idxCount && (idxStart + k) < rawIndices.size(); ++k) {
                    indices.push_back(posOffset + rawIndices[idxStart + k]);
                }
            }
        }
        else {
            // Standard / single-submesh fallback
            for (const auto& dsRef : meshObj->dataStreams) {
                auto ds = dsRef.stream.getReference(file);
                if (!ds) continue;
                for (const auto& s : ds->semanticData) {
                    if (auto idxStream = dynamic_cast<DataStreamIndex*>(s.get())) {
                        for (const auto& idx : idxStream->values) {
                            indices.push_back(idx);
                        }
                    }
                }
            }
        }

        auto arePositionsValid = [](const std::vector<glm::vec3>& posList) -> bool {
            if (posList.empty()) return false;
            for (const auto& p : posList) {
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
                    std::abs(p.x) > 1e7f || std::abs(p.y) > 1e7f || std::abs(p.z) > 1e7f) {
                    return false;
                }
            }
            return true;
        };

        std::vector<glm::vec3> positions;
        if (arePositionsValid(primaryPositions)) {
            positions = std::move(primaryPositions);
        }
        else if (arePositionsValid(morphPositions)) {
            positions = std::move(morphPositions);
        }
        else if (!primaryPositions.empty()) {
            positions = std::move(primaryPositions);
        }

        if (!positions.empty()) {
            if (indices.empty()) {
                indices.resize(positions.size());
                for (size_t i = 0; i < positions.size(); ++i) {
                    indices[i] = static_cast<uint32_t>(i);
                }
            }

            std::vector<Vertex> vertices(positions.size());
            bool hasVertColors = !colors.empty();
            for (size_t i = 0; i < positions.size(); ++i) {
                vertices[i].position = positions[i];
                vertices[i].normal = (i < normals.size()) ? normals[i] : glm::vec3(0.0f);
                vertices[i].texCoords = (i < uvs.size()) ? uvs[i] : glm::vec2(0.0f);
                vertices[i].color = (i < colors.size()) ? colors[i] : glm::vec4(1.0f);
            }

            // Compute missing normals from triangle faces
            if (normals.empty() || normals.size() < positions.size()) {
                for (size_t i = 0; i + 2 < indices.size(); i += 3) {
                    uint32_t i1 = indices[i];
                    uint32_t i2 = indices[i + 1];
                    uint32_t i3 = indices[i + 2];
                    if (i1 < vertices.size() && i2 < vertices.size() && i3 < vertices.size()) {
                        glm::vec3 edge1 = vertices[i2].position - vertices[i1].position;
                        glm::vec3 edge2 = vertices[i3].position - vertices[i1].position;
                        glm::vec3 faceNorm = glm::cross(edge1, edge2);
                        if (glm::length(faceNorm) > 1e-6f) {
                            faceNorm = glm::normalize(faceNorm);
                            vertices[i1].normal += faceNorm;
                            vertices[i2].normal += faceNorm;
                            vertices[i3].normal += faceNorm;
                        }
                    }
                }
                for (auto& v : vertices) {
                    if (glm::length(v.normal) > 1e-6f) {
                        v.normal = glm::normalize(v.normal);
                    }
                    else {
                        v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
                    }
                }
            }

            uploadMeshToGPU(meshObj->name, blockIndex, objectGroupBlockIndex, objectGroupName,
                            vertices, indices, currentTransform,
                            texturePath, embeddedPixelDataIndex,
                            glowTexturePath, glowEmbeddedPixelDataIndex,
                            isHidden, isHiddenByFlag, isHiddenByMissingProperty,
                            alphaProperty.get(), zbufferProperty.get(), materialProperty.get(),
                            hasVertColors, outScene);
        }
    }
    else if (auto dirLight = dynamic_cast<NiDirectionalLight*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiDirectionalLight";
        SceneLight light;
        light.type = SceneLightType::Directional;
        light.name = dirLight->name.empty() ? ("NiDirectionalLight_" + std::to_string(blockIndex)) : dirLight->name;
        light.blockIndex = blockIndex;
        light.switchState = dirLight->switchState;
        light.enabled = dirLight->switchState && !isHiddenByFlag;
        light.worldPosition = glm::vec3(currentTransform[3]);
        // Gamebryo NiDirectionalLight shines along its local +X axis
        glm::vec3 dir = glm::mat3(currentTransform) * glm::vec3(1.0f, 0.0f, 0.0f);
        float len = glm::length(dir);
        light.worldDirection = (len > 1e-6f) ? (dir / len) : glm::vec3(0.0f, 0.0f, -1.0f);
        light.dimmer = dirLight->dimmer;
        light.ambientColor = glm::vec3(dirLight->ambientColor.r, dirLight->ambientColor.g, dirLight->ambientColor.b);
        light.diffuseColor = glm::vec3(dirLight->diffuseColor.r, dirLight->diffuseColor.g, dirLight->diffuseColor.b);
        light.specularColor = glm::vec3(dirLight->specularColor.r, dirLight->specularColor.g, dirLight->specularColor.b);
        light.affectedNodes = dirLight->affectedNodes;
        outScene.lights.push_back(std::move(light));
    }
    else if (auto ptLight = dynamic_cast<NiPointLight*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiPointLight";
        SceneLight light;
        light.type = SceneLightType::Point;
        light.name = ptLight->name.empty() ? ("NiPointLight_" + std::to_string(blockIndex)) : ptLight->name;
        light.blockIndex = blockIndex;
        light.switchState = ptLight->switchState;
        light.enabled = ptLight->switchState && !isHiddenByFlag;
        light.worldPosition = glm::vec3(currentTransform[3]);
        light.dimmer = ptLight->dimmer;
        light.ambientColor = glm::vec3(ptLight->ambientColor.r, ptLight->ambientColor.g, ptLight->ambientColor.b);
        light.diffuseColor = glm::vec3(ptLight->diffuseColor.r, ptLight->diffuseColor.g, ptLight->diffuseColor.b);
        light.specularColor = glm::vec3(ptLight->specularColor.r, ptLight->specularColor.g, ptLight->specularColor.b);
        light.constantAttenuation = ptLight->constantAttenuation;
        light.linearAttenuation = ptLight->linearAttenuation;
        light.quadraticAttenuation = ptLight->quadraticAttenuation;
        light.affectedNodes = ptLight->affectedNodes;
        outScene.lights.push_back(std::move(light));
    }
    else if (auto ambLight = dynamic_cast<NiAmbientLight*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiAmbientLight";
        SceneLight light;
        light.type = SceneLightType::Ambient;
        light.name = ambLight->name.empty() ? ("NiAmbientLight_" + std::to_string(blockIndex)) : ambLight->name;
        light.blockIndex = blockIndex;
        light.switchState = ambLight->switchState;
        light.enabled = ambLight->switchState && !isHiddenByFlag;
        light.worldPosition = glm::vec3(currentTransform[3]);
        light.dimmer = ambLight->dimmer;
        light.ambientColor = glm::vec3(ambLight->ambientColor.r, ambLight->ambientColor.g, ambLight->ambientColor.b);
        light.diffuseColor = glm::vec3(ambLight->diffuseColor.r, ambLight->diffuseColor.g, ambLight->diffuseColor.b);
        light.specularColor = glm::vec3(ambLight->specularColor.r, ambLight->specularColor.g, ambLight->specularColor.b);
        light.affectedNodes = ambLight->affectedNodes;
        outScene.lights.push_back(std::move(light));
    }
    else if (dynamic_cast<NiTextureEffect*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiTextureEffect";
    }
    else {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiAvObject";
    }

    if (parentNodeInfo) {
        parentNodeInfo->children.push_back(nodeInfo);
    }
    else {
        outScene.rootNodes.push_back(nodeInfo);
    }
}

SceneData MeshExtractor::extractScene(NiFile& file) {
    SceneData scene;

    // 1. Populate allBlocks list for UI inspection
    scene.allBlocks.reserve(file.header.numBlocks);
    for (uint32_t i = 0; i < file.header.numBlocks; ++i) {
        NifBlockEntry entry;
        entry.index = static_cast<int>(i);

        if (i < file.header.blockTypeIndex.size() && file.header.blockTypeIndex[i] < file.header.blockTypes.size()) {
            std::string rawType = file.header.blockTypes[file.header.blockTypeIndex[i]];
            for (char c : rawType) {
                if (c == '\0' || !isprint((unsigned char)c)) break;
                entry.typeName += c;
            }
        }
        if (i < file.blockOffsets.size()) {
            entry.fileOffset = static_cast<uint64_t>(file.blockOffsets[i]);
        }
        if (i < file.header.blockSize.size()) {
            entry.sizeBytes = file.header.blockSize[i];
        }
        else if (i < file.blockActualSizes.size()) {
            entry.sizeBytes = static_cast<uint32_t>(file.blockActualSizes[i]);
        }

        if (i < file.blocks.size() && file.blocks[i]) {
            entry.isImplemented = true;
            const auto& block = file.blocks[i];
            if (auto objNet = dynamic_pointer_cast<NiObjectNet>(block)) {
                entry.name = objNet->name;
            }

            if (auto cubeMap = dynamic_pointer_cast<NiSourceCubeMap>(block)) {
                entry.details = "cubemap, file: \"" + cubeMap->filePath + "\"" +
                    (cubeMap->useExternal ? " (ext)" : " (int)") +
                    (cubeMap->unknownLink >= 0 ? (", pixelData -> Block " + std::to_string(cubeMap->unknownLink)) : "");
            }
            else if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(block)) {
                entry.details = "file: \"" + srcTex->filePath + "\"" + (srcTex->useExternal ? " (ext)" : " (int)");
            }
            else if (auto texProp = dynamic_pointer_cast<NiTexturingProperty>(block)) {
                if (texProp->hasBaseTexture && texProp->baseTexture) {
                    entry.details = "baseTex -> Block " + std::to_string(texProp->baseTexture->source.value);
                }
                else {
                    entry.details = "no base texture";
                }
            }
            else if (auto tri = dynamic_pointer_cast<NiTriShape>(block)) {
                entry.details = "triData -> Block " + std::to_string(tri->data.value);
            }
            else if (auto triData = dynamic_pointer_cast<NiTriShapeData>(block)) {
                entry.details = std::to_string(triData->numVertices) + " verts, " + std::to_string(triData->numTriangles) + " tris";
            }
            else if (auto mesh = dynamic_pointer_cast<NiMesh>(block)) {
                entry.details = std::to_string(mesh->numSubmeshes) + " submeshes, " + std::to_string(mesh->dataStreams.size()) + " streams";
            }
            else if (auto node = dynamic_pointer_cast<NiNode>(block)) {
                entry.details = std::to_string(node->children.size()) + " children";
            }
            else if (auto stream = dynamic_pointer_cast<NiDataStream>(block)) {
                entry.details = std::to_string(stream->numBytes) + " bytes, " + std::to_string(stream->semanticData.size()) + " semantics";
            }
            else if (auto mat = dynamic_pointer_cast<NiMaterialProperty>(block)) {
                entry.details = "alpha: " + std::to_string(mat->alpha);
            }
            else if (auto ap = dynamic_pointer_cast<NiAlphaProperty>(block)) {
                entry.details = "blend: " + std::string(ap->alphaBlend() ? "yes" : "no") +
                    ", test: " + std::string(ap->alphaTest() ? "yes" : "no");
            }
            else if (auto zb = dynamic_pointer_cast<NiZBufferProperty>(block)) {
                uint16_t zf = static_cast<uint16_t>(zb->GetFlags());
                entry.details = "test: " + std::string((zf & 1) ? "yes" : "no") +
                    ", write: " + std::string((zf & 2) ? "yes" : "no");
            }
            else if (auto strExtra = dynamic_pointer_cast<NiStringExtraData>(block)) {
                entry.details = "str: \"" + strExtra->stringData + "\"";
            }
            else if (auto colExtra = dynamic_pointer_cast<NiColorExtraData>(block)) {
                char buf[96];
                snprintf(buf, sizeof(buf), "rgba: (%.2f, %.2f, %.2f, %.2f)",
                         colExtra->data.r, colExtra->data.g, colExtra->data.b, colExtra->data.a);
                entry.details = buf;
            }
            else if (auto texEff = dynamic_pointer_cast<NiTextureEffect>(block)) {
                const char* effName = "UNKNOWN";
                switch (texEff->textureType) {
                    case TextureEffectType::PROJECTED_LIGHT:  effName = "PROJECTED_LIGHT"; break;
                    case TextureEffectType::PROJECTED_SHADOW: effName = "PROJECTED_SHADOW"; break;
                    case TextureEffectType::ENVIRONMENT_MAP:  effName = "ENVIRONMENT_MAP"; break;
                    case TextureEffectType::FOG_MAP:          effName = "FOG_MAP"; break;
                }
                const char* cgName = "UNKNOWN";
                switch (texEff->coordGenType) {
                    case CoordGenType::CG_WORLD_PARALLEL:    cgName = "WORLD_PARALLEL"; break;
                    case CoordGenType::CG_WORLD_PERSPECTIVE: cgName = "WORLD_PERSPECTIVE"; break;
                    case CoordGenType::CG_SPHERE_MAP:        cgName = "SPHERE_MAP"; break;
                    case CoordGenType::CG_SPECULAR_CUBE_MAP: cgName = "SPECULAR_CUBE"; break;
                    case CoordGenType::CG_DIFFUSE_CUBE_MAP:  cgName = "DIFFUSE_CUBE"; break;
                }
                char buf[160];
                snprintf(buf, sizeof(buf), "%s, %s, %s, tex -> Block %d",
                         texEff->switchState ? "ON" : "OFF", effName, cgName, texEff->sourceTexture.value);
                entry.details = buf;
            }
            else if (auto ambLight = dynamic_pointer_cast<NiAmbientLight>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "%s, dimmer: %.2f, amb: (%.2f, %.2f, %.2f)",
                         ambLight->switchState ? "ON" : "OFF",
                         ambLight->dimmer,
                         ambLight->ambientColor.r, ambLight->ambientColor.g, ambLight->ambientColor.b);
                entry.details = buf;
            }
            else if (auto ptLight = dynamic_pointer_cast<NiPointLight>(block)) {
                char buf[160];
                snprintf(buf, sizeof(buf), "%s, dimmer: %.2f, diff: (%.2f, %.2f, %.2f), atten: (%.2f, %.4f, %.5f)",
                         ptLight->switchState ? "ON" : "OFF",
                         ptLight->dimmer,
                         ptLight->diffuseColor.r, ptLight->diffuseColor.g, ptLight->diffuseColor.b,
                         ptLight->constantAttenuation, ptLight->linearAttenuation, ptLight->quadraticAttenuation);
                entry.details = buf;
            }
            else if (auto dirLight = dynamic_pointer_cast<NiDirectionalLight>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "%s, dimmer: %.2f, diff: (%.2f, %.2f, %.2f)",
                         dirLight->switchState ? "ON" : "OFF",
                         dirLight->dimmer,
                         dirLight->diffuseColor.r, dirLight->diffuseColor.g, dirLight->diffuseColor.b);
                entry.details = buf;
            }
            else if (auto pTex = dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(block)) {
                const char* fmtName = "OTHER";
                switch (pTex->pixelFormat) {
                    case PixelFormat::PX_FMT_RGB:  fmtName = "RGB"; break;
                    case PixelFormat::PX_FMT_RGBA: fmtName = "RGBA"; break;
                    case PixelFormat::PX_FMT_DXT1: fmtName = "DXT1"; break;
                    case PixelFormat::PX_FMT_DXT3: fmtName = "DXT3"; break;
                    case PixelFormat::PX_FMT_DXT5: fmtName = "DXT5"; break;
                    default: break;
                }
                uint32_t w = pTex->mipMaps.empty() ? 0 : pTex->mipMaps[0].width;
                uint32_t h = pTex->mipMaps.empty() ? 0 : pTex->mipMaps[0].height;
                char buf[128];
                snprintf(buf, sizeof(buf), "%ux%u, %s, %u mips, %u face%s",
                         w, h, fmtName, pTex->numMipMaps, pTex->numFaces, pTex->numFaces == 1 ? "" : "s");
                entry.details = buf;
            }
        }
        else {
            entry.details = "(unparsed block, " + std::to_string(entry.sizeBytes) + " bytes)";
        }

        scene.allBlocks.push_back(std::move(entry));
    }

    // 2. Identify which objects are children of nodes to determine true root objects
    std::unordered_set<const NiAvObject*> childObjects;
    for (const auto& block : file.blocks) {
        if (auto node = dynamic_cast<NiNode*>(block.get())) {
            for (const auto& childRef : node->children) {
                if (auto child = childRef.getReference(file)) {
                    childObjects.insert(child);
                }
            }
        }
    }

    std::unordered_set<const NiAvObject*> visitedObjects;

    // 3. Traverse all root NiAvObjects (objects that are not referenced as children of any NiNode)
    for (size_t i = 0; i < file.blocks.size(); ++i) {
        if (auto avObj = dynamic_cast<NiAvObject*>(file.blocks[i].get())) {
            if (childObjects.find(avObj) == childObjects.end()) {
                traverseNode(file, avObj, static_cast<int>(i), glm::mat4(1.0f), scene, nullptr, visitedObjects);
            }
        }
    }

    // 4. Fallback: Traverse any remaining unvisited NiAvObject blocks
    for (size_t i = 0; i < file.blocks.size(); ++i) {
        if (auto avObj = dynamic_cast<NiAvObject*>(file.blocks[i].get())) {
            if (visitedObjects.find(avObj) == visitedObjects.end()) {
                traverseNode(file, avObj, static_cast<int>(i), glm::mat4(1.0f), scene, nullptr, visitedObjects);
            }
        }
    }

    // 5. If file has no 3D geometry but contains NiPixelData (i.e. it's a standalone texture NIF),
    // create a preview quad so the texture can be viewed directly.
    if (scene.meshes.empty()) {
        int embeddedPixelDataIndex = -1;
        for (size_t i = 0; i < file.blocks.size(); ++i) {
            if (dynamic_cast<NiPixelData*>(file.blocks[i].get()) ||
                dynamic_cast<NiPersistentSrcTextureRendererData*>(file.blocks[i].get())) {
                embeddedPixelDataIndex = static_cast<int>(i);
                break;
            }
        }

        if (embeddedPixelDataIndex >= 0) {
            std::vector<Vertex> vertices = {
                { glm::vec3(-50.0f, -50.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(0.0f, 1.0f), glm::vec4(1.0f) },
                { glm::vec3( 50.0f, -50.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(1.0f, 1.0f), glm::vec4(1.0f) },
                { glm::vec3( 50.0f,  50.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(1.0f, 0.0f), glm::vec4(1.0f) },
                { glm::vec3(-50.0f,  50.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(0.0f, 0.0f), glm::vec4(1.0f) }
            };
            std::vector<uint32_t> indices = { 0, 1, 2, 0, 2, 3 };

            uploadMeshToGPU("Texture_Preview", embeddedPixelDataIndex, embeddedPixelDataIndex, "Texture_Preview",
                            vertices, indices, glm::mat4(1.0f),
                            "", embeddedPixelDataIndex,
                            "", -1,
                            false, false, false,
                            nullptr, nullptr, nullptr, false, scene);

            scene.minBound = glm::vec3(-50.0f, -50.0f, -1.0f);
            scene.maxBound = glm::vec3( 50.0f,  50.0f,  1.0f);
            scene.visibleMinBound = scene.minBound;
            scene.visibleMaxBound = scene.maxBound;
        }
    }

    // Fallback bounding boxes if no geometry found
    if (scene.visibleMinBound.x > scene.visibleMaxBound.x) {
        scene.visibleMinBound = scene.minBound;
        scene.visibleMaxBound = scene.maxBound;
    }
    if (scene.minBound.x > scene.maxBound.x) {
        scene.minBound = glm::vec3(-10.0f);
        scene.maxBound = glm::vec3(10.0f);
        scene.visibleMinBound = scene.minBound;
        scene.visibleMaxBound = scene.maxBound;
    }

    static uint64_t nextSceneVersion = 1;
    scene.version = nextSceneVersion++;

    return scene;
}
