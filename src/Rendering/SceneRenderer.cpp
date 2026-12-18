#include "SceneRenderer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <vector>
#include <algorithm>

static const char* vertexShaderSource = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoords;
layout(location = 3) in vec4 aColor;

uniform mat4 mvp;
uniform mat3 normalMatrix;

out vec3 Normal;
out vec2 TexCoords;
out vec4 VertexColor;

void main() {
    Normal = normalMatrix * aNormal;
    TexCoords = aTexCoords;
    VertexColor = aColor;
    gl_Position = mvp * vec4(aPos, 1.0);
}
)";

static const char* fragmentShaderSource = R"(#version 330 core
out vec4 FragColor;

in vec3 Normal;
in vec2 TexCoords;
in vec4 VertexColor;

uniform vec3 negLightDir;
uniform vec3 meshColor;
uniform bool useNormalsColor;
uniform sampler2D diffuseTexture;
uniform sampler2D glowTexture;
uniform bool hasTexture;
uniform bool hasGlowTexture;
uniform bool isAdditive;
uniform float alphaCutoff;

void main() {
    if (useNormalsColor) {
        vec3 norm = normalize(Normal);
        FragColor = vec4(norm * 0.5 + 0.5, 1.0);
        return;
    }

    vec4 texColor = hasTexture ? texture(diffuseTexture, TexCoords) : vec4(1.0);
    vec4 finalColor = texColor * VertexColor;

    if (alphaCutoff > 0.0 && finalColor.a < alphaCutoff) {
        discard;
    }

    vec3 glow = hasGlowTexture ? texture(glowTexture, TexCoords).rgb : vec3(0.0);

    if (isAdditive) {
        FragColor = vec4(finalColor.rgb + glow, finalColor.a);
    } else {
        vec3 norm = normalize(Normal);
        float d = dot(norm, negLightDir);
        float lightIntensity = max(max(d, 0.0), max(-d, 0.0) * 0.4);

        vec3 base = hasTexture ? finalColor.rgb : (meshColor * VertexColor.rgb);
        FragColor = vec4(base * (0.35 + lightIntensity * 0.65) + glow, finalColor.a);
    }
}
)";

static const char* lineVertexShaderSource = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 mvp;
void main() {
    gl_Position = mvp * vec4(aPos, 1.0);
}
)";

static const char* lineFragmentShaderSource = R"(#version 330 core
out vec4 FragColor;
uniform vec4 lineColor;
void main() {
    FragColor = lineColor;
}
)";

namespace {
struct Frustum
{
    glm::vec4 planes[6];

    void extractFromMatrix(const glm::mat4& m) {
        const glm::vec4 row0(m[0][0], m[1][0], m[2][0], m[3][0]);
        const glm::vec4 row1(m[0][1], m[1][1], m[2][1], m[3][1]);
        const glm::vec4 row2(m[0][2], m[1][2], m[2][2], m[3][2]);
        const glm::vec4 row3(m[0][3], m[1][3], m[2][3], m[3][3]);

        planes[0] = row3 + row0; // Left
        planes[1] = row3 - row0; // Right
        planes[2] = row3 + row1; // Bottom
        planes[3] = row3 - row1; // Top
        planes[4] = row3 + row2; // Near
        planes[5] = row3 - row2; // Far
    }

    bool intersectsAABB(const glm::vec3& minB, const glm::vec3& maxB) const {
        for (int i = 0; i < 6; ++i) {
            const glm::vec4& p = planes[i];
            float px = (p.x >= 0.0f) ? maxB.x : minB.x;
            float py = (p.y >= 0.0f) ? maxB.y : minB.y;
            float pz = (p.z >= 0.0f) ? maxB.z : minB.z;
            if (p.x * px + p.y * py + p.z * pz + p.w < 0.0f) {
                return false;
            }
        }
        return true;
    }
};
} // namespace

