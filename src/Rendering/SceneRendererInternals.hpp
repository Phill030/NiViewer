#pragma once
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
uniform vec3 materialSpecular;
uniform float materialShininess;
uniform float materialAlpha;
uniform bool useNormalsColor;
uniform int debugViewMode; // 0=Lit, 1=Normals, 2=VertexColors, 3=UVChecker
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
    int mode = (useNormalsColor && debugViewMode == 0) ? 1 : debugViewMode;
    if (mode == 1) {
        vec3 norm = normalize(Normal);
        FragColor = vec4(norm * 0.5 + 0.5, 1.0);
        return;
    }
    if (mode == 2) {
        FragColor = vec4(VertexColor.rgb, 1.0);
        return;
    }
    if (mode == 3) {
        vec2 uv = TexCoords * 12.0;
        float cx = floor(uv.x);
        float cy = floor(uv.y);
        float checker = mod(cx + cy, 2.0);
        vec3 c0 = vec3(0.18, 0.20, 0.24);
        vec3 c1 = vec3(0.84, 0.87, 0.92);
        vec3 col = mix(c0, c1, checker);
        col = mix(col, vec3(clamp(fract(TexCoords.x), 0.0, 1.0), clamp(fract(TexCoords.y), 0.0, 1.0), 0.35), 0.25);
        FragColor = vec4(col, 1.0);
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
        bool hasSpec = (materialSpecular.r + materialSpecular.g + materialSpecular.b) > 0.01;
        vec3 V = (hasSpec || envMapMode != 0) ? normalize(cameraPos - WorldPos) : vec3(0.0, 0.0, 1.0);
        vec3 N = (dot(norm, V) >= 0.0) ? norm : -norm;
        float shininess = max(materialShininess, 1.0);

        if (hasSceneLights != 0) {
            vec3 totalLight = sceneAmbient;
            vec3 totalSpec = vec3(0.0);

            for (int i = 0; i < numDirLights; ++i) {
                vec3 L = dirLightDirs[i];
                float ndl = max(dot(norm, L), 0.0);
                totalLight += dirLightAmbient[i] + dirLightDiffuse[i] * ndl;
                if (hasSpec && ndl > 0.0) {
                    vec3 H = normalize(L + V);
                    float sp = pow(max(dot(N, H), 0.0), shininess);
                    totalSpec += dirLightDiffuse[i] * sp;
                }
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
                    if (hasSpec && ndl > 0.0 && atten > 0.04) {
                        vec3 H = normalize(L + V);
                        float sp = pow(max(dot(N, H), 0.0), shininess);
                        totalSpec += pointLightDiffuse[i] * (sp * min(atten, 1.0));
                    }
                    if (totalLight.r >= 1.0 && totalLight.g >= 1.0 && totalLight.b >= 1.0 &&
                        (!hasSpec || (totalSpec.r >= 2.4 && totalSpec.g >= 2.4 && totalSpec.b >= 2.4))) break;
                }
            }

            totalLight = clamp(totalLight, vec3(0.0), vec3(1.0));
            // Keep Blinn-Phong specular subtle so low-gloss Gamebryo terrain/stone doesn't blow out
            vec3 specContrib = hasSpec ? clamp(totalSpec * materialSpecular * 0.12, vec3(0.0), vec3(0.28)) : vec3(0.0);
            vec3 shaded = base * totalLight + specContrib + emissiveContrib + glow;
            if (envMapMode != 0 && finalColor.a > 0.05) {
                float ndv = abs(dot(norm, V));
                vec3 R = reflect(-V, N);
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
            vec3 specContrib = vec3(0.0);
            if (hasSpec && d > 0.0) {
                vec3 H = normalize(negLightDir + V);
                float sp = pow(max(dot(N, H), 0.0), shininess);
                specContrib = materialSpecular * (sp * 0.45);
            }
            vec3 shaded = base * (0.35 + lightIntensity * 0.65) + specContrib + emissiveContrib + glow;
            if (envMapMode != 0 && finalColor.a > 0.05) {
                float ndv = abs(dot(norm, V));
                vec3 R = reflect(-V, N);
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
