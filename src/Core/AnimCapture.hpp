#pragma once
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

class SceneData;
class OrbitCamera;
class Framebuffer;
class SceneRenderer;
struct RenderSettings;

struct AnimCaptureSession
{
    bool active = false;
    bool isGif = true;
    bool turntableMode = false;
    int fps = 30;
    int width = 0;
    int height = 0;
    int frameIdx = 0;
    int totalFrames = 0;
    float startTime = 0.0f;
    float stopTime = 1.0f;
    float prevTime = 0.0f;
    bool prevPlaying = false;
    bool prevHasPlayed = false;
    bool prevTurntable = false;
    float prevYaw = 0.0f;
    std::string outPath;
    FILE* pipe = nullptr;
    std::vector<uint8_t> rgbaBuf;

    ~AnimCaptureSession() { abort(); }

    bool start(const std::string& outputPath,
               bool asGif,
               int targetFps,
               float overrideDuration,
               bool forceTurntable,
               SceneData& sceneData,
               OrbitCamera& camera,
               const Framebuffer& fbo,
               std::string& outError);

    // Renders & writes one frame. Returns true when finished (success or failure).
    bool stepFrame(SceneRenderer& renderer,
                   SceneData& sceneData,
                   OrbitCamera& camera,
                   Framebuffer& fbo,
                   const RenderSettings& renderSettings,
                   int& outExitCode);

    void abort();
};
