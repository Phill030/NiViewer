#pragma once
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <memory>
#include "Core/SceneTypes.hpp"
#include "Core/Shader.hpp"
#include "Core/Camera.hpp"
#include "Core/Framebuffer.hpp"

struct RenderSettings
{
    bool wireframe = false;
    bool culling = false;
    bool rotateZtoY = true;
    bool useNormalsColor = false;
    int debugViewMode = 0; // 0=Lit, 1=Normals, 2=VertexColors, 3=UVChecker
    bool wireframeOverlay = false;
    bool showBoundingBox = true;
    bool enableTextures = true;
    bool fallbackHashlessTextures = false;
    bool showHidden = false;
    bool useSceneLights = true;
    bool showLightGizmos = false;
    bool showEmitterGizmos = false;
    bool showSkeletonOverlay = false;
    bool showBoneNames = false;
    int selectedLightIndex = -1;
    int selectedEmitterIndex = -1;
    int selectedBoneBlockIndex = -1;
    bool showFloorGrid = true;
    int bgPreset = 0; // 0=Dark Slate, 1=Midnight, 2=Neutral Gray, 3=Black, 4=Magenta
    bool vsync = true;
    float clearColor[4] = { 0.11f, 0.12f, 0.15f, 1.0f };
    glm::vec3 lightDir = glm::vec3(-0.4f, -1.0f, -0.6f);
};

struct RenderUniforms
{
    static constexpr int MAX_DIR_LIGHTS = 8;
    static constexpr int MAX_POINT_LIGHTS = 32;

    GLint viewProj = -1;
    GLint model = -1;
    GLint normalMatrix = -1;
    GLint uvTransform = -1;
    GLint glowUvTransform = -1;
    GLint uvAnimFlags = -1;
    GLint negLightDir = -1;
    GLint useNormalsColor = -1;
    GLint debugViewMode = -1;
    GLint diffuseTexture = -1;
    GLint glowTexture = -1;
    GLint detailTexture = -1;
    GLint hasTexture = -1;
    GLint hasGlowTexture = -1;
    GLint hasDetailTexture = -1;
    GLint detailUvScale = -1;
    GLint detailUvTranslate = -1;
    GLint envCubeMap = -1;
    GLint envSphereMap = -1;
    GLint envMapMode = -1;
    GLint cameraPos = -1;
    GLint meshColor = -1;
    GLint materialTint = -1;
    GLint materialEmissive = -1;
    GLint materialSpecular = -1;
    GLint materialShininess = -1;
    GLint materialAlpha = -1;
    GLint isSkinned = -1;
    GLint boneMatrices = -1;
    GLint isAdditive = -1;
    GLint alphaCutoff = -1;

    GLint hasSceneLights = -1;
    GLint sceneAmbient = -1;

    GLint numDirLights = -1;
    GLint dirLightDirs = -1;
    GLint dirLightDiffuse = -1;
    GLint dirLightAmbient = -1;

    GLint numPointLights = -1;
    GLint pointLightPos = -1;
    GLint pointLightDiffuse = -1;
    GLint pointLightAmbient = -1;
    GLint pointLightAtten = -1;

    void init(GLuint prog);
};

class SceneRenderer
{
public:
    SceneRenderer();
    ~SceneRenderer();

    bool init();
    void render(const SceneData& scene, const OrbitCamera& camera, Framebuffer& fbo, const RenderSettings& settings);

    static int pickMesh(const SceneData& scene,
                        const OrbitCamera& camera,
                        int viewportWidth,
                        int viewportHeight,
                        float mouseX,
                        float mouseY,
                        const RenderSettings& settings);

    Shader& getShader() { return shader; }
    bool getNodeWorldPos(int nodeIdx, glm::vec3& outPos) const;

private:
    Shader shader;
    RenderUniforms uniforms;
    std::vector<glm::vec3> m_lastNodeWorldPositions;

    // Wireframe bounding box renderer for selected object
    Shader lineShader;
    GLint lineMvpLoc = -1;
    GLint lineColorLoc = -1;
    GLuint bboxVao = 0;
    GLuint bboxVbo = 0;
    GLuint gridVao = 0;
    GLuint gridVbo = 0;
    int gridVertexCount = 0;
    GLuint particleVao = 0;
    GLuint particleVbo = 0;
};
