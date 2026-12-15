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

bool SceneRenderer::init() {
    if (!shader.init(vertexShaderSource, fragmentShaderSource)) {
        return false;
    }
    uniforms.init(shader.id);
    // Sampler texture units are constant for the lifetime of the shader
    shader.use();
    glUniform1i(uniforms.diffuseTexture, 0);
    glUniform1i(uniforms.glowTexture, 1);
    return true;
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

    for (const auto& mesh : scene.meshes) {
        if (!mesh.visible) continue;
        if (mesh.isHidden && !settings.showHidden) continue;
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

    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    fbo.unbind();
}
