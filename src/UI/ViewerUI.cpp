#include "ViewerUI.hpp"
#include "UI/WadFileVisuals.hpp"
#include <IconsFontAwesome6.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string_view>

namespace {
bool cmdContainsCI(std::string_view hay, std::string_view needleLower) {
    if (needleLower.empty()) return true;
    if (needleLower.size() > hay.size()) return false;
    const size_t limit = hay.size() - needleLower.size();
    for (size_t i = 0; i <= limit; ++i) {
        size_t j = 0;
        while (j < needleLower.size() &&
               static_cast<char>(std::tolower(static_cast<unsigned char>(hay[i + j]))) == needleLower[j]) {
            ++j;
        }
        if (j == needleLower.size()) return true;
    }
    return false;
}
} // namespace

void ViewerUI::setAvailableFonts(std::vector<FontChoice> fonts, int initialIndex) {
    m_fonts = std::move(fonts);
    if (m_fonts.empty()) {
        m_activeFontIndex = 0;
        return;
    }
    m_activeFontIndex = std::clamp(initialIndex, 0, static_cast<int>(m_fonts.size()) - 1);
    if (m_fonts[m_activeFontIndex].font) {
        ImGui::GetIO().FontDefault = m_fonts[m_activeFontIndex].font;
    }
}

ViewerUI::ViewerUI() {
    auto viewport = std::make_unique<ViewportView>();
    auto controls = std::make_unique<ViewerControlsView>();
    auto hierarchy = std::make_unique<SceneHierarchyView>();
    auto blocks = std::make_unique<BlockListView>();
    auto animTimeline = std::make_unique<AnimationTimelineView>();
    auto zones = std::make_unique<ZoneExplorerView>();
    auto wadView = std::make_unique<WadExplorerView>();
    auto textures = std::make_unique<TexturePreviewView>();

    m_viewportView = viewport.get();
    m_viewerControlsView = controls.get();
    m_sceneHierarchyView = hierarchy.get();
    m_blockListView = blocks.get();
    m_animationTimelineView = animTimeline.get();
    m_zoneExplorerView = zones.get();
    m_wadExplorerView = wadView.get();
    m_texturePreviewView = textures.get();

    // Zone Explorer starts closed until toggled or opened, keeping the initial IDE workspace crisp
    m_zoneExplorerView->setOpen(false);
    m_wadExplorerView->setOpen(true);

    m_windows.push_back(std::move(viewport));
    m_windows.push_back(std::move(controls));
    m_windows.push_back(std::move(hierarchy));
    m_windows.push_back(std::move(blocks));
    m_windows.push_back(std::move(animTimeline));
    m_windows.push_back(std::move(zones));
    m_windows.push_back(std::move(wadView));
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

    // Left: Node Tree / Scene Hierarchy (+ WAD Archive & Zone Explorer tabbed)
    ImGui::DockBuilderDockWindow(m_wadExplorerView->getTitle(), dockLeft);
    ImGui::DockBuilderDockWindow(m_zoneExplorerView->getTitle(), dockLeft);
    ImGui::DockBuilderDockWindow(m_sceneHierarchyView->getTitle(), dockLeft);

    // Right: Settings / Viewer Controls (+ Textures tabbed)
    ImGui::DockBuilderDockWindow(m_viewerControlsView->getTitle(), dockRight);
    ImGui::DockBuilderDockWindow(m_texturePreviewView->getTitle(), dockRight);

    // Bottom: Inspection / Block List (+ Animation tabbed, Block List active initially)
    ImGui::DockBuilderDockWindow(m_animationTimelineView->getTitle(), dockBottom);
    ImGui::DockBuilderDockWindow(m_blockListView->getTitle(), dockBottom);

    ImGui::DockBuilderFinish(dockspaceId);
    m_dockLayoutBuilt = true;
}

