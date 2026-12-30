#include "Core/AnimCapture.hpp"
#include "Core/SceneTypes.hpp"
#include "Core/Camera.hpp"
#include "Core/Framebuffer.hpp"
#include "Rendering/SceneRenderer.hpp"
#include <glad/gl.h>
#include <algorithm>
#include <cmath>

bool AnimCaptureSession::start(const std::string& outputPath,
                               bool asGif,
                               int targetFps,
                               float overrideDuration,
                               bool forceTurntable,
                               SceneData& sceneData,
                               OrbitCamera& camera,
                               const Framebuffer& fbo,
                               std::string& outError) {
    if (active) {
        outError = "A capture is already in progress.";
        return false;
    }

    auto& anim = sceneData.animations;
    const bool hasAnim = !anim.empty();
    const bool useTurntable = forceTurntable || camera.turntableEnabled;
    if (!hasAnim && !useTurntable) {
        outError = "No animation clip loaded. Enable Turntable to record a 360° spin.";
        return false;
    }

    const int w = fbo.width;
    const int h = fbo.height;
    if (w < 16 || h < 16) {
        outError = "Viewport is too small to capture.";
        return false;
    }

    int clampedFps = std::clamp(targetFps, 10, 60);
    if (asGif && clampedFps > 15) {
        clampedFps = 15;
    }

    float startT = anim.startTime;
    float stopT = (anim.stopTime > anim.startTime) ? anim.stopTime : (startT + 1.0f);
    if (hasAnim && anim.hasLoopRange && anim.loopEnd > anim.loopStart + 0.01f) {
        startT = std::clamp(anim.loopStart, anim.startTime, stopT);
        stopT = std::clamp(anim.loopEnd, startT + 0.01f, stopT);
    }

    float duration = (overrideDuration > 0.0f)
        ? std::clamp(overrideDuration, 0.1f, 29.0f)
        : (hasAnim
            ? std::clamp(stopT - startT, 0.1f, 29.0f)
            : std::clamp(360.0f / std::max(std::abs(camera.turntableSpeed), 18.0f), 2.0f, 20.0f));

    int count = std::clamp(static_cast<int>(std::round(duration * static_cast<float>(clampedFps))), 2, 1800);

    char cmd[1024];
    if (asGif) {
        snprintf(cmd, sizeof(cmd),
                 "ffmpeg -y -f rawvideo -pix_fmt rgba -s %dx%d -r %d -i - "
                 "-vf \"vflip,scale='min(640,iw)':-1:flags=lanczos,split[s0][s1];"
                 "[s0]palettegen=max_colors=128:reserve_transparent=0:stats_mode=diff[p];"
                 "[s1][p]paletteuse=dither=bayer:bayer_scale=5:diff_mode=rectangle\" "
                 "-loop 0 \"%s\"",
                 w, h, clampedFps, outputPath.c_str());
    }
    else {
        snprintf(cmd, sizeof(cmd),
                 "ffmpeg -y -f rawvideo -pix_fmt rgba -s %dx%d -r %d -i - "
                 "-vf \"vflip,scale=trunc(iw/2)*2:trunc(ih/2)*2\" "
                 "-c:v libx264 -preset fast -crf 18 -pix_fmt yuv420p -movflags +faststart \"%s\"",
                 w, h, clampedFps, outputPath.c_str());
    }

#ifdef _WIN32
    FILE* p = _popen(cmd, "wb");
#else
    FILE* p = popen(cmd, "w");
#endif
    if (!p) {
        outError = "Failed to launch ffmpeg (is ffmpeg on PATH?)";
        return false;
    }

    active = true;
    isGif = asGif;
    turntableMode = useTurntable;
    fps = clampedFps;
    width = w;
    height = h;
    frameIdx = 0;
    totalFrames = count;
    startTime = startT;
    stopTime = stopT;
    prevTime = anim.currentTime;
    prevPlaying = anim.playing;
    prevHasPlayed = anim.hasPlayed;
    prevTurntable = camera.turntableEnabled;
    prevYaw = camera.yaw;
    outPath = outputPath;
    pipe = p;
    rgbaBuf.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);

    anim.playing = false;
    if (turntableMode) {
        camera.turntableEnabled = false;
    }
    return true;
}

bool AnimCaptureSession::stepFrame(SceneRenderer& renderer,
                                   SceneData& sceneData,
                                   OrbitCamera& camera,
                                   Framebuffer& fbo,
                                   const RenderSettings& renderSettings,
                                   int& outExitCode) {
    outExitCode = 0;
    if (!active || !pipe) return true;

    // Divide by totalFrames (not totalFrames - 1) so frame 0 and 360° never duplicate at the loop seam.
    const float u = static_cast<float>(frameIdx) / static_cast<float>(totalFrames);
    if (turntableMode) {
        camera.yaw = prevYaw + u * 360.0f;
    }
    if (!sceneData.animations.empty()) {
        sceneData.animations.currentTime = startTime + u * (stopTime - startTime);
        sceneData.animations.playing = false;
        sceneData.animations.hasPlayed = true;
    }

    renderer.render(sceneData, camera, fbo, renderSettings);

    if (fbo.width == width && fbo.height == height) {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo.fbo);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgbaBuf.data());
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        fwrite(rgbaBuf.data(), 1, rgbaBuf.size(), pipe);
    }

    frameIdx++;
    if (frameIdx >= totalFrames) {
#ifdef _WIN32
        outExitCode = _pclose(pipe);
#else
        outExitCode = pclose(pipe);
#endif
        pipe = nullptr;
        active = false;
        rgbaBuf.clear();
        sceneData.animations.currentTime = prevTime;
        sceneData.animations.playing = prevPlaying;
        sceneData.animations.hasPlayed = prevHasPlayed;
        camera.turntableEnabled = prevTurntable;
        camera.yaw = prevYaw;
        return true;
    }
    return false;
}

void AnimCaptureSession::abort() {
    if (pipe) {
#ifdef _WIN32
        _pclose(pipe);
#else
        pclose(pipe);
#endif
        pipe = nullptr;
    }
    active = false;
    rgbaBuf.clear();
}