void RenderUniforms::init(GLuint prog) {
    mvp = glGetUniformLocation(prog, "mvp");
    normalMatrix = glGetUniformLocation(prog, "normalMatrix");
    negLightDir = glGetUniformLocation(prog, "negLightDir");
    useNormalsColor = glGetUniformLocation(prog, "useNormalsColor");
    diffuseTexture = glGetUniformLocation(prog, "diffuseTexture");
    glowTexture = glGetUniformLocation(prog, "glowTexture");
    hasTexture = glGetUniformLocation(prog, "hasTexture");
    hasGlowTexture = glGetUniformLocation(prog, "hasGlowTexture");
    meshColor = glGetUniformLocation(prog, "meshColor");
    isAdditive = glGetUniformLocation(prog, "isAdditive");
    alphaCutoff = glGetUniformLocation(prog, "alphaCutoff");
}

SceneRenderer::SceneRenderer() = default;

SceneRenderer::~SceneRenderer() {
    if (bboxVbo != 0) { glDeleteBuffers(1, &bboxVbo); bboxVbo = 0; }
    if (bboxVao != 0) { glDeleteVertexArrays(1, &bboxVao); bboxVao = 0; }
}

bool SceneRenderer::init() {
    if (!shader.init(vertexShaderSource, fragmentShaderSource)) {
        return false;
    }
    uniforms.init(shader.id);
    // Sampler texture units are constant for the lifetime of the shader
    shader.use();
    glUniform1i(uniforms.diffuseTexture, 0);
    glUniform1i(uniforms.glowTexture, 1);

    if (lineShader.init(lineVertexShaderSource, lineFragmentShaderSource)) {
        lineMvpLoc = glGetUniformLocation(lineShader.id, "mvp");
        lineColorLoc = glGetUniformLocation(lineShader.id, "lineColor");

        // 12 edges of unit cube [0, 1]^3
        static const float cubeLines[24 * 3] = {
            // Bottom face
            0,0,0, 1,0,0,  1,0,0, 1,1,0,  1,1,0, 0,1,0,  0,1,0, 0,0,0,
            // Top face
            0,0,1, 1,0,1,  1,0,1, 1,1,1,  1,1,1, 0,1,1,  0,1,1, 0,0,1,
            // Vertical edges
            0,0,0, 0,0,1,  1,0,0, 1,0,1,  1,1,0, 1,1,1,  0,1,0, 0,1,1
        };

        glGenVertexArrays(1, &bboxVao);
        glGenBuffers(1, &bboxVbo);
        glBindVertexArray(bboxVao);
        glBindBuffer(GL_ARRAY_BUFFER, bboxVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(cubeLines), cubeLines, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
        glBindVertexArray(0);
    }

    return true;
}

int SceneRenderer::pickMesh(const SceneData& scene,
                            const OrbitCamera& camera,
                            int viewportWidth,
                            int viewportHeight,
                            float mouseX,
                            float mouseY,
                            const RenderSettings& settings) {
    if (viewportWidth <= 0 || viewportHeight <= 0 || scene.meshes.empty()) {
        return -1;
    }

    float aspect = static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight);
    float farClip = std::max(100000.0f, camera.distance * 10.0f);
    float nearClip = std::max(0.1f, camera.distance * 0.0001f);
    glm::mat4 projection = glm::perspective(glm::radians(45.0f), aspect, nearClip, farClip);
    glm::mat4 view = camera.getViewMatrix();

    glm::mat4 baseModel(1.0f);
    if (settings.rotateZtoY) {
        baseModel = glm::rotate(baseModel, glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    }

    glm::mat4 viewProjBase = settings.rotateZtoY ? (projection * view * baseModel) : (projection * view);
    glm::mat4 invViewProjBase = glm::inverse(viewProjBase);

    float ndcX = (2.0f * mouseX) / static_cast<float>(viewportWidth) - 1.0f;
    float ndcY = 1.0f - (2.0f * mouseY) / static_cast<float>(viewportHeight);

    glm::vec4 nearPt = invViewProjBase * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
    glm::vec4 farPt = invViewProjBase * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
    if (std::abs(nearPt.w) < 1e-6f || std::abs(farPt.w) < 1e-6f) {
        return -1;
    }

    glm::vec3 rayOrigin = glm::vec3(nearPt) / nearPt.w;
    glm::vec3 rayEnd = glm::vec3(farPt) / farPt.w;
    glm::vec3 rayDir = glm::normalize(rayEnd - rayOrigin);

    auto intersectAABB = [&](const glm::vec3& bMin, const glm::vec3& bMax, float maxT, float& outTMin) -> bool {
        float tMin = 0.0f;
        float tMax = maxT;
        for (int axis = 0; axis < 3; ++axis) {
            float d = rayDir[axis];
            if (std::abs(d) < 1e-8f) {
                if (rayOrigin[axis] < bMin[axis] || rayOrigin[axis] > bMax[axis]) return false;
            }
            else {
                float invD = 1.0f / d;
                float t1 = (bMin[axis] - rayOrigin[axis]) * invD;
                float t2 = (bMax[axis] - rayOrigin[axis]) * invD;
                if (t1 > t2) std::swap(t1, t2);
                tMin = std::max(tMin, t1);
                tMax = std::min(tMax, t2);
                if (tMin > tMax) return false;
            }
        }
        outTMin = tMin;
        return true;
    };

    float closestT = 1e30f;
    int bestMeshIdx = -1;

    for (size_t i = 0; i < scene.meshes.size(); ++i) {
        if (!scene.isMeshInIsolation(i)) continue;
        const auto& mesh = scene.meshes[i];
        if (!mesh.visible) continue;
        if (mesh.isHidden && !settings.showHidden && !scene.isolated) continue;
        if (mesh.vertices.empty() || mesh.indices.size() < 3) continue;

        float aabbT = 0.0f;
        if (mesh.hasValidBounds && !intersectAABB(mesh.worldMin, mesh.worldMax, closestT, aabbT)) {
            continue;
        }

        // Transform ray into mesh local space
        if (std::abs(glm::determinant(glm::mat3(mesh.transform))) < 1e-12f) continue;
        glm::mat4 invModel = glm::inverse(mesh.transform);
        glm::vec3 localOrigin = glm::vec3(invModel * glm::vec4(rayOrigin, 1.0f));
        glm::vec3 localDir = glm::vec3(invModel * glm::vec4(rayDir, 0.0f));

        // Moller-Trumbore ray-triangle intersection
        const size_t triCount = mesh.indices.size() / 3;
        for (size_t t = 0; t < triCount; ++t) {
            uint32_t i0 = mesh.indices[t * 3 + 0];
            uint32_t i1 = mesh.indices[t * 3 + 1];
            uint32_t i2 = mesh.indices[t * 3 + 2];
            if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) continue;

            const glm::vec3& v0 = mesh.vertices[i0].position;
            const glm::vec3& v1 = mesh.vertices[i1].position;
            const glm::vec3& v2 = mesh.vertices[i2].position;

            glm::vec3 e1 = v1 - v0;
            glm::vec3 e2 = v2 - v0;
            glm::vec3 pvec = glm::cross(localDir, e2);
            float det = glm::dot(e1, pvec);
            if (std::abs(det) < 1e-8f) continue;

            float invDet = 1.0f / det;
            glm::vec3 tvec = localOrigin - v0;
            float u = glm::dot(tvec, pvec) * invDet;
            if (u < 0.0f || u > 1.0f) continue;

            glm::vec3 qvec = glm::cross(tvec, e1);
            float v = glm::dot(localDir, qvec) * invDet;
            if (v < 0.0f || u + v > 1.0f) continue;

            float localT = glm::dot(e2, qvec) * invDet;
            if (localT <= 0.0f) continue;

            glm::vec3 localHit = localOrigin + localDir * localT;
            glm::vec3 worldHit = glm::vec3(mesh.transform * glm::vec4(localHit, 1.0f));
            float worldT = glm::dot(worldHit - rayOrigin, rayDir);
            if (worldT > 0.0f && worldT < closestT) {
                closestT = worldT;
                bestMeshIdx = static_cast<int>(i);
            }
        }
    }

    return bestMeshIdx;
}