void ViewerUI::renderMainMenuBar(GLFWwindow* window,
                                 const SceneData& sceneData,
                                 RenderSettings& renderSettings,
                                 OrbitCamera& camera,
                                 const std::string& currentFilePath) {
    m_menuBarHeight = 0.0f;
    if (ImGui::BeginMainMenuBar()) {
        m_menuBarHeight = ImGui::GetWindowSize().y;
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN " Open NIF File...")) {
                if (onOpenNifDialog) onOpenNifDialog();
            }
            if (ImGui::MenuItem(ICON_FA_BOX_ARCHIVE " Open WAD Archive...")) {
                if (onOpenWadDialog) onOpenWadDialog();
            }
            if (ImGui::MenuItem(ICON_FA_FILM " Load Animation (.kf/.kfm)...")) {
                if (onLoadAnimDialog) onLoadAnimDialog();
            }
            if (sceneData.animations.hasExternalClip) {
                if (ImGui::MenuItem(ICON_FA_XMARK " Clear External Clip")) {
                    if (onClearExternalClip) onClearExternalClip();
                }
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_FILE_EXPORT " Export Scene...")) {
                if (onExportSceneFbx) onExportSceneFbx();
            }
            if (ImGui::MenuItem(ICON_FA_OBJECT_GROUP " Export Selected...", nullptr, false, sceneData.selection.hasSelection())) {
                if (onExportSelectedFbx) onExportSelectedFbx();
            }
            if (ImGui::MenuItem(ICON_FA_DOWNLOAD " Export All Textures...")) {
                if (onExportAllTexturesPng) onExportAllTexturesPng();
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_ROTATE_RIGHT " Reload Textures", "R")) {
                if (onReloadTextures) onReloadTextures();
            }
            if (ImGui::MenuItem(ICON_FA_MAGNIFYING_GLASS " Command Palette...", "Ctrl+P")) {
                m_cmdPaletteOpen = true;
                m_cmdPaletteQuery[0] = '\0';
                m_cmdPaletteSelected = 0;
                m_cmdPaletteFocusInput = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exit", "Alt+F4")) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("View")) {
            if (ImGui::MenuItem(ICON_FA_CROSSHAIRS " Reset Camera", "F")) {
                if (onResetCamera) onResetCamera();
            }
            if (ImGui::BeginMenu(ICON_FA_CUBE " Camera Presets")) {
                if (ImGui::MenuItem("Front"))  camera.setViewPreset(CameraViewPreset::Front);
                if (ImGui::MenuItem("Back"))   camera.setViewPreset(CameraViewPreset::Back);
                if (ImGui::MenuItem("Left"))   camera.setViewPreset(CameraViewPreset::Left);
                if (ImGui::MenuItem("Right"))  camera.setViewPreset(CameraViewPreset::Right);
                if (ImGui::MenuItem("Top"))    camera.setViewPreset(CameraViewPreset::Top);
                if (ImGui::MenuItem("Bottom")) camera.setViewPreset(CameraViewPreset::Bottom);
                ImGui::EndMenu();
            }
            ImGui::MenuItem(ICON_FA_ROTATE " Turntable", nullptr, &camera.turntableEnabled);
            ImGui::Separator();
            ImGui::MenuItem("Wireframe", nullptr, &renderSettings.wireframe);
            ImGui::MenuItem("Backface Culling", nullptr, &renderSettings.culling);
            ImGui::MenuItem("Floor Grid", nullptr, &renderSettings.showFloorGrid);
            ImGui::MenuItem("Show Hidden Objects", nullptr, &renderSettings.showHidden);
            ImGui::MenuItem("Scene Lights", nullptr, &renderSettings.useSceneLights);
            ImGui::MenuItem("Light Gizmos", nullptr, &renderSettings.showLightGizmos);
            ImGui::MenuItem("Enable Textures", nullptr, &renderSettings.enableTextures);
            if (!m_fonts.empty()) {
                ImGui::Separator();
                if (ImGui::BeginMenu(ICON_FA_FONT " Font")) {
                    for (int i = 0; i < static_cast<int>(m_fonts.size()); ++i) {
                        bool isSel = (i == m_activeFontIndex);
                        if (ImGui::MenuItem(m_fonts[i].name.c_str(), nullptr, isSel)) {
                            m_activeFontIndex = i;
                            if (m_fonts[i].font) {
                                ImGui::GetIO().FontDefault = m_fonts[i].font;
                            }
                        }
                    }
                    ImGui::EndMenu();
                }
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Debug")) {
            if (ImGui::MenuItem("Lit (Default)", nullptr, renderSettings.debugViewMode == 0 && !renderSettings.useNormalsColor)) {
                renderSettings.debugViewMode = 0;
                renderSettings.useNormalsColor = false;
            }
            if (ImGui::MenuItem("Normals", nullptr, renderSettings.debugViewMode == 1 || renderSettings.useNormalsColor)) {
                renderSettings.debugViewMode = 1;
                renderSettings.useNormalsColor = false;
            }
            if (ImGui::MenuItem("Vertex Colors", nullptr, renderSettings.debugViewMode == 2)) {
                renderSettings.debugViewMode = 2;
                renderSettings.useNormalsColor = false;
            }
            if (ImGui::MenuItem("UV Checker", nullptr, renderSettings.debugViewMode == 3)) {
                renderSettings.debugViewMode = 3;
                renderSettings.useNormalsColor = false;
            }
            ImGui::Separator();
            ImGui::MenuItem("Wireframe Overlay", nullptr, &renderSettings.wireframeOverlay);
            ImGui::MenuItem("Bounding Box (Selected)", nullptr, &renderSettings.showBoundingBox);
            ImGui::Separator();
            ImGui::MenuItem("Light Gizmos (Clickable)", nullptr, &renderSettings.showLightGizmos);
            ImGui::MenuItem("Particle Emitter Gizmos (Clickable)", nullptr, &renderSettings.showEmitterGizmos);
            ImGui::Separator();
            ImGui::MenuItem("Skeleton / Bone Overlay", nullptr, &renderSettings.showSkeletonOverlay);
            ImGui::MenuItem("Show Bone Names", nullptr, &renderSettings.showBoneNames);
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Performance")) {
            ImGui::MenuItem("V-Sync", nullptr, &renderSettings.vsync);
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Capture")) {
            if (ImGui::MenuItem(ICON_FA_CAMERA " Save Screenshot...")) {
                if (onSaveScreenshot) onSaveScreenshot(false);
            }
            if (ImGui::MenuItem(ICON_FA_IMAGE " Save Screenshot (No Background)...")) {
                if (onSaveScreenshot) onSaveScreenshot(true);
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_FILM " Capture Animation as GIF...")) {
                if (onCaptureAnim) onCaptureAnim(true, 15);
            }
            if (ImGui::MenuItem(ICON_FA_VIDEO " Capture Animation as MP4...")) {
                if (onCaptureAnim) onCaptureAnim(false, 30);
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
            if (ImGui::MenuItem(ICON_FA_BOOK_OPEN " Controls & Guide...")) {
                m_helpWindowOpen = true;
                m_helpInitialTab = 0;
            }
            if (ImGui::MenuItem(ICON_FA_KEYBOARD " Keyboard Shortcuts...")) {
                m_helpWindowOpen = true;
                m_helpInitialTab = 1;
            }
            if (ImGui::MenuItem(ICON_FA_MAGNIFYING_GLASS " Command Palette...", "Ctrl+P")) {
                m_cmdPaletteOpen = true;
                m_cmdPaletteQuery[0] = '\0';
                m_cmdPaletteSelected = 0;
                m_cmdPaletteFocusInput = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_CIRCLE_INFO " About NiViewer...")) {
                m_helpWindowOpen = true;
                m_helpInitialTab = 2;
            }
            ImGui::EndMenu();
        }

        // Centered loaded model name in the top menu bar (plain text, no pill or icon)
        if (!currentFilePath.empty()) {
            if (m_cachedStatusFilePath != currentFilePath) {
                m_cachedStatusFilePath = currentFilePath;
                m_cachedStatusFileName = std::filesystem::path(currentFilePath).filename().string();
            }
            const float afterMenusX = ImGui::GetCursorPosX() + 16.0f;
            const float barW = ImGui::GetWindowWidth();
            ImVec2 tsz = ImGui::CalcTextSize(m_cachedStatusFileName.c_str());
            float centerX = (barW - tsz.x) * 0.5f;
            if (centerX > afterMenusX && centerX + tsz.x < barW - 12.0f) {
                ImGui::SetCursorPosX(centerX);
                ImGui::TextDisabled("%s", m_cachedStatusFileName.c_str());
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", currentFilePath.c_str());
                }
            }
        }
        ImGui::EndMainMenuBar();
    }
}

void ViewerUI::setExportStatus(bool success, const std::string& message) {
    m_exportStatusIsError = !success;
    m_exportStatusMessage = message;
    showToast(message, !success, success ? 3.5f : 5.5f);
}

void ViewerUI::setExportProgress(bool active, float progress, const std::string& message) {
    m_exportInProgress = active;
    m_exportProgress = std::clamp(progress, 0.0f, 1.0f);
    m_exportProgressText = message;
}

void ViewerUI::showToast(const std::string& message, bool isError, float duration) {
    if (message.empty()) return;
    ToastItem t;
    t.message = message;
    t.isError = isError;
    t.remaining = duration;
    t.maxDuration = std::max(duration, 0.1f);
    m_toasts.push_back(std::move(t));
    if (m_toasts.size() > 5) {
        m_toasts.erase(m_toasts.begin());
    }
}

