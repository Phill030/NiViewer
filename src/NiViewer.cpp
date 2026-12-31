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
#include "AssetExtraction/Wad/WadReader.hpp"
#include <mutex>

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

    GLFWwindow* window = glfwCreateWindow(1440, 900, "NiViewer v1.0", nullptr, nullptr);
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

    // Streaming, index-only WAD archive state (declared early so reloadTextures/HEX export can read from it)
    WadReader wadReader;
    ui.wadReader = &wadReader;
    textureManager.setWadReader(&wadReader);

    auto readCurrentNifBlockBytes = [&](const NifBlockEntry& block, std::vector<uint8_t>& outBytes, std::string& outErr) -> bool {
        outBytes.clear();
        if (currentFilePath.empty()) {
            outErr = "Source NIF file is not available.";
            return false;
        }
        const size_t sep = currentFilePath.find("::");
        if (sep != std::string::npos) {
            if (!wadReader.isOpen()) {
                outErr = "Source WAD archive is no longer open.";
                return false;
            }
            std::vector<uint8_t> full;
            if (!wadReader.readEntryByPath(currentFilePath.substr(sep + 2), full, outErr)) {
                return false;
            }
            if (block.fileOffset >= full.size()) {
                outErr = "Block offset is past end of NIF entry.";
                return false;
            }
            size_t len = std::min<size_t>(block.sizeBytes, full.size() - block.fileOffset);
            outBytes.assign(full.begin() + static_cast<ptrdiff_t>(block.fileOffset),
                            full.begin() + static_cast<ptrdiff_t>(block.fileOffset + len));
            return true;
        }
        if (!fs::exists(currentFilePath)) {
            outErr = "Source NIF file is not available.";
            return false;
        }
        std::ifstream in(currentFilePath, std::ios::binary);
        if (!in.is_open()) {
            outErr = "Failed to open NIF file for reading.";
            return false;
        }
        in.seekg(static_cast<std::streamoff>(block.fileOffset), std::ios::beg);
        outBytes.resize(block.sizeBytes);
        in.read(reinterpret_cast<char*>(outBytes.data()), static_cast<std::streamsize>(block.sizeBytes));
        std::streamsize bytesRead = in.gcount();
        outBytes.resize(static_cast<size_t>(std::max<std::streamsize>(0, bytesRead)));
        return true;
    };

    auto reloadTextures = [&]() {
        if (currentFilePath.empty()) return;
        try {
            const size_t sep = currentFilePath.find("::");
            std::shared_ptr<NiFile> filePtr;
            std::string modelDir;
            if (sep != std::string::npos) {
                if (!wadReader.isOpen()) return;
                std::vector<uint8_t> nifBytes;
                std::string wadErr;
                if (!wadReader.readEntryByPath(currentFilePath.substr(sep + 2), nifBytes, wadErr)) {
                    std::cerr << "Failed to reload WAD NIF textures: " << wadErr << "\n";
                    return;
                }
                filePtr = std::make_shared<NiFile>(nifBytes);
                modelDir = fs::path(wadReader.getPath()).parent_path().string();
            }
            else {
                if (!fs::exists(currentFilePath)) return;
                filePtr = std::make_shared<NiFile>(currentFilePath);
                modelDir = fs::path(currentFilePath).parent_path().string();
            }
            textureManager.clear();
            textureManager.invalidateDirectoryIndex();
            textureManager.setAllowHashFallback(renderSettings.fallbackHashlessTextures);
            textureManager.loadSceneTextures(*filePtr, sceneData, ui.getCustomTextureDir(), modelDir);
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
        if (block.sizeBytes == 0) {
            ui.setExportStatus(false, "Block has 0 bytes to export.");
            return;
        }

        std::string defaultName = "block_" + std::to_string(block.index) + "_" + block.typeName + "_hex";
        std::string outPath = FileDialogs::saveHex(defaultName);
        if (outPath.empty()) return;

        std::vector<uint8_t> bytes;
        std::string readErr;
        if (!readCurrentNifBlockBytes(block, bytes, readErr)) {
            ui.setExportStatus(false, readErr);
            return;
        }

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

    // Async WAD index loader state (wadReader declared above)
    struct AsyncWadState
    {
        std::atomic<bool> running{ false };
        std::atomic<bool> done{ false };
        std::atomic<bool> success{ false };
        std::atomic<float> progress{ 0.0f };
        std::atomic<bool> openPaletteOnFinish{ false };
        std::mutex textMutex;
        std::string statusText;
        std::string error;
        std::string wadPath;
        std::thread worker;
    } asyncWad;

    auto startLoadWad = [&](const std::string& wadPath, bool openPaletteAfter) {
        if (wadPath.empty()) return;
        if (asyncWad.running.load()) {
            ui.showToast("Already reading a WAD archive.", true);
            return;
        }
        if (asyncWad.worker.joinable()) {
            asyncWad.worker.join();
        }
        asyncWad.running.store(true);
        asyncWad.done.store(false);
        asyncWad.success.store(false);
        asyncWad.progress.store(0.0f);
        asyncWad.openPaletteOnFinish.store(openPaletteAfter);
        asyncWad.wadPath = wadPath;
        asyncWad.error.clear();
        {
            std::lock_guard<std::mutex> lock(asyncWad.textMutex);
            asyncWad.statusText = "Opening " + fs::path(wadPath).filename().string() + "...";
        }
        ui.setExportProgress(true, 0.0f, "Reading " + fs::path(wadPath).filename().string() + "...");
        ui.showToast("Reading WAD index: " + fs::path(wadPath).filename().string(), false, 2.5f);

        asyncWad.worker = std::thread([&wadReader, &asyncWad, wadPath]() {
            std::string err;
            bool ok = wadReader.openIndex(
                wadPath, err,
                [&asyncWad](float p, const std::string& txt) {
                    asyncWad.progress.store(p);
                    std::lock_guard<std::mutex> lock(asyncWad.textMutex);
                    asyncWad.statusText = txt;
                });
            if (!ok) {
                asyncWad.error = err;
            }
            asyncWad.success.store(ok);
            asyncWad.running.store(false);
            asyncWad.done.store(true);
        });
    };

    ui.onOpenWadDialog = [&]() {
        std::string wadPath = FileDialogs::openFile(
            "KIWAD Archive (*.wad)\0*.wad\0All Files (*.*)\0*.*\0",
            "wad");
        if (!wadPath.empty()) {
            startLoadWad(wadPath, false);
        }
    };

    ui.onExtractWadEntry = [&](int recordIndex) {
        if (!wadReader.isOpen() || recordIndex < 0 ||
            static_cast<size_t>(recordIndex) >= wadReader.getRecords().size()) {
            return;
        }
        const auto& rec = wadReader.getRecords()[recordIndex];
        std::string folder = FileDialogs::selectFolder("Extract File To...");
        if (folder.empty()) return;
        std::vector<uint8_t> bytes;
        std::string err;
        if (!wadReader.readEntry(recordIndex, bytes, err)) {
            ui.setExportStatus(false, "Extract failed: " + err);
            return;
        }
        fs::path baseName = fs::path(rec.filename).filename();
        fs::path outPath = fs::path(folder) / baseName;
        std::ofstream out(outPath, std::ios::binary);
        if (!out) {
            ui.setExportStatus(false, "Could not write " + outPath.filename().string());
            return;
        }
        if (!bytes.empty()) {
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        ui.setExportStatus(true, "Extracted " + outPath.filename().string());
    };

    ui.onExtractAllWad = [&]() {
        if (!wadReader.isOpen()) return;
        if (asyncExport.running.load()) {
            ui.setExportStatus(false, "Another export/extract is already in progress.");
            return;
        }
        std::string folder = FileDialogs::selectFolder("Extract Whole WAD Archive To...");
        if (folder.empty()) return;
        if (asyncExport.worker.joinable()) asyncExport.worker.join();
        asyncExport.running.store(true);
        asyncExport.done.store(false);
        asyncExport.success.store(false);
        asyncExport.progress.store(0.0f);
        asyncExport.label = "Extracted WAD";
        asyncExport.outPath = folder;
        asyncExport.error.clear();
        asyncExport.texCount = 0;

        asyncExport.worker = std::thread([&wadReader, &asyncExport, folder]() {
            const auto& recs = wadReader.getRecords();
            const size_t total = recs.size();
            size_t okCount = 0;
            std::string lastErr;
            std::vector<uint8_t> bytes;
            for (size_t i = 0; i < total; ++i) {
                const auto& rec = recs[i];
                std::string err;
                if (wadReader.readEntry(static_cast<int>(i), bytes, err)) {
                    fs::path rel(rec.filename);
                    fs::path dest = fs::path(folder) / rel;
                    std::error_code ec;
                    fs::create_directories(dest.parent_path(), ec);
                    std::ofstream out(dest, std::ios::binary);
                    if (out) {
                        if (!bytes.empty()) {
                            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                        }
                        ++okCount;
                    }
                    else {
                        lastErr = "Could not write " + rec.filename;
                    }
                }
                else {
                    lastErr = err;
                }
                if ((i & 31) == 0 || i + 1 == total) {
                    asyncExport.progress.store(static_cast<float>(i + 1) / std::max<size_t>(1, total));
                }
            }
            asyncExport.texCount = okCount;
            if (okCount > 0 || total == 0) {
                asyncExport.success.store(true);
            }
            else {
                asyncExport.error = lastErr.empty() ? "No files extracted" : lastErr;
                asyncExport.success.store(false);
            }
            asyncExport.running.store(false);
            asyncExport.done.store(true);
        });
    };

    ui.onOpenWadEntry = [&](int recordIndex) {
        if (!wadReader.isOpen() || recordIndex < 0 ||
            static_cast<size_t>(recordIndex) >= wadReader.getRecords().size()) {
            return;
        }
        const WadRecord rec = wadReader.getRecords()[recordIndex];
        std::vector<uint8_t> bytes;
        std::string err;
        if (!wadReader.readEntry(recordIndex, bytes, err)) {
            ui.setExportStatus(false, err);
            return;
        }
        std::string ext = fs::path(rec.filename).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".nif") {
            try {
                // Cancel any active async NIF load first
                if (asyncLoad.worker.joinable()) {
                    asyncLoad.worker.join();
                }
                asyncLoad.parsing.store(false);
                asyncLoad.parsedReady.store(false);
                asyncLoad.parseFailed.store(false);
                asyncLoad.streamingTextures = false;
                asyncLoad.activeFile.reset();

                ui.loadedKfm = KfmFile{};
                ui.activeKfmClipIndex = -1;
                sceneData.clear();
                textureManager.clear();

                auto filePtr = std::make_shared<NiFile>(bytes);
                SceneData newScene = MeshExtractor::extractScene(*filePtr, false);
                MeshExtractor::uploadSharedBuffers(newScene);
                sceneData = std::move(newScene);
                sceneData.version = SceneData::nextVersion();
                currentFilePath = wadReader.getPath() + "::" + rec.filename;
                strncpy_s(ui.filePathBuffer, sizeof(ui.filePathBuffer), currentFilePath.c_str(), _TRUNCATE);

                // Resolve textures from WAD parent dir (unpacked sibling WADs if present) or custom dir
                asyncLoad.modelDir = fs::path(wadReader.getPath()).parent_path().string();
                asyncLoad.customDir = ui.getCustomTextureDir();
                asyncLoad.fileName = fs::path(rec.filename).filename().string();
                asyncLoad.activeFile = std::move(filePtr);
                asyncLoad.nextMeshIdx = 0;
                asyncLoad.streamingTextures = !sceneData.meshes.empty();

                camera.frameBounds(sceneData.getEffectiveMinBound(), sceneData.getEffectiveMaxBound(), renderSettings.rotateZtoY);
                if (!asyncLoad.streamingTextures) {
                    asyncLoad.activeFile.reset();
                    ui.setExportStatus(true, "Loaded from WAD: " + asyncLoad.fileName);
                }
                else {
                    ui.setExportProgress(true, 0.45f, "Loading textures (0/" + std::to_string(sceneData.meshes.size()) + ")");
                }
            }
            catch (const std::exception& e) {
                ui.setExportStatus(false, std::string("WAD NIF load failed: ") + e.what());
            }
        }
        else if (ext == ".kf" || ext == ".kfm") {
            fs::path tmpPath = fs::temp_directory_path() / fs::path(rec.filename).filename();
            std::ofstream out(tmpPath, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            out.close();
            loadAnimFile(tmpPath.string());
            ui.setExportStatus(true, "Loaded animation from WAD: " + fs::path(rec.filename).filename().string());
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

        // If the referenced .kf isn't on disk, extract it from the currently open WAD archive
        if (!fs::exists(kfPath) && wadReader.isOpen()) {
            std::string kfNameLower = fs::path(anim.kfPath).filename().string();
            std::transform(kfNameLower.begin(), kfNameLower.end(), kfNameLower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            int kfRec = wadReader.findByFilenameLower(kfNameLower);
            if (kfRec >= 0) {
                std::vector<uint8_t> kfBytes;
                std::string wadErr;
                if (wadReader.readEntry(kfRec, kfBytes, wadErr)) {
                    fs::path tmpKf = fs::temp_directory_path() / fs::path(anim.kfPath).filename();
                    std::ofstream out(tmpKf, std::ios::binary);
                    out.write(reinterpret_cast<const char*>(kfBytes.data()), static_cast<std::streamsize>(kfBytes.size()));
                    out.close();
                    kfPath = tmpKf.string();
                }
                else {
                    ui.setExportStatus(false, "WAD clip read failed: " + wadErr);
                    return;
                }
            }
        }

        std::string err;
        if (KfLoader::loadIntoScene(kfPath, sceneData, err)) {
            ui.activeKfmClipIndex = clipIdx;
            ui.setExportStatus(true, "Loaded clip: " + (anim.sequenceName.empty() ? anim.kfPath : anim.sequenceName));
        }
        else {
            ui.setExportStatus(false, "KF load error: " + err);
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
                        else if (ext == ".wad") {
                            startLoadWad(pathStr, true);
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
            // Stop and reset animation state whenever a new model finishes loading
            sceneData.animations.playing = false;
            sceneData.animations.hasPlayed = false;
            sceneData.animations.scrubbing = false;
            sceneData.animations.currentTime = sceneData.animations.startTime;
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
                for (auto& ps : sceneData.particleSystems) {
                    if (!ps.texturePath.empty() || ps.embeddedPixelDataIndex >= 0) {
                        ps.textureId = textureManager.getOrCreateTexture(*asyncLoad.activeFile, ps.texturePath,
                                                                         ps.embeddedPixelDataIndex,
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

        // Poll async WAD index loading progress / completion
        if (asyncWad.running.load()) {
            std::string statusCopy;
            {
                std::lock_guard<std::mutex> lock(asyncWad.textMutex);
                statusCopy = asyncWad.statusText;
            }
            ui.setExportProgress(true, asyncWad.progress.load(), statusCopy);
        }
        else if (asyncWad.done.exchange(false)) {
            if (asyncWad.worker.joinable()) {
                asyncWad.worker.join();
            }
            ui.setExportProgress(false, 0.0f, "");
            if (asyncWad.success.load()) {
                std::string wName = fs::path(asyncWad.wadPath).filename().string();
                ui.setExportStatus(true, "Loaded " + wName + " (" +
                                         std::to_string(wadReader.getSupportedFileCount()) + " supported / " +
                                         std::to_string(wadReader.getTotalRecordCount()) + " total)");
                if (asyncWad.openPaletteOnFinish.exchange(false)) {
                    ui.openCommandPaletteWadMode();
                }
            }
            else {
                ui.setExportStatus(false, "WAD failed: " + asyncWad.error);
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
                const bool isWadExtract = (asyncExport.label == "Extracted WAD");
                const char* unit = isWadExtract ? " file" : " texture";
                ui.setExportStatus(true, asyncExport.label + ": " + fs::path(asyncExport.outPath).filename().string() +
                                         " (" + std::to_string(asyncExport.texCount) + unit +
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
    if (asyncWad.worker.joinable()) {
        asyncWad.worker.join();
    }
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

