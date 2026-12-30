#include <glad/gl.h>
#include <GLFW/glfw3.h>

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>
#include <IconsFontAwesome6.h>

#include <Core/NiFile.hpp>
#include "Core/SceneTypes.hpp"
#include "Core/Camera.hpp"
#include "Core/Framebuffer.hpp"
#include "Core/FileDialogs.hpp"
#include "Core/AnimCapture.hpp"
#include "Core/CliRunner.hpp"
#include "AssetExtraction/MeshExtractor.hpp"
#include "AssetExtraction/FbxExporter.hpp"
#include "AssetExtraction/KfmParser.hpp"
#include "AssetExtraction/KfLoader.hpp"
#include "AssetExtraction/TextureManager.hpp"
#include "Rendering/SceneRenderer.hpp"
#include "UI/ViewerUI.hpp"
#include "UI/Theme.hpp"
#include "AssetExtraction/ZoneParser.hpp"

#include <iostream>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <filesystem>
#include <vector>
#include <string>
#include <algorithm>
#include <thread>
#include <atomic>
#include <chrono>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#undef APIENTRY
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#endif

namespace fs = std::filesystem;

static void glfwErrorCallback(int error, const char* description) {
    std::cerr << "GLFW Error " << error << ": " << description << "\n";
}

static std::vector<std::string> g_pendingDroppedFiles;

static void glfwDropCallback(GLFWwindow* /*window*/, int count, const char** paths) {
    for (int i = 0; i < count; ++i) {
        if (paths && paths[i]) {
            g_pendingDroppedFiles.push_back(paths[i]);
        }
    }
}

