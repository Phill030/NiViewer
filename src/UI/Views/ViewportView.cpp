#include "ViewportView.hpp"
#include "UI/ViewerContext.hpp"
#include <algorithm>
#include <cstdio>

void ViewportView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;

    ImGuiIO& io = ImGui::GetIO();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGuiWindowFlags vpFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

    bool visible = ImGui::Begin(getTitle(), openPtr(), vpFlags);
    ImGui::PopStyleVar();

    if (!visible) {
        ImGui::End();
        return;
    }

    ImVec2 availSize = ImGui::GetContentRegionAvail();
    if (availSize.x < 1.0f) availSize.x = 1.0f;
    if (availSize.y < 1.0f) availSize.y = 1.0f;

    // Resize framebuffer to match the 3D Viewport window's content area
    ctx.fbo.resize(static_cast<int>(availSize.x), static_cast<int>(availSize.y));

    ImVec2 canvasPos = ImGui::GetCursorScreenPos();

    // Render FBO texture to ImGui (flip vertically for OpenGL coordinates)
    ImGui::Image(
        (ImTextureID)(intptr_t)ctx.fbo.textureColor,
        availSize,
        ImVec2(0, 1),
        ImVec2(1, 0)
    );

    // Invisible button to capture mouse interaction for camera navigation & picking
    ImGui::SetCursorScreenPos(canvasPos);
    ImGui::InvisibleButton("viewport_canvas", availSize,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

    bool isViewportHovered = ImGui::IsItemHovered();
    bool isViewportActive = ImGui::IsItemActive();
    ctx.camera.handleInputs(isViewportHovered, isViewportActive);

    auto pickAtCursor = [&]() -> int {
        ImVec2 mousePos = ImGui::GetMousePos();
        float localX = mousePos.x - canvasPos.x;
        float localY = mousePos.y - canvasPos.y;
        return SceneRenderer::pickMesh(
            ctx.sceneData,
            ctx.camera,
            static_cast<int>(availSize.x),
            static_cast<int>(availSize.y),
            localX,
            localY,
            ctx.renderSettings
        );
    };

    // Clean left-click selects object (ignores orbit drag)
    if (isViewportHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        ImVec2 dragDelta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f);
        float dragDistSq = dragDelta.x * dragDelta.x + dragDelta.y * dragDelta.y;
        if (dragDistSq < 16.0f) {
            int hitMesh = pickAtCursor();
            if (hitMesh >= 0) {
                ctx.sceneData.selectMesh(hitMesh, true, true);
            }
            else {
                ctx.sceneData.selection.clear();
            }
        }
    }

    // Clean right-click on an object opens context menu (ignores right-drag pan)
    if (isViewportHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        ImVec2 dragDelta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Right, 0.0f);
        float dragDistSq = dragDelta.x * dragDelta.x + dragDelta.y * dragDelta.y;
        if (dragDistSq < 16.0f) {
            int hitMesh = pickAtCursor();
            if (hitMesh >= 0) {
                // Keep existing selection if clicking a mesh already inside it; otherwise select the hit object
                const auto& selIndices = ctx.sceneData.selection.meshIndices;
                bool alreadySelected = std::find(selIndices.begin(), selIndices.end(), hitMesh) != selIndices.end();
                if (!alreadySelected) {
                    ctx.sceneData.selectMesh(hitMesh, true, true);
                }
                ImGui::OpenPopup("ViewportObjectCtx");
            }
            else if (ctx.sceneData.isolated) {
                ImGui::OpenPopup("ViewportObjectCtx");
            }
        }
    }

    // Object right-click context menu
    if (ImGui::BeginPopup("ViewportObjectCtx")) {
        if (ctx.sceneData.selection.hasSelection()) {
            const auto& sel = ctx.sceneData.selection;
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.15f, 1.0f), "%s", sel.label.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("(%zu mesh%s)", sel.meshIndices.size(), sel.meshIndices.size() == 1 ? "" : "es");
            ImGui::Separator();

            if (ImGui::MenuItem("Export Object as .fbx...")) {
                if (ctx.onExportSelectedFbx) ctx.onExportSelectedFbx();
            }

            if (!ctx.sceneData.isolated) {
                if (ImGui::MenuItem("View Only This Object (Isolate)")) {
                    ctx.sceneData.isolateSelection();
                    if (ctx.sceneData.hasIsolatedBounds) {
                        ctx.camera.frameBounds(ctx.sceneData.isolatedMin, ctx.sceneData.isolatedMax, ctx.renderSettings.rotateZtoY);
                    }
                }
            }
            else {
                if (ImGui::MenuItem("View Only This Object (Isolate)")) {
                    ctx.sceneData.isolateSelection();
                    if (ctx.sceneData.hasIsolatedBounds) {
                        ctx.camera.frameBounds(ctx.sceneData.isolatedMin, ctx.sceneData.isolatedMax, ctx.renderSettings.rotateZtoY);
                    }
                }
                if (ImGui::MenuItem("Show Full Scene (Exit Isolation)")) {
                    ctx.sceneData.clearIsolation();
                    if (ctx.onResetCamera) ctx.onResetCamera();
                }
            }

            size_t groupCount = ctx.sceneData.getGroupMeshCount(sel.groupBlockIndex);
            if (groupCount > 1) {
                ImGui::Separator();
                if (sel.selectWholeGroup) {
                    if (ImGui::MenuItem("Select Single Mesh Only")) {
                        ctx.sceneData.selectMesh(sel.primaryMeshIndex, false);
                    }
                }
                else {
                    char grpLabel[64];
                    snprintf(grpLabel, sizeof(grpLabel), "Select Whole Object (%zu meshes)", groupCount);
                    if (ImGui::MenuItem(grpLabel)) {
                        ctx.sceneData.selectMesh(sel.primaryMeshIndex, true);
                    }
                }
            }

            ImGui::Separator();
            if (sel.hasValidBounds && ImGui::MenuItem("Frame Camera")) {
                ctx.camera.frameBounds(sel.worldMin, sel.worldMax, ctx.renderSettings.rotateZtoY);
            }
            if (ImGui::MenuItem("Clear Selection")) {
                ctx.sceneData.selection.clear();
            }
        }
        else if (ctx.sceneData.isolated) {
            ImGui::TextDisabled("Isolated: %s", ctx.sceneData.isolatedLabel.c_str());
            ImGui::Separator();
            if (ImGui::MenuItem("Show Full Scene (Exit Isolation)")) {
                ctx.sceneData.clearIsolation();
                if (ctx.onResetCamera) ctx.onResetCamera();
            }
        }
        ImGui::EndPopup();
    }

    // Escape clears selection (or exits isolation if nothing selected)
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if (ctx.sceneData.selection.hasSelection()) {
            ctx.sceneData.selection.clear();
        }
        else if (ctx.sceneData.isolated) {
            ctx.sceneData.clearIsolation();
            if (ctx.onResetCamera) ctx.onResetCamera();
        }
    }

    // Overlay badge inside viewport top-left
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 badgePos = ImVec2(canvasPos.x + 10.0f, canvasPos.y + 10.0f);
    const char* hintText = "Drop .nif | Left-click: Select | Right-click: Object Menu";
    ImVec2 textSize = ImGui::CalcTextSize(hintText);
    drawList->AddRectFilled(badgePos, ImVec2(badgePos.x + textSize.x + 16.0f, badgePos.y + 24.0f),
                            IM_COL32(20, 22, 28, 200), 4.0f);
    drawList->AddText(ImVec2(badgePos.x + 8.0f, badgePos.y + 4.0f),
                      IM_COL32(180, 210, 240, 230), hintText);

    // Floating Isolation / Selection HUD pinned to top-right or bottom-center inside viewport
    if (ctx.sceneData.isolated || ctx.sceneData.selection.hasSelection()) {
        ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + 10.0f, canvasPos.y + 42.0f));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.08f, 0.09f, 0.12f, 0.88f));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 5.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
        if (ImGui::BeginChild("##ViewportOverlayHUD", ImVec2(0, 0),
                              ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders)) {
            if (ctx.sceneData.isolated) {
                ImGui::TextColored(ImVec4(0.4f, 0.85f, 1.0f, 1.0f), "Isolated View: %s", ctx.sceneData.isolatedLabel.c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Show Full Scene")) {
                    ctx.sceneData.clearIsolation();
                    if (ctx.onResetCamera) ctx.onResetCamera();
                }
                if (ctx.sceneData.selection.hasSelection()) {
                    ImGui::Separator();
                }
            }

            if (ctx.sceneData.selection.hasSelection()) {
                const auto& sel = ctx.sceneData.selection;
                unsigned int selVerts = 0;
                unsigned int selTris = 0;
                for (int idx : sel.meshIndices) {
                    if (idx >= 0 && idx < static_cast<int>(ctx.sceneData.meshes.size())) {
                        selVerts += ctx.sceneData.meshes[idx].vertexCount;
                        selTris += ctx.sceneData.meshes[idx].indexCount / 3;
                    }
                }

                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.15f, 1.0f), "Selected: %s", sel.label.c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("(%zu mesh%s, %u tris, %u verts)",
                                    sel.meshIndices.size(), sel.meshIndices.size() == 1 ? "" : "es",
                                    selTris, selVerts);

                if (ImGui::SmallButton("Export (.fbx)")) {
                    if (ctx.onExportSelectedFbx) ctx.onExportSelectedFbx();
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("View Only This")) {
                    ctx.sceneData.isolateSelection();
                    if (ctx.sceneData.hasIsolatedBounds) {
                        ctx.camera.frameBounds(ctx.sceneData.isolatedMin, ctx.sceneData.isolatedMax, ctx.renderSettings.rotateZtoY);
                    }
                }

                size_t groupCount = ctx.sceneData.getGroupMeshCount(sel.groupBlockIndex);
                if (groupCount > 1) {
                    ImGui::SameLine();
                    if (sel.selectWholeGroup) {
                        if (ImGui::SmallButton("Single Mesh")) {
                            ctx.sceneData.selectMesh(sel.primaryMeshIndex, false);
                        }
                    }
                    else {
                        char grpBtn[48];
                        snprintf(grpBtn, sizeof(grpBtn), "Whole Object (%zu)", groupCount);
                        if (ImGui::SmallButton(grpBtn)) {
                            ctx.sceneData.selectMesh(sel.primaryMeshIndex, true);
                        }
                    }
                }

                if (sel.hasValidBounds) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Frame")) {
                        ctx.camera.frameBounds(sel.worldMin, sel.worldMax, ctx.renderSettings.rotateZtoY);
                    }
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Clear")) {
                    ctx.sceneData.selection.clear();
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
    }

    ImGui::End();
}
