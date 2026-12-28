#include "SceneRenderer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>

static const char* vertexShaderSource = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTexCoords;
layout(location = 3) in vec4 aColor;
layout(location = 4) in uvec4 aBoneIndices;
layout(location = 5) in vec4 aBoneWeights;

uniform mat4 viewProj;
uniform mat4 model;
uniform mat3 normalMatrix;
uniform mat3 uvTransform;
uniform mat3 glowUvTransform;
uniform int uvAnimFlags;
uniform int isSkinned;
uniform mat4 boneMatrices[96];

out vec3 WorldPos;
out vec3 Normal;
out vec2 TexCoords;
out vec2 GlowTexCoords;
out vec4 VertexColor;

void main() {
    vec4 localPos = vec4(aPos, 1.0);
    vec3 localNormal = aNormal;
    if (isSkinned != 0) {
        mat4 skinMat =
            aBoneWeights.x * boneMatrices[aBoneIndices.x] +
            aBoneWeights.y * boneMatrices[aBoneIndices.y] +
            aBoneWeights.z * boneMatrices[aBoneIndices.z] +
            aBoneWeights.w * boneMatrices[aBoneIndices.w];
        localPos = skinMat * localPos;
        localNormal = mat3(skinMat) * localNormal;
    }
    vec4 worldPos = model * localPos;
    WorldPos = worldPos.xyz;
    Normal = normalMatrix * localNormal;
    TexCoords = ((uvAnimFlags & 1) != 0) ? (uvTransform * vec3(aTexCoords, 1.0)).xy : aTexCoords;
    GlowTexCoords = ((uvAnimFlags & 2) != 0) ? (glowUvTransform * vec3(aTexCoords, 1.0)).xy : aTexCoords;
    VertexColor = aColor;
    gl_Position = viewProj * worldPos;
}
)";

static const char* fragmentShaderSource = R"(#version 330 core
out vec4 FragColor;

in vec3 WorldPos;
in vec3 Normal;
in vec2 TexCoords;
in vec2 GlowTexCoords;
in vec4 VertexColor;

uniform vec3 negLightDir;
uniform vec3 meshColor;
uniform vec3 materialTint;
uniform vec3 materialEmissive;
uniform float materialAlpha;
uniform bool useNormalsColor;
uniform sampler2D diffuseTexture;
uniform sampler2D glowTexture;
uniform sampler2D detailTexture;
uniform samplerCube envCubeMap;
uniform sampler2D envSphereMap;
uniform int envMapMode; // 0 = none, 1 = sphere map, 2 = cube map
uniform vec3 cameraPos;
uniform bool hasTexture;
uniform bool hasGlowTexture;
uniform bool hasDetailTexture;
uniform vec2 detailUvScale;
uniform vec2 detailUvTranslate;
uniform bool isAdditive;
uniform float alphaCutoff;

uniform int hasSceneLights;
uniform vec3 sceneAmbient;

uniform int numDirLights;
uniform vec3 dirLightDirs[8];
uniform vec3 dirLightDiffuse[8];
uniform vec3 dirLightAmbient[8];

uniform int numPointLights;
uniform vec3 pointLightPos[32];
uniform vec3 pointLightDiffuse[32];
uniform vec3 pointLightAmbient[32];
uniform vec3 pointLightAtten[32];