int main(int argc, char** argv) {
    // Handle headless CLI exports/captures before creating a visible GUI window
    std::string initialCliNif;
    if (auto cliExit = CliRunner::tryRunHeadless(argc, argv, initialCliNif)) {
        return *cliExit;
    }

    glfwSetErrorCallback(glfwErrorCallback);
    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW\n";
        return -1;
    }

    // OpenGL 3.3 Core Profile
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#if defined(__APPLE__)
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    GLFWwindow* window = glfwCreateWindow(1440, 900, "NiViewer", nullptr, nullptr);
    if (!window) {
        std::cerr << "Failed to create GLFW window\n";
        glfwTerminate();
        return -1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1); // Enable VSync
    glfwSetDropCallback(window, glfwDropCallback);

    // Initialize GLAD
    if (!gladLoadGL(reinterpret_cast<GLADloadfunc>(glfwGetProcAddress))) {
        std::cerr << "Failed to initialize GLAD\n";
        return -1;
    }

    // Initialize Dear ImGui
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    // Load UI fonts (each merged with Font Awesome 6 icons) and apply dark slate theme
    auto loadedFonts = NiViewerTheme::loadAvailableFonts(io);
    NiViewerTheme::applyDarkSlateTheme();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    // Subsystems
    SceneRenderer renderer;
    if (!renderer.init()) {
        std::cerr << "Failed to initialize SceneRenderer shader program\n";
        return -1;
    }

    Framebuffer fbo;
    fbo.init(800, 600);

    OrbitCamera camera;
    SceneData sceneData;
    RenderSettings renderSettings;

    TextureManager textureManager;
    textureManager.init();

    ViewerUI ui;
    ui.setAvailableFonts(std::move(loadedFonts), 0);
    std::string currentFilePath;

    // Async FBX export state (keeps UI responsive while encoding PNGs & writing binary FBX)
    struct AsyncExportState
    {
        std::atomic<bool> running{ false };
        std::atomic<bool> done{ false };
        std::atomic<bool> success{ false };
        std::atomic<float> progress{ 0.0f };
        std::string label;
        std::string outPath;
        std::string error;
        size_t texCount = 0;
        std::thread worker;
    };
    AsyncExportState asyncExport;

    auto startAsyncFbxExport = [&](const std::string& outPath,
                                   const std::string& label,
                                   const std::vector<const RenderableMesh*>& toExport,
                                   bool recenter) {
        if (asyncExport.running.load()) {
            ui.showToast("An FBX export is already in progress.", true);
            return;
        }
        if (asyncExport.worker.joinable()) {
            asyncExport.worker.join();
        }
        auto job = FbxExporter::prepareJob(outPath, toExport, renderSettings.rotateZtoY, recenter, &sceneData, ui.fbxOptions);
        asyncExport.running.store(true);
        asyncExport.done.store(false);
        asyncExport.success.store(false);
        asyncExport.progress.store(0.0f);
        asyncExport.label = label;
        asyncExport.outPath = outPath;
        asyncExport.error.clear();
        asyncExport.texCount = 0;

        ui.setExportProgress(true, 0.0f, "Exporting " + fs::path(outPath).filename().string());

        asyncExport.worker = std::thread([&asyncExport, job]() {
            std::string err;
            size_t texCount = 0;
            bool ok = FbxExporter::runJob(*job, err, &texCount, &asyncExport.progress);
            asyncExport.error = std::move(err);
            asyncExport.texCount = texCount;
            asyncExport.success.store(ok);
            asyncExport.done.store(true);
            asyncExport.running.store(false);
        });
    };

    // Async NIF loader + live frame-by-frame texture streaming state
    struct AsyncLoadState
    {
        std::atomic<bool> parsing{ false };
        std::atomic<bool> parsedReady{ false };
        std::atomic<bool> parseFailed{ false };
        std::atomic<float> progress{ 0.0f };
        std::string resolvedPath;
        std::string fileName;
        std::string error;
        std::shared_ptr<NiFile> parsedFile;
        SceneData stagedScene;
        std::thread worker;

        // Stage 2: main-thread live texture streaming
        bool streamingTextures = false;
        std::shared_ptr<NiFile> activeFile;
        std::string modelDir;
        std::string customDir;
        size_t nextMeshIdx = 0;
    };
    AsyncLoadState asyncLoad;

    auto loadNifFile = [&](const std::string& path) -> bool {
        std::string resolvedPath = path;
        if (!fs::exists(resolvedPath)) {
            if (fs::exists("tests/" + path)) resolvedPath = "tests/" + path;
            else if (fs::exists("../" + path)) resolvedPath = "../" + path;
            else if (fs::exists("../../" + path)) resolvedPath = "../../" + path;
            else if (fs::exists("data/" + path)) resolvedPath = "data/" + path;
            else {
                std::cerr << "File does not exist: " << path << "\n";
                ui.showToast("File does not exist: " + path, true);
                return false;
            }
        }
        if (asyncLoad.parsing.load()) {
            ui.showToast("Already loading a NIF file...", true);
            return false;
        }
        if (asyncLoad.worker.joinable()) {
            asyncLoad.worker.join();
        }
        asyncLoad.streamingTextures = false;
        asyncLoad.activeFile.reset();
        asyncLoad.nextMeshIdx = 0;
        asyncLoad.resolvedPath = resolvedPath;
        asyncLoad.fileName = fs::path(resolvedPath).filename().string();
        asyncLoad.error.clear();
        asyncLoad.parsedFile.reset();
        asyncLoad.stagedScene = SceneData{};
        asyncLoad.parsing.store(true);
        asyncLoad.parsedReady.store(false);
        asyncLoad.parseFailed.store(false);
        asyncLoad.progress.store(0.05f);

        std::cout << "Loading NIF: " << resolvedPath << "...\n";
        ui.setExportProgress(true, 0.05f, "Parsing " + asyncLoad.fileName);

        asyncLoad.worker = std::thread([&asyncLoad, resolvedPath]() {
            try {
                auto file = std::make_shared<NiFile>(resolvedPath);
                asyncLoad.progress.store(0.25f);
                SceneData staged = MeshExtractor::extractScene(*file, false);
                asyncLoad.progress.store(0.45f);
                asyncLoad.parsedFile = std::move(file);
                asyncLoad.stagedScene = std::move(staged);
                asyncLoad.parsedReady.store(true);
            }
            catch (const std::exception& e) {
                asyncLoad.error = e.what();
                asyncLoad.parseFailed.store(true);
            }
            asyncLoad.parsing.store(false);
        });
        return true;
    };

    auto reloadTextures = [&]() {
        if (currentFilePath.empty() || !fs::exists(currentFilePath)) return;
        try {
            NiFile file(currentFilePath);
            textureManager.clear();
            textureManager.invalidateDirectoryIndex();
            textureManager.setAllowHashFallback(renderSettings.fallbackHashlessTextures);
            std::string modelDir = fs::path(currentFilePath).parent_path().string();
            textureManager.loadSceneTextures(file, sceneData, ui.getCustomTextureDir(), modelDir);
            sceneData.version = SceneData::nextVersion();
        }
        catch (const std::exception& e) {
            std::cerr << "Failed to reload textures: " << e.what() << "\n";
        }
    };

    // UI Callbacks
    ui.onLoadFile = loadNifFile;
    ui.onReloadTextures = reloadTextures;
    ui.onResetCamera = [&]() {
        if (sceneData.isolated && sceneData.hasIsolatedBounds) {
            camera.frameBounds(sceneData.isolatedMin, sceneData.isolatedMax, renderSettings.rotateZtoY);
        }
        else if (renderSettings.showHidden) {
            camera.frameBounds(sceneData.minBound, sceneData.maxBound, renderSettings.rotateZtoY);
        }
        else {
            camera.frameBounds(sceneData.getEffectiveMinBound(), sceneData.getEffectiveMaxBound(), renderSettings.rotateZtoY);
        }
    };
    ui.onExportSceneFbx = [&]() {
        if (asyncExport.running.load()) {
            ui.showToast("An FBX export is already in progress.", true);
            return;
        }
        std::vector<const RenderableMesh*> toExport;
        toExport.reserve(sceneData.meshes.size());
        const bool includeHidden = ui.fbxOptions.includeHidden || renderSettings.showHidden;
        for (const auto& m : sceneData.meshes) {
            if (!m.visible) continue;
            if (m.isHidden && !includeHidden) continue;
            toExport.push_back(&m);
        }
        if (toExport.empty()) {
            ui.setExportStatus(false, "No visible meshes to export.");
            return;
        }
        std::string defaultName = fs::path(currentFilePath).stem().string();
        std::string outPath = FileDialogs::saveFbx(defaultName);
        if (outPath.empty()) return;

        startAsyncFbxExport(outPath, "Exported", toExport, false);
    };
    ui.onExportSelectedFbx = [&]() {
        if (asyncExport.running.load()) {
            ui.showToast("An FBX export is already in progress.", true);
            return;
        }
        if (!sceneData.selection.hasSelection()) {
            ui.setExportStatus(false, "No object selected.");
            return;
        }
        std::vector<const RenderableMesh*> toExport;
        toExport.reserve(sceneData.selection.meshIndices.size());
        for (int idx : sceneData.selection.meshIndices) {
            if (idx >= 0 && idx < static_cast<int>(sceneData.meshes.size())) {
                toExport.push_back(&sceneData.meshes[idx]);
            }
        }
        std::string outPath = FileDialogs::saveFbx(sceneData.selection.label);
        if (outPath.empty()) return;

        startAsyncFbxExport(outPath, "Exported object", toExport, ui.fbxOptions.recenterSelected);
    };
    ui.onSaveScreenshot = [&](bool transparentBg) {
        std::string defaultStem = sceneData.selection.hasSelection()
            ? sceneData.selection.label
            : (currentFilePath.empty() ? "screenshot" : fs::path(currentFilePath).stem().string());
        std::string suffix = transparentBg ? "_nobg" : "_screenshot";
        std::string outPath = FileDialogs::savePng(defaultStem + suffix);
        if (outPath.empty()) return;

        if (transparentBg) {
            // Re-render into the viewport FBO with transparent clear color (preserving all other settings)
            RenderSettings tmpSettings = renderSettings;
            tmpSettings.bgPreset = -1;
            tmpSettings.clearColor[0] = 0.0f;
            tmpSettings.clearColor[1] = 0.0f;
            tmpSettings.clearColor[2] = 0.0f;
            tmpSettings.clearColor[3] = 0.0f;
            renderer.render(sceneData, camera, fbo, tmpSettings);
        }

        std::string err;
        bool ok = FbxExporter::saveFramebufferToPng(fbo.textureColor, outPath, err, transparentBg);

        if (transparentBg) {
            // Restore the normal viewport render immediately
            renderer.render(sceneData, camera, fbo, renderSettings);
        }

        if (ok) {
            ui.setExportStatus(true, "Saved screenshot: " + fs::path(outPath).filename().string());
        }
        else {
            ui.setExportStatus(false, "Screenshot failed: " + err);
        }
    };

    // Frame-by-frame GIF/MP4 capture session (pipes raw RGBA frames directly into ffmpeg)
    AnimCaptureSession animCapture;

    ui.onCaptureAnim = [&](bool isGif, int fps) {
        std::string defaultStem = !sceneData.animations.externalClipName.empty()
            ? sceneData.animations.externalClipName
            : (currentFilePath.empty() ? "capture" : fs::path(currentFilePath).stem().string());
        std::string outPath = FileDialogs::saveAnim(defaultStem + (isGif ? "_clip" : "_video"), isGif);
        if (outPath.empty()) return;

        std::string err;
        if (!animCapture.start(outPath, isGif, fps, -1.0f, false, sceneData, camera, fbo, err)) {
            ui.setExportStatus(false, err);
            return;
        }
        ui.setExportProgress(true, 0.0f, std::string("Capturing ") + (isGif ? "GIF" : "MP4") + "...");
    };
    ui.onExportTexturePng = [&](GLuint texId, const std::string& texName) {
        std::string outPath = FileDialogs::savePng(texName);
        if (outPath.empty()) return;

        std::string err;
        if (FbxExporter::exportTextureToPng(texId, outPath, err)) {
            ui.setExportStatus(true, "Exported texture: " + fs::path(outPath).filename().string());
        }
        else {
            ui.setExportStatus(false, "Texture export failed: " + err);
        }
    };
    ui.onExportAllTexturesPng = [&]() {
        const auto& textures = textureManager.getLoadedTextures();
        if (textures.empty()) {
            ui.setExportStatus(false, "No loaded textures to export.");
            return;
        }
        std::string folder = FileDialogs::selectFolder("Select folder to export PNG textures");
        if (folder.empty()) return;

        size_t exported = 0;
        std::string lastErr;
        for (const auto& tex : textures) {
            std::string stem = FileDialogs::sanitizeFilename(fs::path(tex.name).stem().string());
            fs::path outPath = fs::path(folder) / (stem + ".png");
            std::string err;
            if (FbxExporter::exportTextureToPng(tex.texId, outPath.string(), err)) {
                ++exported;
            }
            else {
                lastErr = err;
            }
        }
        if (exported > 0) {
            ui.setExportStatus(true, "Exported " + std::to_string(exported) + " texture" + (exported == 1 ? "" : "s") + " to folder.");
        }
        else {
            ui.setExportStatus(false, "Export failed: " + lastErr);
        }
    };
    ui.onExportBlockHex = [&](const NifBlockEntry& block) {
        if (currentFilePath.empty() || !fs::exists(currentFilePath)) {
            ui.setExportStatus(false, "Source NIF file is not available.");
            return;
        }
        if (block.sizeBytes == 0) {
            ui.setExportStatus(false, "Block has 0 bytes to export.");
            return;
        }

        std::string defaultName = "block_" + std::to_string(block.index) + "_" + block.typeName + "_hex";
        std::string outPath = FileDialogs::saveHex(defaultName);
        if (outPath.empty()) return;

        std::ifstream in(currentFilePath, std::ios::binary);
        if (!in.is_open()) {
            ui.setExportStatus(false, "Failed to open NIF file for reading.");
            return;
        }
        in.seekg(static_cast<std::streamoff>(block.fileOffset), std::ios::beg);
        std::vector<uint8_t> bytes(block.sizeBytes);
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(block.sizeBytes));
        std::streamsize bytesRead = in.gcount();
        bytes.resize(static_cast<size_t>(std::max<std::streamsize>(0, bytesRead)));

        std::ofstream out(outPath, std::ios::out | std::ios::trunc);
        if (!out.is_open()) {
            ui.setExportStatus(false, "Failed to write HEX file.");
            return;
        }

        out << "; Block [" << block.index << "] " << block.typeName;
        if (!block.name.empty()) out << " (" << block.name << ")";
        out << "\n; File: " << currentFilePath
            << "\n; Offset: 0x" << std::hex << std::uppercase << block.fileOffset
            << " | Size: " << std::dec << bytes.size() << " bytes\n\n";

        char lineBuf[128];
        for (size_t offset = 0; offset < bytes.size(); offset += 16) {
            snprintf(lineBuf, sizeof(lineBuf), "%08zX: ", offset);
            out << lineBuf;
            for (size_t i = 0; i < 16; ++i) {
                if (offset + i < bytes.size()) {
                    snprintf(lineBuf, sizeof(lineBuf), "%02X ", bytes[offset + i]);
                    out << lineBuf;
                }
                else {
                    out << "   ";
                }
            }
            out << " |";
            for (size_t i = 0; i < 16 && offset + i < bytes.size(); ++i) {
                unsigned char c = bytes[offset + i];
                out << ((c >= 32 && c < 127) ? static_cast<char>(c) : '.');
            }
            out << "|\n";
        }
        out.flush();
        ui.setExportStatus(true, "Exported HEX: " + fs::path(outPath).filename().string());
    };
    auto loadAnimFile = [&](const std::string& animPath) {
        if (animPath.empty()) return;
        std::string ext = fs::path(animPath).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        std::string err;
        if (ext == ".kfm") {
            KfmFile kfm;
            if (!KfmParser::parse(animPath, kfm, err)) {
                ui.setExportStatus(false, err);
                return;
            }
            ui.loadedKfm = std::move(kfm);
            ui.activeKfmClipIndex = -1;
            std::string masterNif = KfmParser::resolveRelativePath(animPath, ui.loadedKfm.nifPath);
            if (!masterNif.empty() && fs::exists(masterNif) && sceneData.meshes.empty()) {
                if (ui.onLoadFile) ui.onLoadFile(masterNif);
            }
        }
        else if (ext == ".kf") {
            if (KfLoader::loadIntoScene(animPath, sceneData, err)) {
                ui.activeKfmClipIndex = -1;
            }
            else {
                std::cerr << "KF load error: " << err << "\n";
            }
        }
    };
    ui.onOpenNifDialog = [&]() {
        std::string nifPath = FileDialogs::openFile(
            "Gamebryo NIF (*.nif)\0*.nif\0All Files (*.*)\0*.*\0",
            "nif");
        if (!nifPath.empty() && ui.onLoadFile) {
            ui.onLoadFile(nifPath);
        }
    };
    ui.onLoadAnimDialog = [&]() {
        std::string animPath = FileDialogs::openFile(
            "Gamebryo Animation (*.kf;*.kfm)\0*.kf;*.kfm\0Keyframe (*.kf)\0*.kf\0KFM Manifest (*.kfm)\0*.kfm\0All Files (*.*)\0*.*\0",
            "kf");
        loadAnimFile(animPath);
    };
    ui.onSelectKfmClip = [&](int clipIdx) {
        if (clipIdx < 0 || clipIdx >= static_cast<int>(ui.loadedKfm.animations.size())) return;
        const auto& anim = ui.loadedKfm.animations[clipIdx];
        std::string kfPath = KfmParser::resolveRelativePath(ui.loadedKfm.sourcePath, anim.kfPath);
        std::string err;
        if (KfLoader::loadIntoScene(kfPath, sceneData, err)) {
            ui.activeKfmClipIndex = clipIdx;
        }
        else {
            std::cerr << "KF load error: " << err << "\n";
        }
    };
    ui.onClearExternalClip = [&]() {
        KfLoader::restoreEmbeddedTracks(sceneData);
        ui.activeKfmClipIndex = -1;
    };
    ui.getZoneExplorer().onLoadXmlRequested = [&](const std::string& path) {
        try {
            std::vector<AccessPass> passes = ZoneParser::ParseFromFile(path);
            ui.getZoneExplorer().setPasses(passes);
            ui.getZoneExplorer().setLoadStatus(true, "Loaded " + std::to_string(passes.size()) + " passes.");
        }
        catch (const std::exception& e) {
            ui.getZoneExplorer().setLoadStatus(false, std::string("Failed: ") + e.what());
        }
    };

    // Load file from command-line argument if provided
    if (argc > 1 && argv[1] && argv[1][0] != '\0') {
        loadNifFile(argv[1]);
    }

    // Main Application Loop
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        // Process drag-and-dropped files
        if (!g_pendingDroppedFiles.empty()) {
            std::vector<std::string> dropped = std::move(g_pendingDroppedFiles);
            g_pendingDroppedFiles.clear();

            for (const auto& pathStr : dropped) {
                try {
                    if (fs::is_directory(pathStr)) {
                        ui.setCustomTextureDir(pathStr);
                        reloadTextures();
                    }
                    else {
                        std::string ext = fs::path(pathStr).extension().string();
                        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        if (ext == ".nif") {
                            loadNifFile(pathStr);
                        }
                        else if (ext == ".kf" || ext == ".kfm") {
                            loadAnimFile(pathStr);
                        }
                        else if (ext == ".dds") {
                            std::string dir = fs::path(pathStr).parent_path().string();
                            ui.setCustomTextureDir(dir);
                            reloadTextures();
                        }
                    }
                }
                catch (const std::exception& e) {
                    std::cerr << "Drop error: " << e.what() << "\n";
                }
            }
        }

        // Poll async NIF load + live frame-by-frame texture streaming (keeps UI responsive!)
        if (asyncLoad.parsing.load()) {
            float p = asyncLoad.progress.load();
            const char* stage = (p < 0.24f) ? "Parsing " : "Extracting ";
            ui.setExportProgress(true, p, std::string(stage) + asyncLoad.fileName);
        }
        else if (asyncLoad.parseFailed.exchange(false)) {
            if (asyncLoad.worker.joinable()) asyncLoad.worker.join();
            ui.setExportProgress(false, 0.0f, "");
            std::cerr << "Error loading NIF: " << asyncLoad.error << "\n";
            ui.setExportStatus(false, "Load failed: " + asyncLoad.error);
        }
        else if (asyncLoad.parsedReady.exchange(false)) {
            if (asyncLoad.worker.joinable()) asyncLoad.worker.join();
            sceneData.clear();
            textureManager.clear();
            // Clear any previously loaded external .kf/.kfm animations when switching NIF files
            ui.loadedKfm = KfmFile{};
            ui.activeKfmClipIndex = -1;

            sceneData = std::move(asyncLoad.stagedScene);
            MeshExtractor::uploadSharedBuffers(sceneData);
            camera.frameBounds(sceneData.getEffectiveMinBound(), sceneData.getEffectiveMaxBound(), renderSettings.rotateZtoY);
            currentFilePath = asyncLoad.resolvedPath;
            strncpy_s(ui.filePathBuffer, asyncLoad.resolvedPath.c_str(), sizeof(ui.filePathBuffer) - 1);

            textureManager.setAllowHashFallback(renderSettings.fallbackHashlessTextures);
            asyncLoad.activeFile = std::move(asyncLoad.parsedFile);
            asyncLoad.modelDir = fs::path(asyncLoad.resolvedPath).parent_path().string();
            asyncLoad.customDir = ui.getCustomTextureDir();
            asyncLoad.nextMeshIdx = 0;
            asyncLoad.streamingTextures = (asyncLoad.activeFile != nullptr && !sceneData.meshes.empty());
            ui.setExportProgress(asyncLoad.streamingTextures, 0.45f,
                                 "Loading textures (0/" + std::to_string(sceneData.meshes.size()) + ")");
            if (!asyncLoad.streamingTextures) {
                asyncLoad.activeFile.reset();
                ui.setExportStatus(true, "Loaded " + asyncLoad.fileName + " (" + std::to_string(sceneData.meshes.size()) + " meshes)");
            }
        }

        if (asyncLoad.streamingTextures && asyncLoad.activeFile) {
            const auto frameStart = std::chrono::steady_clock::now();
            const size_t totalMeshes = sceneData.meshes.size();
            while (asyncLoad.nextMeshIdx < totalMeshes) {
                auto& mesh = sceneData.meshes[asyncLoad.nextMeshIdx++];
                if (!mesh.texturePath.empty() || mesh.embeddedPixelDataIndex >= 0) {
                    GLuint texId = textureManager.getOrCreateTexture(*asyncLoad.activeFile, mesh.texturePath,
                                                                     mesh.embeddedPixelDataIndex,
                                                                     asyncLoad.customDir, asyncLoad.modelDir);
                    if (texId != 0) {
                        mesh.textureId = texId;
                        mesh.hasTexture = true;
                    }
                }
                if (!mesh.glowTexturePath.empty() || mesh.glowEmbeddedPixelDataIndex >= 0) {
                    GLuint gId = textureManager.getOrCreateTexture(*asyncLoad.activeFile, mesh.glowTexturePath,
                                                                   mesh.glowEmbeddedPixelDataIndex,
                                                                   asyncLoad.customDir, asyncLoad.modelDir);
                    if (gId != 0) {
                        mesh.glowTextureId = gId;
                        mesh.hasGlowTexture = true;
                    }
                }
                if (!mesh.detailTexturePath.empty() || mesh.detailEmbeddedPixelDataIndex >= 0) {
                    GLuint dId = textureManager.getOrCreateTexture(*asyncLoad.activeFile, mesh.detailTexturePath,
                                                                   mesh.detailEmbeddedPixelDataIndex,
                                                                   asyncLoad.customDir, asyncLoad.modelDir);
                    if (dId != 0) {
                        mesh.detailTextureId = dId;
                        mesh.hasDetailTexture = true;
                    }
                }
                auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - frameStart).count();
                if (elapsedMs >= 8) break;
            }

            if (asyncLoad.nextMeshIdx >= totalMeshes) {
                // Finish cube maps and flipbook animation textures
                for (auto& te : sceneData.textureEffects) {
                    if (te.embeddedPixelDataIndex >= 0 || !te.sourcePath.empty()) {
                        te.texId = te.isCubeMap
                            ? textureManager.getOrCreateCubeMap(*asyncLoad.activeFile, te.sourcePath, te.embeddedPixelDataIndex)
                            : textureManager.getOrCreateTexture(*asyncLoad.activeFile, te.sourcePath, te.embeddedPixelDataIndex,
                                                                asyncLoad.customDir, asyncLoad.modelDir);
                    }
                }
                for (auto& tr : sceneData.animations.tracks) {
                    if (tr.kind != AnimTrackKind::Flipbook) continue;
                    tr.flipTextureIds.resize(tr.flipSourcePaths.size(), 0);
                    for (size_t fi = 0; fi < tr.flipSourcePaths.size(); ++fi) {
                        int embIdx = (fi < tr.flipEmbeddedIndices.size()) ? tr.flipEmbeddedIndices[fi] : -1;
                        tr.flipTextureIds[fi] = textureManager.getOrCreateTexture(*asyncLoad.activeFile, tr.flipSourcePaths[fi],
                                                                                  embIdx, asyncLoad.customDir, asyncLoad.modelDir);
                    }
                }
                asyncLoad.streamingTextures = false;
                asyncLoad.activeFile.reset();
                // Assign a fresh globally unique version so SceneRenderer re-sorts opaque MultiDraw batches by textureId
                // without ever colliding with the next loaded NIF's version!
                sceneData.version = SceneData::nextVersion();
                ui.setExportProgress(false, 0.0f, "");
                std::cout << "Loaded " << sceneData.meshes.size() << " meshes, "
                    << sceneData.totalTriangles << " triangles.\n";
                ui.setExportStatus(true, "Loaded " + asyncLoad.fileName + " (" +
                                         std::to_string(sceneData.meshes.size()) + " meshes, " +
                                         std::to_string(sceneData.totalTriangles) + " tris)");
            }
            else {
                float frac = static_cast<float>(asyncLoad.nextMeshIdx) / static_cast<float>(totalMeshes);
                ui.setExportProgress(true, 0.45f + 0.55f * frac,
                                     "Loading textures (" + std::to_string(asyncLoad.nextMeshIdx) + "/" +
                                     std::to_string(totalMeshes) + ")");
            }
        }

        // Poll async FBX export progress / completion
        if (asyncExport.running.load()) {
            ui.setExportProgress(true, asyncExport.progress.load(),
                                 "Exporting " + fs::path(asyncExport.outPath).filename().string());
        }
        else if (asyncExport.done.exchange(false)) {
            if (asyncExport.worker.joinable()) {
                asyncExport.worker.join();
            }
            ui.setExportProgress(false, 0.0f, "");
            if (asyncExport.success.load()) {
                ui.setExportStatus(true, asyncExport.label + ": " + fs::path(asyncExport.outPath).filename().string() +
                                         " (" + std::to_string(asyncExport.texCount) + " texture" +
                                         (asyncExport.texCount == 1 ? "" : "s") + ")");
            }
            else {
                ui.setExportStatus(false, "Export failed: " + asyncExport.error);
            }
        }

        // Sync V-Sync setting dynamically
        static bool lastVsync = true;
        if (renderSettings.vsync != lastVsync) {
            lastVsync = renderSettings.vsync;
            glfwSwapInterval(lastVsync ? 1 : 0);
        }

        // Skip rendering while window is minimized to save CPU/GPU
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        if (display_w == 0 || display_h == 0) {
            glfwWaitEventsTimeout(0.05);
            continue;
        }

        // Render 3D Scene to offscreen Framebuffer
        if (animCapture.active) {
            int rc = 0;
            bool finished = animCapture.stepFrame(renderer, sceneData, camera, fbo, renderSettings, rc);
            float frac = static_cast<float>(animCapture.frameIdx) / std::max(1.0f, static_cast<float>(animCapture.totalFrames));
            ui.setExportProgress(true, frac,
                                 std::string("Capturing ") + (animCapture.isGif ? "GIF" : "MP4") +
                                 " (" + std::to_string(animCapture.frameIdx) + "/" +
                                 std::to_string(animCapture.totalFrames) + ")");
            if (finished) {
                ui.setExportProgress(false, 0.0f, "");
                if (rc == 0) {
                    ui.setExportStatus(true, std::string("Saved ") + (animCapture.isGif ? "GIF: " : "MP4: ") +
                                             fs::path(animCapture.outPath).filename().string());
                }
                else {
                    ui.setExportStatus(false, "Capture failed (ffmpeg exit code " + std::to_string(rc) + ")");
                }
            }
        }
        else {
            renderer.render(sceneData, camera, fbo, renderSettings);
        }

        // Render ImGui UI
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        ui.render(window, sceneData, renderSettings, camera, fbo, textureManager, currentFilePath, &renderer);

        ImGui::Render();

        // Final presentation
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    // Cleanup
    animCapture.abort();
    if (asyncLoad.worker.joinable()) {
        asyncLoad.worker.join();
    }
    if (asyncExport.worker.joinable()) {
        asyncExport.worker.join();
    }
    sceneData.clear();
    fbo.cleanup();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}