void ViewerUI::renderToasts() {
    if (m_toasts.empty() && !m_exportInProgress) return;
    ImGuiIO& io = ImGui::GetIO();
    const float dt = io.DeltaTime;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float padX = 16.0f;
    float curY = vp->WorkPos.y + vp->WorkSize.y - 38.0f; // sit above bottom status bar

    ImDrawList* dl = ImGui::GetForegroundDrawList();

    // Live export progress toast (stays pinned until finished)
    if (m_exportInProgress) {
        char buf[160];
        snprintf(buf, sizeof(buf), "%s  %s (%.0f%%)", ICON_FA_SPINNER,
                 m_exportProgressText.empty() ? "Exporting FBX..." : m_exportProgressText.c_str(),
                 m_exportProgress * 100.0f);
        ImVec2 sz = ImGui::CalcTextSize(buf);
        float w = std::max(240.0f, sz.x + 28.0f);
        float h = sz.y + 24.0f;
        curY -= h;
        ImVec2 p0(vp->WorkPos.x + vp->WorkSize.x - padX - w, curY);
        ImVec2 p1(p0.x + w, p0.y + h);
        dl->AddRectFilled(p0, p1, IM_COL32(22, 27, 36, 240), 7.0f);
        dl->AddRect(p0, p1, IM_COL32(72, 152, 255, 210), 7.0f, 0, 1.2f);
        dl->AddText(ImVec2(p0.x + 12.0f, p0.y + ((h - 10.0f) - sz.y) * 0.5f), IM_COL32(230, 242, 255, 255), buf);
        // Progress bar
        float barX0 = p0.x + 12.0f;
        float barX1 = p1.x - 12.0f;
        float barY0 = p1.y - 9.0f;
        float barY1 = p1.y - 5.0f;
        dl->AddRectFilled(ImVec2(barX0, barY0), ImVec2(barX1, barY1), IM_COL32(45, 52, 66, 255), 2.0f);
        dl->AddRectFilled(ImVec2(barX0, barY0),
                          ImVec2(barX0 + (barX1 - barX0) * m_exportProgress, barY1),
                          IM_COL32(72, 160, 255, 255), 2.0f);
        curY -= 8.0f;
    }

    for (size_t i = m_toasts.size(); i-- > 0;) {
        auto& t = m_toasts[i];
        t.remaining -= dt;
        if (t.remaining <= 0.0f) {
            m_toasts.erase(m_toasts.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        float alpha = std::clamp(t.remaining / 0.5f, 0.0f, 1.0f);
        const char* icon = t.isError ? ICON_FA_CIRCLE_EXCLAMATION : ICON_FA_CIRCLE_CHECK;
        ImU32 accent = t.isError
            ? IM_COL32(255, 92, 92, static_cast<int>(alpha * 255))
            : IM_COL32(78, 214, 134, static_cast<int>(alpha * 255));
        ImU32 bg = IM_COL32(22, 26, 34, static_cast<int>(alpha * 238));
        ImU32 textCol = IM_COL32(236, 242, 250, static_cast<int>(alpha * 255));

        std::string full = std::string(icon) + "  " + t.message;
        ImVec2 sz = ImGui::CalcTextSize(full.c_str());
        float w = sz.x + 28.0f;
        float h = sz.y + 16.0f;
        curY -= h;
        ImVec2 p0(vp->WorkPos.x + vp->WorkSize.x - padX - w, curY);
        ImVec2 p1(p0.x + w, p0.y + h);
        dl->AddRectFilled(p0, p1, bg, 7.0f);
        dl->AddRectFilled(p0, ImVec2(p0.x + 4.0f, p1.y), accent, 7.0f, ImDrawFlags_RoundCornersLeft);
        dl->AddRect(p0, p1, IM_COL32(60, 70, 88, static_cast<int>(alpha * 180)), 7.0f);
        dl->AddText(ImVec2(p0.x + 14.0f, p0.y + (h - sz.y) * 0.5f), textCol, full.c_str());
        curY -= 8.0f;
    }
}

void ViewerUI::renderStatusBar(const SceneData& sceneData, const std::string& currentFilePath) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float barH = 24.0f;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x, vp->WorkPos.y + vp->WorkSize.y - barH));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, barH));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.08f, 0.09f, 0.12f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    if (ImGui::Begin("##MainStatusBar", nullptr, flags)) {
        const float textY = (barH - ImGui::GetTextLineHeight()) * 0.5f;
        ImGui::SetCursorPosY(textY);
        if (m_exportInProgress) {
            ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), ICON_FA_SPINNER "  %s",
                               m_exportProgressText.empty() ? "Exporting..." : m_exportProgressText.c_str());
            ImGui::SameLine();
            ImGui::SetCursorPosY((barH - 12.0f) * 0.5f);
            ImGui::ProgressBar(m_exportProgress, ImVec2(130.0f, 12.0f), "");
        }
        else if (!m_exportStatusMessage.empty()) {
            ImVec4 col = m_exportStatusIsError ? ImVec4(1.0f, 0.45f, 0.45f, 1.0f) : ImVec4(0.55f, 0.90f, 0.65f, 1.0f);
            ImGui::TextColored(col, "%s  %s",
                               m_exportStatusIsError ? ICON_FA_CIRCLE_EXCLAMATION : ICON_FA_CIRCLE_CHECK,
                               m_exportStatusMessage.c_str());
        }
        else if (!currentFilePath.empty()) {
            if (m_cachedStatusFilePath != currentFilePath) {
                m_cachedStatusFilePath = currentFilePath;
                m_cachedStatusFileName = std::filesystem::path(currentFilePath).filename().string();
            }
            ImGui::TextDisabled(ICON_FA_CUBE "  %s  |  %zu meshes  |  %u tris",
                                m_cachedStatusFileName.c_str(), sceneData.meshes.size(), sceneData.totalTriangles);
        }
        else {
            ImGui::TextDisabled("Ready  —  Drop a .nif / .kf / .kfm file to open  |  Ctrl+P Command Palette");
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void ViewerUI::openCommandPaletteWadMode() {
    m_cmdPaletteOpen = true;
    m_cmdPaletteWadMode = true;
    m_cmdPaletteQuery[0] = '\0';
    m_cmdPaletteSelected = 0;
    m_cmdPaletteFocusInput = true;
    m_wadPaletteExpanded.clear();
}

void ViewerUI::renderCommandPalette(ViewerContext& ctx) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_P, false)) {
        m_cmdPaletteOpen = !m_cmdPaletteOpen;
        if (m_cmdPaletteOpen) {
            m_cmdPaletteWadMode = false;
            m_cmdPaletteQuery[0] = '\0';
            m_cmdPaletteSelected = 0;
            m_cmdPaletteFocusInput = true;
        }
    }
    if (!m_cmdPaletteOpen) return;

    // Special WAD Tree Mode (triggered automatically when dropping a .wad onto the window)
    if (m_cmdPaletteWadMode && wadReader && wadReader->isOpen()) {
        ImGuiViewport* vp = ImGui::GetMainViewport();
        const float paletteW = std::min(620.0f, vp->WorkSize.x - 48.0f);
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + (vp->WorkSize.x - paletteW) * 0.5f,
                                       vp->WorkPos.y + std::max(56.0f, vp->WorkSize.y * 0.12f)),
                                ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(paletteW, 0.0f), ImGuiCond_Always);

        ImGuiWindowFlags pFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                  ImGuiWindowFlags_AlwaysAutoResize;
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f, 0.11f, 0.15f, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.32f, 0.58f, 0.92f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));

        bool closeWadPalette = false;
        int openRecordIdx = -1;

        if (ImGui::Begin("##CommandPaletteWad", nullptr, pFlags)) {
            ImGui::TextColored(ImVec4(0.55f, 0.82f, 1.0f, 1.0f), ICON_FA_BOX_ARCHIVE "  %s",
                               std::filesystem::path(wadReader->getPath()).filename().string().c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("(%zu supported files)", wadReader->getSupportedFileCount());

            if (m_cmdPaletteFocusInput) {
                ImGui::SetKeyboardFocusHere();
                m_cmdPaletteFocusInput = false;
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.15f, 0.17f, 0.22f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 7.0f));
            bool pressedEnter = ImGui::InputTextWithHint("##wadPaletteInput",
                                                         ICON_FA_MAGNIFYING_GLASS "  Filter WAD files (.nif / .kf / .kfm)...",
                                                         m_cmdPaletteQuery, sizeof(m_cmdPaletteQuery),
                                                         ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::IsItemEdited()) {
                m_cmdPaletteSelected = 0;
            }
            ImGui::PopStyleVar();
            ImGui::PopStyleColor();

            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) closeWadPalette = true;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                !ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
                closeWadPalette = true;
            }

            ImGui::Separator();

            std::string qLower(m_cmdPaletteQuery);
            std::transform(qLower.begin(), qLower.end(), qLower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            auto wadIcon = [](const std::string& p) -> std::pair<const char*, ImVec4> {
                return WadFileVisuals::getIconAndColor(p);
            };

            struct WadPalRow {
                bool isDir = false;
                int depth = 0;
                int recordIndex = -1;
                int parentRow = -1;
                size_t childCount = 0;
                std::string label;
                std::string fullPath;
            };
            std::vector<WadPalRow> rows;

            if (qLower.empty()) {
                std::function<void(const WadTreeNode&, int, int)> flatten = [&](const WadTreeNode& node, int depth, int parentRow) {
                    int myRow = static_cast<int>(rows.size());
                    WadPalRow r;
                    r.isDir = node.isDir;
                    r.depth = depth;
                    r.recordIndex = node.recordIndex;
                    r.parentRow = parentRow;
                    r.childCount = node.children.size();
                    r.label = node.name;
                    r.fullPath = node.fullPath;
                    rows.push_back(std::move(r));
                    if (node.isDir && m_wadPaletteExpanded.count(node.fullPath) > 0) {
                        for (const auto& ch : node.children) {
                            flatten(ch, depth + 1, myRow);
                        }
                    }
                };
                const auto& root = wadReader->getSupportedTree();
                for (const auto& ch : root.children) {
                    flatten(ch, 0, -1);
                }
            }
            else {
                const auto& recs = wadReader->getRecords();
                for (int i = 0; i < static_cast<int>(recs.size()) && rows.size() < 200; ++i) {
                    if (!WadReader::isSupportedExtension(recs[i].filename)) continue;
                    if (!cmdContainsCI(recs[i].filename, qLower)) continue;
                    WadPalRow r;
                    r.isDir = false;
                    r.depth = 0;
                    r.recordIndex = i;
                    r.parentRow = -1;
                    r.label = recs[i].filename;
                    r.fullPath = recs[i].filename;
                    rows.push_back(std::move(r));
                }
            }

            if (rows.empty()) {
                m_cmdPaletteSelected = 0;
            }
            else {
                m_cmdPaletteSelected = std::clamp(m_cmdPaletteSelected, 0, static_cast<int>(rows.size()) - 1);
            }

            // Full arrow-key navigation across visible tree rows
            const bool keyDown = ImGui::IsKeyPressed(ImGuiKey_DownArrow, true);
            const bool keyUp = ImGui::IsKeyPressed(ImGuiKey_UpArrow, true);
            const bool keyRight = ImGui::IsKeyPressed(ImGuiKey_RightArrow, false);
            const bool keyLeft = ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false);
            const bool keyEnter = pressedEnter || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
            bool movedSelection = false;

            if (!rows.empty()) {
                if (keyDown) {
                    m_cmdPaletteSelected = (m_cmdPaletteSelected + 1) % static_cast<int>(rows.size());
                    movedSelection = true;
                }
                else if (keyUp) {
                    m_cmdPaletteSelected = (m_cmdPaletteSelected - 1 + static_cast<int>(rows.size())) % static_cast<int>(rows.size());
                    movedSelection = true;
                }
                else if (qLower.empty() && keyRight) {
                    const auto& sel = rows[m_cmdPaletteSelected];
                    if (sel.isDir) {
                        if (m_wadPaletteExpanded.count(sel.fullPath) == 0) {
                            m_wadPaletteExpanded.insert(sel.fullPath);
                        }
                        else if (m_cmdPaletteSelected + 1 < static_cast<int>(rows.size()) &&
                                 rows[m_cmdPaletteSelected + 1].parentRow == m_cmdPaletteSelected) {
                            m_cmdPaletteSelected++;
                            movedSelection = true;
                        }
                    }
                }
                else if (qLower.empty() && keyLeft) {
                    const auto& sel = rows[m_cmdPaletteSelected];
                    if (sel.isDir && m_wadPaletteExpanded.count(sel.fullPath) > 0) {
                        m_wadPaletteExpanded.erase(sel.fullPath);
                    }
                    else if (sel.parentRow >= 0) {
                        m_cmdPaletteSelected = sel.parentRow;
                        movedSelection = true;
                    }
                }
                else if (keyEnter) {
                    const auto& sel = rows[m_cmdPaletteSelected];
                    if (sel.isDir) {
                        if (m_wadPaletteExpanded.count(sel.fullPath) > 0) m_wadPaletteExpanded.erase(sel.fullPath);
                        else m_wadPaletteExpanded.insert(sel.fullPath);
                    }
                    else if (sel.recordIndex >= 0) {
                        openRecordIdx = sel.recordIndex;
                    }
                }
            }

            if (ImGui::BeginChild("##wadPaletteTree", ImVec2(0.0f, 340.0f), ImGuiChildFlags_None)) {
                if (rows.empty()) {
                    ImGui::TextDisabled(qLower.empty()
                        ? "No supported .nif / .kf / .kfm files found in this WAD."
                        : "No matching files.");
                }
                else {
                    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
                        const auto& r = rows[i];
                        const bool isSel = (i == m_cmdPaletteSelected);
                        ImGui::PushID(i);
                        char rowId[32];
                        snprintf(rowId, sizeof(rowId), "##wp_%d", i);
                        if (ImGui::Selectable(rowId, isSel, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, 22.0f))) {
                            m_cmdPaletteSelected = i;
                            if (r.isDir) {
                                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) || true) {
                                    if (m_wadPaletteExpanded.count(r.fullPath) > 0) m_wadPaletteExpanded.erase(r.fullPath);
                                    else m_wadPaletteExpanded.insert(r.fullPath);
                                }
                            }
                            else if (r.recordIndex >= 0) {
                                openRecordIdx = r.recordIndex;
                            }
                        }
                        if (isSel && movedSelection) {
                            ImGui::SetScrollHereY();
                        }
                        ImVec2 rMin = ImGui::GetItemRectMin();
                        ImVec2 rMax = ImGui::GetItemRectMax();
                        float textY = rMin.y + (rMax.y - rMin.y - ImGui::GetFontSize()) * 0.5f;
                        float indentX = rMin.x + 8.0f + static_cast<float>(r.depth) * 16.0f;
                        ImDrawList* dl = ImGui::GetWindowDrawList();
                        if (r.isDir) {
                            bool exp = m_wadPaletteExpanded.count(r.fullPath) > 0;
                            char txt[320];
                            snprintf(txt, sizeof(txt), "%s  %s  %s (%zu)",
                                     exp ? ICON_FA_CARET_DOWN : ICON_FA_CARET_RIGHT,
                                     exp ? ICON_FA_FOLDER_OPEN : ICON_FA_FOLDER,
                                     r.label.c_str(), r.childCount);
                            dl->AddText(ImVec2(indentX, textY), isSel ? IM_COL32(255, 255, 255, 255) : IM_COL32(220, 226, 236, 255), txt);
                        }
                        else {
                            auto [ic, col] = wadIcon(r.fullPath);
                            ImU32 cu = ImGui::ColorConvertFloat4ToU32(col);
                            char txt[360];
                            snprintf(txt, sizeof(txt), "%s  %s", ic, r.label.c_str());
                            dl->AddText(ImVec2(indentX + 12.0f, textY), isSel ? IM_COL32(255, 255, 255, 255) : cu, txt);
                        }
                        ImGui::PopID();
                    }
                }
            }
            ImGui::EndChild();

            ImGui::Separator();
            ImGui::TextDisabled("Up/Down Move   Left/Right Fold   Enter Open   Esc Close   (Ctrl+P for commands)");
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        if (openRecordIdx >= 0) {
            m_cmdPaletteOpen = false;
            m_cmdPaletteWadMode = false;
            if (m_wadExplorerView) {
                m_wadExplorerView->setOpen(true);
                m_wadExplorerView->focusRecord(openRecordIdx);
            }
            if (onOpenWadEntry) onOpenWadEntry(openRecordIdx);
        }
        else if (closeWadPalette) {
            m_cmdPaletteOpen = false;
            m_cmdPaletteWadMode = false;
        }
        return;
    }

    struct CmdItem {
        std::string icon;
        std::string title;
        std::string hint;
        std::function<void()> run;
    };

    std::string qLower(m_cmdPaletteQuery);
    std::transform(qLower.begin(), qLower.end(), qLower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    std::vector<CmdItem> items;
    items.reserve(32);

    auto addCmd = [&](const char* icon, const std::string& title, const char* hint, std::function<void()> fn) {
        if (items.size() >= 32) return;
        if (!qLower.empty() && !cmdContainsCI(title, qLower) && !cmdContainsCI(hint ? hint : "", qLower)) return;
        items.push_back({ icon, title, hint ? hint : "", std::move(fn) });
    };

    // Core actions & toggles
    addCmd(ICON_FA_FOLDER_OPEN, "Open NIF File...", "File", [&]() { if (onOpenNifDialog) onOpenNifDialog(); });
    addCmd(ICON_FA_BOX_ARCHIVE, "Open WAD Archive...", "File", [&]() { if (onOpenWadDialog) onOpenWadDialog(); });
    addCmd(ICON_FA_CROSSHAIRS, "Reset Camera", "F", [&]() { if (onResetCamera) onResetCamera(); });
    addCmd(ICON_FA_CUBE, "Camera View: Front", "Preset", [&]() { ctx.camera.setViewPreset(CameraViewPreset::Front); });
    addCmd(ICON_FA_CUBE, "Camera View: Back", "Preset", [&]() { ctx.camera.setViewPreset(CameraViewPreset::Back); });
    addCmd(ICON_FA_CUBE, "Camera View: Left", "Preset", [&]() { ctx.camera.setViewPreset(CameraViewPreset::Left); });
    addCmd(ICON_FA_CUBE, "Camera View: Right", "Preset", [&]() { ctx.camera.setViewPreset(CameraViewPreset::Right); });
    addCmd(ICON_FA_CUBE, "Camera View: Top", "Preset", [&]() { ctx.camera.setViewPreset(CameraViewPreset::Top); });
    addCmd(ICON_FA_CUBE, "Camera View: Bottom", "Preset", [&]() { ctx.camera.setViewPreset(CameraViewPreset::Bottom); });

    addCmd(ICON_FA_BORDER_ALL, ctx.renderSettings.wireframe ? "Wireframe: Turn OFF" : "Wireframe: Turn ON", "Render",
           [&]() { ctx.renderSettings.wireframe = !ctx.renderSettings.wireframe; });
    addCmd(ICON_FA_EYE, ctx.renderSettings.culling ? "Backface Culling: Turn OFF" : "Backface Culling: Turn ON", "Render",
           [&]() { ctx.renderSettings.culling = !ctx.renderSettings.culling; });
    addCmd(ICON_FA_TABLE_CELLS, ctx.renderSettings.showFloorGrid ? "Floor Grid: Hide" : "Floor Grid: Show", "Render",
           [&]() { ctx.renderSettings.showFloorGrid = !ctx.renderSettings.showFloorGrid; });
    addCmd(ICON_FA_LIGHTBULB, ctx.renderSettings.useSceneLights ? "Scene Lights: Turn OFF" : "Scene Lights: Turn ON", "Render",
           [&]() { ctx.renderSettings.useSceneLights = !ctx.renderSettings.useSceneLights; });
    addCmd(ICON_FA_SUN, ctx.renderSettings.showLightGizmos ? "Light Gizmos: Hide" : "Light Gizmos: Show", "Render",
           [&]() { ctx.renderSettings.showLightGizmos = !ctx.renderSettings.showLightGizmos; });
    addCmd(ICON_FA_IMAGE, ctx.renderSettings.enableTextures ? "Textures: Disable" : "Textures: Enable", "Render",
           [&]() { ctx.renderSettings.enableTextures = !ctx.renderSettings.enableTextures; });
    addCmd(ICON_FA_EYE_SLASH, ctx.renderSettings.showHidden ? "Hidden Objects: Hide" : "Hidden Objects: Show", "Render",
           [&]() { ctx.renderSettings.showHidden = !ctx.renderSettings.showHidden; });
    addCmd(ICON_FA_GAUGE_HIGH, ctx.renderSettings.vsync ? "V-Sync: Turn OFF" : "V-Sync: Turn ON", "Perf",
           [&]() { ctx.renderSettings.vsync = !ctx.renderSettings.vsync; });
    addCmd(ICON_FA_CIRCLE_QUESTION, "Open Help & Shortcuts", "Help", [&]() { m_helpWindowOpen = true; m_helpInitialTab = 0; });

    for (int i = 0; i < static_cast<int>(m_fonts.size()); ++i) {
        if (!m_fonts[i].font) continue;
        std::string title = "Font: " + m_fonts[i].name;
        const char* hint = (i == m_activeFontIndex) ? "Active" : "Font";
        addCmd(ICON_FA_FONT, title, hint, [this, i]() {
            m_activeFontIndex = i;
            if (m_fonts[i].font) {
                ImGui::GetIO().FontDefault = m_fonts[i].font;
            }
        });
    }

    addCmd(ICON_FA_CAMERA, "Take Screenshot", "Viewport", [&]() { if (onSaveScreenshot) onSaveScreenshot(false); });
    addCmd(ICON_FA_CAMERA, "Take Screenshot (No Background)", "Transparent", [&]() { if (onSaveScreenshot) onSaveScreenshot(true); });
    addCmd(ICON_FA_ROTATE, ctx.camera.turntableEnabled ? "Turntable: Turn OFF" : "Turntable: Turn ON", "Camera",
           [&]() { ctx.camera.turntableEnabled = !ctx.camera.turntableEnabled; });
    addCmd(ICON_FA_FILM, "Capture Animation as GIF...", "30 fps", [&]() { if (onCaptureAnim) onCaptureAnim(true, 30); });
    addCmd(ICON_FA_VIDEO, "Capture Animation as MP4...", "30 fps", [&]() { if (onCaptureAnim) onCaptureAnim(false, 30); });
    addCmd(ICON_FA_FOLDER_OPEN, "Load Animation (.kf / .kfm)", "Anim", [&]() { if (onLoadAnimDialog) onLoadAnimDialog(); });
    if (ctx.sceneData.animations.hasExternalClip) {
        addCmd(ICON_FA_XMARK, "Clear External Animation Clip", "Anim", [&]() { if (onClearExternalClip) onClearExternalClip(); });
    }
    addCmd(ICON_FA_ROTATE, "Reload Textures", "R", [&]() { if (onReloadTextures) onReloadTextures(); });
    addCmd(ICON_FA_FILE_EXPORT, "Export Scene...", "Export", [&]() { if (onExportSceneFbx) onExportSceneFbx(); });
    if (ctx.sceneData.selection.hasSelection()) {
        addCmd(ICON_FA_FILE_EXPORT, "Export Selected...", "Export", [&]() { if (onExportSelectedFbx) onExportSelectedFbx(); });
    }
    addCmd(ICON_FA_FILE_EXPORT, "Export All Textures...", "Export", [&]() { if (onExportAllTexturesPng) onExportAllTexturesPng(); });
    if (wadReader && wadReader->isOpen()) {
        addCmd(ICON_FA_FILE_EXPORT, "Extract Whole WAD Archive...", "WAD", [&]() { if (onExtractAllWad) onExtractAllWad(); });
    }

    addCmd(ICON_FA_TABLE_COLUMNS, "Reset Panel Layout", "Window", [&]() {
        layoutNeedsReset = true;
        m_viewportView->setOpen(true);
        m_sceneHierarchyView->setOpen(true);
        m_viewerControlsView->setOpen(true);
        m_blockListView->setOpen(true);
        m_animationTimelineView->setOpen(true);
        m_texturePreviewView->setOpen(true);
    });

    for (auto& win : m_windows) {
        if (!win->isToggleable()) continue;
        IViewerWindow* wPtr = win.get();
        addCmd(ICON_FA_WINDOW_MAXIMIZE,
               std::string(wPtr->isOpen() ? "Hide Panel: " : "Show Panel: ") + wPtr->getTitle(),
               "Panel",
               [wPtr]() { wPtr->setOpen(!wPtr->isOpen()); });
    }

    // KFM animation clips
    if (!ctx.loadedKfm.empty()) {
        for (int i = 0; i < static_cast<int>(ctx.loadedKfm.animations.size()) && items.size() < 32; ++i) {
            const auto& kfmAnim = ctx.loadedKfm.animations[i];
            std::string clipTitle = "Clip: " + (kfmAnim.sequenceName.empty() ? kfmAnim.kfPath : kfmAnim.sequenceName);
            if (qLower.empty() || cmdContainsCI(clipTitle, qLower)) {
                items.push_back({ ICON_FA_FILM, clipTitle, "KFM", [this, i]() { if (onSelectKfmClip) onSelectKfmClip(i); } });
            }
        }
    }

    // Scene meshes & nodes (when user types a query)
    if (!qLower.empty()) {
        for (size_t i = 0; i < ctx.sceneData.meshes.size() && items.size() < 32; ++i) {
            const auto& m = ctx.sceneData.meshes[i];
            if (cmdContainsCI(m.name, qLower) || cmdContainsCI(m.textureFilename, qLower)) {
                int meshIdx = static_cast<int>(i);
                items.push_back({
                    ICON_FA_CUBE,
                    "Mesh: " + m.name,
                    "Frame",
                    [&ctx, meshIdx]() {
                        if (meshIdx >= 0 && meshIdx < static_cast<int>(ctx.sceneData.meshes.size())) {
                            ctx.sceneData.selectMesh(meshIdx, false, true);
                            const auto& sel = ctx.sceneData.meshes[meshIdx];
                            if (sel.hasValidBounds) {
                                ctx.camera.frameBounds(sel.worldMin, sel.worldMax, ctx.renderSettings.rotateZtoY);
                            }
                        }
                    }
                });
            }
        }

        const bool blockMode = (!qLower.empty() && qLower[0] == '#');
        std::string bQuery = blockMode ? qLower.substr(1) : qLower;
        for (size_t i = 0; i < ctx.sceneData.allBlocks.size() && items.size() < 32; ++i) {
            const auto& b = ctx.sceneData.allBlocks[i];
            char idStr[24];
            snprintf(idStr, sizeof(idStr), "%d", b.index);
            if (blockMode ? (cmdContainsCI(idStr, bQuery) || cmdContainsCI(b.typeName, bQuery) || cmdContainsCI(b.name, bQuery))
                          : (!b.name.empty() && cmdContainsCI(b.name, qLower))) {
                int blkIdx = b.index;
                std::string label = "Block #" + std::to_string(b.index) + "  " + b.typeName;
                if (!b.name.empty()) label += "  (" + b.name + ")";
                items.push_back({
                    ICON_FA_LIST,
                    label,
                    "Block",
                    [this, blkIdx]() {
                        m_blockListView->setOpen(true);
                        m_blockListView->focusBlock(blkIdx);
                        ImGui::SetWindowFocus(m_blockListView->getTitle());
                    }
                });
            }
        }
    }

    if (items.empty()) {
        m_cmdPaletteSelected = 0;
    }
    else {
        m_cmdPaletteSelected = std::clamp(m_cmdPaletteSelected, 0, static_cast<int>(items.size()) - 1);
    }

    // Centered floating palette window
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float paletteW = std::min(560.0f, vp->WorkSize.x - 48.0f);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + (vp->WorkSize.x - paletteW) * 0.5f,
                                   vp->WorkPos.y + std::max(56.0f, vp->WorkSize.y * 0.14f)),
                            ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(paletteW, 0.0f), ImGuiCond_Always);

    ImGuiWindowFlags pFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                              ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.10f, 0.11f, 0.15f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.32f, 0.58f, 0.92f, 0.85f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));

    bool executeSelected = false;
    bool closePalette = false;

    if (ImGui::Begin("##CommandPalette", nullptr, pFlags)) {
        if (m_cmdPaletteFocusInput) {
            ImGui::SetKeyboardFocusHere();
            m_cmdPaletteFocusInput = false;
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.15f, 0.17f, 0.22f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 7.0f));
        if (ImGui::InputTextWithHint("##cmdPaletteInput",
                                     ICON_FA_MAGNIFYING_GLASS "  Type a command, mesh, clip, or #block...",
                                     m_cmdPaletteQuery, sizeof(m_cmdPaletteQuery),
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            executeSelected = true;
        }
        if (ImGui::IsItemEdited()) {
            m_cmdPaletteSelected = 0;
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();

        if (!items.empty() && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
            executeSelected = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            closePalette = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) && !items.empty()) {
            m_cmdPaletteSelected = (m_cmdPaletteSelected + 1) % static_cast<int>(items.size());
        }
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) && !items.empty()) {
            m_cmdPaletteSelected = (m_cmdPaletteSelected - 1 + static_cast<int>(items.size())) % static_cast<int>(items.size());
        }

        // Click outside closes palette
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
            closePalette = true;
        }

        ImGui::Separator();

        const float listH = std::min(280.0f, std::max(28.0f, static_cast<float>(items.size()) * 26.0f));
        if (ImGui::BeginChild("##cmdPaletteList", ImVec2(0.0f, listH), ImGuiChildFlags_None)) {
            if (items.empty()) {
                ImGui::TextDisabled("No matching commands, meshes, clips, or blocks.");
            }
            else {
                for (int i = 0; i < static_cast<int>(items.size()); ++i) {
                    const bool isSel = (i == m_cmdPaletteSelected);
                    char rowId[32];
                    snprintf(rowId, sizeof(rowId), "##cmd_%d", i);
                    ImGui::PushID(i);
                    if (ImGui::Selectable(rowId, isSel, ImGuiSelectableFlags_SpanAvailWidth, ImVec2(0.0f, 24.0f))) {
                        m_cmdPaletteSelected = i;
                        executeSelected = true;
                    }
                    if (isSel && (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) || ImGui::IsKeyPressed(ImGuiKey_UpArrow, true))) {
                        ImGui::SetScrollHereY();
                    }
                    ImVec2 rMin = ImGui::GetItemRectMin();
                    ImVec2 rMax = ImGui::GetItemRectMax();
                    float textY = rMin.y + (rMax.y - rMin.y - ImGui::GetFontSize()) * 0.5f;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddText(ImVec2(rMin.x + 8.0f, textY), isSel ? IM_COL32(130, 195, 255, 255) : IM_COL32(150, 162, 182, 220), items[i].icon.c_str());
                    dl->AddText(ImVec2(rMin.x + 30.0f, textY), isSel ? IM_COL32(255, 255, 255, 255) : IM_COL32(224, 230, 240, 255), items[i].title.c_str());
                    if (!items[i].hint.empty()) {
                        ImVec2 hsz = ImGui::CalcTextSize(items[i].hint.c_str());
                        dl->AddText(ImVec2(rMax.x - hsz.x - 8.0f, textY), IM_COL32(135, 145, 162, 190), items[i].hint.c_str());
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::TextDisabled("Up/Down Navigate   Enter Run   Esc Close   (#123 for block)");
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    if (executeSelected && !items.empty() && m_cmdPaletteSelected >= 0 && m_cmdPaletteSelected < static_cast<int>(items.size())) {
        auto fn = items[m_cmdPaletteSelected].run;
        m_cmdPaletteOpen = false;
        if (fn) fn();
    }
    else if (closePalette) {
        m_cmdPaletteOpen = false;
    }
}

void ViewerUI::renderHelpWindow() {
    if (!m_helpWindowOpen) return;

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(560.0f, 410.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));

    if (ImGui::Begin(ICON_FA_CIRCLE_QUESTION "  Help & Reference", &m_helpWindowOpen,
                     ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) {
        auto keyRow = [](const char* keys, const char* desc) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.22f, 0.29f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.36f, 0.44f, 0.58f, 0.85f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
            ImGui::SmallButton(keys);
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
            ImGui::TableSetColumnIndex(1);
            ImGui::TextWrapped("%s", desc);
        };

        if (ImGui::BeginTabBar("##HelpTabs")) {
            const ImGuiTabItemFlags t0 = (m_helpInitialTab == 0) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
            const ImGuiTabItemFlags t1 = (m_helpInitialTab == 1) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
            const ImGuiTabItemFlags t2 = (m_helpInitialTab == 2) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;

            if (ImGui::BeginTabItem(ICON_FA_BOOK_OPEN "  Controls & Guide", nullptr, t0)) {
                ImGui::TextColored(ImVec4(0.52f, 0.78f, 1.0f, 1.0f), ICON_FA_FOLDER_OPEN "  Loading Assets");
                ImGui::Separator();
                ImGui::TextWrapped("Drag & drop any .nif model/map, .kf keyframe, .kfm animation manifest, or texture folder directly onto the window.");
                ImGui::Spacing();

                ImGui::TextColored(ImVec4(0.52f, 0.78f, 1.0f, 1.0f), ICON_FA_CUBE "  3D Viewport Navigation");
                ImGui::Separator();
                if (ImGui::BeginTable("##HelpNavTable", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Input", ImGuiTableColumnFlags_WidthFixed, 150.0f);
                    ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
                    keyRow("Left Drag", "Orbit camera around target");
                    keyRow("Right Drag", "Pan camera across view plane");
                    keyRow("Mouse Wheel", "Zoom in / out");
                    keyRow("WASD / Q / E", "Fly camera forward/back/strafe/down/up (Shift = 3x)");
                    keyRow("Left Click", "Select object in viewport");
                    keyRow("Right Click", "Context menu (Isolate, Frame, Export)");
                    ImGui::EndTable();
                }
                ImGui::Spacing();

                ImGui::TextColored(ImVec4(0.52f, 0.78f, 1.0f, 1.0f), ICON_FA_SLIDERS "  Tips");
                ImGui::Separator();
                ImGui::TextWrapped("Use the Command Palette (Ctrl+P) to run any action, switch camera views, jump to a mesh, or inspect a block (#123).");
                ImGui::TextWrapped("Shift+Drag on the Animation ruler to set a loop sub-range, and double-click the ruler to reset zoom.");
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem(ICON_FA_KEYBOARD "  Shortcuts", nullptr, t1)) {
                if (ImGui::BeginTable("##HelpKeyTable", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, 150.0f);
                    ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
                    keyRow("Ctrl + P", "Open Command Palette");
                    keyRow("F", "Reset / frame camera");
                    keyRow("R", "Reload textures");
                    keyRow("Space", "Play / Pause animation");
                    keyRow("Home", "Reset animation to start");
                    keyRow("Left / Right", "Step frame or snap to previous/next keyframe");
                    keyRow("Ctrl + Wheel", "Zoom timeline horizontally");
                    keyRow("Middle Drag", "Pan timeline horizontally");
                    keyRow("Shift + Drag", "Set animation loop sub-range on ruler");
                    keyRow("Esc", "Close palette / clear selection");
                    ImGui::EndTable();
                }
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem(ICON_FA_CIRCLE_INFO "  About", nullptr, t2)) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.55f, 0.82f, 1.0f, 1.0f), "NiViewer v1.0");
                ImGui::TextDisabled("Gamebryo / NetImmerse Asset Viewer, Inspector & Exporter");
                ImGui::Separator();
                ImGui::Spacing();
                ImGui::TextWrapped("Inspect .nif scenes, skeletal rigs, materials, particles, animations (.kf / .kfm), and raw block data with OpenGL & Dear ImGui.");
                ImGui::Spacing();
                ImGui::TextDisabled("Author:");
                ImGui::SameLine();
                ImGui::Text("Phill030");
                ImGui::TextDisabled("License:");
                ImGui::SameLine();
                ImGui::Text("CC BY-NC-SA 4.0");
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();
                ImGui::SetWindowFontScale(0.82f);
                ImGui::TextDisabled("Developed with assistance from Gemini Carbon & Helium.");
                ImGui::SetWindowFontScale(1.0f);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        m_helpInitialTab = -1;
    }
    ImGui::End();
}

void ViewerUI::render(GLFWwindow* window,
                      SceneData& sceneData,
                      RenderSettings& renderSettings,
                      OrbitCamera& camera,
                      Framebuffer& fbo,
                      TextureManager& textureManager,
                      const std::string& currentFilePath,
                      const SceneRenderer* renderer) {
    renderMainMenuBar(window, sceneData, renderSettings, camera, currentFilePath);

    // Reserve space at bottom for status bar so docked panels never cover it
    const float statusBarH = 24.0f;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, std::max(1.0f, vp->WorkSize.y - statusBarH)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGuiWindowFlags hostFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                                 ImGuiWindowFlags_NoDocking;
    ImGui::Begin("##MainDockHost", nullptr, hostFlags);
    ImGui::PopStyleVar(3);
    ImGuiID dockspaceId = ImGui::GetID("MainDockSpace");
    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);
    ImGui::End();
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
    std::function<void(int)> jumpToNodeFn = [&](int blockIndex) {
        if (blockIndex < 0) return;
        m_sceneHierarchyView->setOpen(true);
        m_sceneHierarchyView->focusNode(blockIndex);
        ImGui::SetWindowFocus(m_sceneHierarchyView->getTitle());
    };
    std::function<void(int)> jumpToBlockFn = [&](int blockIndex) {
        if (blockIndex < 0) return;
        m_blockListView->setOpen(true);
        m_blockListView->focusBlock(blockIndex);
        ImGui::SetWindowFocus(m_blockListView->getTitle());
    };

    ViewerContext ctx {
        window,
        sceneData,
        renderSettings,
        renderer,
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
        onSaveScreenshot,
        onCaptureAnim,
        openTexturesFn,
        onExportBlockHex,
        onLoadAnimDialog,
        onOpenWadDialog,
        onOpenWadEntry,
        onExtractWadEntry,
        onExtractAllWad,
        wadReader,
        onSelectKfmClip,
        onClearExternalClip,
        jumpToNodeFn,
        jumpToBlockFn,
        loadedKfm,
        activeKfmClipIndex,
        fbxOptions,
        m_exportInProgress,
        m_exportProgress,
        m_exportProgressText,
        m_exportStatusMessage,
        m_exportStatusIsError
    };

    for (auto& win : m_windows) {
        if (win->isOpen()) {
            win->render(ctx, layoutCond);
        }
    }

    const bool hasPlayable = !sceneData.animations.empty() || !sceneData.particleSystems.empty();
    if (sceneData.animations.scrubbing) {
        sceneData.animations.hasPlayed = true;
    }
    if (sceneData.animations.playing && !sceneData.animations.scrubbing && hasPlayable) {
        auto& anim = sceneData.animations;
        anim.hasPlayed = true;
        float startT = anim.startTime;
        float stopT = (anim.stopTime > anim.startTime) ? anim.stopTime : (startT + (sceneData.particleSystems.empty() ? 1.0f : 3.33f));
        if (anim.hasLoopRange && anim.loopEnd > anim.loopStart + 0.01f) {
            startT = std::clamp(anim.loopStart, anim.startTime, stopT);
            stopT = std::clamp(anim.loopEnd, startT + 0.01f, stopT);
            if (anim.currentTime < startT) anim.currentTime = startT;
        }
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

    renderStatusBar(sceneData, currentFilePath);
    renderToasts();
    renderHelpWindow();
    renderCommandPalette(ctx);

    // Global keyboard shortcuts (disabled while typing in inputs or using Command Palette)
    ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput && !m_cmdPaletteOpen && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper) {
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            if (io.KeyShift && sceneData.selection.hasSelection() && sceneData.selection.hasValidBounds) {
                camera.frameBounds(sceneData.selection.worldMin, sceneData.selection.worldMax, renderSettings.rotateZtoY);
            }
            else if (onResetCamera) {
                onResetCamera();
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) {
            if (onReloadTextures) onReloadTextures();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && hasPlayable) {
            auto& anim = sceneData.animations;
            float startT = anim.startTime;
            float stopT = (anim.stopTime > anim.startTime) ? anim.stopTime : (startT + (sceneData.particleSystems.empty() ? 1.0f : 3.33f));
            if (!anim.playing && anim.currentTime >= stopT) {
                anim.currentTime = startT;
            }
            anim.playing = !anim.playing;
            if (anim.playing) anim.hasPlayed = true;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Home, false) && hasPlayable) {
            auto& anim = sceneData.animations;
            anim.currentTime = anim.startTime;
            anim.playing = false;
            anim.hasPlayed = false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            sceneData.selection.clear();
        }
    }

    layoutNeedsReset = false;
}