void SceneRenderer::render(const SceneData& scene, const OrbitCamera& camera, Framebuffer& fbo, const RenderSettings& settings) {
    fbo.bind();

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    if (settings.culling) {
        glEnable(GL_CULL_FACE);
    }
    else {
        glDisable(GL_CULL_FACE);
    }

    if (settings.wireframe) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    }
    else {
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }

    glClearColor(settings.clearColor[0], settings.clearColor[1], settings.clearColor[2], settings.clearColor[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (fbo.width <= 0 || fbo.height <= 0 || scene.meshes.empty()) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        fbo.unbind();
        return;
    }

    shader.use();

    float aspect = static_cast<float>(fbo.width) / static_cast<float>(fbo.height);
    float farClip = std::max(100000.0f, camera.distance * 10.0f);
    float nearClip = std::max(0.1f, camera.distance * 0.0001f);
    glm::mat4 projection = glm::perspective(glm::radians(45.0f), aspect, nearClip, farClip);
    glm::mat4 view = camera.getViewMatrix();
    glm::mat4 viewProj = projection * view;

    // Pre-normalize -lightDir once per frame on CPU
    glm::vec3 negLight = -settings.lightDir;
    float lightLen = glm::length(negLight);
    if (lightLen > 1e-6f) {
        negLight /= lightLen;
    }
    else {
        negLight = glm::vec3(0.0f, 1.0f, 0.0f);
    }

    // Set frame-level uniforms directly via cached locations
    glUniform3fv(uniforms.negLightDir, 1, glm::value_ptr(negLight));
    glUniform1i(uniforms.useNormalsColor, settings.useNormalsColor ? 1 : 0);

    // Base transform (e.g. rotate Z-up to Y-up)
    glm::mat4 baseModel(1.0f);
    glm::mat3 baseNormalMat(1.0f);
    if (settings.rotateZtoY) {
        baseModel = glm::rotate(baseModel, glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        baseNormalMat = glm::mat3(baseModel);
    }

    glm::mat4 viewProjBase = settings.rotateZtoY ? (viewProj * baseModel) : viewProj;
    glm::mat4 viewBase = settings.rotateZtoY ? (view * baseModel) : view;

    Frustum frustum;
    frustum.extractFromMatrix(viewProjBase);

    // Partition visible in-frustum meshes into persistent vectors (zero heap allocations per frame)
    struct OpaqueEntry
    {
        const RenderableMesh* mesh;
        uint64_t sortKey;
    };
    struct TransparentEntry
    {
        const RenderableMesh* mesh;
        float viewDepth;
    };
    static std::vector<OpaqueEntry> opaqueMeshes;
    static std::vector<TransparentEntry> transparentSorted;
    opaqueMeshes.clear();
    transparentSorted.clear();

    for (size_t i = 0; i < scene.meshes.size(); ++i) {
        if (!scene.isMeshInIsolation(i)) continue;
        const auto& mesh = scene.meshes[i];
        if (!mesh.visible) continue;
        if (mesh.isHidden && !settings.showHidden && !scene.isolated) continue;
        if (mesh.hasValidBounds && !frustum.intersectsAABB(mesh.worldMin, mesh.worldMax)) {
            continue;
        }
        if (mesh.hasAlphaBlend) {
            glm::vec4 viewPos = viewBase * glm::vec4(mesh.worldCenter, 1.0f);
            float viewDepth = -viewPos.z; // In OpenGL view space, depth along camera forward axis is -Z
            transparentSorted.push_back({ &mesh, viewDepth });
        }
        else {
            uint64_t nonStdDepth = (!mesh.depthTest || !mesh.depthWrite) ? 1ULL : 0ULL;
            uint64_t alphaTestBit = mesh.hasAlphaTest ? 1ULL : 0ULL;
            uint64_t depthFuncBits = static_cast<uint64_t>(mesh.depthFunc) & 0xFULL;
            uint64_t texKey = (settings.enableTextures && mesh.hasTexture) ? static_cast<uint64_t>(mesh.textureId & 0x0FFFFFFFU) : 0ULL;
            uint64_t glowKey = (settings.enableTextures && mesh.hasGlowTexture) ? static_cast<uint64_t>(mesh.glowTextureId & 0x0FFFFFFFU) : 0ULL;
            uint64_t key = (nonStdDepth << 63) | (alphaTestBit << 62) | (depthFuncBits << 58) | (texKey << 30) | (glowKey << 2);
            opaqueMeshes.push_back({ &mesh, key });
        }
    }

    // State cache to avoid redundant OpenGL driver calls
    GLuint boundTexId = 0;
    GLuint boundGlowTexId = 0;
    GLuint boundVao = 0;
    int currentHasTexture = -1;
    int currentHasGlowTexture = -1;
    float currentAlphaCutoff = -999.0f;
    int currentIsAdditive = -1;
    bool currentDepthTest = true;
    GLenum currentDepthFunc = GL_LEQUAL;
    bool currentDepthWrite = true;
    glm::vec3 currentMeshColor(-1.0f);

    auto applyMeshState = [&](const RenderableMesh& mesh, float targetCutoff, int targetAdditive) {
        glm::mat4 mvp = viewProjBase * mesh.transform;
        glUniformMatrix4fv(uniforms.mvp, 1, GL_FALSE, glm::value_ptr(mvp));

        glm::mat3 normMat = settings.rotateZtoY ? (baseNormalMat * mesh.normalMatrix) : mesh.normalMatrix;
        glUniformMatrix3fv(uniforms.normalMatrix, 1, GL_FALSE, glm::value_ptr(normMat));

        bool texActive = (settings.enableTextures && mesh.hasTexture && mesh.textureId != 0);
        int hasTexInt = texActive ? 1 : 0;
        if (hasTexInt != currentHasTexture) {
            glUniform1i(uniforms.hasTexture, hasTexInt);
            currentHasTexture = hasTexInt;
        }

        if (texActive) {
            if (mesh.textureId != boundTexId) {
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, mesh.textureId);
                boundTexId = mesh.textureId;
            }
        }
        else if (mesh.baseColor != currentMeshColor) {
            glUniform3fv(uniforms.meshColor, 1, glm::value_ptr(mesh.baseColor));
            currentMeshColor = mesh.baseColor;
        }

        bool glowActive = (settings.enableTextures && mesh.hasGlowTexture && mesh.glowTextureId != 0);
        int hasGlowInt = glowActive ? 1 : 0;
        if (hasGlowInt != currentHasGlowTexture) {
            glUniform1i(uniforms.hasGlowTexture, hasGlowInt);
            currentHasGlowTexture = hasGlowInt;
        }

        if (glowActive) {
            if (mesh.glowTextureId != boundGlowTexId) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, mesh.glowTextureId);
                boundGlowTexId = mesh.glowTextureId;
            }
        }

        float effectiveCutoff = texActive ? std::max(targetCutoff, 0.005f) : targetCutoff;
        if (effectiveCutoff != currentAlphaCutoff) {
            glUniform1f(uniforms.alphaCutoff, effectiveCutoff);
            currentAlphaCutoff = effectiveCutoff;
        }

        if (targetAdditive != currentIsAdditive) {
            glUniform1i(uniforms.isAdditive, targetAdditive);
            currentIsAdditive = targetAdditive;
        }

        if (mesh.depthTest != currentDepthTest) {
            if (mesh.depthTest) glEnable(GL_DEPTH_TEST);
            else glDisable(GL_DEPTH_TEST);
            currentDepthTest = mesh.depthTest;
        }
        if (mesh.depthTest && mesh.depthFunc != currentDepthFunc) {
            glDepthFunc(mesh.depthFunc);
            currentDepthFunc = mesh.depthFunc;
        }

        bool targetDepthWrite = mesh.depthWrite && (targetAdditive == 0);
        if (targetDepthWrite != currentDepthWrite) {
            glDepthMask(targetDepthWrite ? GL_TRUE : GL_FALSE);
            currentDepthWrite = targetDepthWrite;
        }

        if (mesh.vao != boundVao) {
            glBindVertexArray(mesh.vao);
            boundVao = mesh.vao;
        }
        glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, 0);
    };

    // Pass 1: Opaque meshes (sorted by material/texture state for minimal state switches & early-Z)
    glDisable(GL_BLEND);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE);
    currentDepthWrite = true;

    if (opaqueMeshes.size() > 1) {
        std::stable_sort(opaqueMeshes.begin(), opaqueMeshes.end(),
                         [](const OpaqueEntry& a, const OpaqueEntry& b) {
            return a.sortKey < b.sortKey;
        });
    }

    for (const auto& entry : opaqueMeshes) {
        const auto* m = entry.mesh;
        float cutoff = m->hasAlphaTest ? std::max(m->alphaTestRef, 0.001f) : 0.0f;
        applyMeshState(*m, cutoff, 0);
    }

    // Pass 2: Transparent / blended meshes (sorted back-to-front)
    if (!transparentSorted.empty()) {
        std::sort(transparentSorted.begin(), transparentSorted.end(),
                  [](const TransparentEntry& a, const TransparentEntry& b) {
            return a.viewDepth > b.viewDepth;
        });

        glEnable(GL_BLEND);

        GLenum curSrc = 0, curDest = 0;
        bool cullingDisabledForAdditive = false;
        bool polyOffsetActive = false;

        for (const auto& entry : transparentSorted) {
            const auto* m = entry.mesh;

            if (m->srcBlend != curSrc || m->destBlend != curDest) {
                glBlendFunc(m->srcBlend, m->destBlend);
                curSrc = m->srcBlend;
                curDest = m->destBlend;
            }

            if (m->isAdditive) {
                if (!cullingDisabledForAdditive) {
                    glDisable(GL_CULL_FACE);
                    cullingDisabledForAdditive = true;
                }
            }
            else {
                if (cullingDisabledForAdditive) {
                    if (settings.culling) glEnable(GL_CULL_FACE);
                    else glDisable(GL_CULL_FACE);
                    cullingDisabledForAdditive = false;
                }
            }

            // Polygon offset for co-planar decals (e.g. ground textures with alpha blend but no alpha test)
            bool needsPolyOffset = (m->hasAlphaBlend && !m->hasAlphaTest && !m->isAdditive);
            if (needsPolyOffset != polyOffsetActive) {
                if (needsPolyOffset) {
                    glEnable(GL_POLYGON_OFFSET_FILL);
                    glPolygonOffset(-1.0f, -1.0f);
                }
                else {
                    glDisable(GL_POLYGON_OFFSET_FILL);
                }
                polyOffsetActive = needsPolyOffset;
            }

            float cutoff = m->hasAlphaTest ? m->alphaTestRef : 0.0f;
            applyMeshState(*m, cutoff, m->isAdditive ? 1 : 0);
        }

        if (polyOffsetActive) {
            glDisable(GL_POLYGON_OFFSET_FILL);
        }

        // Restore culling, depth mask, depth test, and blend
        if (settings.culling) {
            glEnable(GL_CULL_FACE);
        }
        else {
            glDisable(GL_CULL_FACE);
        }
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_BLEND);
    }

    // Draw 3D selection bounding box overlay
    if (scene.selection.hasSelection() && scene.selection.hasValidBounds && bboxVao != 0 && lineShader.id != 0) {
        glm::vec3 bMin = scene.selection.worldMin;
        glm::vec3 bMax = scene.selection.worldMax;
        glm::vec3 pad = glm::max((bMax - bMin) * 0.005f, glm::vec3(0.05f));
        bMin -= pad;
        bMax += pad;

        glm::mat4 boxModel = glm::translate(glm::mat4(1.0f), bMin) * glm::scale(glm::mat4(1.0f), bMax - bMin);
        glm::mat4 boxMvp = viewProjBase * boxModel;

        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_BLEND);

        lineShader.use();
        glUniformMatrix4fv(lineMvpLoc, 1, GL_FALSE, glm::value_ptr(boxMvp));
        glUniform4f(lineColorLoc, 1.0f, 0.85f, 0.15f, 1.0f);
        glLineWidth(2.0f);
        glBindVertexArray(bboxVao);
        glDrawArrays(GL_LINES, 0, 24);
        glLineWidth(1.0f);
    }

    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    fbo.unbind();
}
