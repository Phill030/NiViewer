#include "Core/CliRunner.hpp"
#include "Core/AnimCapture.hpp"
#include "Core/Camera.hpp"
#include "Core/Framebuffer.hpp"
#include "Core/SceneTypes.hpp"
#include "AssetExtraction/FbxExporter.hpp"
#include "AssetExtraction/KfLoader.hpp"
#include "AssetExtraction/KfmParser.hpp"
#include "AssetExtraction/MeshExtractor.hpp"
#include "AssetExtraction/TextureManager.hpp"
#include "Rendering/SceneRenderer.hpp"
#include <Core/NiFile.hpp>

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

namespace CliRunner
{
namespace
{
struct CliOptions
{
    bool showHelp = false;
    std::string inputNif;
    std::string texDir;
    bool hashFallback = false;
    std::string animPath;
    std::string clipSelector;

    std::string exportFbxPath;
    FbxExportOptions fbxOpts{};

    std::string screenshotPath;
    bool transparentBg = false;

    std::string exportGifPath;
    std::string exportMp4Path;
    int width = 1280;
    int height = 720;
    int fps = 30;
    float duration = -1.0f;
    bool turntable = false;
    bool hasYaw = false;
    bool hasPitch = false;
    float yaw = 45.0f;
    float pitch = 25.0f;
    int bgPreset = 0;

    bool hasHeadlessAction() const {
        return showHelp || !exportFbxPath.empty() || !screenshotPath.empty() ||
               !exportGifPath.empty() || !exportMp4Path.empty();
    }
};

void printHelp() {
    std::cout
        << "NiViewer v1.0 — Gamebryo/NIF Viewer & Headless Exporter\n\n"
        << "Usage:\n"
        << "  NiViewer.exe [file.nif]                         Launch GUI\n"
        << "  NiViewer.exe -i <file.nif> [export options]     Run headless CLI\n\n"
        << "General:\n"
        << "  -h, --help                 Show this help message\n"
        << "  -i, --input <path.nif>     Input NIF file\n"
        << "  --tex-dir <dir>            Custom texture search directory\n"
        << "  --hash-fallback            Enable hashless texture name fallback\n"
        << "  --anim <path.kf|.kfm>      Load external animation file\n"
        << "  --clip <index|name>        Select KFM animation clip\n\n"
        << "FBX Export:\n"
        << "  --export-fbx <out.fbx>     Export scene to FBX 7.4 (bind pose, no animations)\n"
        << "  --no-skin                  Exclude skeleton/skinning\n"
        << "  --no-detail                Exclude detail textures\n"
        << "  --no-lights                Exclude lights\n"
        << "  --recenter                 Recenter geometry to origin\n"
        << "  --include-hidden           Include hidden meshes\n"
        << "  --blender-script           Generate companion Blender setup script (.py)\n\n"
        << "Screenshot / Video / GIF Capture:\n"
        << "  --screenshot <out.png>     Render a PNG screenshot\n"
        << "  --transparent              Save screenshot with transparent background\n"
        << "  --export-gif <out.gif>     Capture clip or 360° turntable as GIF (<=640px, <=15fps)\n"
        << "  --export-mp4 <out.mp4>     Capture clip or 360° turntable as MP4 (H.264)\n"
        << "  --width <px>               Render width (default: 1280)\n"
        << "  --height <px>              Render height (default: 720)\n"
        << "  --fps <n>                  Capture FPS (default: 30, GIF capped at 15)\n"
        << "  --duration <sec>           Override capture duration (max 29s)\n"
        << "  --turntable                Enable full 360° turntable rotation\n"
        << "  --yaw <deg>                Set camera yaw angle\n"
        << "  --pitch <deg>              Set camera pitch angle\n"
        << "  --bg <0..4>                Background preset (0=Slate,1=Midnight,2=Gray,3=Black,4=Magenta)\n";
}

bool parseArgs(int argc, char** argv, CliOptions& opts, std::string& outErr) {
    auto needVal = [&](int& idx, const char* flag, std::string& dst) -> bool {
        if (idx + 1 >= argc) {
            outErr = std::string("Missing value for ") + flag;
            return false;
        }
        dst = argv[++idx];
        return true;
    };

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") { opts.showHelp = true; }
        else if (arg == "-i" || arg == "--input") { if (!needVal(i, arg.c_str(), opts.inputNif)) return false; }
        else if (arg == "--tex-dir") { if (!needVal(i, arg.c_str(), opts.texDir)) return false; }
        else if (arg == "--hash-fallback") { opts.hashFallback = true; }
        else if (arg == "--anim") { if (!needVal(i, arg.c_str(), opts.animPath)) return false; }
        else if (arg == "--clip") { if (!needVal(i, arg.c_str(), opts.clipSelector)) return false; }
        else if (arg == "--export-fbx") { if (!needVal(i, arg.c_str(), opts.exportFbxPath)) return false; }
        else if (arg == "--no-skin") { opts.fbxOpts.includeSkin = false; }
        else if (arg == "--no-detail") { opts.fbxOpts.includeDetailTextures = false; }
        else if (arg == "--no-lights") { opts.fbxOpts.includeLights = false; }
        else if (arg == "--recenter") { opts.fbxOpts.recenterSelected = true; }
        else if (arg == "--include-hidden") { opts.fbxOpts.includeHidden = true; }
        else if (arg == "--blender-script") { opts.fbxOpts.generateBlenderScript = true; }
        else if (arg == "--screenshot") { if (!needVal(i, arg.c_str(), opts.screenshotPath)) return false; }
        else if (arg == "--transparent") { opts.transparentBg = true; }
        else if (arg == "--export-gif") { if (!needVal(i, arg.c_str(), opts.exportGifPath)) return false; }
        else if (arg == "--export-mp4") { if (!needVal(i, arg.c_str(), opts.exportMp4Path)) return false; }
        else if (arg == "--width") { std::string v; if (!needVal(i, arg.c_str(), v)) return false; opts.width = std::clamp(std::atoi(v.c_str()), 16, 4096); }
        else if (arg == "--height") { std::string v; if (!needVal(i, arg.c_str(), v)) return false; opts.height = std::clamp(std::atoi(v.c_str()), 16, 4096); }
        else if (arg == "--fps") { std::string v; if (!needVal(i, arg.c_str(), v)) return false; opts.fps = std::clamp(std::atoi(v.c_str()), 10, 60); }
        else if (arg == "--duration") { std::string v; if (!needVal(i, arg.c_str(), v)) return false; opts.duration = static_cast<float>(std::atof(v.c_str())); }
        else if (arg == "--turntable") { opts.turntable = true; }
        else if (arg == "--yaw") { std::string v; if (!needVal(i, arg.c_str(), v)) return false; opts.yaw = static_cast<float>(std::atof(v.c_str())); opts.hasYaw = true; }
        else if (arg == "--pitch") { std::string v; if (!needVal(i, arg.c_str(), v)) return false; opts.pitch = static_cast<float>(std::atof(v.c_str())); opts.hasPitch = true; }
        else if (arg == "--bg") { std::string v; if (!needVal(i, arg.c_str(), v)) return false; opts.bgPreset = std::clamp(std::atoi(v.c_str()), 0, 4); }
        else if (!arg.empty() && arg[0] != '-' && opts.inputNif.empty()) { opts.inputNif = arg; }
        else { outErr = "Unknown option: " + arg; return false; }
    }
    return true;
}
} // namespace

