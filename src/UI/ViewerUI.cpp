#include "ViewerUI.hpp"
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

ViewerUI::ViewerUI() {
    auto viewport = std::make_unique<ViewportView>();
    auto controls = std::make_unique<ViewerControlsView>();
    auto hierarchy = std::make_unique<SceneHierarchyView>();
    auto blocks = std::make_unique<BlockListView>();
    auto animTimeline = std::make_unique<AnimationTimelineView>();
    auto zones = std::make_unique<ZoneExplorerView>();
    auto textures = std::make_unique<TexturePreviewView>();

    m_viewportView = viewport.get();
    m_viewerControlsView = controls.get();
    m_sceneHierarchyView = hierarchy.get();
    m_blockListView = blocks.get();
    m_animationTimelineView = animTimeline.get();
    m_zoneExplorerView = zones.get();
    m_texturePreviewView = textures.get();

    // Zone Explorer starts closed until toggled or opened, keeping the initial IDE workspace crisp
    m_zoneExplorerView->setOpen(false);

    m_windows.push_back(std::move(viewport));
    m_windows.push_back(std::move(controls));
    m_windows.push_back(std::move(hierarchy));
    m_windows.push_back(std::move(blocks));
    m_windows.push_back(std::move(animTimeline));
    m_windows.push_back(std::move(zones));
    m_windows.push_back(std::move(textures));
}

void ViewerUI::buildDefaultDockLayout(ImGuiID dockspaceId) {
    ImGuiViewport* vp = ImGui::GetMainViewport();

    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, vp->WorkSize);

    ImGuiID dockMain = dockspaceId;
    ImGuiID dockBottom = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.25f, nullptr, &dockMain);
    ImGuiID dockLeft = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Left, 0.22f, nullptr, &dockMain);
    ImGuiID dockRight = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.26f, nullptr, &dockMain);

    // Center: 3D Viewport
    ImGui::DockBuilderDockWindow(m_viewportView->getTitle(), dockMain);

    // Left: Node Tree / Scene Hierarchy (+ Zone Explorer tabbed)
    ImGui::DockBuilderDockWindow(m_sceneHierarchyView->getTitle(), dockLeft);
    ImGui::DockBuilderDockWindow(m_zoneExplorerView->getTitle(), dockLeft);

    // Right: Settings / Viewer Controls (+ Textures tabbed)
    ImGui::DockBuilderDockWindow(m_viewerControlsView->getTitle(), dockRight);
    ImGui::DockBuilderDockWindow(m_texturePreviewView->getTitle(), dockRight);

    // Bottom: Inspection / Block List (+ Animation tabbed, Block List active initially)
    ImGui::DockBuilderDockWindow(m_animationTimelineView->getTitle(), dockBottom);
    ImGui::DockBuilderDockWindow(m_blockListView->getTitle(), dockBottom);

    ImGui::DockBuilderFinish(dockspaceId);
    m_dockLayoutBuilt = true;
}

