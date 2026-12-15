#include "ViewportView.hpp"
#include "UI/ViewerContext.hpp"

void ViewportView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond; // this window always pins itself full-screen with ImGuiCond_Always

    ImGuiIO& io = ImGui::GetIO();
    ImVec2 bgViewportPos = ImVec2(0.0f, ctx.menuBarHeight);
    ImVec2 bgViewportSize = ImVec2(io.DisplaySize.x, io.DisplaySize.y - ctx.menuBarHeight);
    if (bgViewportSize.x < 1.0f) bgViewportSize.x = 1.0f;
    if (bgViewportSize.y < 1.0f) bgViewportSize.y = 1.0f;

    ImGui::SetNextWindowPos(bgViewportPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(bgViewportSize, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGuiWindowFlags bgFlags = ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNav;
    ImGui::Begin(getTitle(), nullptr, bgFlags);

    // Resize framebuffer if viewport changed
    if (bgViewportSize.x > 0 && bgViewportSize.y > 0) {
        ctx.fbo.resize(static_cast<int>(bgViewportSize.x), static_cast<int>(bgViewportSize.y));
    }

    ImVec2 canvasPos = ImGui::GetCursorScreenPos();

    // Render FBO texture to ImGui (flip vertically for OpenGL coordinates)
    ImGui::Image(
        (ImTextureID)ctx.fbo.textureColor,
        bgViewportSize,
        ImVec2(0, 1),
        ImVec2(1, 0)
    );

    // Invisible button to capture mouse interaction for camera navigation
    ImGui::SetCursorScreenPos(canvasPos);
    ImGui::InvisibleButton("viewport_canvas", bgViewportSize,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

    bool isViewportHovered = ImGui::IsItemHovered();
    bool isViewportActive = ImGui::IsItemActive();
    ctx.camera.handleInputs(isViewportHovered, isViewportActive);

    // Click-to-select 3D objects (only on a clean left click, not an orbit drag)
    if (isViewportHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        ImVec2 dragDelta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f);
        float dragDistSq = dragDelta.x * dragDelta.x + dragDelta.y * dragDelta.y;
        if (dragDistSq < 16.0f) {
            ImVec2 mousePos = ImGui::GetMousePos();
            float localX = mousePos.x - canvasPos.x;
            float localY = mousePos.y - canvasPos.y;
            int hitMesh = SceneRenderer::pickMesh(
                ctx.sceneData,
                ctx.camera,
                static_cast<int>(bgViewportSize.x),
                static_cast<int>(bgViewportSize.y),
                localX,
                localY,
                ctx.renderSettings
            );
            if (hitMesh >= 0) {
                ctx.sceneData.selectMesh(hitMesh, true);
            }
            else {
                ctx.sceneData.selection.clear();
            }
        }
    }

    // Escape clears selection when not typing in an input box
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape) && ctx.sceneData.selection.hasSelection()) {
        ctx.sceneData.selection.clear();
    }

    // Drag & drop visual badge
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 badgePos = ImVec2(canvasPos.x + 12.0f, canvasPos.y + 12.0f);
    drawList->AddRectFilled(badgePos, ImVec2(badgePos.x + 260.0f, badgePos.y + 26.0f),
                            IM_COL32(20, 22, 28, 200), 4.0f);
    drawList->AddText(ImVec2(badgePos.x + 8.0f, badgePos.y + 5.0f),
                      IM_COL32(180, 210, 240, 230), "Drop .nif to load | Click object to select");

    ImGui::End();
    ImGui::PopStyleVar(2);

    // Floating Selection Inspector HUD when an object is selected
    if (ctx.sceneData.selection.hasSelection()) {
        const auto& sel = ctx.sceneData.selection;
        ImGui::SetNextWindowPos(ImVec2(canvasPos.x + bgViewportSize.x * 0.5f, canvasPos.y + 12.0f),
                                ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.88f);
        ImGuiWindowFlags hudFlags = ImGuiWindowFlags_NoDecoration |
                                    ImGuiWindowFlags_AlwaysAutoResize |
                                    ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoFocusOnAppearing |
                                    ImGuiWindowFlags_NoNav;
        if (ImGui::Begin("##SelectedObjectHUD", nullptr, hudFlags)) {
            unsigned int selVerts = 0;
            unsigned int selTris = 0;
            bool anyAlphaBlend = false;
            bool anyAlphaTest = false;
            bool anyAdditive = false;
            bool anyGlow = false;
            std::string firstTex;
            for (int idx : sel.meshIndices) {
                if (idx >= 0 && idx < static_cast<int>(ctx.sceneData.meshes.size())) {
                    const auto& m = ctx.sceneData.meshes[idx];
                    selVerts += m.vertexCount;
                    selTris += m.indexCount / 3;
                    anyAlphaBlend |= m.hasAlphaBlend;
                    anyAlphaTest |= m.hasAlphaTest;
                    anyAdditive |= m.isAdditive;
                    anyGlow |= m.hasGlowTexture;
                    if (firstTex.empty() && !m.textureFilename.empty()) {
                        firstTex = m.textureFilename;
                    }
                }
            }

            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.15f, 1.0f), "Selected: %s", sel.label.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("(%zu mesh%s, %u tris, %u verts)",
                                sel.meshIndices.size(), sel.meshIndices.size() == 1 ? "" : "es",
                                selTris, selVerts);

            if (sel.hasValidBounds) {
                glm::vec3 dim = sel.worldMax - sel.worldMin;
                ImGui::TextDisabled("Size: %.1f x %.1f x %.1f%s%s%s%s%s%s",
                                    dim.x, dim.y, dim.z,
                                    firstTex.empty() ? "" : " | Tex: ",
                                    firstTex.c_str(),
                                    anyGlow ? " [Glow]" : "",
                                    anyAlphaBlend ? " [AlphaBlend]" : "",
                                    anyAlphaTest ? " [AlphaTest]" : "",
                                    anyAdditive ? " [Additive]" : "");
            }

            if (ImGui::Button("Export Object (.fbx)")) {
                if (ctx.onExportSelectedFbx) ctx.onExportSelectedFbx();
            }

            size_t groupCount = ctx.sceneData.getGroupMeshCount(sel.groupBlockIndex);
            if (groupCount > 1) {
                ImGui::SameLine();
                if (sel.selectWholeGroup) {
                    if (ImGui::Button("Single Mesh Only")) {
                        ctx.sceneData.selectMesh(sel.primaryMeshIndex, false);
                    }
                }
                else {
                    char grpBtn[64];
                    snprintf(grpBtn, sizeof(grpBtn), "Whole Object (%zu)", groupCount);
                    if (ImGui::Button(grpBtn)) {
                        ctx.sceneData.selectMesh(sel.primaryMeshIndex, true);
                    }
                }
            }

            if (sel.hasValidBounds) {
                ImGui::SameLine();
                if (ImGui::Button("Frame")) {
                    ctx.camera.frameBounds(sel.worldMin, sel.worldMax);
                }
            }

            ImGui::SameLine();
            if (ImGui::Button("Clear")) {
                ctx.sceneData.selection.clear();
            }
        }
        ImGui::End();
    }
}