std::optional<int> tryRunHeadless(int argc, char** argv, std::string& outInitialGuiFile) {
    if (argc <= 1) return std::nullopt;

    CliOptions opts;
    std::string parseErr;
    if (!parseArgs(argc, argv, opts, parseErr)) {
        std::cerr << "CLI error: " << parseErr << "\nUse --help for usage.\n";
        return 1;
    }

    if (opts.showHelp) {
        printHelp();
        return 0;
    }

    if (!opts.hasHeadlessAction()) {
        outInitialGuiFile = opts.inputNif;
        return std::nullopt;
    }

    if (opts.inputNif.empty() || !fs::is_regular_file(opts.inputNif)) {
        std::cerr << "CLI error: input NIF file not found: " << opts.inputNif << "\n";
        return 1;
    }

    if (!glfwInit()) {
        std::cerr << "CLI error: failed to initialize GLFW\n";
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    GLFWwindow* window = glfwCreateWindow(opts.width, opts.height, "NiViewer CLI", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        std::cerr << "CLI error: failed to create headless OpenGL context\n";
        return 1;
    }
    glfwMakeContextCurrent(window);
    if (!gladLoadGL(reinterpret_cast<GLADloadfunc>(glfwGetProcAddress))) {
        glfwDestroyWindow(window);
        glfwTerminate();
        std::cerr << "CLI error: failed to initialize GLAD\n";
        return 1;
    }

    int exitCode = 0;
    {
        TextureManager texMgr;
        texMgr.init();
        texMgr.setAllowHashFallback(opts.hashFallback);

        SceneRenderer renderer;
        renderer.init();

        Framebuffer fbo;
        fbo.init(opts.width, opts.height);

        RenderSettings rs;
        rs.bgPreset = opts.bgPreset;
        rs.fallbackHashlessTextures = opts.hashFallback;
        rs.showFloorGrid = false;

        SceneData sceneData;
        OrbitCamera camera;

        try {
            NiFile nif(opts.inputNif);
            std::string modelDir = fs::path(opts.inputNif).parent_path().string();
            sceneData = MeshExtractor::extractScene(nif, true);
            texMgr.loadSceneTextures(nif, sceneData, opts.texDir, modelDir);
            camera.frameBounds(sceneData.getEffectiveMinBound(), sceneData.getEffectiveMaxBound(), rs.rotateZtoY);
            if (opts.hasYaw) camera.yaw = opts.yaw;
            if (opts.hasPitch) camera.pitch = opts.pitch;
            camera.turntableEnabled = opts.turntable;
        }
        catch (const std::exception& e) {
            std::cerr << "CLI error: failed to load NIF: " << e.what() << "\n";
            fbo.cleanup();
            glfwDestroyWindow(window);
            glfwTerminate();
            return 1;
        }

        // Optional external animation (.kf / .kfm)
        if (!opts.animPath.empty()) {
            std::string ext = fs::path(opts.animPath).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            std::string animErr;
            if (ext == ".kfm") {
                KfmFile kfm;
                if (!KfmParser::parse(opts.animPath, kfm, animErr) || kfm.animations.empty()) {
                    std::cerr << "CLI error: failed to parse KFM: " << animErr << "\n";
                    exitCode = 1;
                }
                else {
                    int clipIdx = 0;
                    if (!opts.clipSelector.empty()) {
                        bool matched = false;
                        for (int i = 0; i < static_cast<int>(kfm.animations.size()); ++i) {
                            if (kfm.animations[i].sequenceName == opts.clipSelector ||
                                std::to_string(kfm.animations[i].eventCode) == opts.clipSelector) {
                                clipIdx = i;
                                matched = true;
                                break;
                            }
                        }
                        if (!matched) clipIdx = std::clamp(std::atoi(opts.clipSelector.c_str()), 0, static_cast<int>(kfm.animations.size()) - 1);
                    }
                    std::string kfPath = KfmParser::resolveRelativePath(kfm.sourcePath, kfm.animations[clipIdx].kfPath);
                    if (!KfLoader::loadIntoScene(kfPath, sceneData, animErr)) {
                        std::cerr << "CLI error: failed to bind KF: " << animErr << "\n";
                        exitCode = 1;
                    }
                }
            }
            else if (!KfLoader::loadIntoScene(opts.animPath, sceneData, animErr)) {
                std::cerr << "CLI error: failed to bind KF: " << animErr << "\n";
                exitCode = 1;
            }
        }

        // 1. FBX export
        if (exitCode == 0 && !opts.exportFbxPath.empty()) {
            std::vector<const RenderableMesh*> toExport;
            toExport.reserve(sceneData.meshes.size());
            for (const auto& m : sceneData.meshes) {
                if (!m.visible) continue;
                if (m.isHidden && !opts.fbxOpts.includeHidden) continue;
                toExport.push_back(&m);
            }
            std::string fbxErr;
            size_t texCount = 0;
            bool ok = FbxExporter::exportMeshes(opts.exportFbxPath, toExport, rs.rotateZtoY,
                                                opts.fbxOpts.recenterSelected, fbxErr, &texCount,
                                                &sceneData, opts.fbxOpts);
            if (!ok) {
                std::cerr << "CLI error: FBX export failed: " << fbxErr << "\n";
                exitCode = 1;
            }
            else {
                std::cout << "Exported FBX: " << opts.exportFbxPath << " (" << texCount << " textures)\n";
            }
        }

        // 2. Screenshot
        if (exitCode == 0 && !opts.screenshotPath.empty()) {
            RenderSettings tmp = rs;
            if (opts.transparentBg) {
                tmp.bgPreset = -1;
                tmp.clearColor[0] = tmp.clearColor[1] = tmp.clearColor[2] = tmp.clearColor[3] = 0.0f;
            }
            renderer.render(sceneData, camera, fbo, tmp);
            std::string pngErr;
            if (!FbxExporter::saveFramebufferToPng(fbo.textureColor, opts.screenshotPath, pngErr, opts.transparentBg)) {
                std::cerr << "CLI error: screenshot failed: " << pngErr << "\n";
                exitCode = 1;
            }
            else {
                std::cout << "Saved screenshot: " << opts.screenshotPath << "\n";
            }
        }

        // 3. GIF / MP4 capture
        auto runCapture = [&](const std::string& outPath, bool isGif) {
            if (exitCode != 0 || outPath.empty()) return;
            AnimCaptureSession cap;
            std::string capErr;
            if (!cap.start(outPath, isGif, opts.fps, opts.duration, opts.turntable, sceneData, camera, fbo, capErr)) {
                std::cerr << "CLI error: capture failed: " << capErr << "\n";
                exitCode = 1;
                return;
            }
            int rc = 0;
            while (!cap.stepFrame(renderer, sceneData, camera, fbo, rs, rc)) {}
            if (rc != 0) {
                std::cerr << "CLI error: ffmpeg exited with code " << rc << "\n";
                exitCode = 1;
            }
            else {
                std::cout << "Saved " << (isGif ? "GIF: " : "MP4: ") << outPath << "\n";
            }
        };
        runCapture(opts.exportGifPath, true);
        runCapture(opts.exportMp4Path, false);

        sceneData.clear();
        fbo.cleanup();
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return exitCode;
}

} // namespace CliRunner
