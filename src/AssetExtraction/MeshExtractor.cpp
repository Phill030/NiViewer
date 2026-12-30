#include "MeshExtractor.hpp"
#include "Core/NiFile.hpp"
#include "Blocks/NiNode.hpp"
#include "Blocks/NiBillboardNode.hpp"
#include "Blocks/NiLight.hpp"
#include "Blocks/NiAmbientLight.hpp"
#include "Blocks/NiDirectionalLight.hpp"
#include "Blocks/NiPointLight.hpp"
#include "Blocks/NiSpotLight.hpp"
#include "Blocks/NiCamera.hpp"
#include "Blocks/NiTextureEffect.hpp"
#include "Blocks/NiTriShape.hpp"
#include "Blocks/NiTriStrips.hpp"
#include "Blocks/NiMesh.hpp"
#include "Blocks/Animation/Particles/NiPSParticleSystem.hpp"
#include "Blocks/Animation/Particles/NiPSMeshParticleSystem.hpp"
#include "Blocks/Animation/Particles/NiPSBoxEmitter.hpp"
#include "Blocks/Animation/Particles/NiPSCylinderEmitter.hpp"
#include "Blocks/Animation/Particles/NiPSSphereEmitter.hpp"
#include "Blocks/Animation/Particles/NiPSSimulator.hpp"
#include "Blocks/Animation/Particles/NiPSSimulatorForcesStep.hpp"
#include "Blocks/Animation/Particles/NiPSGravityForce.hpp"
#include "Blocks/Animation/Particles/NiPSEmitterRadiusCtlr.hpp"
#include "Blocks/Animation/Particles/NiPSEmitterSpeedCtlr.hpp"
#include "Blocks/Animation/Particles/NiPSEmitterLifeSpanCtlr.hpp"
#include "Blocks/Animation/NiSkinningMeshModifier.hpp"
#include "Blocks/Animation/NiFloatExtraDataController.hpp"
#include "Blocks/Animation/NiTransformController.hpp"
#include "Blocks/Animation/NiTextureTransformController.hpp"
#include "Blocks/Animation/NiMorphWeightsController.hpp"
#include "Blocks/Animation/NiMaterialColorController.hpp"
#include "Blocks/Animation/NiFlipController.hpp"
#include "Blocks/Animation/NiAlphaController.hpp"
#include "Blocks/Animation/NiLightDimmerController.hpp"
#include "Blocks/Animation/NiVisController.hpp"
#include "Blocks/Animation/NiPoint3Interpolator.hpp"
#include "Blocks/Animation/NiLookAtInterpolator.hpp"
#include "Blocks/Animation/Particles/NiPSResetOnLoopCtlr.hpp"
#include "Blocks/Animation/NiColorData.hpp"
#include "Blocks/Animation/NiMultiTargetTransformController.hpp"
#include "Blocks/Animation/Particles/NiParticleSystem.hpp"
#include "Blocks/Animation/Particles/NiMeshParticleSystem.hpp"
#include "Blocks/Animation/Particles/NiPSysData.hpp"
#include "Blocks/Animation/Particles/NiMeshPSysData.hpp"
#include "Blocks/Animation/Particles/NiPSysEmitter.hpp"
#include "Blocks/Animation/Particles/NiPSysMeshEmitter.hpp"
#include "Blocks/Animation/Particles/NiPSysBoxEmitter.hpp"
#include "Blocks/Animation/Particles/NiPSysGravityModifier.hpp"
#include "Blocks/Animation/Particles/NiPSysColorModifier.hpp"
#include "Blocks/Animation/Particles/NiPSysSpawnModifier.hpp"
#include "Blocks/Animation/Particles/NiPSysGrowFadeModifier.hpp"
#include "Blocks/Animation/Particles/NiPSysMeshUpdateModifier.hpp"
#include "Blocks/Animation/NiTransformInterpolator.hpp"
#include "Blocks/Animation/NiPathInterpolator.hpp"
#include "Blocks/Animation/NiFloatInterpolator.hpp"
#include "Blocks/Animation/NiBoolInterpolator.hpp"
#include "Blocks/Data/NiBoolData.hpp"
#include "Blocks/Data/NiTransformData.hpp"
#include "Blocks/Data/NiFloatData.hpp"
#include "Blocks/Data/NiPosData.hpp"
#include "Blocks/NiSourceTexture.hpp"
#include "Blocks/NiSourceCubeMap.hpp"
#include "Blocks/Property/NiTexturingProperty.hpp"
#include "Blocks/Property/NiMaterialProperty.hpp"
#include "Blocks/Property/NiAlphaProperty.hpp"
#include "Blocks/Property/NiZBufferProperty.hpp"
#include "Blocks/Property/NiSpecularProperty.hpp"
#include "Blocks/NiDataStream.hpp"
#include "Blocks/Data/NiStringExtraData.hpp"
#include "Blocks/Data/NiTextKeyExtraData.hpp"
#include "Blocks/Data/NiColorExtraData.hpp"
#include "Blocks/Data/NiTriShapeData.hpp"
#include "Blocks/Data/NiTriStripsData.hpp"
#include "Blocks/DataStreamData/DataStreamPosition.hpp"
#include "Blocks/DataStreamData/DataStreamMorphPosition.hpp"
#include "Blocks/DataStreamData/DataStreamNormal.hpp"
#include "Blocks/DataStreamData/DataStreamTexCoord.hpp"
#include "Blocks/DataStreamData/DataStreamBlendIndices.hpp"
#include "Blocks/DataStreamData/DataStreamBlendWeight.hpp"
#include "Blocks/DataStreamData/DataStreamBonePalette.hpp"
#include "Blocks/DataStreamData/DataStreamColor.hpp"
#include "Blocks/DataStreamData/DataStreamIndex.hpp"
#include "Blocks/Data/NiPixelData.hpp"
#include "Blocks/Data/NiPersistentSrcTextureRendererData.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <unordered_map>
#include <unordered_set>
#include <iostream>
#include <cmath>
#include <cstring>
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
                                    SceneData& outScene,
                                    int texturingPropBlockIndex,
                                    int transformNodeIdx,
                                    int materialPropBlockIndex,
                                    bool isBillboard,
                                    uint8_t billboardMode) {
    if (vertices.empty() || indices.empty()) return;

    RenderableMesh mesh;
    mesh.name = name.empty() ? "Mesh_" + std::to_string(outScene.meshes.size()) : name;
    mesh.blockIndex = blockIndex;
    mesh.transformNodeIdx = transformNodeIdx;
    mesh.texturingPropBlockIndex = texturingPropBlockIndex;
    mesh.materialPropBlockIndex = materialPropBlockIndex;
    mesh.isBillboard = isBillboard;
    mesh.billboardMode = billboardMode;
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
    {
        static const glm::mat4 kBaseZtoY = glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        static const glm::mat3 kBaseNormZtoY = glm::mat3(kBaseZtoY);
        glm::mat4 zToYModel = kBaseZtoY * worldTransform;
        glm::mat3 zToYNorm = kBaseNormZtoY * mesh.normalMatrix;
        std::memcpy(mesh.modelMatCols, glm::value_ptr(worldTransform), sizeof(float) * 16);
        std::memcpy(mesh.modelMatZtoYCols, glm::value_ptr(zToYModel), sizeof(float) * 16);
        std::memcpy(mesh.normalMatCols, glm::value_ptr(mesh.normalMatrix), sizeof(float) * 9);
        std::memcpy(mesh.normalMatZtoYCols, glm::value_ptr(zToYNorm), sizeof(float) * 9);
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

    // Individual VAOs/VBOs/EBOs are no longer allocated per mesh; a single shared scene VAO/VBO/EBO
    // is built once at the end of MeshExtractor::extractScene for minimal OpenGL driver overhead.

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
                                 std::shared_ptr<NiMaterialProperty> parentMaterialProperty,
                                 int parentTexturingPropBlockIndex,
                                 int parentTransformNodeIdx,
                                 int parentMaterialPropBlockIndex,
                                 bool parentIsBillboard,
                                 uint8_t parentBillboardMode) {
    if (!obj) return;
    if (!visitedObjects.insert(obj).second) {
        return;
    }

    glm::mat4 localTransform = getLocalTransform(*obj);
    glm::mat4 currentTransform = parentTransform * localTransform;

    // Record flat parent-before-child transform hierarchy node for runtime animation
    int myTransformNodeIdx = static_cast<int>(outScene.transformNodes.size());
    {
        SceneTransformNode tn;
        tn.blockIndex = blockIndex;
        tn.parentNodeIdx = parentTransformNodeIdx;
        tn.bindPos = glm::vec3(obj->translation.x, obj->translation.y, obj->translation.z);
        glm::mat3 rotMat(1.0f);
        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 3; ++row) {
                rotMat[col][row] = obj->rotation.m[col][row];
            }
        }
        tn.bindRot = glm::normalize(glm::quat_cast(rotMat));
        tn.bindScale = (obj->scale != 0.0f) ? obj->scale : 1.0f;
        tn.bindLocal = localTransform;
        std::memcpy(tn.bindLocalCols, glm::value_ptr(localTransform), sizeof(float) * 16);
        std::memcpy(tn.bindWorldCols, glm::value_ptr(currentTransform), sizeof(float) * 16);
        outScene.transformNodes.push_back(tn);
        if (blockIndex >= 0 && static_cast<size_t>(blockIndex) < outScene.blockToTransformNode.size()) {
            outScene.blockToTransformNode[blockIndex] = myTransformNodeIdx;
        }
        if (!obj->name.empty() && outScene.nodeNameToBlockIndex.find(obj->name) == outScene.nodeNameToBlockIndex.end()) {
            outScene.nodeNameToBlockIndex[obj->name] = blockIndex;
        }
    }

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
    int texturingPropBlockIndex = parentTexturingPropBlockIndex;
    int materialPropBlockIndex = parentMaterialPropBlockIndex;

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
                materialPropBlockIndex = static_cast<int>(propIdx);
            }
            if (auto texProp = dynamic_pointer_cast<NiTexturingProperty>(file.blocks[propIdx])) {
                hasTexturingOrShaderLighting = true;
                texturingPropBlockIndex = static_cast<int>(propIdx);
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
        bool isBillboard = parentIsBillboard;
        uint8_t billboardMode = parentBillboardMode;
        if (auto bbNode = dynamic_cast<NiBillboardNode*>(node)) {
            if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiBillboardNode";
            isBillboard = true;
            billboardMode = static_cast<uint8_t>(static_cast<uint16_t>(bbNode->billboardMode) & 0x7u);
        }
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
                             alphaProperty, zbufferProperty, materialProperty,
                             texturingPropBlockIndex, myTransformNodeIdx, materialPropBlockIndex,
                             isBillboard, billboardMode);
            }
        }
    }
    else if (auto triGeom = dynamic_cast<NiTriBasedGeom*>(obj)) {
        if (nodeInfo.typeName.empty()) {
            nodeInfo.typeName = dynamic_cast<NiTriStrips*>(obj) ? "NiTriStrips" : "NiTriShape";
        }
        bool isHiddenByMissingProperty = !hasTexturingOrShaderLighting;
        bool isHidden = isHiddenByFlag || isHiddenByMissingProperty;

        auto geomDataRef = triGeom->data.getReference(file);
        auto triShapeData = dynamic_cast<NiTriShapeData*>(geomDataRef);
        auto triStripsData = dynamic_cast<NiTriStripsData*>(geomDataRef);
        NiTriBasedGeomData* triData = triShapeData ? static_cast<NiTriBasedGeomData*>(triShapeData)
                                                   : static_cast<NiTriBasedGeomData*>(triStripsData);

        std::vector<uint32_t> indices;
        bool hasGeomIndices = false;
        if (triShapeData && triShapeData->hasTriangles) {
            indices.reserve(triShapeData->triangles.size() * 3);
            for (const auto& tri : triShapeData->triangles) {
                indices.push_back(tri.v1);
                indices.push_back(tri.v2);
                indices.push_back(tri.v3);
            }
            hasGeomIndices = !indices.empty();
        }
        else if (triStripsData && triStripsData->hasPoints) {
            indices.reserve(static_cast<size_t>(triStripsData->numTriangles) * 3);
            for (const auto& strip : triStripsData->points) {
                if (strip.size() < 3) continue;
                for (size_t i = 0; i + 2 < strip.size(); ++i) {
                    uint16_t a = strip[i];
                    uint16_t b = (i & 1) ? strip[i + 2] : strip[i + 1];
                    uint16_t c = (i & 1) ? strip[i + 1] : strip[i + 2];
                    if (a == b || b == c || a == c) continue;
                    indices.push_back(a);
                    indices.push_back(b);
                    indices.push_back(c);
                }
            }
            hasGeomIndices = !indices.empty();
        }

        if (triData && triData->hasVertices && hasGeomIndices) {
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
                for (size_t i = 0; i + 2 < indices.size(); i += 3) {
                    uint32_t i0 = indices[i];
                    uint32_t i1 = indices[i + 1];
                    uint32_t i2 = indices[i + 2];
                    if (i0 < vertices.size() && i1 < vertices.size() && i2 < vertices.size()) {
                        glm::vec3 edge1 = vertices[i1].position - vertices[i0].position;
                        glm::vec3 edge2 = vertices[i2].position - vertices[i0].position;
                        glm::vec3 faceNorm = glm::cross(edge1, edge2);
                        if (glm::length(faceNorm) > 1e-6f) {
                            faceNorm = glm::normalize(faceNorm);
                            vertices[i0].normal += faceNorm;
                            vertices[i1].normal += faceNorm;
                            vertices[i2].normal += faceNorm;
                        }
                    }
                }
                for (auto& v : vertices) {
                    if (glm::length(v.normal) > 1e-6f) {
                        v.normal = glm::normalize(v.normal);
                    }
                }
            }

            bool hasVertColors = triData->hasVertexColors && !triData->vertexColors.empty();
            uploadMeshToGPU(triGeom->name, blockIndex, objectGroupBlockIndex, objectGroupName,
                            vertices, indices, currentTransform,
                            texturePath, embeddedPixelDataIndex,
                            glowTexturePath, glowEmbeddedPixelDataIndex,
                            isHidden, isHiddenByFlag, isHiddenByMissingProperty,
                            alphaProperty.get(), zbufferProperty.get(), materialProperty.get(),
                            hasVertColors, outScene, texturingPropBlockIndex, myTransformNodeIdx, materialPropBlockIndex,
                            parentIsBillboard, parentBillboardMode);
            if (!outScene.meshes.empty() && texturingPropBlockIndex >= 0 && texturingPropBlockIndex < static_cast<int>(file.blocks.size())) {
                if (auto tp = dynamic_pointer_cast<NiTexturingProperty>(file.blocks[texturingPropBlockIndex])) {
                    if (tp->hasDetailTexture && tp->detailTexture) {
                        int dSrcIdx = tp->detailTexture->source.value;
                        if (dSrcIdx >= 0 && dSrcIdx < static_cast<int>(file.blocks.size()) && file.blocks[dSrcIdx]) {
                            if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(file.blocks[dSrcIdx])) {
                                auto& m = outScene.meshes.back();
                                m.detailTexturePath = srcTex->filePath;
                                if (srcTex->unknownLink >= 0 && srcTex->unknownLink < static_cast<int>(file.blocks.size())) {
                                    if (dynamic_pointer_cast<NiPixelData>(file.blocks[srcTex->unknownLink]) ||
                                        dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(file.blocks[srcTex->unknownLink])) {
                                        m.detailEmbeddedPixelDataIndex = srcTex->unknownLink;
                                    }
                                }
                                m.hasDetailTexture = (!m.detailTexturePath.empty() || m.detailEmbeddedPixelDataIndex >= 0);
                                if (tp->detailTexture->hasTextureTransform && tp->detailTexture->textureTransform) {
                                    m.detailUvTranslate = glm::vec2(tp->detailTexture->textureTransform->translation.u,
                                                                    tp->detailTexture->textureTransform->translation.v);
                                    m.detailUvScale = glm::vec2(tp->detailTexture->textureTransform->scale.u,
                                                                tp->detailTexture->textureTransform->scale.v);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    else if (dynamic_cast<NiPSMeshParticleSystem*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiPSMeshParticleSystem";
    }
    else if (auto psys = dynamic_cast<NiParticleSystem*>(obj)) {
        const bool isMeshPSys = dynamic_cast<NiMeshParticleSystem*>(obj) != nullptr;
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = isMeshPSys ? "NiMeshParticleSystem" : "NiParticleSystem";
        SceneParticleSystem sps;
        sps.name = psys->name.empty() ? ((isMeshPSys ? "NiMeshParticleSystem_" : "NiParticleSystem_") + std::to_string(blockIndex)) : psys->name;
        sps.blockIndex = blockIndex;
        sps.transformNodeIdx = myTransformNodeIdx;
        sps.worldPosition = glm::vec3(currentTransform[3]);
        sps.texturePath = texturePath;
        sps.embeddedPixelDataIndex = embeddedPixelDataIndex;
        sps.isAdditive = alphaProperty ? (alphaProperty->alphaBlend() && (alphaProperty->destBlend() == AlphaFunction::ONE || alphaProperty->srcBlend() == AlphaFunction::ONE)) : true;
        if (psys->data >= 0 && psys->data < static_cast<int>(file.blocks.size()) && file.blocks[psys->data]) {
            if (auto pd = dynamic_pointer_cast<NiPSysData>(file.blocks[psys->data])) {
                sps.maxParticles = pd->numVertices > 0 ? pd->numVertices : 32u;
                if (!pd->radii.empty() && std::isfinite(pd->radii[0]) && pd->radii[0] > 0.01f) {
                    sps.initialSize = pd->radii[0] * 2.0f;
                }
            }
        }
        for (int modIdx : psys->modifiers) {
            if (modIdx < 0 || modIdx >= static_cast<int>(file.blocks.size()) || !file.blocks[modIdx]) continue;
            if (auto em = dynamic_pointer_cast<NiPSysEmitter>(file.blocks[modIdx])) {
                if (std::isfinite(em->speed)) sps.speed = em->speed;
                if (std::isfinite(em->speedVariation)) sps.speedVar = em->speedVariation;
                if (std::isfinite(em->lifeSpan) && em->lifeSpan > 0.01f) sps.lifeSpan = em->lifeSpan;
                if (std::isfinite(em->lifeSpanVariation)) sps.lifeSpanVar = em->lifeSpanVariation;
                if (std::isfinite(em->initialRadius) && em->initialRadius > 0.01f) sps.initialSize = em->initialRadius * 2.0f;
                if (std::isfinite(em->radiusVariation)) sps.sizeVar = em->radiusVariation * 2.0f;
                sps.color = glm::vec4(em->initialColor.r, em->initialColor.g, em->initialColor.b, em->initialColor.a);
                if (auto bem = dynamic_pointer_cast<NiPSysBoxEmitter>(file.blocks[modIdx])) {
                    if (bem->width > 0.0f || bem->height > 0.0f || bem->depth > 0.0f) {
                        sps.boxSize = glm::vec3(bem->width, bem->height, bem->depth);
                    }
                }
            }
            else if (auto grav = dynamic_pointer_cast<NiPSysGravityModifier>(file.blocks[modIdx])) {
                if (grav->active) {
                    glm::vec3 gDir(grav->gravityAxis.x, grav->gravityAxis.y, grav->gravityAxis.z);
                    float gl = glm::length(gDir);
                    if (gl > 1e-5f) sps.gravityDir = gDir / gl;
                    sps.gravityStrength = std::isfinite(grav->strength) ? grav->strength : 0.0f;
                }
            }
        }
        if (!isHiddenByFlag) {
            outScene.particleSystems.push_back(std::move(sps));
        }
    }
    else if (auto ps = dynamic_cast<NiPSParticleSystem*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiPSParticleSystem";
        SceneParticleSystem sps;
        sps.name = ps->name.empty() ? ("ParticleSys_" + std::to_string(blockIndex)) : ps->name;
        sps.blockIndex = blockIndex;
        sps.transformNodeIdx = myTransformNodeIdx;
        sps.worldPosition = glm::vec3(currentTransform[3]);
        sps.maxParticles = std::min<uint32_t>(std::max<uint32_t>(ps->maxNumParticles, 8u), 128u);
        sps.texturePath = texturePath;
        sps.embeddedPixelDataIndex = embeddedPixelDataIndex;
        sps.isAdditive = alphaProperty ? (alphaProperty->alphaBlend() && (alphaProperty->destBlend() == AlphaFunction::ONE || alphaProperty->srcBlend() == AlphaFunction::ONE)) : true;

        // Read first attached emitter (NiPSEmitter / NiPSBoxEmitter)
        for (int32_t emIdx : ps->emitters) {
            if (emIdx >= 0 && emIdx < static_cast<int>(file.blocks.size()) && file.blocks[emIdx]) {
                if (auto em = dynamic_pointer_cast<NiPSEmitter>(file.blocks[emIdx])) {
                    sps.speed = std::isfinite(em->speed) ? em->speed : 30.0f;
                    sps.speedVar = std::isfinite(em->speedVar) ? em->speedVar : 0.0f;
                    sps.lifeSpan = (std::isfinite(em->lifeSpan) && em->lifeSpan > 0.05f) ? em->lifeSpan : 2.0f;
                    sps.lifeSpanVar = std::isfinite(em->lifeSpanVar) ? em->lifeSpanVar : 0.0f;
                    sps.initialSize = (std::isfinite(em->initialSize) && em->initialSize > 0.01f) ? em->initialSize : 10.0f;
                    sps.sizeVar = std::isfinite(em->sizeVar) ? em->sizeVar : 0.0f;
                    sps.color = glm::vec4(em->initialColorR / 255.0f, em->initialColorG / 255.0f,
                                          em->initialColorB / 255.0f, em->initialColorA / 255.0f);
                }
                if (auto bem = dynamic_pointer_cast<NiPSBoxEmitter>(file.blocks[emIdx])) {
                    sps.boxSize = glm::vec3(bem->boxSize.x, bem->boxSize.y, bem->boxSize.z);
                }
                else if (auto cem = dynamic_pointer_cast<NiPSCylinderEmitter>(file.blocks[emIdx])) {
                    float d = std::isfinite(cem->emitterRadius) ? (cem->emitterRadius * 2.0f) : 10.0f;
                    float h = std::isfinite(cem->emitterHeight) ? cem->emitterHeight : 10.0f;
                    sps.boxSize = glm::vec3(d, d, h);
                }
                else if (auto sem = dynamic_pointer_cast<NiPSSphereEmitter>(file.blocks[emIdx])) {
                    float d = std::isfinite(sem->emitterRadius) ? (sem->emitterRadius * 2.0f) : 10.0f;
                    sps.boxSize = glm::vec3(d, d, d);
                }
                break;
            }
        }

        // Read first gravity force from attached NiPSSimulator
        if (ps->simulator >= 0 && ps->simulator < static_cast<int>(file.blocks.size()) && file.blocks[ps->simulator]) {
            if (auto sim = dynamic_pointer_cast<NiPSSimulator>(file.blocks[ps->simulator])) {
                for (const auto& stepRef : sim->simulationSteps) {
                    int sIdx = stepRef.value;
                    if (sIdx < 0 || sIdx >= static_cast<int>(file.blocks.size()) || !file.blocks[sIdx]) continue;
                    if (auto fStep = dynamic_pointer_cast<NiPSSimulatorForcesStep>(file.blocks[sIdx])) {
                        for (int32_t fIdx : fStep->forces) {
                            if (fIdx < 0 || fIdx >= static_cast<int>(file.blocks.size()) || !file.blocks[fIdx]) continue;
                            if (auto grav = dynamic_pointer_cast<NiPSGravityForce>(file.blocks[fIdx])) {
                                if (grav->active) {
                                    glm::vec3 gDir(grav->gravityAxis.x, grav->gravityAxis.y, grav->gravityAxis.z);
                                    float gl = glm::length(gDir);
                                    if (gl > 1e-5f) sps.gravityDir = gDir / gl;
                                    sps.gravityStrength = std::isfinite(grav->strength) ? grav->strength : 0.0f;
                                }
                                break;
                            }
                        }
                    }
                }
            }
        }

        if (!isHiddenByFlag) {
            outScene.particleSystems.push_back(std::move(sps));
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
                            hasVertColors, outScene, texturingPropBlockIndex, myTransformNodeIdx, materialPropBlockIndex,
                            parentIsBillboard, parentBillboardMode);

            // Check for NiSkinningMeshModifier + BLENDWEIGHT/BLENDINDICES/BONE_PALETTE streams
            if (!outScene.meshes.empty() && !meshObj->modifiers.empty()) {
                std::shared_ptr<NiSkinningMeshModifier> skinMod;
                for (int modIdx : meshObj->modifiers) {
                    if (modIdx >= 0 && modIdx < static_cast<int>(file.blocks.size()) && file.blocks[modIdx]) {
                        if (auto sm = std::dynamic_pointer_cast<NiSkinningMeshModifier>(file.blocks[modIdx])) {
                            skinMod = sm;
                            break;
                        }
                    }
                }
                if (skinMod && skinMod->numBones > 0) {
                    std::vector<std::array<float, 4>> rawWeights;
                    std::vector<std::array<uint16_t, 4>> rawIndices;
                    std::vector<uint16_t> bonePalette;
                    const DataStreamRef* bpRef = nullptr;
                    const NiDataStream* bpStream = nullptr;
                    const DataStreamRef* biRef = nullptr;
                    const NiDataStream* biStream = nullptr;

                    for (const auto& dsRef : meshObj->dataStreams) {
                        auto ds = dsRef.stream.getReference(file);
                        if (!ds) continue;
                        for (const auto& s : ds->semanticData) {
                            if (auto bw = dynamic_cast<DataStreamBlendWeight*>(s.get())) {
                                rawWeights = bw->values;
                            }
                            else if (auto bi = dynamic_cast<DataStreamBlendIndices*>(s.get())) {
                                rawIndices = bi->values;
                                biRef = &dsRef;
                                biStream = ds;
                            }
                            else if (auto bp = dynamic_cast<DataStreamBonePalette*>(s.get())) {
                                bonePalette = bp->values;
                                bpRef = &dsRef;
                                bpStream = ds;
                            }
                        }
                    }

                    auto niXformToMat4 = [](const NiTransform& nt) -> glm::mat4 {
                        glm::mat4 T = glm::translate(glm::mat4(1.0f),
                            glm::vec3(nt.translation.x, nt.translation.y, nt.translation.z));
                        glm::mat4 R(1.0f);
                        for (int col = 0; col < 3; ++col) {
                            for (int row = 0; row < 3; ++row) {
                                R[col][row] = nt.rotation.m[col][row];
                            }
                        }
                        float s = (nt.scale != 0.0f) ? nt.scale : 1.0f;
                        return T * R * glm::scale(glm::mat4(1.0f), glm::vec3(s));
                    };

                    if (!rawWeights.empty() && !rawIndices.empty() &&
                        rawWeights.size() == vertices.size() && rawIndices.size() == vertices.size()) {
                        auto sd = std::make_shared<RenderableMesh::MeshSkinData>();
                        sd->skeletonRootBlockIndex = skinMod->skeletonRoot;
                        sd->rootToSkin = niXformToMat4(skinMod->skeletonTransform);
                        sd->boneBlockIndices.assign(skinMod->bones.begin(), skinMod->bones.end());
                        sd->boneNodeIndices.assign(skinMod->numBones, -1);
                        sd->invBindPoses.reserve(skinMod->numBones);
                        for (uint32_t b = 0; b < skinMod->numBones; ++b) {
                            sd->invBindPoses.push_back(niXformToMat4(skinMod->boneTransforms[b]));
                        }
                        sd->vertexBoneIndices.resize(vertices.size(), glm::uvec4(0));
                        sd->vertexBoneWeights.resize(vertices.size(), glm::vec4(0.0f));

                        // Helper to map a vertex's 4 palette indices using a submesh palette slice [palStart, palStart + palCount)
                        auto mapVertex = [&](size_t v, size_t palStart, size_t palCount) {
                            glm::uvec4 idx4(0);
                            glm::vec4 w4(rawWeights[v][0], rawWeights[v][1], rawWeights[v][2], rawWeights[v][3]);
                            float wSum = w4.x + w4.y + w4.z + w4.w;
                            if (wSum > 1e-6f) {
                                w4 /= wSum;
                            }
                            else {
                                w4 = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
                            }
                            for (int k = 0; k < 4; ++k) {
                                uint32_t pi = rawIndices[v][k];
                                uint32_t mapped = pi;
                                if (!bonePalette.empty()) {
                                    size_t pIdx = palStart + pi;
                                    if (palCount > 0 && pi >= palCount) pIdx = palStart;
                                    mapped = (pIdx < bonePalette.size()) ? bonePalette[pIdx] : 0u;
                                }
                                if (mapped >= skinMod->numBones) mapped = 0u;
                                idx4[k] = mapped;
                            }
                            sd->vertexBoneIndices[v] = idx4;
                            sd->vertexBoneWeights[v] = w4;
                        };

                        if (meshObj->numSubmeshes > 1 && bpRef && bpStream && !bpStream->regions.empty() &&
                            biRef && biStream && !biStream->regions.empty()) {
                            // Map each submesh's vertices through its own BONE_PALETTE region
                            for (size_t v = 0; v < vertices.size(); ++v) {
                                mapVertex(v, 0, bonePalette.size());
                            }
                            for (size_t sub = 0; sub < meshObj->numSubmeshes; ++sub) {
                                uint16_t rBi = (sub < biRef->submeshToRegionMap.size()) ? biRef->submeshToRegionMap[sub] : 0;
                                uint16_t rBp = (sub < bpRef->submeshToRegionMap.size()) ? bpRef->submeshToRegionMap[sub] : 0;
                                if (rBi >= biStream->regions.size() || rBp >= bpStream->regions.size()) continue;
                                const uint32_t vStart = biStream->regions[rBi].startIndex;
                                const uint32_t vCount = biStream->regions[rBi].numIndices;
                                const uint32_t pStart = bpStream->regions[rBp].startIndex;
                                const uint32_t pCount = bpStream->regions[rBp].numIndices;
                                for (uint32_t k = 0; k < vCount && (vStart + k) < vertices.size(); ++k) {
                                    mapVertex(vStart + k, pStart, pCount);
                                }
                            }
                        }
                        else {
                            for (size_t v = 0; v < vertices.size(); ++v) {
                                mapVertex(v, 0, bonePalette.size());
                            }
                        }
                        outScene.meshes.back().skin = std::move(sd);
                    }
                }
            }
            if (!outScene.meshes.empty() && texturingPropBlockIndex >= 0 && texturingPropBlockIndex < static_cast<int>(file.blocks.size())) {
                if (auto tp = dynamic_pointer_cast<NiTexturingProperty>(file.blocks[texturingPropBlockIndex])) {
                    if (tp->hasDetailTexture && tp->detailTexture) {
                        int dSrcIdx = tp->detailTexture->source.value;
                        if (dSrcIdx >= 0 && dSrcIdx < static_cast<int>(file.blocks.size()) && file.blocks[dSrcIdx]) {
                            if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(file.blocks[dSrcIdx])) {
                                auto& m = outScene.meshes.back();
                                m.detailTexturePath = srcTex->filePath;
                                if (srcTex->unknownLink >= 0 && srcTex->unknownLink < static_cast<int>(file.blocks.size())) {
                                    if (dynamic_pointer_cast<NiPixelData>(file.blocks[srcTex->unknownLink]) ||
                                        dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(file.blocks[srcTex->unknownLink])) {
                                        m.detailEmbeddedPixelDataIndex = srcTex->unknownLink;
                                    }
                                }
                                m.hasDetailTexture = (!m.detailTexturePath.empty() || m.detailEmbeddedPixelDataIndex >= 0);
                                if (tp->detailTexture->hasTextureTransform && tp->detailTexture->textureTransform) {
                                    m.detailUvTranslate = glm::vec2(tp->detailTexture->textureTransform->translation.u,
                                                                    tp->detailTexture->textureTransform->translation.v);
                                    m.detailUvScale = glm::vec2(tp->detailTexture->textureTransform->scale.u,
                                                                tp->detailTexture->textureTransform->scale.v);
                                }
                            }
                        }
                    }
                }
            }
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
    else if (auto spotLight = dynamic_cast<NiSpotLight*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiSpotLight";
        SceneLight light;
        light.type = SceneLightType::Spot;
        light.name = spotLight->name.empty() ? ("NiSpotLight_" + std::to_string(blockIndex)) : spotLight->name;
        light.blockIndex = blockIndex;
        light.switchState = spotLight->switchState;
        light.enabled = spotLight->switchState && !isHiddenByFlag;
        light.worldPosition = glm::vec3(currentTransform[3]);
        glm::vec3 fwd = glm::mat3(currentTransform) * glm::vec3(1.0f, 0.0f, 0.0f);
        float fwdLen = glm::length(fwd);
        light.worldDirection = (fwdLen > 1e-6f) ? (fwd / fwdLen) : glm::vec3(0.0f, 0.0f, -1.0f);
        light.dimmer = spotLight->dimmer;
        light.ambientColor = glm::vec3(spotLight->ambientColor.r, spotLight->ambientColor.g, spotLight->ambientColor.b);
        light.diffuseColor = glm::vec3(spotLight->diffuseColor.r, spotLight->diffuseColor.g, spotLight->diffuseColor.b);
        light.specularColor = glm::vec3(spotLight->specularColor.r, spotLight->specularColor.g, spotLight->specularColor.b);
        light.constantAttenuation = spotLight->constantAttenuation;
        light.linearAttenuation = spotLight->linearAttenuation;
        light.quadraticAttenuation = spotLight->quadraticAttenuation;
        light.outerSpotAngle = spotLight->outerSpotAngle;
        light.innerSpotAngle = spotLight->innerSpotAngle;
        light.spotExponent = spotLight->exponent;
        light.affectedNodes = spotLight->affectedNodes;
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
    else if (auto texEff = dynamic_cast<NiTextureEffect*>(obj)) {
        if (nodeInfo.typeName.empty()) nodeInfo.typeName = "NiTextureEffect";
        SceneTextureEffect eff;
        eff.blockIndex = blockIndex;
        eff.switchState = (texEff->switchState != 0) && !isHiddenByFlag;
        eff.textureType = static_cast<uint32_t>(texEff->textureType);
        eff.coordGenType = static_cast<uint32_t>(texEff->coordGenType);
        eff.affectedNodes = texEff->affectedNodes;
        int srcIdx = texEff->sourceTexture.value;
        if (srcIdx >= 0 && srcIdx < static_cast<int>(file.blocks.size()) && file.blocks[srcIdx]) {
            if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(file.blocks[srcIdx])) {
                eff.sourcePath = srcTex->filePath;
                if (dynamic_pointer_cast<NiSourceCubeMap>(file.blocks[srcIdx])) {
                    eff.isCubeMap = true;
                }
                if (srcTex->unknownLink >= 0 && srcTex->unknownLink < static_cast<int>(file.blocks.size())) {
                    if (dynamic_pointer_cast<NiPixelData>(file.blocks[srcTex->unknownLink]) ||
                        dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(file.blocks[srcTex->unknownLink])) {
                        eff.embeddedPixelDataIndex = srcTex->unknownLink;
                    }
                }
            }
        }
        outScene.textureEffects.push_back(std::move(eff));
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

SceneData MeshExtractor::extractScene(NiFile& file, bool uploadGpu) {
    SceneData scene;
    scene.blockToTransformNode.assign(file.blocks.size(), -1);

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
            else if (auto strips = dynamic_pointer_cast<NiTriStrips>(block)) {
                entry.details = "stripsData -> Block " + std::to_string(strips->data.value);
            }
            else if (auto stripsData = dynamic_pointer_cast<NiTriStripsData>(block)) {
                entry.details = std::to_string(stripsData->numVertices) + " verts, " +
                                std::to_string(stripsData->numTriangles) + " tris, " +
                                std::to_string(stripsData->numStrips) + (stripsData->numStrips == 1 ? " strip" : " strips");
            }
            else if (auto cem = dynamic_pointer_cast<NiPSCylinderEmitter>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "emitterObj -> Block %d, radius: %.2f, height: %.2f",
                         cem->emitterObject, cem->emitterRadius, cem->emitterHeight);
                entry.details = buf;
            }
            else if (auto sem = dynamic_pointer_cast<NiPSSphereEmitter>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "emitterObj -> Block %d, radius: %.2f",
                         sem->emitterObject, sem->emitterRadius);
                entry.details = buf;
            }
            else if (auto psys = dynamic_pointer_cast<NiParticleSystem>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "data -> Block %d, %u modifier%s",
                         psys->data, psys->numModifiers, psys->numModifiers == 1 ? "" : "s");
                entry.details = buf;
            }
            else if (auto mpd = dynamic_pointer_cast<NiMeshPSysData>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "%u particles (pool: %u, meshes -> Block %d)",
                         mpd->numVertices, mpd->defaultPoolSize, mpd->particleMeshes);
                entry.details = buf;
            }
            else if (auto pd = dynamic_pointer_cast<NiPSysData>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "%u particles (%u active)", pd->numVertices, pd->numActive);
                entry.details = buf;
            }
            else if (auto bem = dynamic_pointer_cast<NiPSysBoxEmitter>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "box (%.1f, %.1f, %.1f), speed %.1f, life %.2fs",
                         bem->width, bem->height, bem->depth, bem->speed, bem->lifeSpan);
                entry.details = buf;
            }
            else if (auto gf = dynamic_pointer_cast<NiPSysGrowFadeModifier>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "grow %.2fs (gen %u), fade %.2fs (gen %u)",
                         gf->growTime, gf->growGeneration, gf->fadeTime, gf->fadeGeneration);
                entry.details = buf;
            }
            else if (auto mu = dynamic_pointer_cast<NiPSysMeshUpdateModifier>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "%u mesh ref%s", mu->numMeshes, mu->numMeshes == 1 ? "" : "s");
                entry.details = buf;
            }
            else if (auto em = dynamic_pointer_cast<NiPSysMeshEmitter>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "speed: %.1f, life: %.2fs, %u mesh(es)",
                         em->speed, em->lifeSpan, em->numEmitterMeshes);
                entry.details = buf;
            }
            else if (auto grav = dynamic_pointer_cast<NiPSysGravityModifier>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "strength: %.1f, obj -> Block %d",
                         grav->strength, grav->gravityObject);
                entry.details = buf;
            }
            else if (auto cmod = dynamic_pointer_cast<NiPSysColorModifier>(block)) {
                entry.details = "colorData -> Block " + std::to_string(cmod->data);
            }
            else if (auto spm = dynamic_pointer_cast<NiPSysSpawnModifier>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "spawn %u-%u (life: %.2fs)",
                         spm->minNumToSpawn, spm->maxNumToSpawn, spm->lifeSpan);
                entry.details = buf;
            }
            else if (auto ps = dynamic_pointer_cast<NiPSParticleSystem>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "max particles: %u, emitters: %u, sim -> Block %d",
                         ps->maxNumParticles, ps->numEmitters, ps->simulator);
                entry.details = buf;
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
            else if (auto skinMod = dynamic_pointer_cast<NiSkinningMeshModifier>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "%u bone%s, root -> Block %d, flags: 0x%04X%s",
                         skinMod->numBones, skinMod->numBones == 1 ? "" : "s",
                         skinMod->skeletonRoot, skinMod->flags,
                         (skinMod->flags & NiSkinningMeshModifier::RECOMPUTE_BOUNDS) ? " (bounds)" : "");
                entry.details = buf;
            }
            else if (auto visCtrl = dynamic_pointer_cast<NiVisController>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "target -> Block %d, interp -> Block %d, [%.2f..%.2f]",
                         visCtrl->target, visCtrl->interpolator.value, visCtrl->startTime, visCtrl->stopTime);
                entry.details = buf;
            }
            else if (auto aCtrl = dynamic_pointer_cast<NiAlphaController>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "target -> Block %d, interp -> Block %d, [%.2f..%.2f]",
                         aCtrl->target, aCtrl->interpolator.value, aCtrl->startTime, aCtrl->stopTime);
                entry.details = buf;
            }
            else if (auto ldCtrl = dynamic_pointer_cast<NiLightDimmerController>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "target -> Block %d, interp -> Block %d, [%.2f..%.2f]",
                         ldCtrl->target, ldCtrl->interpolator.value, ldCtrl->startTime, ldCtrl->stopTime);
                entry.details = buf;
            }
            else if (auto rCtrl = dynamic_pointer_cast<NiPSEmitterRadiusCtlr>(block)) {
                char buf[160];
                snprintf(buf, sizeof(buf), "emitter: \"%s\", target -> Block %d, interp -> Block %d",
                         rCtrl->emitterName.c_str(), rCtrl->target, rCtrl->interpolator.value);
                entry.details = buf;
            }
            else if (auto sCtrl = dynamic_pointer_cast<NiPSEmitterSpeedCtlr>(block)) {
                char buf[160];
                snprintf(buf, sizeof(buf), "emitter: \"%s\", target -> Block %d, interp -> Block %d",
                         sCtrl->emitterName.c_str(), sCtrl->target, sCtrl->interpolator.value);
                entry.details = buf;
            }
            else if (auto lsCtrl = dynamic_pointer_cast<NiPSEmitterLifeSpanCtlr>(block)) {
                char buf[160];
                snprintf(buf, sizeof(buf), "emitter: \"%s\", target -> Block %d, interp -> Block %d",
                         lsCtrl->emitterName.c_str(), lsCtrl->target, lsCtrl->interpolator.value);
                entry.details = buf;
            }
            else if (auto fCtrl = dynamic_pointer_cast<NiFloatExtraDataController>(block)) {
                char buf[160];
                snprintf(buf, sizeof(buf), "extra: \"%s\", target -> Block %d, interp -> Block %d",
                         fCtrl->extraDataName.c_str(), fCtrl->target, fCtrl->interpolator.value);
                entry.details = buf;
            }
            else if (auto textKeys = dynamic_pointer_cast<NiTextKeyExtraData>(block)) {
                std::string summary = std::to_string(textKeys->numTextKeys) + " key";
                if (textKeys->numTextKeys != 1) summary += "s";
                if (!textKeys->textKeys.empty()) {
                    summary += ": ";
                    size_t shown = std::min<size_t>(textKeys->textKeys.size(), 4);
                    char buf[64];
                    for (size_t k = 0; k < shown; ++k) {
                        if (k > 0) summary += ", ";
                        snprintf(buf, sizeof(buf), "%.2f=\"", textKeys->textKeys[k].time);
                        summary += buf;
                        summary += textKeys->textKeys[k].value;
                        summary += "\"";
                    }
                    if (textKeys->textKeys.size() > shown) summary += ", ...";
                }
                entry.details = std::move(summary);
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
            else if (auto rol = dynamic_pointer_cast<NiPSResetOnLoopCtlr>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "target -> Block %d (%.2fs - %.2fs)",
                         rol->target, rol->startTime, rol->stopTime);
                entry.details = buf;
            }
            else if (auto cdata = dynamic_pointer_cast<NiColorData>(block)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "%u color key%s (interp=%u)",
                         cdata->numKeys, cdata->numKeys == 1 ? "" : "s", cdata->interpolation);
                entry.details = buf;
            }
            else if (auto cam = dynamic_pointer_cast<NiCamera>(block)) {
                char buf[160];
                snprintf(buf, sizeof(buf), "near: %.2f, far: %.2f, %s",
                         cam->frustumNear, cam->frustumFar,
                         cam->useOrthographicProjection ? "ortho" : "persp");
                entry.details = buf;
            }
            else if (auto lookAt = dynamic_pointer_cast<NiLookAtInterpolator>(block)) {
                char buf[160];
                snprintf(buf, sizeof(buf), "lookAt -> Block %d, trans -> %d, roll -> %d, scale -> %d",
                         lookAt->lookAt, lookAt->translateInterpolator,
                         lookAt->rollInterpolator, lookAt->scaleInterpolator);
                entry.details = buf;
            }
            else if (auto spotLight = dynamic_pointer_cast<NiSpotLight>(block)) {
                entry.details = "Spot Light (outer=" + std::to_string(spotLight->outerSpotAngle) + " rad, exp=" + std::to_string(spotLight->exponent) + ")";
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

    // 4b. Resolve NiPSysMeshEmitter target meshes to position/size NiParticleSystem emitters accurately
    for (auto& sps : scene.particleSystems) {
        if (sps.blockIndex < 0 || sps.blockIndex >= static_cast<int>(file.blocks.size())) continue;
        auto psys = dynamic_pointer_cast<NiParticleSystem>(file.blocks[sps.blockIndex]);
        if (!psys) continue;
        for (int modIdx : psys->modifiers) {
            if (modIdx < 0 || modIdx >= static_cast<int>(file.blocks.size()) || !file.blocks[modIdx]) continue;
            auto me = dynamic_pointer_cast<NiPSysMeshEmitter>(file.blocks[modIdx]);
            if (!me || me->emitterMeshes.empty()) continue;
            bool resolved = false;
            for (int32_t meshBlkIdx : me->emitterMeshes) {
                if (meshBlkIdx < 0 || meshBlkIdx >= static_cast<int>(file.blocks.size())) continue;
                for (const auto& m : scene.meshes) {
                    if (m.blockIndex == meshBlkIdx && m.hasValidBounds) {
                        sps.worldPosition = 0.5f * (m.worldMin + m.worldMax);
                        sps.boxSize = glm::max(m.worldMax - m.worldMin, glm::vec3(1.0f));
                        if (m.transformNodeIdx >= 0) sps.transformNodeIdx = m.transformNodeIdx;
                        resolved = true;
                        break;
                    }
                }
                if (resolved) break;
                if (meshBlkIdx < static_cast<int>(scene.blockToTransformNode.size())) {
                    int tnIdx = scene.blockToTransformNode[meshBlkIdx];
                    if (tnIdx >= 0 && tnIdx < static_cast<int>(scene.transformNodes.size())) {
                        const float* wc = scene.transformNodes[tnIdx].bindWorldCols;
                        sps.worldPosition = glm::vec3(wc[12], wc[13], wc[14]);
                        sps.transformNodeIdx = tnIdx;
                        resolved = true;
                        break;
                    }
                }
            }
            if (resolved) break;
        }
    }

    // 5. If file has no 3D geometry but contains NiPixelData (i.e. it's a standalone texture NIF),
    // create a preview quad so the texture can be viewed directly.
    if (scene.meshes.empty()) {
        int embeddedPixelDataIndex = -1;
        auto convertFloatKeys = [&](const KeyGroup<float>& kg, std::vector<FloatKeySample>& outKeys) {
            const size_t n = kg.keys.size();
            const uint32_t interp = static_cast<uint32_t>(kg.interpolation);
            outKeys.clear();
            outKeys.reserve(n);
            for (size_t k = 0; k < n; ++k) {
                const auto& src = kg.keys[k];
                FloatKeySample s;
                s.time = src.time;
                s.value = src.value;
                if (interp == 2u) {
                    s.forward = src.forward;
                    s.backward = src.backward;
                }
                else if (interp == 3u && n >= 2) {
                    const float t = src.tbc.t;
                    const float b = src.tbc.b;
                    const float c = src.tbc.c;
                    const float dPrev = (k > 0) ? (src.value - kg.keys[k - 1].value) : (kg.keys[k + 1].value - src.value);
                    const float dNext = (k + 1 < n) ? (kg.keys[k + 1].value - src.value) : (src.value - kg.keys[k - 1].value);
                    // outgoing (in-interval start) stored in backward, incoming (end) stored in forward to match float evaluator
                    s.backward = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f - c) * dPrev + (1.0f - b) * (1.0f + c) * dNext);
                    s.forward  = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f + c) * dPrev + (1.0f - b) * (1.0f - c) * dNext);
                }
                outKeys.push_back(s);
            }
        };

        auto convertVec3Keys = [&](const KeyGroup<Vector3>& kg, std::vector<Vec3KeySample>& outKeys) {
            const size_t n = kg.keys.size();
            const uint32_t interp = static_cast<uint32_t>(kg.interpolation);
            outKeys.clear();
            outKeys.reserve(n);
            for (size_t k = 0; k < n; ++k) {
                const auto& src = kg.keys[k];
                Vec3KeySample s;
                s.time = src.time;
                s.value = glm::vec3(src.value.x, src.value.y, src.value.z);
                if (interp == 2u) {
                    s.forward = glm::vec3(src.forward.x, src.forward.y, src.forward.z);
                    s.backward = glm::vec3(src.backward.x, src.backward.y, src.backward.z);
                }
                else if (interp == 3u && n >= 2) {
                    const float t = src.tbc.t;
                    const float b = src.tbc.b;
                    const float c = src.tbc.c;
                    const glm::vec3 vPrev = (k > 0) ? glm::vec3(kg.keys[k - 1].value.x, kg.keys[k - 1].value.y, kg.keys[k - 1].value.z) : s.value;
                    const glm::vec3 vNext = (k + 1 < n) ? glm::vec3(kg.keys[k + 1].value.x, kg.keys[k + 1].value.y, kg.keys[k + 1].value.z) : s.value;
                    const glm::vec3 dPrev = (k > 0) ? (s.value - vPrev) : (vNext - s.value);
                    const glm::vec3 dNext = (k + 1 < n) ? (vNext - s.value) : (s.value - vPrev);
                    s.backward = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f - c) * dPrev + (1.0f - b) * (1.0f + c) * dNext);
                    s.forward  = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f + c) * dPrev + (1.0f - b) * (1.0f - c) * dNext);
                }
                outKeys.push_back(s);
            }
        };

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

    // 6. Extract animation tracks (Text Keys, Controllers, Interpolators, Keyframes)
    {
        float minStart = 1e9f;
        float maxStop = -1e9f;
        auto updateTimeRange = [&](float s, float e) {
            if (std::isfinite(s) && s >= 0.0f && s < 1e6f) minStart = std::min(minStart, s);
            if (std::isfinite(e) && e >= 0.0f && e < 1e6f) maxStop = std::max(maxStop, e);
        };

        // Build reverse map from property block index -> owning NiAVObject name so unnamed property
        // controllers (e.g. UV Rotate / Alpha / Flipbook / Material Color) display the mesh/node name.
        std::unordered_map<int, std::string> propertyOwnerName;
        std::unordered_map<int, int> propertyOwnerCount;
        for (const auto& blk : file.blocks) {
            if (!blk) continue;
            auto avObj = std::dynamic_pointer_cast<NiAvObject>(blk);
            if (!avObj || avObj->name.empty()) continue;
            for (uint32_t propIdxRaw : avObj->properties) {
                int propIdx = static_cast<int>(propIdxRaw);
                if (propIdx < 0) continue;
                auto it = propertyOwnerName.find(propIdx);
                if (it == propertyOwnerName.end()) {
                    propertyOwnerName.emplace(propIdx, avObj->name);
                    propertyOwnerCount[propIdx] = 1;
                }
                else if (it->second != avObj->name) {
                    propertyOwnerCount[propIdx]++;
                }
            }
        }

        auto resolveTargetName = [&](int targetIdx) -> std::string {
            if (targetIdx >= 0 && targetIdx < static_cast<int>(file.blocks.size()) && file.blocks[targetIdx]) {
                if (auto objNet = dynamic_pointer_cast<NiObjectNet>(file.blocks[targetIdx])) {
                    if (!objNet->name.empty()) return objNet->name;
                }
                auto ownerIt = propertyOwnerName.find(targetIdx);
                if (ownerIt != propertyOwnerName.end()) {
                    int cnt = propertyOwnerCount[targetIdx];
                    if (cnt > 1) {
                        return ownerIt->second + " (+" + std::to_string(cnt - 1) + ")";
                    }
                    return ownerIt->second;
                }
            }
            return (targetIdx >= 0) ? ("Block #" + std::to_string(targetIdx)) : "";
        };

        SceneAnimationTrack groupedFloatExtra;
        groupedFloatExtra.kind = AnimTrackKind::FloatExtraData;
        groupedFloatExtra.blockIndex = -1;
        float floatMinS = 1e9f;
        float floatMaxE = -1e9f;
        size_t floatCtrlCount = 0;

        auto convertFloatKeys = [&](const KeyGroup<float>& kg, std::vector<FloatKeySample>& outKeys) {
            const size_t n = kg.keys.size();
            const uint32_t interp = static_cast<uint32_t>(kg.interpolation);
            outKeys.clear();
            outKeys.reserve(n);
            for (size_t k = 0; k < n; ++k) {
                const auto& src = kg.keys[k];
                FloatKeySample s;
                s.time = src.time;
                s.value = src.value;
                if (interp == 2u) {
                    s.forward = src.forward;
                    s.backward = src.backward;
                }
                else if (interp == 3u && n >= 2) {
                    const float t = src.tbc.t;
                    const float b = src.tbc.b;
                    const float c = src.tbc.c;
                    const float dPrev = (k > 0) ? (src.value - kg.keys[k - 1].value) : (kg.keys[k + 1].value - src.value);
                    const float dNext = (k + 1 < n) ? (kg.keys[k + 1].value - src.value) : (src.value - kg.keys[k - 1].value);
                    // outgoing (in-interval start) stored in backward, incoming (end) stored in forward to match float evaluator
                    s.backward = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f - c) * dPrev + (1.0f - b) * (1.0f + c) * dNext);
                    s.forward  = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f + c) * dPrev + (1.0f - b) * (1.0f - c) * dNext);
                }
                outKeys.push_back(s);
            }
        };

        auto convertVec3Keys = [&](const KeyGroup<Vector3>& kg, std::vector<Vec3KeySample>& outKeys) {
            const size_t n = kg.keys.size();
            const uint32_t interp = static_cast<uint32_t>(kg.interpolation);
            outKeys.clear();
            outKeys.reserve(n);
            for (size_t k = 0; k < n; ++k) {
                const auto& src = kg.keys[k];
                Vec3KeySample s;
                s.time = src.time;
                s.value = glm::vec3(src.value.x, src.value.y, src.value.z);
                if (interp == 2u) {
                    s.forward = glm::vec3(src.forward.x, src.forward.y, src.forward.z);
                    s.backward = glm::vec3(src.backward.x, src.backward.y, src.backward.z);
                }
                else if (interp == 3u && n >= 2) {
                    const float t = src.tbc.t;
                    const float b = src.tbc.b;
                    const float c = src.tbc.c;
                    const glm::vec3 vPrev = (k > 0) ? glm::vec3(kg.keys[k - 1].value.x, kg.keys[k - 1].value.y, kg.keys[k - 1].value.z) : s.value;
                    const glm::vec3 vNext = (k + 1 < n) ? glm::vec3(kg.keys[k + 1].value.x, kg.keys[k + 1].value.y, kg.keys[k + 1].value.z) : s.value;
                    const glm::vec3 dPrev = (k > 0) ? (s.value - vPrev) : (vNext - s.value);
                    const glm::vec3 dNext = (k + 1 < n) ? (vNext - s.value) : (s.value - vPrev);
                    s.backward = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f - c) * dPrev + (1.0f - b) * (1.0f + c) * dNext);
                    s.forward  = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f + c) * dPrev + (1.0f - b) * (1.0f - c) * dNext);
                }
                outKeys.push_back(s);
            }
        };

        for (size_t i = 0; i < file.blocks.size(); ++i) {
            const auto& blk = file.blocks[i];
            if (!blk) continue;

            if (auto tk = dynamic_pointer_cast<NiTextKeyExtraData>(blk)) {
                if (tk->textKeys.empty()) continue;
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::TextKeys;
                track.name = tk->name.empty() ? ("Text Keys #" + std::to_string(i)) : tk->name;
                track.blockIndex = static_cast<int>(i);
                track.startTime = 1e9f;
                track.stopTime = -1e9f;
                for (const auto& k : tk->textKeys) {
                    AnimKeyPoint kp;
                    kp.time = k.time;
                    kp.label = k.value;
                    track.keys.push_back(std::move(kp));
                    track.startTime = std::min(track.startTime, k.time);
                    track.stopTime = std::max(track.stopTime, k.time);
                    updateTimeRange(k.time, k.time);
                }
                if (track.startTime > track.stopTime) track.startTime = track.stopTime = 0.0f;
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto tc = dynamic_pointer_cast<NiTransformController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::Transform;
                track.targetName = resolveTargetName(tc->target);
                track.name = track.targetName.empty() ? ("Transform #" + std::to_string(i)) : track.targetName;
                track.blockIndex = static_cast<int>(i);
                track.targetBlockIndex = tc->target;
                track.flags = tc->flags;
                track.frequency = tc->frequency;
                track.phase = tc->phase;
                track.startTime = tc->startTime;
                track.stopTime = tc->stopTime;
                updateTimeRange(tc->startTime, tc->stopTime);

                if (tc->interpolator.value >= 0 && tc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto tInterp = dynamic_pointer_cast<NiTransformInterpolator>(file.blocks[tc->interpolator.value])) {
                        // Gamebryo uses -FLT_MAX (0xFF7FFFFF) as a per-channel sentinel for "unset / keep bind transform".
                        auto isValidPoseFloat = [](float v) {
                            return std::isfinite(v) && std::abs(v) < 1e30f;
                        };
                        const auto& pt = tInterp->transform.translation;
                        if (isValidPoseFloat(pt.x) && isValidPoseFloat(pt.y) && isValidPoseFloat(pt.z)) {
                            track.transformKeys.hasPosePos = true;
                            track.transformKeys.posePos = glm::vec3(pt.x, pt.y, pt.z);
                        }
                        const auto& pr = tInterp->transform.rotation;
                        if (isValidPoseFloat(pr.w) && isValidPoseFloat(pr.x) && isValidPoseFloat(pr.y) && isValidPoseFloat(pr.z)) {
                            glm::quat pq(pr.w, pr.x, pr.y, pr.z);
                            float len2 = glm::dot(pq, pq);
                            if (len2 > 1e-8f && std::isfinite(len2)) {
                                track.transformKeys.hasPoseRot = true;
                                track.transformKeys.poseRot = glm::normalize(pq);
                            }
                        }
                        const float ps = tInterp->transform.scale;
                        if (isValidPoseFloat(ps) && ps != 0.0f) {
                            track.transformKeys.hasPoseScale = true;
                            track.transformKeys.poseScale = ps;
                        }

                        if (tInterp->data.value >= 0 && tInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto tData = dynamic_pointer_cast<NiTransformData>(file.blocks[tInterp->data.value])) {
                                std::vector<float> keyTimes;
                                size_t approxKeys = (tData->quaternionKeys ? tData->quaternionKeys->size() : 0) +
                                                    tData->translations.keys.size() +
                                                    tData->scales.keys.size();
                                keyTimes.reserve(approxKeys);

                                if (tData->quaternionKeys && tData->rotationType) {
                                    track.transformKeys.rotInterp = static_cast<uint32_t>(*tData->rotationType);
                                    track.transformKeys.rotKeys.reserve(tData->quaternionKeys->size());
                                    for (const auto& rk : *tData->quaternionKeys) {
                                        glm::quat q(rk.value.w, rk.value.x, rk.value.y, rk.value.z);
                                        if (glm::dot(q, q) > 1e-8f) q = glm::normalize(q);
                                        else q = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                                        track.transformKeys.rotKeys.emplace_back(rk.time, q);
                                        keyTimes.push_back(rk.time);
                                        updateTimeRange(rk.time, rk.time);
                                    }
                                }
                                else if (tData->rotationType && static_cast<uint32_t>(*tData->rotationType) == 4u) {
                                    track.transformKeys.hasXyzRot = true;
                                    auto copyAxis = [&](const KeyGroup<float>& kg, uint32_t& outInterp, std::vector<FloatKeySample>& outKeys) {
                                        outInterp = static_cast<uint32_t>(kg.interpolation);
                                        convertFloatKeys(kg, outKeys);
                                        for (const auto& ak : outKeys) {
                                            keyTimes.push_back(ak.time);
                                            updateTimeRange(ak.time, ak.time);
                                        }
                                    };
                                    copyAxis(tData->xyzRotations[0], track.transformKeys.rotXInterp, track.transformKeys.rotXKeys);
                                    copyAxis(tData->xyzRotations[1], track.transformKeys.rotYInterp, track.transformKeys.rotYKeys);
                                    copyAxis(tData->xyzRotations[2], track.transformKeys.rotZInterp, track.transformKeys.rotZKeys);
                                }
                                track.transformKeys.posInterp = static_cast<uint32_t>(tData->translations.interpolation);
                                convertVec3Keys(tData->translations, track.transformKeys.posKeys);
                                for (const auto& pk : track.transformKeys.posKeys) {
                                    keyTimes.push_back(pk.time);
                                    updateTimeRange(pk.time, pk.time);
                                }
                                track.transformKeys.scaleInterp = static_cast<uint32_t>(tData->scales.interpolation);
                                convertFloatKeys(tData->scales, track.transformKeys.scaleKeys);
                                for (const auto& sk : track.transformKeys.scaleKeys) {
                                    keyTimes.push_back(sk.time);
                                    updateTimeRange(sk.time, sk.time);
                                }

                                if (!keyTimes.empty()) {
                                    std::sort(keyTimes.begin(), keyTimes.end());
                                    track.keys.reserve(keyTimes.size());
                                    float lastT = -1e30f;
                                    for (float kt : keyTimes) {
                                        if (kt - lastT > 1e-4f) {
                                            track.keys.push_back({ kt, 0.0f, 0.0f, 0.0f, false, {} });
                                            lastT = kt;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    else if (auto pInterp = dynamic_pointer_cast<NiPathInterpolator>(file.blocks[tc->interpolator.value])) {
                        track.kind = AnimTrackKind::Path;
                        track.pathFlags = static_cast<uint16_t>(pInterp->flags);
                        track.pathFollowAxis = pInterp->followAxis;
                        track.name = (track.targetName.empty() ? ("Path #" + std::to_string(i)) : track.targetName) + " (Path)";
                        if (pInterp->pathData.value >= 0 && pInterp->pathData.value < static_cast<int>(file.blocks.size())) {
                            if (auto pData = dynamic_pointer_cast<NiPosData>(file.blocks[pInterp->pathData.value])) {
                                track.pathInterp = static_cast<uint32_t>(pData->data.interpolation);
                                convertVec3Keys(pData->data, track.pathPosKeys);
                                for (const auto& pk : track.pathPosKeys) {
                                    updateTimeRange(pk.time, pk.time);
                                }
                            }
                        }
                        if (pInterp->percentData.value >= 0 && pInterp->percentData.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[pInterp->percentData.value])) {
                                track.percentInterp = static_cast<uint32_t>(fData->data.interpolation);
                                convertFloatKeys(fData->data, track.pathPercentKeys);
                                for (const auto& fk : track.pathPercentKeys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Path %" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto ttc = dynamic_pointer_cast<NiTextureTransformController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::TextureTransform;
                track.targetName = resolveTargetName(ttc->target);
                const char* opName = "UV";
                switch (ttc->operation) {
                    case TransformMember::TT_TRANSLATE_U: opName = "UV Trans U"; break;
                    case TransformMember::TT_TRANSLATE_V: opName = "UV Trans V"; break;
                    case TransformMember::TT_ROTATE:      opName = "UV Rotate"; break;
                    case TransformMember::TT_SCALE_U:     opName = "UV Scale U"; break;
                    case TransformMember::TT_SCALE_V:     opName = "UV Scale V"; break;
                }
                track.name = track.targetName.empty() ? opName : (track.targetName + " (" + opName + ")");
                track.blockIndex = static_cast<int>(i);
                track.targetBlockIndex = ttc->target;
                track.textureSlot = static_cast<int>(ttc->textureSlot);
                track.transformOp = static_cast<int>(ttc->operation);
                track.flags = ttc->flags;
                track.frequency = ttc->frequency;
                track.phase = ttc->phase;
                track.startTime = ttc->startTime;
                track.stopTime = ttc->stopTime;
                updateTimeRange(ttc->startTime, ttc->stopTime);

                if (ttc->interpolator.value >= 0 && ttc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[ttc->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, opName });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto mc = dynamic_pointer_cast<NiMaterialColorController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::MaterialColor;
                track.targetName = resolveTargetName(mc->target);
                track.targetBlockIndex = mc->target;
                track.materialColorTarget = mc->targetColor;
                const char* cName = (mc->targetColor == 3) ? "Emissive"
                    : (mc->targetColor == 2 ? "Specular" : (mc->targetColor == 1 ? "Diffuse" : "Ambient"));
                track.name = (track.targetName.empty() ? ("Mat #" + std::to_string(mc->target)) : track.targetName) +
                    " (" + cName + ")";
                track.blockIndex = static_cast<int>(i);
                track.flags = mc->flags;
                track.frequency = mc->frequency;
                track.phase = mc->phase;
                track.startTime = mc->startTime;
                track.stopTime = mc->stopTime;
                updateTimeRange(mc->startTime, mc->stopTime);

                if (mc->interpolator.value >= 0 && mc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto p3i = dynamic_pointer_cast<NiPoint3Interpolator>(file.blocks[mc->interpolator.value])) {
                        track.hasColorPose = true;
                        track.colorPose = glm::vec3(p3i->value.x, p3i->value.y, p3i->value.z);
                        if (p3i->data.value >= 0 && p3i->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto pData = dynamic_pointer_cast<NiPosData>(file.blocks[p3i->data.value])) {
                                track.colorInterp = static_cast<uint32_t>(pData->data.interpolation);
                                for (const auto& pk : pData->data.keys) {
                                    glm::vec3 col(pk.value.x, pk.value.y, pk.value.z);
                                    track.colorKeys.emplace_back(pk.time, col);
                                    float lum = col.r * 0.299f + col.g * 0.587f + col.b * 0.114f;
                                    track.keys.push_back({ pk.time, lum, 0.0f, 0.0f, true, cName });
                                    updateTimeRange(pk.time, pk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto fcFlip = dynamic_pointer_cast<NiFlipController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::Flipbook;
                track.targetName = resolveTargetName(fcFlip->target);
                track.targetBlockIndex = fcFlip->target;
                track.textureSlot = static_cast<int>(fcFlip->textureSlot);
                track.name = (track.targetName.empty() ? ("Tex #" + std::to_string(fcFlip->target)) : track.targetName) +
                    " (Flipbook " + std::to_string(fcFlip->sources.size()) + "f)";
                track.blockIndex = static_cast<int>(i);
                track.flags = fcFlip->flags;
                track.frequency = fcFlip->frequency;
                track.phase = fcFlip->phase;
                track.startTime = fcFlip->startTime;
                track.stopTime = fcFlip->stopTime;
                updateTimeRange(fcFlip->startTime, fcFlip->stopTime);

                for (const auto& srcRef : fcFlip->sources) {
                    std::string sPath;
                    int embIdx = -1;
                    if (srcRef.value >= 0 && srcRef.value < static_cast<int>(file.blocks.size())) {
                        if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(file.blocks[srcRef.value])) {
                            sPath = srcTex->filePath;
                            if (srcTex->unknownLink >= 0 && srcTex->unknownLink < static_cast<int>(file.blocks.size())) {
                                if (dynamic_pointer_cast<NiPixelData>(file.blocks[srcTex->unknownLink]) ||
                                    dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(file.blocks[srcTex->unknownLink])) {
                                    embIdx = srcTex->unknownLink;
                                }
                            }
                        }
                    }
                    track.flipSourcePaths.push_back(std::move(sPath));
                    track.flipEmbeddedIndices.push_back(embIdx);
                }

                if (fcFlip->interpolator.value >= 0 && fcFlip->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[fcFlip->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Frame" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto visCtrl = dynamic_pointer_cast<NiVisController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::Visibility;
                track.targetName = resolveTargetName(visCtrl->target);
                track.targetBlockIndex = visCtrl->target;
                track.name = (track.targetName.empty() ? ("Node #" + std::to_string(visCtrl->target)) : track.targetName) + " (Visibility)";
                track.blockIndex = static_cast<int>(i);
                track.flags = visCtrl->flags;
                track.frequency = visCtrl->frequency;
                track.phase = visCtrl->phase;
                track.startTime = visCtrl->startTime;
                track.stopTime = visCtrl->stopTime;
                track.interpolation = 5u; // CONST_KEY step curve
                updateTimeRange(visCtrl->startTime, visCtrl->stopTime);

                if (visCtrl->interpolator.value >= 0 && visCtrl->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto bInterp = dynamic_pointer_cast<NiBoolInterpolator>(file.blocks[visCtrl->interpolator.value])) {
                        if (bInterp->data.value >= 0 && bInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto bData = dynamic_pointer_cast<NiBoolData>(file.blocks[bInterp->data.value])) {
                                track.keys.reserve(bData->data.keys.size());
                                for (const auto& bk : bData->data.keys) {
                                    float v = (bk.value != 0) ? 1.0f : 0.0f;
                                    track.keys.push_back({ bk.time, v, 0.0f, 0.0f, true, bk.value ? "Visible" : "Hidden" });
                                    updateTimeRange(bk.time, bk.time);
                                }
                            }
                        }
                        if (track.keys.empty()) {
                            float v = (bInterp->value != 0) ? 1.0f : 0.0f;
                            track.keys.push_back({ visCtrl->startTime, v, 0.0f, 0.0f, true, bInterp->value ? "Visible" : "Hidden" });
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto aCtrl = dynamic_pointer_cast<NiAlphaController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::MaterialAlpha;
                track.targetName = resolveTargetName(aCtrl->target);
                track.targetBlockIndex = aCtrl->target;
                track.name = (track.targetName.empty() ? ("Material #" + std::to_string(aCtrl->target)) : track.targetName) + " (Alpha)";
                track.blockIndex = static_cast<int>(i);
                track.flags = aCtrl->flags;
                track.frequency = aCtrl->frequency;
                track.phase = aCtrl->phase;
                track.startTime = aCtrl->startTime;
                track.stopTime = aCtrl->stopTime;
                updateTimeRange(aCtrl->startTime, aCtrl->stopTime);

                if (aCtrl->interpolator.value >= 0 && aCtrl->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[aCtrl->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Alpha" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                        if (track.keys.empty() && std::isfinite(fInterp->value)) {
                            track.keys.push_back({ aCtrl->startTime, fInterp->value, 0.0f, 0.0f, true, "Alpha" });
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto ldCtrl = dynamic_pointer_cast<NiLightDimmerController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::LightDimmer;
                track.targetName = resolveTargetName(ldCtrl->target);
                track.targetBlockIndex = ldCtrl->target;
                track.name = (track.targetName.empty() ? ("Light #" + std::to_string(ldCtrl->target)) : track.targetName) + " (Dimmer)";
                track.blockIndex = static_cast<int>(i);
                track.flags = ldCtrl->flags;
                track.frequency = ldCtrl->frequency;
                track.phase = ldCtrl->phase;
                track.startTime = ldCtrl->startTime;
                track.stopTime = ldCtrl->stopTime;
                updateTimeRange(ldCtrl->startTime, ldCtrl->stopTime);

                if (ldCtrl->interpolator.value >= 0 && ldCtrl->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[ldCtrl->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Dimmer" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                        if (track.keys.empty() && std::isfinite(fInterp->value)) {
                            track.keys.push_back({ ldCtrl->startTime, fInterp->value, 0.0f, 0.0f, true, "Dimmer" });
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto mc = dynamic_pointer_cast<NiMorphWeightsController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::MorphWeights;
                track.targetName = resolveTargetName(mc->target);
                track.targetBlockIndex = mc->target;
                track.name = track.targetName.empty() ? ("Morph #" + std::to_string(i)) : (track.targetName + " (Morph)");
                track.blockIndex = static_cast<int>(i);
                track.flags = mc->flags;
                track.frequency = mc->frequency;
                track.phase = mc->phase;
                track.startTime = mc->startTime;
                track.stopTime = mc->stopTime;
                updateTimeRange(mc->startTime, mc->stopTime);

                track.morphWeightKeys.resize(mc->interpolators.size());
                track.morphWeightInterps.resize(mc->interpolators.size(), 1u);
                track.morphWeightPoses.resize(mc->interpolators.size(), 0.0f);
                for (size_t mi = 0; mi < mc->interpolators.size(); ++mi) {
                    int iIdx = mc->interpolators[mi].value;
                    if (iIdx >= 0 && iIdx < static_cast<int>(file.blocks.size())) {
                        if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[iIdx])) {
                            track.morphWeightPoses[mi] = std::isfinite(fInterp->value) ? fInterp->value : 0.0f;
                            if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                                if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                    track.morphWeightInterps[mi] = static_cast<uint32_t>(fData->data.interpolation);
                                    convertFloatKeys(fData->data, track.morphWeightKeys[mi]);
                                    if (track.keys.empty() && !track.morphWeightKeys[mi].empty()) {
                                        for (const auto& fk : track.morphWeightKeys[mi]) {
                                            track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Weight" });
                                            updateTimeRange(fk.time, fk.time);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto fc = dynamic_pointer_cast<NiFloatExtraDataController>(blk)) {
                ++floatCtrlCount;
                if (std::isfinite(fc->startTime) && fc->startTime >= 0.0f && fc->startTime < 1e6f) {
                    floatMinS = std::min(floatMinS, fc->startTime);
                }
                if (std::isfinite(fc->stopTime) && fc->stopTime >= 0.0f && fc->stopTime < 1e6f) {
                    floatMaxE = std::max(floatMaxE, fc->stopTime);
                }
                updateTimeRange(fc->startTime, fc->stopTime);

                if (fc->interpolator.value >= 0 && fc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[fc->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                if (!fData->data.keys.empty()) {
                                    SceneAnimationTrack fTrack;
                                    fTrack.kind = AnimTrackKind::FloatExtraData;
                                    fTrack.targetName = resolveTargetName(fc->target);
                                    fTrack.targetBlockIndex = fc->target;
                                    fTrack.extraDataName = fc->extraDataName;
                                    fTrack.name = (fTrack.targetName.empty() ? ("Extra #" + std::to_string(fc->target)) : fTrack.targetName) +
                                                  " (" + (fc->extraDataName.empty() ? "Float" : fc->extraDataName) + ")";
                                    fTrack.blockIndex = static_cast<int>(i);
                                    fTrack.flags = fc->flags;
                                    fTrack.frequency = fc->frequency;
                                    fTrack.phase = fc->phase;
                                    fTrack.startTime = fc->startTime;
                                    fTrack.stopTime = fc->stopTime;
                                    fTrack.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                    for (const auto& fk : fData->data.keys) {
                                        fTrack.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, fc->extraDataName });
                                        updateTimeRange(fk.time, fk.time);
                                    }
                                    scene.animations.tracks.push_back(std::move(fTrack));
                                }
                            }
                        }
                    }
                }
            }
        }

        scene.animations.floatExtraDataControllerCount = floatCtrlCount;
        if (floatCtrlCount > 0) {
            groupedFloatExtra.name = "Float Extra Data (" + std::to_string(floatCtrlCount) + " ctrls)";
            groupedFloatExtra.startTime = (floatMinS <= floatMaxE) ? floatMinS : 0.0f;
            groupedFloatExtra.stopTime = (floatMinS <= floatMaxE) ? floatMaxE : 0.0f;
            scene.animations.tracks.push_back(std::move(groupedFloatExtra));
        }

        for (auto& tr : scene.animations.tracks) {
            if (!tr.keys.empty()) {
                float vMin = tr.keys[0].value;
                float vMax = tr.keys[0].value;
                for (const auto& k : tr.keys) {
                    vMin = std::min(vMin, k.value);
                    vMax = std::max(vMax, k.value);
                }
                tr.minVal = vMin;
                tr.maxVal = vMax;
            }
        }

        if (minStart <= maxStop && maxStop > minStart) {
            scene.animations.startTime = minStart;
            scene.animations.stopTime = maxStop;
            scene.animations.duration = maxStop - minStart;
        }
        else if (maxStop >= 0.0f) {
            scene.animations.startTime = 0.0f;
            scene.animations.stopTime = std::max(maxStop, 1.0f);
            scene.animations.duration = scene.animations.stopTime;
        }
        else {
            scene.animations.startTime = 0.0f;
            scene.animations.stopTime = 1.0f;
            scene.animations.duration = 1.0f;
        }
        scene.animations.embeddedTracks = scene.animations.tracks;
        scene.animations.embeddedStartTime = scene.animations.startTime;
        scene.animations.embeddedStopTime = scene.animations.stopTime;
        scene.animations.embeddedDuration = scene.animations.duration;
    }

    // Resolve bone NiNode block indices -> transformNodeIndices for all skinned meshes
    for (auto& m : scene.meshes) {
        if (!m.skin) continue;
        auto& sd = *m.skin;
        if (sd.skeletonRootBlockIndex >= 0 &&
            static_cast<size_t>(sd.skeletonRootBlockIndex) < scene.blockToTransformNode.size()) {
            sd.skeletonRootNodeIdx = scene.blockToTransformNode[sd.skeletonRootBlockIndex];
        }
        sd.boneNodeIndices.resize(sd.boneBlockIndices.size(), -1);
        for (size_t b = 0; b < sd.boneBlockIndices.size(); ++b) {
            int blkIdx = sd.boneBlockIndices[b];
            if (blkIdx >= 0 && static_cast<size_t>(blkIdx) < scene.blockToTransformNode.size()) {
                sd.boneNodeIndices[b] = scene.blockToTransformNode[blkIdx];
            }
        }
    }

    // Record each billboard mesh's owning NiBillboardNode transformNodeIdx
    for (auto& m : scene.meshes) {
        if (!m.isBillboard || m.transformNodeIdx < 0) continue;
        int cur = m.transformNodeIdx;
        while (cur >= 0 && static_cast<size_t>(cur) < scene.transformNodes.size()) {
            const auto& tn = scene.transformNodes[cur];
            if (tn.blockIndex >= 0 && static_cast<size_t>(tn.blockIndex) < file.blocks.size() &&
                std::dynamic_pointer_cast<NiBillboardNode>(file.blocks[tn.blockIndex])) {
                m.billboardNodeIdx = cur;
                break;
            }
            cur = tn.parentNodeIdx;
        }
    }

    // Resolve inherited NiSpecularProperty (bit 0 = SPECULAR_ENABLE; default false in Gamebryo)
    for (auto& m : scene.meshes) {
        int cur = m.transformNodeIdx;
        while (cur >= 0 && static_cast<size_t>(cur) < scene.transformNodes.size()) {
            const auto& tn = scene.transformNodes[cur];
            bool found = false;
            if (tn.blockIndex >= 0 && static_cast<size_t>(tn.blockIndex) < file.blocks.size()) {
                if (auto av = std::dynamic_pointer_cast<NiAvObject>(file.blocks[tn.blockIndex])) {
                    for (uint32_t propIdx : av->properties) {
                        if (propIdx < file.blocks.size() && file.blocks[propIdx]) {
                            if (auto sp = std::dynamic_pointer_cast<NiSpecularProperty>(file.blocks[propIdx])) {
                                m.hasSpecular = (sp->flags & 0x0001) != 0;
                                found = true;
                                break;
                            }
                        }
                    }
                }
            }
            if (found) break;
            cur = tn.parentNodeIdx;
        }
    }

    if (uploadGpu) {
        uploadSharedBuffers(scene);
    }

    scene.version = SceneData::nextVersion();

    return scene;
}

void MeshExtractor::uploadSharedBuffers(SceneData& scene) {
    if (scene.meshes.empty() || scene.sharedVao != 0) return;

    // Identify transform nodes affected by embedded Transform or Path animations (and propagate to descendants)
    const size_t numTN = scene.transformNodes.size();
    std::vector<uint8_t> nodeHasTransformAnim(numTN, 0);
    if (numTN > 0) {
        for (const auto& tr : scene.animations.tracks) {
            if (tr.kind != AnimTrackKind::Transform && tr.kind != AnimTrackKind::Path) continue;
            if (tr.targetBlockIndex >= 0 && static_cast<size_t>(tr.targetBlockIndex) < scene.blockToTransformNode.size()) {
                int nIdx = scene.blockToTransformNode[tr.targetBlockIndex];
                if (nIdx >= 0 && static_cast<size_t>(nIdx) < numTN) {
                    nodeHasTransformAnim[nIdx] = 1;
                }
            }
        }
        for (size_t i = 0; i < numTN; ++i) {
            int pIdx = scene.transformNodes[i].parentNodeIdx;
            if (pIdx >= 0 && static_cast<size_t>(pIdx) < i && nodeHasTransformAnim[pIdx]) {
                nodeHasTransformAnim[i] = 1;
            }
        }
    }

    size_t totalVerts = 0;
    size_t totalIndices = 0;
    // staticTransformId = 0 is reserved for static world-baked meshes so ALL static meshes sharing a texture
    // collapse into a single glMultiDrawElements call!
    std::unordered_map<std::string, int> uniqueTransforms;
    uniqueTransforms.reserve(64);
    int nextUniqueTfId = 1;

    for (auto& m : scene.meshes) {
        totalVerts += m.vertices.size();
        totalIndices += m.indices.size();

        const bool hasAnimTf = (m.transformNodeIdx >= 0 &&
                                static_cast<size_t>(m.transformNodeIdx) < numTN &&
                                nodeHasTransformAnim[m.transformNodeIdx] != 0);
        if (!m.isBillboard && !m.skin && !hasAnimTf) {
            m.bakedWorldInSharedVbo = true;
            m.staticTransformId = 0;
        }
        else {
            m.bakedWorldInSharedVbo = false;
            std::string matKey(reinterpret_cast<const char*>(m.modelMatCols), sizeof(float) * 16);
            auto [it, inserted] = uniqueTransforms.emplace(std::move(matKey), nextUniqueTfId);
            if (inserted) ++nextUniqueTfId;
            m.staticTransformId = it->second;
        }
    }

    if (totalVerts > 0 && totalIndices > 0) {
        std::vector<Vertex> mergedVerts;
        std::vector<uint32_t> mergedIndices;
        mergedVerts.resize(totalVerts);
        mergedIndices.resize(totalIndices);

        Vertex* dstV = mergedVerts.data();
        uint32_t* dstI = mergedIndices.data();
        size_t vCursor = 0;
        size_t iCursor = 0;

        for (auto& m : scene.meshes) {
            const uint32_t baseVertex = static_cast<uint32_t>(vCursor);
            m.sharedIndexByteOffset = iCursor * sizeof(uint32_t);

            const size_t vc = m.vertices.size();
            const Vertex* srcV = m.vertices.data();
            if (m.bakedWorldInSharedVbo) {
                const float* mc = m.modelMatCols;
                const float* nc = m.normalMatCols;
                const float m0 = mc[0], m1 = mc[1], m2 = mc[2];
                const float m4 = mc[4], m5 = mc[5], m6 = mc[6];
                const float m8 = mc[8], m9 = mc[9], m10 = mc[10];
                const float m12 = mc[12], m13 = mc[13], m14 = mc[14];
                const float n0 = nc[0], n1 = nc[1], n2 = nc[2];
                const float n3 = nc[3], n4 = nc[4], n5 = nc[5];
                const float n6 = nc[6], n7 = nc[7], n8 = nc[8];

                for (size_t k = 0; k < vc; ++k) {
                    const Vertex& sv = srcV[k];
                    Vertex& dv = dstV[vCursor + k];
                    dv.position.x = m0 * sv.position.x + m4 * sv.position.y + m8 * sv.position.z + m12;
                    dv.position.y = m1 * sv.position.x + m5 * sv.position.y + m9 * sv.position.z + m13;
                    dv.position.z = m2 * sv.position.x + m6 * sv.position.y + m10 * sv.position.z + m14;

                    float nx = n0 * sv.normal.x + n3 * sv.normal.y + n6 * sv.normal.z;
                    float ny = n1 * sv.normal.x + n4 * sv.normal.y + n7 * sv.normal.z;
                    float nz = n2 * sv.normal.x + n5 * sv.normal.y + n8 * sv.normal.z;
                    float lenSq = nx * nx + ny * ny + nz * nz;
                    if (lenSq > 1e-12f) {
                        float invLen = 1.0f / std::sqrt(lenSq);
                        nx *= invLen; ny *= invLen; nz *= invLen;
                    }
                    dv.normal.x = nx;
                    dv.normal.y = ny;
                    dv.normal.z = nz;
                    dv.texCoords = sv.texCoords;
                    dv.color = sv.color;
                }
            }
            else if (vc > 0) {
                std::memcpy(dstV + vCursor, srcV, vc * sizeof(Vertex));
            }
            vCursor += vc;

            const size_t ic = m.indices.size();
            const uint32_t* srcI = m.indices.data();
            for (size_t k = 0; k < ic; ++k) {
                dstI[iCursor + k] = baseVertex + srcI[k];
            }
            iCursor += ic;
        }

        glGenVertexArrays(1, &scene.sharedVao);
        glGenBuffers(1, &scene.sharedVbo);
        glGenBuffers(1, &scene.sharedEbo);

        glBindVertexArray(scene.sharedVao);

        glBindBuffer(GL_ARRAY_BUFFER, scene.sharedVbo);
        glBufferData(GL_ARRAY_BUFFER, mergedVerts.size() * sizeof(Vertex), mergedVerts.data(), GL_STATIC_DRAW);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, scene.sharedEbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, mergedIndices.size() * sizeof(uint32_t), mergedIndices.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, position));

        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));

        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, texCoords));

        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, color));

        glBindVertexArray(0);
    }
}