void main() {
    if (useNormalsColor) {
        vec3 norm = normalize(Normal);
        FragColor = vec4(norm * 0.5 + 0.5, 1.0);
        return;
    }

    vec4 texColor = hasTexture ? texture(diffuseTexture, TexCoords) : vec4(1.0);
    if (hasDetailTexture) {
        vec2 dUv = TexCoords * detailUvScale + detailUvTranslate;
        vec3 det = texture(detailTexture, dUv).rgb;
        // Gamebryo DETAIL_MAP modulates base color by 2x detail (centered around 0.5 gray)
        texColor.rgb *= (det * 2.0);
    }
    vec4 finalColor = texColor * VertexColor;
    finalColor.a *= materialAlpha;

    if (alphaCutoff > 0.0 && finalColor.a < alphaCutoff) {
        discard;
    }

    vec3 glow = hasGlowTexture ? texture(glowTexture, GlowTexCoords).rgb : vec3(0.0);

    if (isAdditive) {
        vec3 addColor = hasTexture
            ? (finalColor.rgb * (materialTint + materialEmissive) + glow)
            : (finalColor.rgb * materialTint + materialEmissive + glow);
        FragColor = vec4(addColor, finalColor.a);
    } else {
        vec3 norm = normalize(Normal);
        vec3 base = (hasTexture ? finalColor.rgb : (meshColor * VertexColor.rgb)) * materialTint;
        vec3 emissiveContrib = hasTexture ? (finalColor.rgb * materialEmissive) : materialEmissive;

        if (hasSceneLights != 0) {
            vec3 totalLight = sceneAmbient;

            for (int i = 0; i < numDirLights; ++i) {
                float ndl = max(dot(norm, dirLightDirs[i]), 0.0);
                totalLight += dirLightAmbient[i] + dirLightDiffuse[i] * ndl;
            }

            if (numPointLights > 0) {
                for (int i = 0; i < numPointLights; ++i) {
                    vec3 toLight = pointLightPos[i] - WorldPos;
                    float distSq = dot(toLight, toLight);
                    float invDist = inversesqrt(max(distSq, 1e-8));
                    float dist = distSq * invDist;
                    vec3 L = toLight * invDist;
                    vec3 att = pointLightAtten[i];
                    float atten = 1.0 / max(att.x + att.y * dist + att.z * distSq, 1e-5);
                    float ndl = max(dot(norm, L), 0.0);
                    totalLight += (pointLightAmbient[i] + pointLightDiffuse[i] * ndl) * atten;
                    if (totalLight.r >= 1.0 && totalLight.g >= 1.0 && totalLight.b >= 1.0) break;
                }
            }

            totalLight = clamp(totalLight, vec3(0.0), vec3(1.0));
            vec3 shaded = base * totalLight + emissiveContrib + glow;
            if (envMapMode != 0 && finalColor.a > 0.05) {
                vec3 V = normalize(cameraPos - WorldPos);
                float ndv = abs(dot(norm, V));
                vec3 R = reflect(-V, (dot(norm, V) >= 0.0) ? norm : -norm);
                float fresnel = pow(1.0 - ndv, 3.0);
                vec3 envCol = (envMapMode == 2)
                    ? texture(envCubeMap, R).rgb
                    : texture(envSphereMap, R.xy * 0.5 + 0.5).rgb;
                shaded += envCol * (0.04 + 0.14 * fresnel) * finalColor.a;
            }
            FragColor = vec4(shaded, finalColor.a);
        } else {
            float d = dot(norm, negLightDir);
            float lightIntensity = max(max(d, 0.0), max(-d, 0.0) * 0.4);
            vec3 shaded = base * (0.35 + lightIntensity * 0.65) + emissiveContrib + glow;
            if (envMapMode != 0 && finalColor.a > 0.05) {
                vec3 V = normalize(cameraPos - WorldPos);
                float ndv = abs(dot(norm, V));
                vec3 R = reflect(-V, (dot(norm, V) >= 0.0) ? norm : -norm);
                float fresnel = pow(1.0 - ndv, 3.0);
                vec3 envCol = (envMapMode == 2)
                    ? texture(envCubeMap, R).rgb
                    : texture(envSphereMap, R.xy * 0.5 + 0.5).rgb;
                shaded += envCol * (0.04 + 0.14 * fresnel) * finalColor.a;
            }
            FragColor = vec4(shaded, finalColor.a);
        }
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
struct ScalarFrustum
{
    float p[6][4]{};

    void extractFromCols(const float m[16]) {
        // Column-major m[col*4 + row]
        const float r0x = m[0],  r0y = m[4],  r0z = m[8],  r0w = m[12];
        const float r1x = m[1],  r1y = m[5],  r1z = m[9],  r1w = m[13];
        const float r2x = m[2],  r2y = m[6],  r2z = m[10], r2w = m[14];
        const float r3x = m[3],  r3y = m[7],  r3z = m[11], r3w = m[15];

        p[0][0] = r3x + r0x; p[0][1] = r3y + r0y; p[0][2] = r3z + r0z; p[0][3] = r3w + r0w; // Left
        p[1][0] = r3x - r0x; p[1][1] = r3y - r0y; p[1][2] = r3z - r0z; p[1][3] = r3w - r0w; // Right
        p[2][0] = r3x + r1x; p[2][1] = r3y + r1y; p[2][2] = r3z + r1z; p[2][3] = r3w + r1w; // Bottom
        p[3][0] = r3x - r1x; p[3][1] = r3y - r1y; p[3][2] = r3z - r1z; p[3][3] = r3w - r1w; // Top
        p[4][0] = r3x + r2x; p[4][1] = r3y + r2y; p[4][2] = r3z + r2z; p[4][3] = r3w + r2w; // Near
        p[5][0] = r3x - r2x; p[5][1] = r3y - r2y; p[5][2] = r3z - r2z; p[5][3] = r3w - r2w; // Far
    }

    bool intersectsAABB(float minX, float minY, float minZ, float maxX, float maxY, float maxZ) const {
        for (int i = 0; i < 6; ++i) {
            const float a = p[i][0];
            const float b = p[i][1];
            const float c = p[i][2];
            const float px = (a >= 0.0f) ? maxX : minX;
            const float py = (b >= 0.0f) ? maxY : minY;
            const float pz = (c >= 0.0f) ? maxZ : minZ;
            if (a * px + b * py + c * pz + p[i][3] < 0.0f) {
                return false;
            }
        }
        return true;
    }
};

// Pure scalar column-major matrix helpers (zero un-inlined GLM operator calls in MSVC Debug builds)
void buildTRS16(float out[16], float tx, float ty, float tz, float qw, float qx, float qy, float qz, float s) {
    const float xx = qx * qx, yy = qy * qy, zz = qz * qz;
    const float xy = qx * qy, xz = qx * qz, yz = qy * qz;
    const float wx = qw * qx, wy = qw * qy, wz = qw * qz;

    out[0]  = (1.0f - 2.0f * (yy + zz)) * s;
    out[1]  = (2.0f * (xy + wz)) * s;
    out[2]  = (2.0f * (xz - wy)) * s;
    out[3]  = 0.0f;

    out[4]  = (2.0f * (xy - wz)) * s;
    out[5]  = (1.0f - 2.0f * (xx + zz)) * s;
    out[6]  = (2.0f * (yz + wx)) * s;
    out[7]  = 0.0f;

    out[8]  = (2.0f * (xz + wy)) * s;
    out[9]  = (2.0f * (yz - wx)) * s;
    out[10] = (1.0f - 2.0f * (xx + yy)) * s;
    out[11] = 0.0f;

    out[12] = tx;
    out[13] = ty;
    out[14] = tz;
    out[15] = 1.0f;
}

void mulMat4_16(float out[16], const float a[16], const float b[16]) {
    for (int col = 0; col < 4; ++col) {
        const float b0 = b[col * 4 + 0];
        const float b1 = b[col * 4 + 1];
        const float b2 = b[col * 4 + 2];
        const float b3 = b[col * 4 + 3];
        out[col * 4 + 0] = a[0] * b0 + a[4] * b1 + a[8]  * b2 + a[12] * b3;
        out[col * 4 + 1] = a[1] * b0 + a[5] * b1 + a[9]  * b2 + a[13] * b3;
        out[col * 4 + 2] = a[2] * b0 + a[6] * b1 + a[10] * b2 + a[14] * b3;
        out[col * 4 + 3] = a[3] * b0 + a[7] * b1 + a[11] * b2 + a[15] * b3;
    }
}

void applyZtoY16(float out[16], const float m[16]) {
    for (int col = 0; col < 4; ++col) {
        const int base = col * 4;
        out[base + 0] = m[base + 0];
        out[base + 1] = m[base + 2];
        out[base + 2] = -m[base + 1];
        out[base + 3] = m[base + 3];
    }
}

void computeNormalMat9(float out9[9], const float m16[16]) {
    // Upper-left 3x3 column-major: col0=(m0,m1,m2), col1=(m4,m5,m6), col2=(m8,m9,m10)
    const float a00 = m16[0], a10 = m16[1], a20 = m16[2];
    const float a01 = m16[4], a11 = m16[5], a21 = m16[6];
    const float a02 = m16[8], a12 = m16[9], a22 = m16[10];

    const float c00 = a11 * a22 - a21 * a12;
    const float c10 = a20 * a12 - a10 * a22;
    const float c20 = a10 * a21 - a20 * a11;
    const float det = a00 * c00 + a01 * c10 + a02 * c20;

    if (std::abs(det) <= 1e-12f) {
        out9[0] = 1.0f; out9[1] = 0.0f; out9[2] = 0.0f;
        out9[3] = 0.0f; out9[4] = 1.0f; out9[5] = 0.0f;
        out9[6] = 0.0f; out9[7] = 0.0f; out9[8] = 1.0f;
        return;
    }

    const float invDet = 1.0f / det;
    // inverse-transpose(A) column-major has cofactors directly in each column!
    out9[0] = c00 * invDet;
    out9[1] = c10 * invDet;
    out9[2] = c20 * invDet;

    out9[3] = (a21 * a02 - a01 * a22) * invDet;
    out9[4] = (a00 * a22 - a20 * a02) * invDet;
    out9[5] = (a20 * a01 - a00 * a21) * invDet;

    out9[6] = (a01 * a12 - a11 * a02) * invDet;
    out9[7] = (a10 * a02 - a00 * a12) * invDet;
    out9[8] = (a00 * a11 - a10 * a01) * invDet;
}

void applyZtoY9(float out[9], const float n[9]) {
    for (int col = 0; col < 3; ++col) {
        const int base = col * 3;
        out[base + 0] = n[base + 0];
        out[base + 1] = n[base + 2];
        out[base + 2] = -n[base + 1];
    }
}
} // namespace

void RenderUniforms::init(GLuint prog) {
    viewProj = glGetUniformLocation(prog, "viewProj");
    model = glGetUniformLocation(prog, "model");
    normalMatrix = glGetUniformLocation(prog, "normalMatrix");
    uvTransform = glGetUniformLocation(prog, "uvTransform");
    glowUvTransform = glGetUniformLocation(prog, "glowUvTransform");
    uvAnimFlags = glGetUniformLocation(prog, "uvAnimFlags");
    negLightDir = glGetUniformLocation(prog, "negLightDir");
    useNormalsColor = glGetUniformLocation(prog, "useNormalsColor");
    diffuseTexture = glGetUniformLocation(prog, "diffuseTexture");
    glowTexture = glGetUniformLocation(prog, "glowTexture");
    detailTexture = glGetUniformLocation(prog, "detailTexture");
    envCubeMap = glGetUniformLocation(prog, "envCubeMap");
    envSphereMap = glGetUniformLocation(prog, "envSphereMap");
    envMapMode = glGetUniformLocation(prog, "envMapMode");
    cameraPos = glGetUniformLocation(prog, "cameraPos");
    hasTexture = glGetUniformLocation(prog, "hasTexture");
    hasGlowTexture = glGetUniformLocation(prog, "hasGlowTexture");
    hasDetailTexture = glGetUniformLocation(prog, "hasDetailTexture");
    detailUvScale = glGetUniformLocation(prog, "detailUvScale");
    detailUvTranslate = glGetUniformLocation(prog, "detailUvTranslate");
    meshColor = glGetUniformLocation(prog, "meshColor");
    materialTint = glGetUniformLocation(prog, "materialTint");
    materialEmissive = glGetUniformLocation(prog, "materialEmissive");
    materialAlpha = glGetUniformLocation(prog, "materialAlpha");
    isSkinned = glGetUniformLocation(prog, "isSkinned");
    boneMatrices = glGetUniformLocation(prog, "boneMatrices");
    isAdditive = glGetUniformLocation(prog, "isAdditive");
    alphaCutoff = glGetUniformLocation(prog, "alphaCutoff");

    hasSceneLights = glGetUniformLocation(prog, "hasSceneLights");
    sceneAmbient = glGetUniformLocation(prog, "sceneAmbient");

    numDirLights = glGetUniformLocation(prog, "numDirLights");
    dirLightDirs = glGetUniformLocation(prog, "dirLightDirs");
    dirLightDiffuse = glGetUniformLocation(prog, "dirLightDiffuse");
    dirLightAmbient = glGetUniformLocation(prog, "dirLightAmbient");

    numPointLights = glGetUniformLocation(prog, "numPointLights");
    pointLightPos = glGetUniformLocation(prog, "pointLightPos");
    pointLightDiffuse = glGetUniformLocation(prog, "pointLightDiffuse");
    pointLightAmbient = glGetUniformLocation(prog, "pointLightAmbient");
    pointLightAtten = glGetUniformLocation(prog, "pointLightAtten");
}

SceneRenderer::SceneRenderer() = default;

SceneRenderer::~SceneRenderer() {
    if (bboxVbo != 0) { glDeleteBuffers(1, &bboxVbo); bboxVbo = 0; }
    if (bboxVao != 0) { glDeleteVertexArrays(1, &bboxVao); bboxVao = 0; }
    if (lightGizmoVbo != 0) { glDeleteBuffers(1, &lightGizmoVbo); lightGizmoVbo = 0; }
    if (lightGizmoVao != 0) { glDeleteVertexArrays(1, &lightGizmoVao); lightGizmoVao = 0; }
    if (particleVbo != 0) { glDeleteBuffers(1, &particleVbo); particleVbo = 0; }
    if (particleVao != 0) { glDeleteVertexArrays(1, &particleVao); particleVao = 0; }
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
    glUniform1i(uniforms.envCubeMap, 2);
    glUniform1i(uniforms.envSphereMap, 3);
    glUniform1i(uniforms.detailTexture, 4);

    // Reusable unit quad VAO/VBO for deterministic billboard particle rendering
    {
        static const Vertex quadVerts[6] = {
            { { -0.5f, -0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } },
            { {  0.5f, -0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } },
            { {  0.5f,  0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } },
            { { -0.5f, -0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } },
            { {  0.5f,  0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } },
            { { -0.5f,  0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f, 1.0f } }
        };
        glGenVertexArrays(1, &particleVao);
        glGenBuffers(1, &particleVbo);
        glBindVertexArray(particleVao);
        glBindBuffer(GL_ARRAY_BUFFER, particleVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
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

        // Octahedron diamond + 3 axis ticks for light gizmos (centered at origin, radius 1)
        static const float gizmoLines[18 * 2 * 3] = {
            // Upper pyramid edges
             0, 1, 0,  1, 0, 0,   0, 1, 0, -1, 0, 0,   0, 1, 0,  0, 0, 1,   0, 1, 0,  0, 0,-1,
            // Lower pyramid edges
             0,-1, 0,  1, 0, 0,   0,-1, 0, -1, 0, 0,   0,-1, 0,  0, 0, 1,   0,-1, 0,  0, 0,-1,
            // Equator
             1, 0, 0,  0, 0, 1,   0, 0, 1, -1, 0, 0,  -1, 0, 0,  0, 0,-1,   0, 0,-1,  1, 0, 0,
            // Ray/axis lines (6 segments: +X direction ray is longer for directional lights)
            -1.5f, 0, 0,  1.5f, 0, 0,
             0,-1.5f, 0,  0, 1.5f, 0,
             0, 0,-1.5f,  0, 0, 1.5f,
            // Extra directional indicator arrow along +X (vertices 30..35)
             0, 0, 0,  4.0f, 0, 0,
             4.0f, 0, 0,  3.2f, 0.5f, 0,
             4.0f, 0, 0,  3.2f,-0.5f, 0
        };
        glGenVertexArrays(1, &lightGizmoVao);
        glGenBuffers(1, &lightGizmoVbo);
        glBindVertexArray(lightGizmoVao);
        glBindBuffer(GL_ARRAY_BUFFER, lightGizmoVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(gizmoLines), gizmoLines, GL_STATIC_DRAW);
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

    // Bind active ENVIRONMENT_MAP NiTextureEffect (prefer cube map over sphere map)
    const glm::vec3 camEyePos = camera.getEyePosition();
    int envMode = 0;
    GLuint envCubeId = 0;
    GLuint envSphereId = 0;
    if (settings.enableTextures) {
        for (const auto& eff : scene.textureEffects) {
            if (!eff.switchState || eff.textureType != 2u || eff.texId == 0) continue;
            if (eff.isCubeMap) {
                envCubeId = eff.texId;
                envMode = 2;
                break;
            }
            else if (envMode == 0 && eff.coordGenType == 2u) {
                envSphereId = eff.texId;
                envMode = 1;
            }
        }
    }
    glUniform1i(uniforms.envMapMode, envMode);
    if (envMode != 0) {
        glUniform3fv(uniforms.cameraPos, 1, glm::value_ptr(camEyePos));
        if (envMode == 2) {
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_CUBE_MAP, envCubeId);
        }
        else {
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, envSphereId);
        }
    }

    // Base transform (e.g. rotate Z-up to Y-up)
    glm::mat4 baseModel(1.0f);
    glm::mat3 baseNormalMat(1.0f);
    if (settings.rotateZtoY) {
        baseModel = glm::rotate(baseModel, glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        baseNormalMat = glm::mat3(baseModel);
    }

    const bool animActive = (scene.animations.hasPlayed || scene.animations.playing || scene.animations.scrubbing) &&
                            !scene.animations.empty();
    const float animTime = scene.animations.currentTime;

    // Upload NIF scene lights (NiAmbientLight, NiDirectionalLight & NiPointLight)
    // Apply NiLightDimmerController animation overrides directly when active
    int numDir = 0;
    int numPt = 0;
    int numAmb = 0;
    bool fileHasAmbientLight = false;
    glm::vec3 ambientAccum(0.0f);
    glm::vec3 dirDirs[RenderUniforms::MAX_DIR_LIGHTS];
    glm::vec3 dirDiff[RenderUniforms::MAX_DIR_LIGHTS];
    glm::vec3 dirAmb[RenderUniforms::MAX_DIR_LIGHTS];
    glm::vec3 ptPos[RenderUniforms::MAX_POINT_LIGHTS];
    glm::vec3 ptDiff[RenderUniforms::MAX_POINT_LIGHTS];
    glm::vec3 ptAmb[RenderUniforms::MAX_POINT_LIGHTS];
    glm::vec3 ptAtten[RenderUniforms::MAX_POINT_LIGHTS];

    auto wrapLightTime = [&](const SceneAnimationTrack& tr, float kStart, float kEnd) -> float {
        float freq = (std::abs(tr.frequency) > 1e-6f) ? tr.frequency : 1.0f;
        float localT = animTime * freq + tr.phase;
        float kDur = kEnd - kStart;
        if (kDur <= 1e-5f) return kStart;
        uint16_t cycle = (tr.flags >> 1) & 0x3u;
        if (cycle == 0) {
            float mod = std::fmod(localT - kStart, kDur);
            if (mod < 0.0f) mod += kDur;
            return kStart + mod;
        }
        if (cycle == 1) {
            float mod = std::fmod(localT - kStart, kDur * 2.0f);
            if (mod < 0.0f) mod += kDur * 2.0f;
            return (mod <= kDur) ? (kStart + mod) : (kEnd - (mod - kDur));
        }
        return std::clamp(localT, kStart, kEnd);
    };

    auto evalLightDimmer = [&](int lightBlockIdx, float fallbackDimmer) -> float {
        if (!animActive || lightBlockIdx < 0) return fallbackDimmer;
        for (const auto& tr : scene.animations.tracks) {
            if (tr.kind != AnimTrackKind::LightDimmer || tr.targetBlockIndex != lightBlockIdx || tr.keys.empty()) continue;
            const auto& keys = tr.keys;
            if (keys.size() == 1) return keys.front().value;
            float lt = wrapLightTime(tr, keys.front().time, keys.back().time);
            if (lt <= keys.front().time) return keys.front().value;
            if (lt >= keys.back().time) return keys.back().value;
            auto it = std::upper_bound(keys.begin(), keys.end(), lt,
                                       [](float t, const AnimKeyPoint& kp) { return t < kp.time; });
            size_t idx = (it == keys.begin()) ? 0 : static_cast<size_t>((it - keys.begin()) - 1);
            if (idx + 1 >= keys.size()) return keys.back().value;
            const auto& a = keys[idx];
            const auto& b = keys[idx + 1];
            if (tr.interpolation == 5u) return a.value;
            float seg = b.time - a.time;
            float u = (seg > 1e-6f) ? ((lt - a.time) / seg) : 0.0f;
            return a.value + (b.value - a.value) * u;
        }
        return fallbackDimmer;
    };

    if (settings.useSceneLights) {
        for (const auto& light : scene.lights) {
            if (light.type == SceneLightType::Ambient) {
                fileHasAmbientLight = true;
            }
            if (!light.enabled) continue;
            const float dimmer = std::max(0.0f, evalLightDimmer(light.blockIndex, light.dimmer));
            if (light.type == SceneLightType::Ambient) {
                ambientAccum += light.ambientColor * dimmer;
                ++numAmb;
            }
            else if (light.type == SceneLightType::Directional) {
                if (numDir >= RenderUniforms::MAX_DIR_LIGHTS) continue;
                glm::vec3 d = settings.rotateZtoY ? (baseNormalMat * light.worldDirection) : light.worldDirection;
                float len = glm::length(d);
                d = (len > 1e-6f) ? (-d / len) : glm::vec3(0.0f, 1.0f, 0.0f);
                dirDirs[numDir] = d;
                dirDiff[numDir] = light.diffuseColor * dimmer;
                dirAmb[numDir] = light.ambientColor * dimmer;
                ++numDir;
            }
            else if (light.type == SceneLightType::Point) {
                if (numPt >= RenderUniforms::MAX_POINT_LIGHTS) continue;
                glm::vec3 p = settings.rotateZtoY ? glm::vec3(baseModel * glm::vec4(light.worldPosition, 1.0f)) : light.worldPosition;
                ptPos[numPt] = p;
                ptDiff[numPt] = light.diffuseColor * dimmer;
                ptAmb[numPt] = light.ambientColor * dimmer;
                ptAtten[numPt] = glm::vec3(light.constantAttenuation, light.linearAttenuation, light.quadraticAttenuation);
                ++numPt;
            }
        }
    }

    // If the file defines an Ambient light, keep the default shader headlight and fallback ambient off
    int anyLight = (numDir > 0 || numPt > 0 || numAmb > 0 || fileHasAmbientLight) ? 1 : 0;
    glm::vec3 finalAmbient = (fileHasAmbientLight || numAmb > 0) ? ambientAccum : glm::vec3(0.22f);
    glUniform1i(uniforms.hasSceneLights, anyLight);
    glUniform3fv(uniforms.sceneAmbient, 1, glm::value_ptr(finalAmbient));

    glUniform1i(uniforms.numDirLights, numDir);
    if (numDir > 0) {
        glUniform3fv(uniforms.dirLightDirs, numDir, glm::value_ptr(dirDirs[0]));
        glUniform3fv(uniforms.dirLightDiffuse, numDir, glm::value_ptr(dirDiff[0]));
        glUniform3fv(uniforms.dirLightAmbient, numDir, glm::value_ptr(dirAmb[0]));
    }
    glUniform1i(uniforms.numPointLights, numPt);
    if (numPt > 0) {
        glUniform3fv(uniforms.pointLightPos, numPt, glm::value_ptr(ptPos[0]));
        glUniform3fv(uniforms.pointLightDiffuse, numPt, glm::value_ptr(ptDiff[0]));
        glUniform3fv(uniforms.pointLightAmbient, numPt, glm::value_ptr(ptAmb[0]));
        glUniform3fv(uniforms.pointLightAtten, numPt, glm::value_ptr(ptAtten[0]));
    }

    glm::mat4 viewProjBase = settings.rotateZtoY ? (viewProj * baseModel) : viewProj;
    glm::mat4 viewBase = settings.rotateZtoY ? (view * baseModel) : view;

    // Upload viewProj ONCE per frame (eliminates per-mesh MVP matrix multiplication and uniform uploads)
    glUniformMatrix4fv(uniforms.viewProj, 1, GL_FALSE, glm::value_ptr(viewProj));

    // Cached per-(scene.version, currentTime) animation evaluation state using flat O(1) direct arrays.
    // Right after loading (before Play or Scrub), animActive is false so ZERO animation evaluation or per-mesh lookups run.
    struct UvParams
    {
        float transU = 0.0f;
        float transV = 0.0f;
        float rotate = 0.0f;
        float scaleU = 1.0f;
        float scaleV = 1.0f;
    };
    struct MatColorOverride
    {
        uint8_t active = 0;
        bool hasTint = false;
        glm::vec3 tint{ 1.0f };
        bool hasEmissive = false;
        glm::vec3 emissive{ 0.0f };
        bool hasAlpha = false;
        float alpha = 1.0f;
    };
    struct AnimMatSlot
    {
        float localCols[16];
        float worldCols[16];
        float worldZtoYCols[16];
        float normCols[9];
        float normZtoYCols[9];
    };
    struct TrackKeyHints
    {
        uint32_t floatIdx = 0;
        uint32_t posIdx = 0;
        uint32_t rotIdx = 0;
        uint32_t scaleIdx = 0;
    };

    static uint64_t cachedAnimSceneVersion = UINT64_MAX;
    static uint64_t cachedAnimClipVersion = UINT64_MAX;
    static float cachedAnimTime = -1e30f;
    static bool cachedAnimActive = false;

    static std::vector<uint8_t> uvMask;
    static std::vector<glm::mat3> uvMats;
    static std::vector<UvParams> uvParamsBuf;
    static std::vector<int> touchedUvProps;

    static std::vector<uint8_t> glowUvMask;
    static std::vector<glm::mat3> glowUvMats;
    static std::vector<UvParams> glowUvParamsBuf;
    static std::vector<int> touchedGlowUvProps;

    static std::vector<MatColorOverride> matColors;
    static std::vector<int> touchedMatProps;

    static std::vector<GLuint> flipDiffuse;
    static std::vector<int> touchedFlipDiffProps;
    static std::vector<GLuint> flipGlow;
    static std::vector<int> touchedFlipGlowProps;
    static std::vector<GLuint> flipDetail;
    static std::vector<int> touchedFlipDetailProps;

    static std::vector<AnimMatSlot> animNodeSlots;
    static std::vector<uint8_t> nodeIsAnimated;
    static std::vector<uint8_t> nodeHiddenAnim;
    static std::vector<int> touchedHiddenNodes;
    static std::vector<int> touchedAnimNodes;
    static std::vector<TrackKeyHints> trackHints;
    static bool hasAnimatedTransforms = false;
    static bool hasAnimatedVisibility = false;

    auto clearTouchedArrays = [&]() {
        for (int idx : touchedUvProps) {
            if (idx >= 0 && static_cast<size_t>(idx) < uvMask.size()) {
                uvMask[idx] = 0;
                uvParamsBuf[idx] = UvParams{};
            }
        }
        touchedUvProps.clear();

        for (int idx : touchedGlowUvProps) {
            if (idx >= 0 && static_cast<size_t>(idx) < glowUvMask.size()) {
                glowUvMask[idx] = 0;
                glowUvParamsBuf[idx] = UvParams{};
            }
        }
        touchedGlowUvProps.clear();

        for (int idx : touchedMatProps) {
            if (idx >= 0 && static_cast<size_t>(idx) < matColors.size()) {
                matColors[idx] = MatColorOverride{};
            }
        }
        touchedMatProps.clear();

        for (int idx : touchedFlipDiffProps) {
            if (idx >= 0 && static_cast<size_t>(idx) < flipDiffuse.size()) {
                flipDiffuse[idx] = 0;
            }
        }
        touchedFlipDiffProps.clear();

        for (int idx : touchedFlipGlowProps) {
            if (idx >= 0 && static_cast<size_t>(idx) < flipGlow.size()) {
                flipGlow[idx] = 0;
            }
        }
        touchedFlipGlowProps.clear();

        for (int idx : touchedFlipDetailProps) {
            if (idx >= 0 && static_cast<size_t>(idx) < flipDetail.size()) {
                flipDetail[idx] = 0;
            }
        }
        touchedFlipDetailProps.clear();

        for (int idx : touchedAnimNodes) {
            if (idx >= 0 && static_cast<size_t>(idx) < nodeIsAnimated.size()) {
                nodeIsAnimated[idx] = 0;
            }
        }
        touchedAnimNodes.clear();
        for (int idx : touchedHiddenNodes) {
            if (idx >= 0 && static_cast<size_t>(idx) < nodeHiddenAnim.size()) {
                nodeHiddenAnim[idx] = 0;
            }
        }
        touchedHiddenNodes.clear();
        hasAnimatedTransforms = false;
        hasAnimatedVisibility = false;
    };

    if (!animActive) {
        if (cachedAnimActive || cachedAnimSceneVersion != scene.version || cachedAnimClipVersion != scene.animations.animVersion) {
            clearTouchedArrays();
            cachedAnimActive = false;
            cachedAnimSceneVersion = scene.version;
            cachedAnimClipVersion = scene.animations.animVersion;
            cachedAnimTime = -1e30f;
        }
    }
    else {
        const size_t numBlocks = scene.allBlocks.size();
        const size_t numTracks = scene.animations.tracks.size();
        const bool versionChanged = (cachedAnimSceneVersion != scene.version) ||
                                    (cachedAnimClipVersion != scene.animations.animVersion);
        if (versionChanged || uvMask.size() < numBlocks) {
            touchedUvProps.clear();
            touchedGlowUvProps.clear();
            touchedMatProps.clear();
            touchedFlipDiffProps.clear();
            touchedFlipGlowProps.clear();
            touchedFlipDetailProps.clear();
            touchedAnimNodes.clear();
            uvMask.assign(numBlocks, 0);
            uvMats.assign(numBlocks, glm::mat3(1.0f));
            uvParamsBuf.assign(numBlocks, UvParams{});
            glowUvMask.assign(numBlocks, 0);
            glowUvMats.assign(numBlocks, glm::mat3(1.0f));
            glowUvParamsBuf.assign(numBlocks, UvParams{});
            matColors.assign(numBlocks, MatColorOverride{});
            flipDiffuse.assign(numBlocks, 0);
            flipGlow.assign(numBlocks, 0);
            flipDetail.assign(numBlocks, 0);
            animNodeSlots.resize(scene.transformNodes.size());
            nodeIsAnimated.assign(scene.transformNodes.size(), 0);
            trackHints.assign(numTracks, TrackKeyHints{});
        }
        if (trackHints.size() < numTracks) {
            trackHints.resize(numTracks, TrackKeyHints{});
        }

        const bool animDirty = versionChanged || !cachedAnimActive || (cachedAnimTime != animTime);
        if (animDirty) {
            if (!versionChanged) {
                clearTouchedArrays();
            }
            cachedAnimSceneVersion = scene.version;
            cachedAnimClipVersion = scene.animations.animVersion;
            cachedAnimTime = animTime;
            cachedAnimActive = true;
            hasAnimatedTransforms = false;

            auto wrapTrackTime = [&](const SceneAnimationTrack& tr, float kStart, float kEnd) -> float {
                float freq = (std::abs(tr.frequency) > 1e-6f) ? tr.frequency : 1.0f;
                float localT = animTime * freq + tr.phase;
                float kDur = kEnd - kStart;
                if (kDur <= 1e-5f) return kStart;
                uint16_t cycle = (tr.flags >> 1) & 0x3u;
                if (cycle == 0) {
                    float mod = std::fmod(localT - kStart, kDur);
                    if (mod < 0.0f) mod += kDur;
                    return kStart + mod;
                }
                if (cycle == 1) {
                    float mod = std::fmod(localT - kStart, kDur * 2.0f);
                    if (mod < 0.0f) mod += kDur * 2.0f;
                    return (mod <= kDur) ? (kStart + mod) : (kEnd - (mod - kDur));
                }
                return std::clamp(localT, kStart, kEnd);
            };

            auto evalFloatTrack = [&](const SceneAnimationTrack& tr, uint32_t& hint) -> float {
                const auto* kPtr = tr.keys.data();
                const size_t n = tr.keys.size();
                if (n == 0) return 0.0f;
                if (n == 1) return kPtr[0].value;
                float lt = wrapTrackTime(tr, kPtr[0].time, kPtr[n - 1].time);
                if (lt <= kPtr[0].time) { hint = 0; return kPtr[0].value; }
                if (lt >= kPtr[n - 1].time) { hint = static_cast<uint32_t>(n - 2); return kPtr[n - 1].value; }

                size_t idx = hint;
                if (idx + 1 < n && lt >= kPtr[idx].time && lt <= kPtr[idx + 1].time) {
                    // O(1) cache hit
                }
                else if (idx + 2 < n && lt >= kPtr[idx + 1].time && lt <= kPtr[idx + 2].time) {
                    ++idx;
                    hint = static_cast<uint32_t>(idx);
                }
                else {
                    auto it = std::upper_bound(tr.keys.begin(), tr.keys.end(), lt,
                                               [](float t, const AnimKeyPoint& kp) { return t < kp.time; });
                    idx = (it == tr.keys.begin()) ? 0 : static_cast<size_t>((it - tr.keys.begin()) - 1);
                    if (idx + 1 >= n) return kPtr[n - 1].value;
                    hint = static_cast<uint32_t>(idx);
                }

                const auto& a = kPtr[idx];
                const auto& b = kPtr[idx + 1];
                if (tr.interpolation == 5u) return a.value;
                float seg = b.time - a.time;
                float u = (seg > 1e-6f) ? ((lt - a.time) / seg) : 0.0f;
                if (tr.interpolation == 2u) {
                    float u2 = u * u, u3 = u2 * u;
                    return (2.0f * u3 - 3.0f * u2 + 1.0f) * a.value +
                           (u3 - 2.0f * u2 + u) * a.backward +
                           (-2.0f * u3 + 3.0f * u2) * b.value +
                           (u3 - u2) * b.forward;
                }
                return a.value + (b.value - a.value) * u;
            };

            auto applyUvOp = [](UvParams& p, int op, float val) {
                switch (op) {
                    case 0: p.transU = val; break;
                    case 1: p.transV = val; break;
                    case 2: p.rotate = val; break;
                    case 3: p.scaleU = val; break;
                    case 4: p.scaleV = val; break;
                    default: break;
                }
            };

            auto buildUvMat = [](const UvParams& p) -> glm::mat3 {
                float cs = std::cos(p.rotate);
                float sn = std::sin(p.rotate);
                float m00 = cs * p.scaleU;
                float m01 = sn * p.scaleU;
                float m10 = -sn * p.scaleV;
                float m11 = cs * p.scaleV;
                glm::mat3 out(1.0f);
                out[0][0] = m00; out[0][1] = m01; out[0][2] = 0.0f;
                out[1][0] = m10; out[1][1] = m11; out[1][2] = 0.0f;
                out[2][0] = -0.5f * m00 - 0.5f * m10 + 0.5f + p.transU;
                out[2][1] = -0.5f * m01 - 0.5f * m11 + 0.5f + p.transV;
                out[2][2] = 1.0f;
                return out;
            };

            auto findKeyPairIdx = [&](const auto& keys, float lt, uint32_t& hint) -> size_t {
                const auto* kPtr = keys.data();
                const size_t n = keys.size();
                size_t idx = hint;
                if (idx + 1 < n && lt >= kPtr[idx].first && lt <= kPtr[idx + 1].first) {
                    return idx;
                }
                if (idx + 2 < n && lt >= kPtr[idx + 1].first && lt <= kPtr[idx + 2].first) {
                    hint = static_cast<uint32_t>(idx + 1);
                    return idx + 1;
                }
                auto it = std::upper_bound(keys.begin(), keys.end(), lt,
                                           [](float t, const auto& kp) { return t < kp.first; });
                idx = (it == keys.begin()) ? 0 : static_cast<size_t>((it - keys.begin()) - 1);
                hint = static_cast<uint32_t>(idx);
                return idx;
            };

            auto sampleVec3Keys = [&](const SceneAnimationTrack& tr, const std::vector<Vec3KeySample>& keys,
                                      uint32_t interp, const glm::vec3& fallback, uint32_t& hint) -> glm::vec3 {
                const size_t n = keys.size();
                if (n == 0) return fallback;
                const auto* kPtr = keys.data();
                if (n == 1) return kPtr[0].value;
                float lt = wrapTrackTime(tr, kPtr[0].time, kPtr[n - 1].time);
                if (lt <= kPtr[0].time) { hint = 0; return kPtr[0].value; }
                if (lt >= kPtr[n - 1].time) { hint = static_cast<uint32_t>(n - 2); return kPtr[n - 1].value; }

                size_t k = hint;
                if (k + 1 < n && lt >= kPtr[k].time && lt <= kPtr[k + 1].time) {
                    // cache hit
                }
                else if (k + 2 < n && lt >= kPtr[k + 1].time && lt <= kPtr[k + 2].time) {
                    ++k;
                    hint = static_cast<uint32_t>(k);
                }
                else {
                    auto it = std::upper_bound(keys.begin(), keys.end(), lt,
                                               [](float t, const Vec3KeySample& kp) { return t < kp.time; });
                    k = (it == keys.begin()) ? 0 : static_cast<size_t>((it - keys.begin()) - 1);
                    hint = static_cast<uint32_t>(k);
                }
                if (k + 1 >= n) return kPtr[n - 1].value;
                const auto& a = kPtr[k];
                const auto& b = kPtr[k + 1];
                if (interp == 5u) return a.value;
                float seg = b.time - a.time;
                float u = (seg > 1e-6f) ? ((lt - a.time) / seg) : 0.0f;
                if (interp == 2u || interp == 3u) {
                    float u2 = u * u, u3 = u2 * u;
                    return (2.0f * u3 - 3.0f * u2 + 1.0f) * a.value +
                           (u3 - 2.0f * u2 + u) * a.backward +
                           (-2.0f * u3 + 3.0f * u2) * b.value +
                           (u3 - u2) * b.forward;
                }
                return glm::vec3(a.value.x + (b.value.x - a.value.x) * u,
                                 a.value.y + (b.value.y - a.value.y) * u,
                                 a.value.z + (b.value.z - a.value.z) * u);
            };

            auto sampleFloatKeys = [&](const SceneAnimationTrack& tr, const std::vector<FloatKeySample>& keys,
                                       uint32_t interp, float fallback, uint32_t& hint) -> float {
                const size_t n = keys.size();
                if (n == 0) return fallback;
                const auto* kPtr = keys.data();
                if (n == 1) return kPtr[0].value;
                float lt = wrapTrackTime(tr, kPtr[0].time, kPtr[n - 1].time);
                if (lt <= kPtr[0].time) { hint = 0; return kPtr[0].value; }
                if (lt >= kPtr[n - 1].time) { hint = static_cast<uint32_t>(n - 2); return kPtr[n - 1].value; }

                size_t k = hint;
                if (k + 1 < n && lt >= kPtr[k].time && lt <= kPtr[k + 1].time) {
                    // cache hit
                }
                else if (k + 2 < n && lt >= kPtr[k + 1].time && lt <= kPtr[k + 2].time) {
                    ++k;
                    hint = static_cast<uint32_t>(k);
                }
                else {
                    auto it = std::upper_bound(keys.begin(), keys.end(), lt,
                                               [](float t, const FloatKeySample& kp) { return t < kp.time; });
                    k = (it == keys.begin()) ? 0 : static_cast<size_t>((it - keys.begin()) - 1);
                    hint = static_cast<uint32_t>(k);
                }
                if (k + 1 >= n) return kPtr[n - 1].value;
                const auto& a = kPtr[k];
                const auto& b = kPtr[k + 1];
                if (interp == 5u) return a.value;
                float seg = b.time - a.time;
                float u = (seg > 1e-6f) ? ((lt - a.time) / seg) : 0.0f;
                if (interp == 2u || interp == 3u) {
                    float u2 = u * u, u3 = u2 * u;
                    return (2.0f * u3 - 3.0f * u2 + 1.0f) * a.value +
                           (u3 - 2.0f * u2 + u) * a.backward +
                           (-2.0f * u3 + 3.0f * u2) * b.value +
                           (u3 - u2) * b.forward;
                }
                return a.value + (b.value - a.value) * u;
            };

            auto sampleVec3 = [&](const SceneAnimationTrack& tr, const std::vector<std::pair<float, glm::vec3>>& keys,
                                  uint32_t interp, const glm::vec3& fallback, uint32_t& hint) -> glm::vec3 {
                const size_t n = keys.size();
                if (n == 0) return fallback;
                const auto* kPtr = keys.data();
                if (n == 1) return kPtr[0].second;
                float lt = wrapTrackTime(tr, kPtr[0].first, kPtr[n - 1].first);
                if (lt <= kPtr[0].first) { hint = 0; return kPtr[0].second; }
                if (lt >= kPtr[n - 1].first) { hint = static_cast<uint32_t>(n - 2); return kPtr[n - 1].second; }

                size_t k = findKeyPairIdx(keys, lt, hint);
                if (k + 1 >= n) return kPtr[n - 1].second;
                if (interp == 5u) return kPtr[k].second;
                float seg = kPtr[k + 1].first - kPtr[k].first;
                float u = (seg > 1e-6f) ? ((lt - kPtr[k].first) / seg) : 0.0f;
                const glm::vec3& a = kPtr[k].second;
                const glm::vec3& b = kPtr[k + 1].second;
                return glm::vec3(a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u);
            };

            auto sampleFloat = [&](const SceneAnimationTrack& tr, const std::vector<std::pair<float, float>>& keys,
                                   uint32_t interp, float fallback, uint32_t& hint) -> float {
                const size_t n = keys.size();
                if (n == 0) return fallback;
                const auto* kPtr = keys.data();
                if (n == 1) return kPtr[0].second;
                float lt = wrapTrackTime(tr, kPtr[0].first, kPtr[n - 1].first);
                if (lt <= kPtr[0].first) { hint = 0; return kPtr[0].second; }
                if (lt >= kPtr[n - 1].first) { hint = static_cast<uint32_t>(n - 2); return kPtr[n - 1].second; }

                size_t k = findKeyPairIdx(keys, lt, hint);
                if (k + 1 >= n) return kPtr[n - 1].second;
                if (interp == 5u) return kPtr[k].second;
                float seg = kPtr[k + 1].first - kPtr[k].first;
                float u = (seg > 1e-6f) ? ((lt - kPtr[k].first) / seg) : 0.0f;
                return kPtr[k].second + (kPtr[k + 1].second - kPtr[k].second) * u;
            };

            auto sampleQuat = [&](const SceneAnimationTrack& tr, const std::vector<std::pair<float, glm::quat>>& keys,
                                  uint32_t interp, const glm::quat& fallback, uint32_t& hint) -> glm::quat {
                const size_t n = keys.size();
                if (n == 0) return fallback;
                const auto* kPtr = keys.data();
                if (n == 1) return kPtr[0].second;
                float lt = wrapTrackTime(tr, kPtr[0].first, kPtr[n - 1].first);
                if (lt <= kPtr[0].first) { hint = 0; return kPtr[0].second; }
                if (lt >= kPtr[n - 1].first) { hint = static_cast<uint32_t>(n - 2); return kPtr[n - 1].second; }

                size_t k = findKeyPairIdx(keys, lt, hint);
                if (k + 1 >= n) return kPtr[n - 1].second;
                if (interp == 5u) return kPtr[k].second;
                float seg = kPtr[k + 1].first - kPtr[k].first;
                float u = (seg > 1e-6f) ? ((lt - kPtr[k].first) / seg) : 0.0f;

                const glm::quat& q0 = kPtr[k].second;
                glm::quat q1 = kPtr[k + 1].second;
                float dot = q0.w * q1.w + q0.x * q1.x + q0.y * q1.y + q0.z * q1.z;
                if (dot < 0.0f) {
                    q1.w = -q1.w; q1.x = -q1.x; q1.y = -q1.y; q1.z = -q1.z;
                    dot = -dot;
                }
                if (dot > 0.9995f) {
                    float rw = q0.w + (q1.w - q0.w) * u;
                    float rx = q0.x + (q1.x - q0.x) * u;
                    float ry = q0.y + (q1.y - q0.y) * u;
                    float rz = q0.z + (q1.z - q0.z) * u;
                    float invLen = 1.0f / std::sqrt(std::max(rw * rw + rx * rx + ry * ry + rz * rz, 1e-12f));
                    return glm::quat(rw * invLen, rx * invLen, ry * invLen, rz * invLen);
                }
                float theta0 = std::acos(std::clamp(dot, -1.0f, 1.0f));
                float theta = theta0 * u;
                float sinTheta = std::sin(theta);
                float sinTheta0 = std::sin(theta0);
                float s1 = sinTheta / sinTheta0;
                float s0 = std::cos(theta) - dot * s1;
                return glm::quat(s0 * q0.w + s1 * q1.w,
                                 s0 * q0.x + s1 * q1.x,
                                 s0 * q0.y + s1 * q1.y,
                                 s0 * q0.z + s1 * q1.z);
            };

            const auto* tracksPtr = scene.animations.tracks.data();
            const auto* blockToNodePtr = scene.blockToTransformNode.empty() ? nullptr : scene.blockToTransformNode.data();
            const size_t blockToNodeSize = scene.blockToTransformNode.size();
            const auto* tnPtr = scene.transformNodes.empty() ? nullptr : scene.transformNodes.data();
            const size_t numTransformNodes = scene.transformNodes.size();

            if (animNodeSlots.size() < numTransformNodes) {
                animNodeSlots.resize(numTransformNodes);
                nodeIsAnimated.assign(numTransformNodes, 0);
            }
            if (nodeHiddenAnim.size() < numTransformNodes) {
                nodeHiddenAnim.assign(numTransformNodes, 0);
            }

            for (size_t tIdx = 0; tIdx < numTracks; ++tIdx) {
                const auto& tr = tracksPtr[tIdx];
                const int targetIdx = tr.targetBlockIndex;
                if (targetIdx < 0) continue;
                TrackKeyHints& th = trackHints[tIdx];

                if (tr.kind == AnimTrackKind::TextureTransform && !tr.keys.empty() && static_cast<size_t>(targetIdx) < numBlocks) {
                    float val = evalFloatTrack(tr, th.floatIdx);
                    if (tr.textureSlot == 4) {
                        if (!glowUvMask[targetIdx]) {
                            glowUvMask[targetIdx] = 1;
                            touchedGlowUvProps.push_back(targetIdx);
                        }
                        applyUvOp(glowUvParamsBuf[targetIdx], tr.transformOp, val);
                    }
                    else if (tr.textureSlot == 0 || tr.textureSlot == 1 || tr.textureSlot == 2 || tr.textureSlot == 8) {
                        if (!uvMask[targetIdx]) {
                            uvMask[targetIdx] = 1;
                            touchedUvProps.push_back(targetIdx);
                        }
                        applyUvOp(uvParamsBuf[targetIdx], tr.transformOp, val);
                    }
                }
                else if (tr.kind == AnimTrackKind::MaterialAlpha && !tr.keys.empty() && static_cast<size_t>(targetIdx) < numBlocks) {
                    float aVal = std::clamp(evalFloatTrack(tr, th.floatIdx), 0.0f, 1.0f);
                    MatColorOverride& ov = matColors[targetIdx];
                    if (!ov.active) {
                        ov.active = 1;
                        touchedMatProps.push_back(targetIdx);
                    }
                    ov.hasAlpha = true;
                    ov.alpha = aVal;
                }
                else if (tr.kind == AnimTrackKind::MaterialColor && (!tr.colorKeys.empty() || tr.hasColorPose) && static_cast<size_t>(targetIdx) < numBlocks) {
                    glm::vec3 col = tr.colorKeys.empty() ? tr.colorPose : sampleVec3(tr, tr.colorKeys, tr.colorInterp, tr.colorPose, th.posIdx);
                    MatColorOverride& ov = matColors[targetIdx];
                    if (!ov.active) {
                        ov.active = 1;
                        touchedMatProps.push_back(targetIdx);
                    }
                    if (tr.materialColorTarget == 3) {
                        ov.hasEmissive = true;
                        ov.emissive = glm::clamp(col, glm::vec3(0.0f), glm::vec3(1.0f));
                    }
                    else if (tr.materialColorTarget == 1 || tr.materialColorTarget == 0) {
                        ov.hasTint = true;
                        ov.tint = glm::clamp(col, glm::vec3(0.0f), glm::vec3(2.0f));
                    }
                }
                else if (tr.kind == AnimTrackKind::Flipbook && !tr.flipTextureIds.empty() && static_cast<size_t>(targetIdx) < numBlocks) {
                    float frameVal = evalFloatTrack(tr, th.floatIdx);
                    int frameIdx = std::clamp(static_cast<int>(std::floor(frameVal)), 0, static_cast<int>(tr.flipTextureIds.size()) - 1);
                    GLuint fid = tr.flipTextureIds[frameIdx];
                    if (fid != 0) {
                        if (tr.textureSlot == 0) {
                            if (flipDiffuse[targetIdx] == 0) touchedFlipDiffProps.push_back(targetIdx);
                            flipDiffuse[targetIdx] = fid;
                        }
                        else if (tr.textureSlot == 2) {
                            if (flipDetail[targetIdx] == 0) touchedFlipDetailProps.push_back(targetIdx);
                            flipDetail[targetIdx] = fid;
                        }
                        else if (tr.textureSlot == 4) {
                            if (flipGlow[targetIdx] == 0) touchedFlipGlowProps.push_back(targetIdx);
                            flipGlow[targetIdx] = fid;
                        }
                    }
                }
                else if (tr.kind == AnimTrackKind::Path && !tr.pathPosKeys.empty() && numTransformNodes > 0) {
                    if (!blockToNodePtr || static_cast<size_t>(targetIdx) >= blockToNodeSize) continue;
                    int nodeIdx = blockToNodePtr[targetIdx];
                    if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= numTransformNodes) continue;

                    const auto& tn = tnPtr[nodeIdx];
                    float pct = 0.0f;
                    if (!tr.pathPercentKeys.empty()) {
                        pct = sampleFloatKeys(tr, tr.pathPercentKeys, tr.percentInterp, 0.0f, th.scaleIdx);
                    }
                    else {
                        float dur = std::max(tr.stopTime - tr.startTime, 1e-5f);
                        float lt = wrapTrackTime(tr, tr.startTime, tr.stopTime);
                        pct = (lt - tr.startTime) / dur;
                    }
                    const bool isClosedPath = (tr.pathFlags & 0x0002u) == 0u;
                    auto wrapPathPct = [isClosedPath](float p) {
                        return isClosedPath ? (p - std::floor(p)) : std::clamp(p, 0.0f, 1.0f);
                    };
                    pct = wrapPathPct(pct);

                    const auto& pKeys = tr.pathPosKeys;
                    const size_t nP = pKeys.size();
                    auto evalPathPos = [&](float pVal) -> glm::vec3 {
                        if (nP == 1) return pKeys[0].value;
                        float pw = wrapPathPct(pVal);
                        float scaled = pw * static_cast<float>(nP - 1);
                        size_t idx0 = std::min(static_cast<size_t>(std::floor(scaled)), nP - 2);
                        float u = scaled - static_cast<float>(idx0);
                        const auto& a = pKeys[idx0];
                        const auto& b = pKeys[idx0 + 1];
                        if (tr.pathInterp == 2u || tr.pathInterp == 3u) {
                            float u2 = u * u, u3 = u2 * u;
                            return (2.0f * u3 - 3.0f * u2 + 1.0f) * a.value +
                                   (u3 - 2.0f * u2 + u) * a.backward +
                                   (-2.0f * u3 + 3.0f * u2) * b.value +
                                   (u3 - u2) * b.forward;
                        }
                        return a.value + (b.value - a.value) * u;
                    };

                    glm::vec3 pos = evalPathPos(pct);
                    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) pos = tn.bindPos;

                    glm::quat rot = tn.bindRot;
                    const bool doFollow = (tr.pathFlags & 0x0020u) != 0u;
                    if (doFollow && nP >= 2) {
                        const float eps = 0.002f;
                        glm::vec3 pPrev = evalPathPos(pct - eps);
                        glm::vec3 pNext = evalPathPos(pct + eps);
                        glm::vec3 tangent = pNext - pPrev;
                        float tLen = glm::length(tangent);
                        if (tLen > 1e-5f && std::isfinite(tLen)) {
                            tangent /= tLen;
                            if ((tr.pathFlags & 0x0040u) != 0u) {
                                tangent = -tangent;
                            }
                            glm::vec3 worldUp(0.0f, 0.0f, 1.0f);
                            if (std::abs(glm::dot(tangent, worldUp)) > 0.99f) {
                                worldUp = glm::vec3(0.0f, 1.0f, 0.0f);
                            }
                            glm::vec3 ax, ay, az;
                            if (tr.pathFollowAxis == 1) {
                                ay = tangent;
                                ax = glm::normalize(glm::cross(ay, worldUp));
                                az = glm::cross(ax, ay);
                            }
                            else if (tr.pathFollowAxis == 2) {
                                az = tangent;
                                ax = glm::normalize(glm::cross(worldUp, az));
                                ay = glm::cross(az, ax);
                            }
                            else {
                                // Default / followAxis == 0 (X)
                                ax = tangent;
                                ay = glm::normalize(glm::cross(worldUp, ax));
                                az = glm::cross(ax, ay);
                            }
                            glm::quat followRot = glm::quat_cast(glm::mat3(ax, ay, az));
                            if (std::isfinite(followRot.w) && std::isfinite(followRot.x) &&
                                std::isfinite(followRot.y) && std::isfinite(followRot.z)) {
                                rot = glm::normalize(followRot);
                            }
                        }
                    }

                    buildTRS16(animNodeSlots[nodeIdx].localCols, pos.x, pos.y, pos.z,
                               rot.w, rot.x, rot.y, rot.z, tn.bindScale);
                    if (!nodeIsAnimated[nodeIdx]) {
                        nodeIsAnimated[nodeIdx] = 1;
                        touchedAnimNodes.push_back(nodeIdx);
                    }
                    hasAnimatedTransforms = true;
                }
                else if (tr.kind == AnimTrackKind::Visibility && !tr.keys.empty() && numTransformNodes > 0) {
                    if (!blockToNodePtr || static_cast<size_t>(targetIdx) >= blockToNodeSize) continue;
                    int nodeIdx = blockToNodePtr[targetIdx];
                    if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= numTransformNodes) continue;
                    float visVal = evalFloatTrack(tr, th.floatIdx);
                    if (visVal < 0.5f) {
                        if (!nodeHiddenAnim[nodeIdx]) {
                            nodeHiddenAnim[nodeIdx] = 1;
                            touchedHiddenNodes.push_back(nodeIdx);
                        }
                        hasAnimatedVisibility = true;
                    }
                }
                else if (tr.kind == AnimTrackKind::Transform &&
                         (tr.transformKeys.hasAnyKeys() ||
                          tr.transformKeys.hasPosePos ||
                          tr.transformKeys.hasPoseRot ||
                          tr.transformKeys.hasPoseScale) &&
                         numTransformNodes > 0) {
                    if (!blockToNodePtr || static_cast<size_t>(targetIdx) >= blockToNodeSize) continue;
                    int nodeIdx = blockToNodePtr[targetIdx];
                    if (nodeIdx < 0 || static_cast<size_t>(nodeIdx) >= numTransformNodes) continue;

                    const auto& tn = tnPtr[nodeIdx];
                    const auto& tk = tr.transformKeys;
                    glm::vec3 pos = tk.posKeys.empty() ? (tk.hasPosePos ? tk.posePos : tn.bindPos) : sampleVec3Keys(tr, tk.posKeys, tk.posInterp, tn.bindPos, th.posIdx);
                    glm::quat rot;
                    if (!tk.rotKeys.empty()) {
                        rot = sampleQuat(tr, tk.rotKeys, tk.rotInterp, tn.bindRot, th.rotIdx);
                    }
                    else if (tk.hasXyzRot && (!tk.rotXKeys.empty() || !tk.rotYKeys.empty() || !tk.rotZKeys.empty())) {
                        float rx = tk.rotXKeys.empty() ? 0.0f : sampleFloatKeys(tr, tk.rotXKeys, tk.rotXInterp, 0.0f, th.rotIdx);
                        float ry = tk.rotYKeys.empty() ? 0.0f : sampleFloatKeys(tr, tk.rotYKeys, tk.rotYInterp, 0.0f, th.rotIdx);
                        float rz = tk.rotZKeys.empty() ? 0.0f : sampleFloatKeys(tr, tk.rotZKeys, tk.rotZInterp, 0.0f, th.rotIdx);
                        // Gamebryo NiMatrix3::FromEulerAnglesXYZ composes as Rz * Ry * Rx
                        rot = glm::angleAxis(rz, glm::vec3(0.0f, 0.0f, 1.0f)) *
                              glm::angleAxis(ry, glm::vec3(0.0f, 1.0f, 0.0f)) *
                              glm::angleAxis(rx, glm::vec3(1.0f, 0.0f, 0.0f));
                    }
                    else {
                        rot = tk.hasPoseRot ? tk.poseRot : tn.bindRot;
                    }
                    float scl = tk.scaleKeys.empty() ? (tk.hasPoseScale ? tk.poseScale : tn.bindScale) : sampleFloatKeys(tr, tk.scaleKeys, tk.scaleInterp, tn.bindScale, th.scaleIdx);

                    if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) pos = tn.bindPos;
                    if (!std::isfinite(rot.w) || !std::isfinite(rot.x) || !std::isfinite(rot.y) || !std::isfinite(rot.z)) rot = tn.bindRot;
                    if (!std::isfinite(scl) || scl == 0.0f) scl = tn.bindScale;

                    buildTRS16(animNodeSlots[nodeIdx].localCols, pos.x, pos.y, pos.z, rot.w, rot.x, rot.y, rot.z, scl);
                    if (!nodeIsAnimated[nodeIdx]) {
                        nodeIsAnimated[nodeIdx] = 1; // 1 = local animated
                        touchedAnimNodes.push_back(nodeIdx);
                    }
                    hasAnimatedTransforms = true;
                }
            }

            for (int propIdx : touchedUvProps) {
                uvMats[propIdx] = buildUvMat(uvParamsBuf[propIdx]);
            }
            for (int propIdx : touchedGlowUvProps) {
                glowUvMats[propIdx] = buildUvMat(glowUvParamsBuf[propIdx]);
            }

            // Propagate ONLY along animated nodes and their descendants (skips all ~2,700 static nodes!)
            if (hasAnimatedTransforms) {
                uint8_t* animFlags = nodeIsAnimated.data();
                AnimMatSlot* slots = animNodeSlots.data();
                for (size_t i = 0; i < numTransformNodes; ++i) {
                    const int pIdx = tnPtr[i].parentNodeIdx;
                    const bool parentAnim = (pIdx >= 0 && static_cast<size_t>(pIdx) < i && animFlags[pIdx] != 0);
                    const bool selfLocalAnim = (animFlags[i] == 1);
                    if (!selfLocalAnim && !parentAnim) {
                        continue;
                    }

                    const float* localM = selfLocalAnim ? slots[i].localCols : tnPtr[i].bindLocalCols;
                    if (pIdx >= 0 && static_cast<size_t>(pIdx) < i) {
                        const float* parentWorldM = parentAnim ? slots[pIdx].worldCols : tnPtr[pIdx].bindWorldCols;
                        mulMat4_16(slots[i].worldCols, parentWorldM, localM);
                    }
                    else {
                        std::memcpy(slots[i].worldCols, localM, sizeof(float) * 16);
                    }

                    if (!selfLocalAnim) {
                        animFlags[i] = 2; // 2 = inherited animated world transform
                        touchedAnimNodes.push_back(static_cast<int>(i));
                    }

                    applyZtoY16(slots[i].worldZtoYCols, slots[i].worldCols);
                    computeNormalMat9(slots[i].normCols, slots[i].worldCols);
                    applyZtoY9(slots[i].normZtoYCols, slots[i].normCols);
                }
            }

            // Propagate NiVisController hidden state down to descendant nodes
            if (hasAnimatedVisibility) {
                uint8_t* hidFlags = nodeHiddenAnim.data();
                for (size_t i = 0; i < numTransformNodes; ++i) {
                    const int pIdx = tnPtr[i].parentNodeIdx;
                    if (!hidFlags[i] && pIdx >= 0 && static_cast<size_t>(pIdx) < i && hidFlags[pIdx]) {
                        hidFlags[i] = 1;
                        touchedHiddenNodes.push_back(static_cast<int>(i));
                    }
                }
            }
        }
    }

    const bool anyUvAnims = animActive && !touchedUvProps.empty();
    const bool anyGlowUvAnims = animActive && !touchedGlowUvProps.empty();
    const bool anyAnyUvAnims = anyUvAnims || anyGlowUvAnims;
    const bool anyMatColorAnims = animActive && !touchedMatProps.empty();
    const bool anyFlipDiffAnims = animActive && !touchedFlipDiffProps.empty();
    const bool anyFlipGlowAnims = animActive && !touchedFlipGlowProps.empty();
    const bool anyFlipDetailAnims = animActive && !touchedFlipDetailProps.empty();
    const bool anyNodeAnims = animActive && hasAnimatedTransforms;
    const bool anyVisAnims = animActive && hasAnimatedVisibility;
    const uint8_t* nodeHiddenPtr = nodeHiddenAnim.empty() ? nullptr : nodeHiddenAnim.data();
    const int numHiddenSlots = static_cast<int>(nodeHiddenAnim.size());

    // Pre-sorted master mesh lists (built ONCE per scene load / texture bind — ZERO per-frame std::stable_sort!)
    struct OpaqueMasterEntry
    {
        uint32_t meshIdx;
        uint64_t sortKey;
    };
    struct TransparentDrawEntry
    {
        uint32_t meshIdx;
        float viewDepth;
    };

    static uint64_t cachedMasterVersion = UINT64_MAX;
    static bool cachedMasterTexEnabled = true;
    static std::vector<uint32_t> cachedOpaqueOrder;
    static std::vector<uint32_t> cachedTransparentMaster;

    if (cachedMasterVersion != scene.version || cachedMasterTexEnabled != settings.enableTextures) {
        cachedMasterVersion = scene.version;
        cachedMasterTexEnabled = settings.enableTextures;

        std::vector<OpaqueMasterEntry> tempOpaque;
        tempOpaque.reserve(scene.meshes.size());
        cachedTransparentMaster.clear();

        const RenderableMesh* meshesPtr = scene.meshes.data();
        const size_t nMeshes = scene.meshes.size();
        for (size_t i = 0; i < nMeshes; ++i) {
            const RenderableMesh& m = meshesPtr[i];
            if (m.hasAlphaBlend) {
                cachedTransparentMaster.push_back(static_cast<uint32_t>(i));
            }
            else {
                uint64_t nonStdDepth = (!m.depthTest || !m.depthWrite) ? 1ULL : 0ULL;
                uint64_t alphaTestBit = m.hasAlphaTest ? 1ULL : 0ULL;
                uint64_t depthFuncBits = static_cast<uint64_t>(m.depthFunc) & 0xFULL;
                uint64_t texKey = (settings.enableTextures && m.hasTexture) ? static_cast<uint64_t>(m.textureId & 0xFFFFFU) : 0ULL;
                uint64_t glowKey = (settings.enableTextures && m.hasGlowTexture) ? static_cast<uint64_t>(m.glowTextureId & 0xFFFFFU) : 0ULL;
                uint64_t tfKey = static_cast<uint64_t>(m.staticTransformId & 0x3FFF);
                uint64_t key = (nonStdDepth << 63) | (alphaTestBit << 62) | (depthFuncBits << 58) |
                               (texKey << 38) | (glowKey << 18) | tfKey;
                tempOpaque.push_back({ static_cast<uint32_t>(i), key });
            }
        }

        std::stable_sort(tempOpaque.begin(), tempOpaque.end(),
                         [](const OpaqueMasterEntry& a, const OpaqueMasterEntry& b) {
            return a.sortKey < b.sortKey;
        });

        cachedOpaqueOrder.resize(tempOpaque.size());
        for (size_t i = 0; i < tempOpaque.size(); ++i) {
            cachedOpaqueOrder[i] = tempOpaque[i].meshIdx;
        }
    }

    // Cached frustum-culled visible lists (reused at 0.00 ms when camera & scene flags are stationary!)
    static uint64_t cachedVisVersion = UINT64_MAX;
    static uint64_t cachedVisIsolationVersion = UINT64_MAX;
    static bool cachedVisShowHidden = false;
    static bool cachedVisIsolated = false;
    static bool cachedVisTexEnabled = true;
    static bool cachedVisHadNodeAnims = false;
    static float cachedViewProjBaseCols[16]{};
    static std::vector<uint32_t> visibleOpaqueIndices;
    static std::vector<TransparentDrawEntry> visibleTransparent;

    float curViewProjBaseCols[16];
    std::memcpy(curViewProjBaseCols, glm::value_ptr(viewProjBase), sizeof(float) * 16);

    const bool visibilityDirty =
        (cachedVisVersion != scene.version) ||
        (cachedVisIsolationVersion != scene.isolationVersion) ||
        (cachedVisShowHidden != settings.showHidden) ||
        (cachedVisIsolated != scene.isolated) ||
        (cachedVisTexEnabled != settings.enableTextures) ||
        (cachedVisHadNodeAnims != anyNodeAnims) ||
        anyNodeAnims ||
        (std::memcmp(curViewProjBaseCols, cachedViewProjBaseCols, sizeof(float) * 16) != 0);

    const RenderableMesh* meshesData = scene.meshes.data();
    const int numTransformSlots = static_cast<int>(nodeIsAnimated.size());
    const uint8_t* nodeAnimPtr = nodeIsAnimated.empty() ? nullptr : nodeIsAnimated.data();
    const AnimMatSlot* animSlotsPtr = animNodeSlots.empty() ? nullptr : animNodeSlots.data();

    if (visibilityDirty) {
        cachedVisVersion = scene.version;
        cachedVisIsolationVersion = scene.isolationVersion;
        cachedVisShowHidden = settings.showHidden;
        cachedVisIsolated = scene.isolated;
        cachedVisTexEnabled = settings.enableTextures;
        cachedVisHadNodeAnims = anyNodeAnims;
        std::memcpy(cachedViewProjBaseCols, curViewProjBaseCols, sizeof(float) * 16);

        ScalarFrustum frustum;
        frustum.extractFromCols(curViewProjBaseCols);

        const bool isIsolated = scene.isolated;
        const uint8_t* isoMaskPtr = scene.isolatedMask.empty() ? nullptr : scene.isolatedMask.data();
        const size_t isoMaskSize = scene.isolatedMask.size();
        const bool hideHidden = !settings.showHidden && !isIsolated;

        visibleOpaqueIndices.clear();
        visibleOpaqueIndices.reserve(cachedOpaqueOrder.size());
        const uint32_t* opaqueOrdPtr = cachedOpaqueOrder.data();
        const size_t nOpaqueMaster = cachedOpaqueOrder.size();

        for (size_t k = 0; k < nOpaqueMaster; ++k) {
            const uint32_t idx = opaqueOrdPtr[k];
            if (isIsolated && (!isoMaskPtr || idx >= isoMaskSize || isoMaskPtr[idx] == 0)) continue;
            const RenderableMesh& m = meshesData[idx];
            if (hideHidden && m.isHidden) continue;
            const bool isAnimMesh = (m.skin != nullptr) ||
                                    (anyNodeAnims && m.transformNodeIdx >= 0 &&
                                     m.transformNodeIdx < numTransformSlots &&
                                     nodeAnimPtr[m.transformNodeIdx] != 0);
            if (!isAnimMesh && m.hasValidBounds &&
                !frustum.intersectsAABB(m.worldMin.x, m.worldMin.y, m.worldMin.z,
                                        m.worldMax.x, m.worldMax.y, m.worldMax.z)) {
                continue;
            }
            visibleOpaqueIndices.push_back(idx);
        }

        visibleTransparent.clear();
        visibleTransparent.reserve(cachedTransparentMaster.size());
        const uint32_t* transMasterPtr = cachedTransparentMaster.data();
        const size_t nTransMaster = cachedTransparentMaster.size();
        const float* vbCols = glm::value_ptr(viewBase);
        const float vb02 = vbCols[2], vb12 = vbCols[6], vb22 = vbCols[10], vb32 = vbCols[14];

        for (size_t k = 0; k < nTransMaster; ++k) {
            const uint32_t idx = transMasterPtr[k];
            if (isIsolated && (!isoMaskPtr || idx >= isoMaskSize || isoMaskPtr[idx] == 0)) continue;
            const RenderableMesh& m = meshesData[idx];
            if (hideHidden && m.isHidden) continue;
            const bool isAnimMesh = (m.skin != nullptr) ||
                                    (anyNodeAnims && m.transformNodeIdx >= 0 &&
                                     m.transformNodeIdx < numTransformSlots &&
                                     nodeAnimPtr[m.transformNodeIdx] != 0);
            if (!isAnimMesh && m.hasValidBounds &&
                !frustum.intersectsAABB(m.worldMin.x, m.worldMin.y, m.worldMin.z,
                                        m.worldMax.x, m.worldMax.y, m.worldMax.z)) {
                continue;
            }
            const float viewDepth = -(vb02 * m.worldCenter.x + vb12 * m.worldCenter.y + vb22 * m.worldCenter.z + vb32);
            visibleTransparent.push_back({ idx, viewDepth });
        }

        if (visibleTransparent.size() > 1) {
            std::stable_sort(visibleTransparent.begin(), visibleTransparent.end(),
                             [meshesData](const TransparentDrawEntry& a, const TransparentDrawEntry& b) {
                const RenderableMesh& ma = meshesData[a.meshIdx];
                const RenderableMesh& mb = meshesData[b.meshIdx];

                // Draw order buckets:
                // 0: depth-writing alpha-blended meshes (e.g. water base, alpha-blended walls)
                // 1: non-depth-writing alpha-blended large surfaces (lake water/caustics planes)
                // 2: non-depth-writing alpha-blended local overlays (shoreline foam strips, decals, mist)
                // 3: additive overlays (glow flares, sparkles)
                auto getBucket = [](const RenderableMesh& m) -> int {
                    if (m.isAdditive) return 3;
                    if (m.depthWrite) return 0;
                    if (m.hasValidBounds) {
                        const float spanX = m.worldMax.x - m.worldMin.x;
                        const float spanY = m.worldMax.y - m.worldMin.y;
                        const float maxHorizSpan = (spanX > spanY) ? spanX : spanY;
                        if (maxHorizSpan > 2500.0f) return 1;
                    }
                    return 2;
                };
                const int bucketA = getBucket(ma);
                const int bucketB = getBucket(mb);
                if (bucketA != bucketB) return bucketA < bucketB;

                // Within the same bucket, sort back-to-front with stable meshIdx tie-breaker
                const float diff = a.viewDepth - b.viewDepth;
                if (std::abs(diff) > 1e-2f) return diff > 0.0f;
                return a.meshIdx < b.meshIdx;
            });
        }
    }

    // State cache to avoid redundant OpenGL driver calls
    GLuint boundTexId = 0;
    GLuint boundGlowTexId = 0;
    GLuint boundDetailTexId = 0;
    int currentHasTexture = -1;
    int currentHasGlowTexture = -1;
    int currentHasDetailTexture = -1;
    float currentAlphaCutoff = -999.0f;
    int currentIsAdditive = -1;
    bool currentDepthTest = true;
    GLenum currentDepthFunc = GL_LEQUAL;
    bool currentDepthWrite = true;
    glm::vec3 currentMeshColor(-1.0f);
    int lastTransformKey = -999999; // >= 0: staticTransformId, < -1: -(2 + animated transformNodeIdx)

    int currentUvAnimFlags = 0;
    int lastUvPropIdx = -1;
    int lastGlowUvPropIdx = -1;
    glm::vec3 currentMatTint(1.0f);
    glm::vec3 currentMatEmissive(0.0f);
    float currentMatAlpha = 1.0f;

    glUniform1i(uniforms.uvAnimFlags, 0);
    glUniform3f(uniforms.materialTint, 1.0f, 1.0f, 1.0f);
    glUniform3f(uniforms.materialEmissive, 0.0f, 0.0f, 0.0f);
    glUniform1f(uniforms.materialAlpha, 1.0f);
    glUniform1i(uniforms.isSkinned, 0);

    const int numBlockSlots = static_cast<int>(uvMask.size());
    const uint8_t* uvMaskPtr = uvMask.empty() ? nullptr : uvMask.data();
    const glm::mat3* uvMatsPtr = uvMats.empty() ? nullptr : uvMats.data();
    const uint8_t* glowUvMaskPtr = glowUvMask.empty() ? nullptr : glowUvMask.data();
    const glm::mat3* glowUvMatsPtr = glowUvMats.empty() ? nullptr : glowUvMats.data();
    const MatColorOverride* matColorsPtr = matColors.empty() ? nullptr : matColors.data();
    const GLuint* flipDiffPtr = flipDiffuse.empty() ? nullptr : flipDiffuse.data();
    const GLuint* flipGlowPtr = flipGlow.empty() ? nullptr : flipGlow.data();
    const GLuint* flipDetailPtr = flipDetail.empty() ? nullptr : flipDetail.data();

    // Bind the single shared scene VAO ONCE for the entire frame
    const bool useSharedVao = (scene.sharedVao != 0);
    GLuint boundVao = 0;
    if (useSharedVao) {
        glBindVertexArray(scene.sharedVao);
        boundVao = scene.sharedVao;
    }

    // Persistent MultiDraw batch buffers for consecutive same-state opaque meshes
    static std::vector<GLsizei> batchCounts;
    static std::vector<const void*> batchOffsets;
    batchCounts.clear();
    batchOffsets.clear();

    auto flushMultiDrawBatch = [&]() {
        if (batchCounts.empty()) return;
        if (batchCounts.size() == 1) {
            glDrawElements(GL_TRIANGLES, batchCounts[0], GL_UNSIGNED_INT, batchOffsets[0]);
        }
        else {
            glMultiDrawElements(GL_TRIANGLES, batchCounts.data(), GL_UNSIGNED_INT,
                                batchOffsets.data(), static_cast<GLsizei>(batchCounts.size()));
        }
        batchCounts.clear();
        batchOffsets.clear();
    };

    const bool rotZtoY = settings.rotateZtoY;
    const bool texEnabled = settings.enableTextures;

    // Camera basis for NiBillboardNode orientation (in final OpenGL world space)
    const float* viewCols = glm::value_ptr(view);
    const glm::vec3 camRight(viewCols[0], viewCols[4], viewCols[8]);
    const glm::vec3 camUp(viewCols[1], viewCols[5], viewCols[9]);
    const glm::vec3 camBack(viewCols[2], viewCols[6], viewCols[10]);
    const glm::vec3 camEye = camera.getEyePosition();
    const glm::vec3 worldUp = rotZtoY ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);

    auto drawOrBatchMesh = [&](const RenderableMesh& mesh, float targetCutoff, int targetAdditive, bool allowMultiDraw) {
        const bool isMeshSkinned = (mesh.skin != nullptr && !mesh.skin->boneNodeIndices.empty() &&
                                    !mesh.vertices.empty() && !mesh.indices.empty());
        if (isMeshSkinned) {
            allowMultiDraw = false;
        }
        const bool meshAnim = anyNodeAnims && mesh.transformNodeIdx >= 0 &&
                              mesh.transformNodeIdx < numTransformSlots &&
                              nodeAnimPtr[mesh.transformNodeIdx] != 0;
        const bool isBB = mesh.isBillboard;
        // Billboards always use a unique dynamic transform key (never merged into static MultiDraw batches)
        const int tfKey = isBB ? (-1000000 - mesh.blockIndex) : (meshAnim ? (-2 - mesh.transformNodeIdx) : mesh.staticTransformId);

        int targetUvFlags = 0;
        const int tpIdx = mesh.texturingPropBlockIndex;
        const bool validTp = anyAnyUvAnims && (tpIdx >= 0 && tpIdx < numBlockSlots);
        if (validTp) {
            if (anyUvAnims && uvMaskPtr[tpIdx] != 0) targetUvFlags |= 1;
            if (anyGlowUvAnims && glowUvMaskPtr[tpIdx] != 0) targetUvFlags |= 2;
        }

        glm::vec3 targetTint(1.0f);
        glm::vec3 targetEmissive(0.0f);
        float targetMatAlpha = 1.0f;
        if (anyMatColorAnims) {
            const int mpIdx = mesh.materialPropBlockIndex;
            if (mpIdx >= 0 && mpIdx < numBlockSlots && matColorsPtr[mpIdx].active != 0) {
                const MatColorOverride& ov = matColorsPtr[mpIdx];
                if (ov.hasTint) targetTint = ov.tint;
                if (ov.hasEmissive) targetEmissive = ov.emissive;
                if (ov.hasAlpha) targetMatAlpha = ov.alpha;
            }
        }

        GLuint effectiveTexId = mesh.textureId;
        GLuint effectiveGlowTexId = mesh.glowTextureId;
        GLuint effectiveDetailTexId = mesh.detailTextureId;
        if (anyFlipDiffAnims && tpIdx >= 0 && tpIdx < numBlockSlots) {
            GLuint fid = flipDiffPtr[tpIdx];
            if (fid != 0) effectiveTexId = fid;
        }
        if (anyFlipGlowAnims && tpIdx >= 0 && tpIdx < numBlockSlots) {
            GLuint fgid = flipGlowPtr[tpIdx];
            if (fgid != 0) effectiveGlowTexId = fgid;
        }
        if (anyFlipDetailAnims && tpIdx >= 0 && tpIdx < numBlockSlots) {
            GLuint fdid = flipDetailPtr[tpIdx];
            if (fdid != 0) effectiveDetailTexId = fdid;
        }

        const bool texActive = (texEnabled && effectiveTexId != 0 && (mesh.hasTexture || anyFlipDiffAnims));
        const int hasTexInt = texActive ? 1 : 0;
        const bool glowActive = (texEnabled && effectiveGlowTexId != 0 && (mesh.hasGlowTexture || anyFlipGlowAnims));
        const int hasGlowInt = glowActive ? 1 : 0;
        const bool detailActive = (texEnabled && effectiveDetailTexId != 0 && (mesh.hasDetailTexture || anyFlipDetailAnims));
        const int hasDetailInt = detailActive ? 1 : 0;
        const float effectiveCutoff = texActive ? (targetCutoff > 0.005f ? targetCutoff : 0.005f) : targetCutoff;
        const bool targetDepthWrite = mesh.depthWrite && (targetAdditive == 0);

        const bool stateChanged =
            (tfKey != lastTransformKey) ||
            (targetUvFlags != currentUvAnimFlags) ||
            ((targetUvFlags & 1) != 0 && tpIdx != lastUvPropIdx) ||
            ((targetUvFlags & 2) != 0 && tpIdx != lastGlowUvPropIdx) ||
            (anyMatColorAnims && (targetTint.x != currentMatTint.x || targetTint.y != currentMatTint.y || targetTint.z != currentMatTint.z ||
                                  targetEmissive.x != currentMatEmissive.x || targetEmissive.y != currentMatEmissive.y || targetEmissive.z != currentMatEmissive.z ||
                                  targetMatAlpha != currentMatAlpha)) ||
            (hasTexInt != currentHasTexture) ||
            (texActive && effectiveTexId != boundTexId) ||
            (!texActive && (mesh.baseColor.x != currentMeshColor.x || mesh.baseColor.y != currentMeshColor.y || mesh.baseColor.z != currentMeshColor.z)) ||
            (hasGlowInt != currentHasGlowTexture) ||
            (glowActive && effectiveGlowTexId != boundGlowTexId) ||
            (hasDetailInt != currentHasDetailTexture) ||
            (detailActive && effectiveDetailTexId != boundDetailTexId) ||
            (effectiveCutoff != currentAlphaCutoff) ||
            (targetAdditive != currentIsAdditive) ||
            (mesh.depthTest != currentDepthTest) ||
            (mesh.depthTest && mesh.depthFunc != currentDepthFunc) ||
            (targetDepthWrite != currentDepthWrite);

        if (stateChanged) {
            flushMultiDrawBatch();

            if (tfKey != lastTransformKey) {
                const float* modelPtr = nullptr;
                const float* normPtr = nullptr;
                float bbModel[16];
                float bbNorm[9];
                if (isBB) {
                    const float* srcM = nullptr;
                    if (meshAnim) {
                        const AnimMatSlot& slot = animSlotsPtr[mesh.transformNodeIdx];
                        srcM = rotZtoY ? slot.worldZtoYCols : slot.worldCols;
                    }
                    else {
                        srcM = rotZtoY ? mesh.modelMatZtoYCols : mesh.modelMatCols;
                    }
                    const glm::vec3 pos(srcM[12], srcM[13], srcM[14]);
                    const float scale = std::sqrt(srcM[0] * srcM[0] + srcM[1] * srcM[1] + srcM[2] * srcM[2]);
                    glm::vec3 r = camRight;
                    glm::vec3 u = camUp;
                    glm::vec3 b = camBack;
                    // ROTATE_ABOUT_UP (1) / BSROTATE_ABOUT_UP (5): lock vertical axis to world up
                    if (mesh.billboardMode == 1 || mesh.billboardMode == 5) {
                        glm::vec3 toCam = camEye - pos;
                        toCam -= worldUp * glm::dot(toCam, worldUp);
                        float len = glm::length(toCam);
                        if (len > 1e-5f) {
                            b = toCam / len;
                            u = worldUp;
                            r = glm::normalize(glm::cross(u, b));
                        }
                    }
                    bbModel[0]  = r.x * scale; bbModel[1]  = r.y * scale; bbModel[2]  = r.z * scale; bbModel[3]  = 0.0f;
                    bbModel[4]  = u.x * scale; bbModel[5]  = u.y * scale; bbModel[6]  = u.z * scale; bbModel[7]  = 0.0f;
                    bbModel[8]  = b.x * scale; bbModel[9]  = b.y * scale; bbModel[10] = b.z * scale; bbModel[11] = 0.0f;
                    bbModel[12] = pos.x;       bbModel[13] = pos.y;       bbModel[14] = pos.z;       bbModel[15] = 1.0f;

                    bbNorm[0] = r.x; bbNorm[1] = r.y; bbNorm[2] = r.z;
                    bbNorm[3] = u.x; bbNorm[4] = u.y; bbNorm[5] = u.z;
                    bbNorm[6] = b.x; bbNorm[7] = b.y; bbNorm[8] = b.z;
                    modelPtr = bbModel;
                    normPtr = bbNorm;
                }
                else if (meshAnim) {
                    const AnimMatSlot& slot = animSlotsPtr[mesh.transformNodeIdx];
                    modelPtr = rotZtoY ? slot.worldZtoYCols : slot.worldCols;
                    normPtr = rotZtoY ? slot.normZtoYCols : slot.normCols;
                }
                else {
                    modelPtr = rotZtoY ? mesh.modelMatZtoYCols : mesh.modelMatCols;
                    normPtr = rotZtoY ? mesh.normalMatZtoYCols : mesh.normalMatCols;
                }
                glUniformMatrix4fv(uniforms.model, 1, GL_FALSE, modelPtr);
                glUniformMatrix3fv(uniforms.normalMatrix, 1, GL_FALSE, normPtr);
                lastTransformKey = tfKey;
            }

            if (anyAnyUvAnims) {
                if ((targetUvFlags & 1) != 0 && tpIdx != lastUvPropIdx) {
                    glUniformMatrix3fv(uniforms.uvTransform, 1, GL_FALSE, glm::value_ptr(uvMatsPtr[tpIdx]));
                    lastUvPropIdx = tpIdx;
                }
                if ((targetUvFlags & 2) != 0 && tpIdx != lastGlowUvPropIdx) {
                    glUniformMatrix3fv(uniforms.glowUvTransform, 1, GL_FALSE, glm::value_ptr(glowUvMatsPtr[tpIdx]));
                    lastGlowUvPropIdx = tpIdx;
                }
                if (targetUvFlags != currentUvAnimFlags) {
                    glUniform1i(uniforms.uvAnimFlags, targetUvFlags);
                    currentUvAnimFlags = targetUvFlags;
                }
            }

            if (anyMatColorAnims) {
                if (targetTint != currentMatTint) {
                    glUniform3fv(uniforms.materialTint, 1, glm::value_ptr(targetTint));
                    currentMatTint = targetTint;
                }
                if (targetEmissive != currentMatEmissive) {
                    glUniform3fv(uniforms.materialEmissive, 1, glm::value_ptr(targetEmissive));
                    currentMatEmissive = targetEmissive;
                }
                if (targetMatAlpha != currentMatAlpha) {
                    glUniform1f(uniforms.materialAlpha, targetMatAlpha);
                    currentMatAlpha = targetMatAlpha;
                }
            }

            if (hasTexInt != currentHasTexture) {
                glUniform1i(uniforms.hasTexture, hasTexInt);
                currentHasTexture = hasTexInt;
            }
            if (texActive) {
                if (effectiveTexId != boundTexId) {
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, effectiveTexId);
                    boundTexId = effectiveTexId;
                }
            }
            else if (mesh.baseColor != currentMeshColor) {
                glUniform3fv(uniforms.meshColor, 1, glm::value_ptr(mesh.baseColor));
                currentMeshColor = mesh.baseColor;
            }

            if (hasGlowInt != currentHasGlowTexture) {
                glUniform1i(uniforms.hasGlowTexture, hasGlowInt);
                currentHasGlowTexture = hasGlowInt;
            }
            if (glowActive && effectiveGlowTexId != boundGlowTexId) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, effectiveGlowTexId);
                boundGlowTexId = effectiveGlowTexId;
            }

            if (hasDetailInt != currentHasDetailTexture) {
                glUniform1i(uniforms.hasDetailTexture, hasDetailInt);
                currentHasDetailTexture = hasDetailInt;
            }
            if (detailActive) {
                if (effectiveDetailTexId != boundDetailTexId) {
                    glActiveTexture(GL_TEXTURE4);
                    glBindTexture(GL_TEXTURE_2D, effectiveDetailTexId);
                    boundDetailTexId = effectiveDetailTexId;
                }
                glUniform2fv(uniforms.detailUvScale, 1, glm::value_ptr(mesh.detailUvScale));
                glUniform2fv(uniforms.detailUvTranslate, 1, glm::value_ptr(mesh.detailUvTranslate));
            }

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
            if (targetDepthWrite != currentDepthWrite) {
                glDepthMask(targetDepthWrite ? GL_TRUE : GL_FALSE);
                currentDepthWrite = targetDepthWrite;
            }
        }

        if (isMeshSkinned) {
            flushMultiDrawBatch();
            auto& sd = *mesh.skin;
            if (sd.skinVao == 0) {
                glGenVertexArrays(1, &sd.skinVao);
                glBindVertexArray(sd.skinVao);

                glGenBuffers(1, &sd.skinVbo);
                glBindBuffer(GL_ARRAY_BUFFER, sd.skinVbo);
                glBufferData(GL_ARRAY_BUFFER, mesh.vertices.size() * sizeof(Vertex),
                             mesh.vertices.data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, position));
                glEnableVertexAttribArray(1);
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));
                glEnableVertexAttribArray(2);
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, texCoords));
                glEnableVertexAttribArray(3);
                glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, color));

                glGenBuffers(1, &sd.boneIndicesVbo);
                glBindBuffer(GL_ARRAY_BUFFER, sd.boneIndicesVbo);
                glBufferData(GL_ARRAY_BUFFER, sd.vertexBoneIndices.size() * sizeof(glm::uvec4),
                             sd.vertexBoneIndices.data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray(4);
                glVertexAttribIPointer(4, 4, GL_UNSIGNED_INT, sizeof(glm::uvec4), (void*)0);

                glGenBuffers(1, &sd.boneWeightsVbo);
                glBindBuffer(GL_ARRAY_BUFFER, sd.boneWeightsVbo);
                glBufferData(GL_ARRAY_BUFFER, sd.vertexBoneWeights.size() * sizeof(glm::vec4),
                             sd.vertexBoneWeights.data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray(5);
                glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(glm::vec4), (void*)0);

                glGenBuffers(1, &sd.skinEbo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sd.skinEbo);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, mesh.indices.size() * sizeof(uint32_t),
                             mesh.indices.data(), GL_STATIC_DRAW);
            }
            else if (boundVao != sd.skinVao) {
                glBindVertexArray(sd.skinVao);
            }
            boundVao = sd.skinVao;

            constexpr size_t MAX_BONES = 96;
            const size_t numBones = std::min(sd.boneNodeIndices.size(), MAX_BONES);
            const size_t totalTN = scene.transformNodes.size();
            const SceneTransformNode* tnBase = scene.transformNodes.data();
            glm::mat4 meshWorld(1.0f);
            if (mesh.transformNodeIdx >= 0 && static_cast<size_t>(mesh.transformNodeIdx) < totalTN) {
                if (anyNodeAnims && mesh.transformNodeIdx < numTransformSlots && nodeAnimPtr[mesh.transformNodeIdx] != 0) {
                    std::memcpy(glm::value_ptr(meshWorld), animNodeSlots[mesh.transformNodeIdx].worldCols, sizeof(float) * 16);
                }
                else {
                    std::memcpy(glm::value_ptr(meshWorld), tnBase[mesh.transformNodeIdx].bindWorldCols, sizeof(float) * 16);
                }
            }
            else {
                meshWorld = mesh.transform;
            }
            const glm::mat4 preSkin = meshWorld * sd.rootToSkin;
            static std::vector<glm::mat4> skinPalette;
            skinPalette.resize(numBones);
            for (size_t b = 0; b < numBones; ++b) {
                int bnIdx = sd.boneNodeIndices[b];
                glm::mat4 boneWorld(1.0f);
                if (bnIdx >= 0 && static_cast<size_t>(bnIdx) < totalTN) {
                    if (anyNodeAnims && bnIdx < numTransformSlots && nodeAnimPtr[bnIdx] != 0) {
                        std::memcpy(glm::value_ptr(boneWorld), animNodeSlots[bnIdx].worldCols, sizeof(float) * 16);
                    }
                    else {
                        std::memcpy(glm::value_ptr(boneWorld), tnBase[bnIdx].bindWorldCols, sizeof(float) * 16);
                    }
                }
                skinPalette[b] = preSkin * boneWorld * sd.invBindPoses[b];
            }

            static const glm::mat4 zToYModel = glm::mat4(
                glm::vec4(1, 0, 0, 0),
                glm::vec4(0, 0, -1, 0),
                glm::vec4(0, 1, 0, 0),
                glm::vec4(0, 0, 0, 1));
            static const glm::mat3 zToYNorm = glm::mat3(zToYModel);
            static const glm::mat4 identModel(1.0f);
            static const glm::mat3 identNorm(1.0f);

            const glm::mat4& mRef = rotZtoY ? zToYModel : identModel;
            const glm::mat3& nRef = rotZtoY ? zToYNorm : identNorm;
            glUniformMatrix4fv(uniforms.model, 1, GL_FALSE, glm::value_ptr(mRef));
            glUniformMatrix3fv(uniforms.normalMatrix, 1, GL_FALSE, glm::value_ptr(nRef));
            glUniform1i(uniforms.isSkinned, 1);
            if (numBones > 0) {
                glUniformMatrix4fv(uniforms.boneMatrices, static_cast<GLsizei>(numBones), GL_FALSE, glm::value_ptr(skinPalette[0]));
            }
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.indexCount), GL_UNSIGNED_INT, 0);
            glUniform1i(uniforms.isSkinned, 0);
            lastTransformKey = -999999;
            if (useSharedVao) {
                glBindVertexArray(scene.sharedVao);
                boundVao = scene.sharedVao;
            }
        }
        else if (useSharedVao) {
            const void* idxOffsetPtr = reinterpret_cast<const void*>(mesh.sharedIndexByteOffset);
            if (allowMultiDraw) {
                batchCounts.push_back(static_cast<GLsizei>(mesh.indexCount));
                batchOffsets.push_back(idxOffsetPtr);
            }
            else {
                glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.indexCount), GL_UNSIGNED_INT, idxOffsetPtr);
            }
        }
        else {
            if (mesh.vao != boundVao) {
                glBindVertexArray(mesh.vao);
                boundVao = mesh.vao;
            }
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(mesh.indexCount), GL_UNSIGNED_INT, nullptr);
        }
    };

    // Pass 1: Opaque meshes (already pre-sorted by texture + staticTransformId, drawn via MultiDraw batches)
    glDisable(GL_BLEND);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE);
    currentDepthWrite = true;

    const uint32_t* visOpaquePtr = visibleOpaqueIndices.data();
    const size_t nVisOpaque = visibleOpaqueIndices.size();
    for (size_t i = 0; i < nVisOpaque; ++i) {
        const RenderableMesh& m = meshesData[visOpaquePtr[i]];
        if (!m.visible) continue;
        if (!m.hasTexture && m.hasMaterial && m.materialAlpha <= 0.001f) continue;
        if (anyVisAnims && m.transformNodeIdx >= 0 && m.transformNodeIdx < numHiddenSlots && nodeHiddenPtr[m.transformNodeIdx]) continue;
        const float cutoff = m.hasAlphaTest ? (m.alphaTestRef > 0.001f ? m.alphaTestRef : 0.001f) : 0.0f;
        drawOrBatchMesh(m, cutoff, 0, useSharedVao);
    }
    flushMultiDrawBatch();

    // Pass 2: Transparent / blended meshes (sorted back-to-front)
    if (!visibleTransparent.empty()) {
        glEnable(GL_BLEND);

        GLenum curSrc = 0, curDest = 0;
        bool cullingDisabledForAdditive = false;
        bool polyOffsetActive = false;

        const TransparentDrawEntry* visTransPtr = visibleTransparent.data();
        const size_t nVisTrans = visibleTransparent.size();
        for (size_t i = 0; i < nVisTrans; ++i) {
            const RenderableMesh& m = meshesData[visTransPtr[i].meshIdx];
            if (!m.visible) continue;
            if (!m.hasTexture && m.hasMaterial && m.materialAlpha <= 0.001f) continue;
            if (anyVisAnims && m.transformNodeIdx >= 0 && m.transformNodeIdx < numHiddenSlots && nodeHiddenPtr[m.transformNodeIdx]) continue;

            if (m.srcBlend != curSrc || m.destBlend != curDest) {
                glBlendFunc(m.srcBlend, m.destBlend);
                curSrc = m.srcBlend;
                curDest = m.destBlend;
            }

            if (m.isAdditive) {
                if (!cullingDisabledForAdditive) {
                    glDisable(GL_CULL_FACE);
                    cullingDisabledForAdditive = true;
                }
            }
            else if (cullingDisabledForAdditive) {
                if (settings.culling) glEnable(GL_CULL_FACE);
                else glDisable(GL_CULL_FACE);
                cullingDisabledForAdditive = false;
            }

            const bool needsPolyOffset = (m.hasAlphaBlend && !m.hasAlphaTest && !m.isAdditive);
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

            if (m.hasAlphaBlend) {
                glUniform1i(uniforms.envMapMode, 0);
            }
            const float cutoff = m.hasAlphaTest ? m.alphaTestRef : 0.0f;
            drawOrBatchMesh(m, cutoff, m.isAdditive ? 1 : 0, false);
        }

        if (polyOffsetActive) {
            glDisable(GL_POLYGON_OFFSET_FILL);
        }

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

    // Pass 3: Deterministic particle system simulation & billboard rendering (only active during playback/scrub)
    if (animActive && !scene.particleSystems.empty() && particleVao != 0) {
        glEnable(GL_BLEND);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glUniform1i(uniforms.uvAnimFlags, 0);
        glUniform1i(uniforms.hasGlowTexture, 0);
        glUniform1i(uniforms.hasDetailTexture, 0);
        glUniform1i(uniforms.envMapMode, 0);
        glUniform3f(uniforms.materialEmissive, 0.0f, 0.0f, 0.0f);
        glUniform1f(uniforms.materialAlpha, 1.0f);
    glUniform1i(uniforms.isSkinned, 0);
        glUniform1f(uniforms.alphaCutoff, 0.01f);
        glBindVertexArray(particleVao);

        auto hash01 = [](uint32_t s) -> float {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return static_cast<float>(s & 0x00FFFFFFu) / 16777216.0f;
        };

        for (const auto& ps : scene.particleSystems) {
            if (anyVisAnims && ps.transformNodeIdx >= 0 && ps.transformNodeIdx < numHiddenSlots && nodeHiddenPtr[ps.transformNodeIdx]) continue;
            const bool hasTex = (texEnabled && ps.textureId != 0);
            if (!hasTex) continue;

            glUniform1i(uniforms.hasTexture, 1);
            glUniform1i(uniforms.isAdditive, ps.isAdditive ? 1 : 0);
            glBlendFunc(ps.isAdditive ? GL_ONE : GL_SRC_ALPHA, ps.isAdditive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, ps.textureId);

            glm::vec3 basePos = ps.worldPosition;
            if (anyNodeAnims && ps.transformNodeIdx >= 0 && ps.transformNodeIdx < numTransformSlots && nodeAnimPtr[ps.transformNodeIdx]) {
                const float* wm = animSlotsPtr[ps.transformNodeIdx].worldCols;
                basePos = glm::vec3(wm[12], wm[13], wm[14]);
            }
            const uint32_t count = std::min<uint32_t>(ps.maxParticles, 64u);
            for (uint32_t p = 0; p < count; ++p) {
                uint32_t seed = static_cast<uint32_t>(ps.blockIndex * 73856093u) ^ (p * 19349663u + 17u);
                float r0 = hash01(seed);
                float r1 = hash01(seed + 1u);
                float r2 = hash01(seed + 2u);
                float r3 = hash01(seed + 3u);
                float r4 = hash01(seed + 4u);

                float life = std::max(0.2f, ps.lifeSpan + (r0 - 0.5f) * ps.lifeSpanVar);
                float age = std::fmod(animTime + r1 * life, life);
                if (age < 0.0f) age += life;
                float u = age / life;

                glm::vec3 offset((r2 - 0.5f) * ps.boxSize.x, (r3 - 0.5f) * ps.boxSize.y, (r4 - 0.5f) * ps.boxSize.z);
                float spd = ps.speed + (r1 - 0.5f) * ps.speedVar;
                glm::vec3 vel(0.0f, 0.0f, spd);
                glm::vec3 nifPos = basePos + offset + vel * age + 0.5f * ps.gravityDir * ps.gravityStrength * age * age;
                glm::vec3 worldPos = rotZtoY ? glm::vec3(nifPos.x, nifPos.z, -nifPos.y) : nifPos;

                float fade = std::sin(u * 3.14159265f);
                float sz = std::max(0.5f, ps.initialSize + (r0 - 0.5f) * ps.sizeVar) * (0.65f + 0.35f * fade);
                float m[16] = {
                    camRight.x * sz, camRight.y * sz, camRight.z * sz, 0.0f,
                    camUp.x * sz,    camUp.y * sz,    camUp.z * sz,    0.0f,
                    camBack.x * sz,  camBack.y * sz,  camBack.z * sz,  0.0f,
                    worldPos.x,      worldPos.y,      worldPos.z,      1.0f
                };
                float n[9] = {
                    camRight.x, camRight.y, camRight.z,
                    camUp.x,    camUp.y,    camUp.z,
                    camBack.x,  camBack.y,  camBack.z
                };
                glUniformMatrix4fv(uniforms.model, 1, GL_FALSE, m);
                glUniformMatrix3fv(uniforms.normalMatrix, 1, GL_FALSE, n);
                glUniform3f(uniforms.materialTint, ps.color.r * fade, ps.color.g * fade, ps.color.b * fade);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            }
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        if (settings.culling) glEnable(GL_CULL_FACE);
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

    // Draw 3D wireframe light gizmos when enabled
    if (settings.showLightGizmos && !scene.lights.empty() && lightGizmoVao != 0 && lineShader.id != 0) {
        glm::vec3 sceneExtent = scene.getEffectiveMaxBound() - scene.getEffectiveMinBound();
        float sceneDiag = glm::length(sceneExtent);
        float gizmoScale = std::clamp(sceneDiag * 0.015f, 4.0f, 40.0f);

        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_BLEND);

        lineShader.use();
        glLineWidth(1.5f);
        glBindVertexArray(lightGizmoVao);

        for (const auto& light : scene.lights) {
            if (light.type == SceneLightType::Ambient) continue;
            glm::mat4 gModel = glm::translate(glm::mat4(1.0f), light.worldPosition);
            if (light.type == SceneLightType::Directional) {
                // Orient local +X axis along light.worldDirection
                glm::vec3 xAxis = glm::normalize(light.worldDirection);
                glm::vec3 upRef = (std::abs(xAxis.z) < 0.99f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                glm::vec3 yAxis = glm::normalize(glm::cross(upRef, xAxis));
                glm::vec3 zAxis = glm::cross(xAxis, yAxis);
                glm::mat4 rot(1.0f);
                rot[0] = glm::vec4(xAxis, 0.0f);
                rot[1] = glm::vec4(yAxis, 0.0f);
                rot[2] = glm::vec4(zAxis, 0.0f);
                gModel = gModel * rot;
            }
            gModel = glm::scale(gModel, glm::vec3(gizmoScale));
            glm::mat4 gMvp = viewProjBase * gModel;

            glm::vec3 col = light.enabled ? glm::max(light.diffuseColor, glm::vec3(0.25f)) : glm::vec3(0.35f);
            glUniformMatrix4fv(lineMvpLoc, 1, GL_FALSE, glm::value_ptr(gMvp));
            glUniform4f(lineColorLoc, col.r, col.g, col.b, 1.0f);
            glDrawArrays(GL_LINES, 0, light.type == SceneLightType::Directional ? 36 : 30);
        }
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
