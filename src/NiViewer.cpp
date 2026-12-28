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
#include "AssetExtraction/MeshExtractor.hpp"
#include "AssetExtraction/FbxExporter.hpp"
#include "AssetExtraction/KfmParser.hpp"
#include "AssetExtraction/KfLoader.hpp"
#include "AssetExtraction/TextureManager.hpp"
#include "Rendering/SceneRenderer.hpp"
#include "UI/ViewerUI.hpp"
#include "AssetExtraction/ZoneParser.hpp"

#include <iostream>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <filesystem>
#include <vector>
#include <string>
#include <algorithm>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#undef APIENTRY
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#endif

namespace fs = std::filesystem;

static std::string sanitizeFilename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        }
        else {
            out.push_back(c);
        }
    }
    return out.empty() ? "export" : out;
}

static std::string showOpenFileDialog(const char* filter, const char* defExt) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    (void)filter; (void)defExt;
    return "";
#endif
}

static std::string showSaveFbxDialog(const std::string& defaultName) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    std::string suggested = sanitizeFilename(defaultName);
    if (suggested.size() < 4 || suggested.substr(suggested.size() - 4) != ".fbx") {
        suggested += ".fbx";
    }
    strncpy_s(fileBuf, sizeof(fileBuf), suggested.c_str(), _TRUNCATE);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = "FBX Files (*.fbx)\0*.fbx\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "fbx";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetSaveFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    return sanitizeFilename(defaultName) + ".fbx";
#endif
}

static std::string showSavePngDialog(const std::string& defaultName) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    std::string stem = fs::path(defaultName).stem().string();
    std::string suggested = sanitizeFilename(stem) + ".png";
    strncpy_s(fileBuf, sizeof(fileBuf), suggested.c_str(), _TRUNCATE);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = "PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetSaveFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    return sanitizeFilename(defaultName) + ".png";
#endif
}

static std::string showSaveHexDialog(const std::string& defaultName) {
#ifdef _WIN32
    char fileBuf[MAX_PATH] = "";
    std::string suggested = sanitizeFilename(defaultName) + ".txt";
    strncpy_s(fileBuf, sizeof(fileBuf), suggested.c_str(), _TRUNCATE);

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = "HEX Dump (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = "txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetSaveFileNameA(&ofn)) {
        return std::string(fileBuf);
    }
    return "";
#else
    return sanitizeFilename(defaultName) + ".txt";
#endif
}

static std::string showSelectFolderDialog(const char* title) {
#ifdef _WIN32
    BROWSEINFOA bi{};
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
    if (pidl) {
        char pathBuf[MAX_PATH] = "";
        bool ok = SHGetPathFromIDListA(pidl, pathBuf) != FALSE;
        CoTaskMemFree(pidl);
        if (ok) return std::string(pathBuf);
    }
    return "";
#else
    (void)title;
    return ".";
#endif
}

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

    // Load default font + merge Font Awesome 6 Free Solid icons
    {
        ImFontConfig defaultConfig;
        defaultConfig.SizePixels = 13.0f;
        defaultConfig.PixelSnapH = true;
        io.Fonts->AddFontDefault(&defaultConfig);

        fs::path faPath = "fonts/fa-solid-900.ttf";
#ifdef _WIN32
        if (!fs::exists(faPath)) {
            char exePath[MAX_PATH] = "";
            if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) > 0) {
                faPath = fs::path(exePath).parent_path() / "fonts" / "fa-solid-900.ttf";
            }
        }