void ViewerUI::renderMainMenuBar(GLFWwindow* window, const SceneData& sceneData) {
    m_menuBarHeight = 0.0f;
    if (ImGui::BeginMainMenuBar()) {
        m_menuBarHeight = ImGui::GetWindowSize().y;
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Export Scene as .fbx...")) {
                if (onExportSceneFbx) onExportSceneFbx();
            }
            if (ImGui::MenuItem("Export Selected as .fbx...", nullptr, false, sceneData.selection.hasSelection())) {
                if (onExportSelectedFbx) onExportSelectedFbx();
            }
            if (ImGui::MenuItem("Export All Textures (.png)...")) {
                if (onExportAllTexturesPng) onExportAllTexturesPng();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Reset Camera", "F")) {
                if (onResetCamera) onResetCamera();
            }
            if (ImGui::MenuItem("Reload Textures", "R")) {
                if (onReloadTextures) onReloadTextures();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exit", "Alt+F4")) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Windows")) {
            for (auto& win : m_windows) {
                if (!win->isToggleable()) continue;
                bool open = win->isOpen();
                if (ImGui::MenuItem(win->getTitle(), nullptr, &open)) {
                    win->setOpen(open);
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Reset Layout")) {
                layoutNeedsReset = true;
                m_viewportView->setOpen(true);
                m_sceneHierarchyView->setOpen(true);
                m_viewerControlsView->setOpen(true);
                m_blockListView->setOpen(true);
                m_animationTimelineView->setOpen(true);
                m_texturePreviewView->setOpen(true);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Help")) {
            ImGui::BulletText("Drag & Drop: Drop any .nif file directly onto the window.");
            ImGui::BulletText("Textures: Drop a texture folder or .dds file to load textures.");
            ImGui::BulletText("Controls: Left-drag to rotate, Right-drag to pan, Scroll to zoom.");
            ImGui::BulletText("Selection: Left-click object to select, Right-click for export/isolate menu.");
            ImGui::BulletText("Docking: Drag any window tab to dock left, right, top, bottom, or center.");
            ImGui::BulletText("NiViewer by Phill030 is licensed under CC BY-NC-SA 4.0!");
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
}

void ViewerUI::render(GLFWwindow* window,
                      SceneData& sceneData,
                      RenderSettings& renderSettings,
                      OrbitCamera& camera,
                      Framebuffer& fbo,
                      TextureManager& textureManager,
                      const std::string& currentFilePath) {
    renderMainMenuBar(window, sceneData);

    // Full-window dockspace with magnetic docking zones (left, right, top, bottom, center)
    ImGuiID dockspaceId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);
    if (!m_dockLayoutBuilt || layoutNeedsReset) {
        // Only build default layout if no saved imgui.ini node exists or user clicked Reset Layout
        ImGuiDockNode* existingNode = ImGui::DockBuilderGetNode(dockspaceId);
        if (layoutNeedsReset || existingNode == nullptr || !existingNode->IsSplitNode()) {
            buildDefaultDockLayout(dockspaceId);
        }
        else {
            m_dockLayoutBuilt = true;
        }
    }

    ImGuiCond layoutCond = layoutNeedsReset ? ImGuiCond_Always : ImGuiCond_FirstUseEver;

    std::function<void()> openTexturesFn = [&]() {
        m_texturePreviewView->setOpen(true);
        ImGui::SetWindowFocus(m_texturePreviewView->getTitle());
    };

    ViewerContext ctx {
        window,
        sceneData,
        renderSettings,
        camera,
        fbo,
        textureManager,
        currentFilePath,
        m_menuBarHeight,
        onLoadFile,
        onReloadTextures,
        onResetCamera,
        onExportSceneFbx,
        onExportSelectedFbx,
        onExportTexturePng,
        onExportAllTexturesPng,
        openTexturesFn,
        onExportBlockHex,
        onLoadKfDialog,
        onLoadKfmDialog,
        onSelectKfmClip,
        onClearExternalClip,
        loadedKfm,
        activeKfmClipIndex,
        m_exportStatusMessage,
        m_exportStatusIsError
    };

    for (auto& win : m_windows) {
        if (win->isOpen()) {
            win->render(ctx, layoutCond);
        }
    }

    // Advance animation clock every frame regardless of which tab is focused or open
    if (sceneData.animations.scrubbing) {
        sceneData.animations.hasPlayed = true;
    }
    if (sceneData.animations.playing && !sceneData.animations.scrubbing && !sceneData.animations.empty()) {
        auto& anim = sceneData.animations;
        anim.hasPlayed = true;
        float startT = anim.startTime;
        float stopT = (anim.stopTime > anim.startTime) ? anim.stopTime : (startT + 1.0f);
        float dur = std::max(stopT - startT, 0.001f);
        anim.currentTime += ImGui::GetIO().DeltaTime * anim.playbackSpeed;
        if (anim.currentTime > stopT) {
            if (anim.loop) {
                anim.currentTime = startT + std::fmod(anim.currentTime - startT, dur);
            }
            else {
                anim.currentTime = stopT;
                anim.playing = false;
            }
        }
        else if (anim.currentTime < startT) {
            anim.currentTime = startT;
        }
    }

    layoutNeedsReset = false;
}
