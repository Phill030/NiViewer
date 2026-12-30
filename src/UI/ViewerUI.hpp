#pragma once
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <string>
#include <unordered_set>
#include <vector>
#include <memory>
#include <functional>

#include "Core/SceneTypes.hpp"
#include "Rendering/SceneRenderer.hpp"
#include "AssetExtraction/TextureManager.hpp"
#include "AssetExtraction/KfmParser.hpp"
#include "Core/Camera.hpp"
#include "Core/Framebuffer.hpp"
#include "UI/IViewerWindow.hpp"
#include "UI/ViewerContext.hpp"
#include "UI/Views/ViewportView.hpp"
#include "UI/Views/ViewerControlsView.hpp"
#include "UI/Views/SceneHierarchyView.hpp"
#include "UI/Views/BlockListView.hpp"
#include "UI/Views/AnimationTimelineView.hpp"
#include "UI/Views/ZoneExplorerView.hpp"
#include "UI/Views/WadExplorerView.hpp"
#include "UI/Views/TexturePreviewView.hpp"
#include "AssetExtraction/Wad/WadReader.hpp"

class ViewerUI
{
public:
    bool layoutNeedsReset = false;
    char filePathBuffer[512] = "";

    // Callbacks to communicate with main application
    std::function<void(const std::string&)> onLoadFile;
    std::function<void()> onOpenNifDialog;
    std::function<void()> onReloadTextures;
    std::function<void()> onResetCamera;
    std::function<void()> onExportSceneFbx;
    std::function<void()> onExportSelectedFbx;
    std::function<void(GLuint, const std::string&)> onExportTexturePng;
    std::function<void()> onExportAllTexturesPng;
    std::function<void(bool)> onSaveScreenshot;
    std::function<void(bool, int)> onCaptureAnim; // (isGif, fps)
    std::function<void(const NifBlockEntry&)> onExportBlockHex;
    std::function<void()> onLoadAnimDialog;
    std::function<void()> onOpenWadDialog;
    std::function<void(int)> onOpenWadEntry;
    std::function<void(int)> onExtractWadEntry;
    std::function<void()> onExtractAllWad;
    WadReader* wadReader = nullptr;
    std::function<void(int)> onSelectKfmClip;
    std::function<void()> onClearExternalClip;
    KfmFile loadedKfm;
    int activeKfmClipIndex = -1;
    FbxExportOptions fbxOptions{};

    void setExportStatus(bool success, const std::string& message);
    void setExportProgress(bool active, float progress, const std::string& message);
    void showToast(const std::string& message, bool isError = false, float duration = 3.5f);

    struct FontChoice
    {
        std::string name;
        ImFont* font = nullptr;
    };
    void setAvailableFonts(std::vector<FontChoice> fonts, int initialIndex = 0);
    void openCommandPaletteWadMode();

    ViewerUI();

    void render(GLFWwindow* window,
                SceneData& sceneData,
                RenderSettings& renderSettings,
                OrbitCamera& camera,
                Framebuffer& fbo,
                TextureManager& textureManager,
                const std::string& currentFilePath,
                const SceneRenderer* renderer = nullptr);

    // Typed access for the app code to reach specific windows directly
    // (e.g. feeding ZoneExplorerView data after a WAD loads, or reading
    // the texture directory typed into Viewer Controls).
    ZoneExplorerView& getZoneExplorer() { return *m_zoneExplorerView; }
    const char* getCustomTextureDir() const { return m_viewerControlsView->getTextureDir(); }
    void setCustomTextureDir(const std::string& dir) { m_viewerControlsView->setTextureDir(dir); }

private:
    float m_menuBarHeight = 0.0f;
    bool m_dockLayoutBuilt = false;
    std::string m_exportStatusMessage;
    bool m_exportStatusIsError = false;
    std::string m_cachedStatusFilePath;
    std::string m_cachedStatusFileName;
    bool m_exportInProgress = false;
    float m_exportProgress = 0.0f;
    std::string m_exportProgressText;

    struct ToastItem
    {
        std::string message;
        bool isError = false;
        float remaining = 3.5f;
        float maxDuration = 3.5f;
    };
    std::vector<ToastItem> m_toasts;

    void renderToasts();
    void renderStatusBar(const SceneData& sceneData, const std::string& currentFilePath);
    void renderCommandPalette(ViewerContext& ctx);
    void renderHelpWindow();

    // Command Palette (Ctrl+P) — doubles as WAD file tree browser when a .wad is dropped
    bool m_cmdPaletteOpen = false;
    bool m_cmdPaletteWadMode = false;
    bool m_cmdPaletteFocusInput = false;
    char m_cmdPaletteQuery[160] = "";
    int m_cmdPaletteSelected = 0;
    std::unordered_set<std::string> m_wadPaletteExpanded;

    // Help & Reference window
    bool m_helpWindowOpen = false;
    int m_helpInitialTab = 0;

    // Runtime UI font selection
    std::vector<FontChoice> m_fonts;
    int m_activeFontIndex = 0;

    // Ownership lives in m_windows; these are non-owning pointers cached
    // at construction time purely for the typed accessors above.
    ViewportView* m_viewportView = nullptr;
    ViewerControlsView* m_viewerControlsView = nullptr;
    SceneHierarchyView* m_sceneHierarchyView = nullptr;
    BlockListView* m_blockListView = nullptr;
    AnimationTimelineView* m_animationTimelineView = nullptr;
    ZoneExplorerView* m_zoneExplorerView = nullptr;
    WadExplorerView* m_wadExplorerView = nullptr;
    TexturePreviewView* m_texturePreviewView = nullptr;

    std::vector<std::unique_ptr<IViewerWindow>> m_windows;

    void renderMainMenuBar(GLFWwindow* window,
                           const SceneData& sceneData,
                           RenderSettings& renderSettings,
                           OrbitCamera& camera,
                           const std::string& currentFilePath);
    void buildDefaultDockLayout(ImGuiID dockspaceId);
};