#endif
        if (fs::exists(faPath)) {
            ImFontConfig iconsConfig;
            iconsConfig.MergeMode = true;
            iconsConfig.PixelSnapH = true;
            iconsConfig.GlyphMinAdvanceX = 13.0f;
            static const ImWchar iconRanges[] = { ICON_MIN_FA, ICON_MAX_16_FA, 0 };
            io.Fonts->AddFontFromFileTTF(faPath.string().c_str(), 13.0f, &iconsConfig, iconRanges);
        }
    }

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 5.0f;
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;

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
    std::string currentFilePath;

    auto loadNifFile = [&](const std::string& path) -> bool {
        std::string resolvedPath = path;
        if (!fs::exists(resolvedPath)) {
            if (fs::exists("tests/" + path)) resolvedPath = "tests/" + path;
            else if (fs::exists("../" + path)) resolvedPath = "../" + path;
            else if (fs::exists("../../" + path)) resolvedPath = "../../" + path;
            else if (fs::exists("data/" + path)) resolvedPath = "data/" + path;
            else {
                std::cerr << "File does not exist: " << path << "\n";
                return false;
            }
        }
        try {
            std::cout << "Loading NIF: " << resolvedPath << "...\n";
            NiFile file(resolvedPath);
            sceneData.clear();
            textureManager.clear();
            sceneData = MeshExtractor::extractScene(file);

            // Bind textures from NiPixelData / NiPersistentSrcTextureRendererData (embedded or parallel external texture NIFs)
            textureManager.setAllowHashFallback(renderSettings.fallbackHashlessTextures);
            std::string modelDir = fs::path(resolvedPath).parent_path().string();
            textureManager.loadSceneTextures(file, sceneData, ui.getCustomTextureDir(), modelDir);

            camera.frameBounds(sceneData.getEffectiveMinBound(), sceneData.getEffectiveMaxBound(), renderSettings.rotateZtoY);
            currentFilePath = resolvedPath;
            strncpy_s(ui.filePathBuffer, resolvedPath.c_str(), sizeof(ui.filePathBuffer) - 1);
            std::cout << "Loaded " << sceneData.meshes.size() << " meshes, "
                << sceneData.totalTriangles << " triangles.\n";
            return true;
        }
        catch (const std::exception& e) {
            std::cerr << "Error loading NIF: " << e.what() << "\n";
            return false;
        }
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
        std::vector<const RenderableMesh*> toExport;
        toExport.reserve(sceneData.meshes.size());
        for (const auto& m : sceneData.meshes) {
            if (!m.visible) continue;
            if (m.isHidden && !renderSettings.showHidden) continue;
            toExport.push_back(&m);
        }
        if (toExport.empty()) {
            ui.setExportStatus(false, "No visible meshes to export.");
            return;
        }
        std::string defaultName = fs::path(currentFilePath).stem().string();
        std::string outPath = showSaveFbxDialog(defaultName);
        if (outPath.empty()) return;

        std::string err;
        size_t texCount = 0;
        if (FbxExporter::exportMeshes(outPath, toExport, renderSettings.rotateZtoY, false, err, &texCount)) {
            ui.setExportStatus(true, "Exported: " + fs::path(outPath).filename().string() +
                                     " (" + std::to_string(texCount) + " texture" + (texCount == 1 ? "" : "s") + ")");
        }
        else {
            ui.setExportStatus(false, "Export failed: " + err);
        }
    };
    ui.onExportSelectedFbx = [&]() {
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
        std::string outPath = showSaveFbxDialog(sceneData.selection.label);
        if (outPath.empty()) return;

        std::string err;
        size_t texCount = 0;
        if (FbxExporter::exportMeshes(outPath, toExport, renderSettings.rotateZtoY, true, err, &texCount)) {
            ui.setExportStatus(true, "Exported object: " + fs::path(outPath).filename().string() +
                                     " (" + std::to_string(texCount) + " texture" + (texCount == 1 ? "" : "s") + ")");
        }
        else {
            ui.setExportStatus(false, "Export failed: " + err);
        }
    };
    ui.onExportTexturePng = [&](GLuint texId, const std::string& texName) {
        std::string outPath = showSavePngDialog(texName);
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
        std::string folder = showSelectFolderDialog("Select folder to export PNG textures");
        if (folder.empty()) return;

        size_t exported = 0;
        std::string lastErr;
        for (const auto& tex : textures) {
            std::string stem = sanitizeFilename(fs::path(tex.name).stem().string());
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
        std::string outPath = showSaveHexDialog(defaultName);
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
    ui.onLoadKfDialog = [&]() {
        std::string kfPath = showOpenFileDialog("Gamebryo Keyframe (*.kf)\0*.kf\0All Files (*.*)\0*.*\0", "kf");
        if (kfPath.empty()) return;
        std::string err;
        if (KfLoader::loadIntoScene(kfPath, sceneData, err)) {
            ui.setExportStatus(true, "Loaded KF: " + sceneData.animations.externalClipName +
                               " (" + std::to_string(sceneData.animations.tracks.size()) + " tracks)");
        }
        else {
            ui.setExportStatus(false, err);
        }
    };
    ui.onLoadKfmDialog = [&]() {
        std::string kfmPath = showOpenFileDialog("Gamebryo KFM (*.kfm)\0*.kfm\0All Files (*.*)\0*.*\0", "kfm");
        if (kfmPath.empty()) return;
        KfmFile kfm;
        std::string err;
        if (!KfmParser::parse(kfmPath, kfm, err)) {
            ui.setExportStatus(false, err);
            return;
        }
        ui.loadedKfm = std::move(kfm);
        ui.activeKfmClipIndex = -1;
        // Auto-load master NIF if none is loaded or if it exists alongside the KFM
        std::string masterNif = KfmParser::resolveRelativePath(kfmPath, ui.loadedKfm.nifPath);
        if (!masterNif.empty() && fs::exists(masterNif) && sceneData.meshes.empty()) {
            if (ui.onLoadFile) ui.onLoadFile(masterNif);
        }
        ui.setExportStatus(true, "Loaded KFM: " + std::to_string(ui.loadedKfm.animations.size()) + " clips");
    };
    ui.onSelectKfmClip = [&](int clipIdx) {
        if (clipIdx < 0 || clipIdx >= static_cast<int>(ui.loadedKfm.animations.size())) return;
        const auto& anim = ui.loadedKfm.animations[clipIdx];
        std::string kfPath = KfmParser::resolveRelativePath(ui.loadedKfm.sourcePath, anim.kfPath);
        std::string err;
        if (KfLoader::loadIntoScene(kfPath, sceneData, err)) {
            ui.activeKfmClipIndex = clipIdx;
            ui.setExportStatus(true, "Playing clip: " + sceneData.animations.externalClipName);
        }
        else {
            ui.setExportStatus(false, err);
        }
    };
    ui.onClearExternalClip = [&]() {
        KfLoader::restoreEmbeddedTracks(sceneData);
        ui.activeKfmClipIndex = -1;
        ui.setExportStatus(true, "Cleared external clip");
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
                    else if (pathStr.size() >= 4) {
                        std::string ext = pathStr.substr(pathStr.size() - 4);
                        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                        if (ext == ".nif") {
                            loadNifFile(pathStr);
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

        // Skip rendering while window is minimized to save CPU/GPU
        int display_w, display_h;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        if (display_w == 0 || display_h == 0) {
            glfwWaitEventsTimeout(0.05);
            continue;
        }

        // Render 3D Scene to offscreen Framebuffer
        renderer.render(sceneData, camera, fbo, renderSettings);

        // Render ImGui UI
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        ui.render(window, sceneData, renderSettings, camera, fbo, textureManager, currentFilePath);

        ImGui::Render();

        // Final presentation
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    // Cleanup
    sceneData.clear();
    fbo.cleanup();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}

