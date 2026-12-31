#include "ViewportView.hpp"
#include "UI/ViewerContext.hpp"
#include <IconsFontAwesome6.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cstdio>
#include <filesystem>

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

    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("WAD_ANIM_ENTRY")) {
            if (payload->DataSize == sizeof(int) && ctx.onOpenWadEntry) {
                int recIdx = *static_cast<const int*>(payload->Data);
                ctx.onOpenWadEntry(recIdx);
            }
        }
        else if (const ImGuiPayload* payloadNif = ImGui::AcceptDragDropPayload("WAD_NIF_ENTRY")) {
            if (payloadNif->DataSize == sizeof(int) && ctx.onOpenWadEntry) {
                int recIdx = *static_cast<const int*>(payloadNif->Data);
                ctx.onOpenWadEntry(recIdx);
            }
        }
        ImGui::EndDragDropTarget();
    }

    bool isViewportHovered = ImGui::IsItemHovered();
    bool isViewportActive = ImGui::IsItemActive();
    bool allowKeyboardCam = isViewportHovered || isViewportActive ||
                            ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    ctx.camera.handleInputs(isViewportHovered, isViewportActive, allowKeyboardCam);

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

    // Clean left-click selects gizmo (light/emitter) first, then scene mesh (ignores orbit drag)
    const bool leftClickClean = isViewportHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                                (ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).x * ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).x +
                                 ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).y * ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).y) < 16.0f;
    bool gizmoClicked = false;

    // Project & draw light gizmos, emitter gizmos, and skeleton overlay
    {
        const float aspect = (availSize.y > 0.0f) ? (availSize.x / availSize.y) : 1.0f;
        const float fovRad = glm::radians(45.0f);
        const float nearClip = std::clamp(ctx.camera.distance * 0.01f, 0.5f, 200.0f);
        const float farClip = std::max(40000.0f, ctx.camera.distance * 8.0f);
        glm::mat4 proj = glm::perspective(fovRad, aspect, nearClip, farClip);
        glm::mat4 view = ctx.camera.getViewMatrix();
        glm::mat4 vp = proj * view;
        glm::mat4 baseModel(1.0f);
        if (ctx.renderSettings.rotateZtoY) {
            baseModel = glm::rotate(baseModel, glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
        }
        glm::mat4 vpNif = vp * baseModel;
        const float pixelsPerUnit = (availSize.y * 0.5f) / std::tan(fovRad * 0.5f);

        glm::vec3 sceneExtent = ctx.sceneData.getEffectiveMaxBound() - ctx.sceneData.getEffectiveMinBound();
        const float sceneDiag = std::max(1.0f, glm::length(sceneExtent));
        const float worldIconRadius = std::clamp(sceneDiag * 0.020f, 10.0f, 52.0f);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImFont* font = ImGui::GetFont();
        const float baseFontSize = ImGui::GetFontSize();
        const ImVec2 mouse = ImGui::GetMousePos();
        std::string hoveredTip;

        auto projectMat = [&](const glm::mat4& mat, const glm::vec3& wp, float& outX, float& outY, float& outW) -> bool {
            glm::vec4 clip = mat * glm::vec4(wp, 1.0f);
            if (clip.w <= 0.01f) return false;
            glm::vec3 ndc = glm::vec3(clip) / clip.w;
            if (ndc.z < -1.0f || ndc.z > 1.0f) return false;
            outX = canvasPos.x + (ndc.x * 0.5f + 0.5f) * availSize.x;
            outY = canvasPos.y + (1.0f - (ndc.y * 0.5f + 0.5f)) * availSize.y;
            outW = clip.w;
            return true;
        };
        auto projectPoint = [&](const glm::vec3& wp, float& outX, float& outY, float& outW) -> bool {
            return projectMat(vpNif, wp, outX, outY, outW);
        };
        auto projectWorldPoint = [&](const glm::vec3& wp, float& outX, float& outY, float& outW) -> bool {
            return projectMat(vp, wp, outX, outY, outW);
        };

        dl->PushClipRect(canvasPos, ImVec2(canvasPos.x + availSize.x, canvasPos.y + availSize.y), true);

        // 1. Clickable Light Gizmos
        if (ctx.renderSettings.showLightGizmos && !ctx.sceneData.lights.empty()) {
            for (int li = 0; li < static_cast<int>(ctx.sceneData.lights.size()); ++li) {
                const auto& light = ctx.sceneData.lights[li];
                if (light.type == SceneLightType::Ambient) continue;
                float sx = 0.0f, sy = 0.0f, depth = 1.0f;
                if (!projectPoint(light.worldPosition, sx, sy, depth)) continue;
                if (sx < canvasPos.x - 40.0f || sx > canvasPos.x + availSize.x + 40.0f ||
                    sy < canvasPos.y - 40.0f || sy > canvasPos.y + availSize.y + 40.0f) {
                    continue;
                }
                const float radius = std::clamp((worldIconRadius / depth) * pixelsPerUnit, 8.0f, 36.0f);
                const float iconFontSize = std::clamp(radius * 1.15f, baseFontSize * 0.70f, baseFontSize * 2.5f);
                const char* icon = (light.type == SceneLightType::Directional) ? ICON_FA_SUN : ICON_FA_LIGHTBULB;
                const bool isSel = (ctx.renderSettings.selectedLightIndex == li);

                glm::vec3 c = light.enabled ? glm::clamp(light.diffuseColor * 1.15f + glm::vec3(0.15f), glm::vec3(0.25f), glm::vec3(1.0f))
                                            : glm::vec3(0.45f);
                int cr = static_cast<int>(c.r * 255);
                int cg = static_cast<int>(c.g * 255);
                int cb = static_cast<int>(c.b * 255);
                ImU32 iconCol = IM_COL32(cr, cg, cb, 255);
                ImU32 ringCol = isSel ? IM_COL32(255, 220, 60, 255) : IM_COL32(cr, cg, cb, 165);

                if (light.type == SceneLightType::Directional || light.type == SceneLightType::Spot) {
                    float dlen = glm::length(light.worldDirection);
                    if (dlen > 1e-4f) {
                        glm::vec3 dir = light.worldDirection / dlen;
                        float ex = 0.0f, ey = 0.0f, ew = 1.0f;
                        if (projectPoint(light.worldPosition + dir * (worldIconRadius * 4.5f), ex, ey, ew)) {
                            float dx = ex - sx, dy = ey - sy;
                            float segLen = std::hypot(dx, dy);
                            if (segLen > radius + 4.0f) {
                                float ux = dx / segLen, uy = dy / segLen;
                                float headLen = std::clamp(radius * 0.85f, 6.0f, 14.0f);
                                float headW = headLen * 0.55f;
                                ImVec2 tip(ex, ey);
                                ImVec2 base(tip.x - ux * headLen, tip.y - uy * headLen);
                                dl->AddLine(ImVec2(sx + ux * radius, sy + uy * radius), base, IM_COL32(cr, cg, cb, 220), std::clamp(radius * 0.16f, 1.2f, 2.8f));
                                dl->AddTriangleFilled(tip, ImVec2(base.x - uy * headW, base.y + ux * headW),
                                                      ImVec2(base.x + uy * headW, base.y - ux * headW), iconCol);
                            }
                        }
                    }
                }

                ImVec2 isz = font->CalcTextSizeA(iconFontSize, FLT_MAX, 0.0f, icon);
                dl->AddCircleFilled(ImVec2(sx, sy), radius, IM_COL32(16, 18, 24, 200), 20);
                dl->AddCircle(ImVec2(sx, sy), radius, ringCol, 20, isSel ? 2.5f : std::clamp(radius * 0.10f, 1.0f, 1.8f));
                dl->AddText(font, iconFontSize, ImVec2(sx - isz.x * 0.5f, sy - isz.y * 0.5f), iconCol, icon);

                if (std::hypot(mouse.x - sx, mouse.y - sy) <= radius + 4.0f) {
                    if (leftClickClean && !gizmoClicked) {
                        ctx.renderSettings.selectedLightIndex = li;
                        ctx.renderSettings.selectedEmitterIndex = -1;
                        ctx.sceneData.selection.clear();
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && light.blockIndex >= 0 && ctx.onJumpToNode) {
                            ctx.onJumpToNode(light.blockIndex);
                        }
                        gizmoClicked = true;
                    }
                    else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !gizmoClicked) {
                        ctx.renderSettings.selectedLightIndex = li;
                        ctx.renderSettings.selectedEmitterIndex = -1;
                        ctx.sceneData.selection.clear();
                        if (light.blockIndex >= 0 && ctx.onJumpToNode) {
                            ctx.onJumpToNode(light.blockIndex);
                        }
                        gizmoClicked = true;
                    }
                    char buf[224];
                    snprintf(buf, sizeof(buf), "%s %s\nDimmer: %.2f  (%s)\nClick to inspect & toggle",
                             (light.type == SceneLightType::Directional) ? "Directional"
                             : ((light.type == SceneLightType::Spot) ? "Spot" : "Point"),
                             light.name.c_str(), light.dimmer, light.enabled ? "ON" : "OFF");
                    hoveredTip = buf;
                }
            }
        }

        // 2. Clickable Particle Emitter Gizmos
        if (ctx.renderSettings.showEmitterGizmos && !ctx.sceneData.particleSystems.empty()) {
            for (int pi = 0; pi < static_cast<int>(ctx.sceneData.particleSystems.size()); ++pi) {
                const auto& ps = ctx.sceneData.particleSystems[pi];
                glm::vec3 wp = ps.worldPosition;
                float sx = 0.0f, sy = 0.0f, depth = 1.0f;
                if (!projectPoint(wp, sx, sy, depth)) continue;
                const float radius = std::clamp((worldIconRadius * 0.85f / depth) * pixelsPerUnit, 8.0f, 28.0f);
                const float iconFontSize = std::clamp(radius * 1.1f, baseFontSize * 0.70f, baseFontSize * 2.0f);
                const bool isSel = (ctx.renderSettings.selectedEmitterIndex == pi);
                const char* icon = ICON_FA_FIRE_FLAME_CURVED;
                ImVec2 isz = font->CalcTextSizeA(iconFontSize, FLT_MAX, 0.0f, icon);
                dl->AddCircleFilled(ImVec2(sx, sy), radius, IM_COL32(28, 16, 12, 200), 16);
                dl->AddCircle(ImVec2(sx, sy), radius, isSel ? IM_COL32(255, 220, 60, 255) : IM_COL32(255, 130, 60, 200), 16, isSel ? 2.5f : 1.5f);
                dl->AddText(font, iconFontSize, ImVec2(sx - isz.x * 0.5f, sy - isz.y * 0.5f), IM_COL32(255, 155, 75, 255), icon);

                if (std::hypot(mouse.x - sx, mouse.y - sy) <= radius + 4.0f) {
                    if (leftClickClean && !gizmoClicked) {
                        ctx.renderSettings.selectedEmitterIndex = pi;
                        ctx.renderSettings.selectedLightIndex = -1;
                        ctx.sceneData.selection.clear();
                        gizmoClicked = true;
                    }
                    char buf[224];
                    snprintf(buf, sizeof(buf), "Emitter: %s\nMax Particles: %u  Speed: %.1f\nClick to inspect",
                             ps.name.c_str(), ps.maxParticles, ps.speed);
                    hoveredTip = buf;
                }
            }
        }

        // 3. Live Skeleton / Bone Overlay (+ optional joint names)
        if (ctx.renderSettings.showSkeletonOverlay && ctx.renderer != nullptr && !ctx.sceneData.transformNodes.empty()) {
            std::vector<uint8_t> drawnBone(ctx.sceneData.transformNodes.size(), 0);
            std::vector<uint8_t> isBone(ctx.sceneData.transformNodes.size(), 0);
            for (const auto& mesh : ctx.sceneData.meshes) {
                if (!mesh.skin) continue;
                for (int ni : mesh.skin->boneNodeIndices) {
                    if (ni >= 0 && static_cast<size_t>(ni) < isBone.size()) {
                        isBone[ni] = 1;
                    }
                }
            }
            for (size_t ni = 0; ni < ctx.sceneData.transformNodes.size(); ++ni) {
                if (isBone[ni] == 0) continue;
                const auto& tn = ctx.sceneData.transformNodes[ni];
                glm::vec3 childPos;
                if (!ctx.renderer->getNodeWorldPos(static_cast<int>(ni), childPos)) continue;
                float cx = 0.0f, cy = 0.0f, cw = 1.0f;
                if (!projectWorldPoint(childPos, cx, cy, cw)) continue;
                const bool isSelBone = (ctx.renderSettings.selectedBoneBlockIndex >= 0 &&
                                        tn.blockIndex == ctx.renderSettings.selectedBoneBlockIndex);
                if (tn.parentNodeIdx >= 0 && static_cast<size_t>(tn.parentNodeIdx) < isBone.size() && isBone[tn.parentNodeIdx] != 0) {
                    glm::vec3 parentPos;
                    if (ctx.renderer->getNodeWorldPos(tn.parentNodeIdx, parentPos)) {
                        float px = 0.0f, py = 0.0f, pw = 1.0f;
                        if (projectWorldPoint(parentPos, px, py, pw)) {
                            dl->AddLine(ImVec2(px, py), ImVec2(cx, cy),
                                        isSelBone ? IM_COL32(255, 225, 65, 245) : IM_COL32(95, 210, 255, 210),
                                        isSelBone ? 2.6f : 1.6f);
                        }
                    }
                }
                dl->AddCircleFilled(ImVec2(cx, cy), isSelBone ? 5.0f : 3.2f,
                                    isSelBone ? IM_COL32(255, 220, 50, 255) : IM_COL32(255, 255, 255, 225));
                if (ctx.renderSettings.showBoneNames && tn.blockIndex >= 0 &&
                    static_cast<size_t>(tn.blockIndex) < ctx.sceneData.allBlocks.size() && drawnBone[ni] == 0) {
                    drawnBone[ni] = 1;
                    const std::string& bName = ctx.sceneData.allBlocks[tn.blockIndex].name;
                    if (!bName.empty()) {
                        dl->AddText(ImVec2(cx + 6.0f, cy - 6.0f),
                                    isSelBone ? IM_COL32(255, 230, 90, 255) : IM_COL32(190, 235, 255, 215),
                                    bName.c_str());
                    }
                }
            }
        }

        dl->PopClipRect();
        if (!hoveredTip.empty()) {
            ImGui::SetTooltip("%s", hoveredTip.c_str());
        }
    }

    if (leftClickClean && !gizmoClicked) {
        int hitMesh = pickAtCursor();
        if (hitMesh >= 0) {
            ctx.renderSettings.selectedLightIndex = -1;
            ctx.renderSettings.selectedEmitterIndex = -1;
            ctx.sceneData.selectMesh(hitMesh, true, true);
        }
        else {
            ctx.sceneData.selection.clear();
            ctx.renderSettings.selectedLightIndex = -1;
            ctx.renderSettings.selectedEmitterIndex = -1;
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

    // Space play/pause is handled globally in ViewerUI so focused panels never double-toggle it.

    const float pad = 10.0f;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.07f, 0.08f, 0.11f, 0.80f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.28f, 0.34f, 0.44f, 0.45f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9.0f, 5.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 4.0f));

    // Top-right floating pill: isometric cube camera view preset icons + Screenshot menu button
    {
        const float btnSz = 22.0f;
        const float presetsW = (btnSz * 6.0f) + (3.0f * 5.0f) + 6.0f + 4.0f + 6.0f + 26.0f + 18.0f;
        ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + availSize.x - presetsW - pad, canvasPos.y + pad));
        if (ImGui::BeginChild("##ViewportViewPresets", ImVec2(0, 0),
                              ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders)) {
            struct PresetBtn { const char* id; const char* tip; CameraViewPreset preset; int face; };
            // face: 0=Front(+Z), 1=Back(-Z), 2=Left(-X), 3=Right(+X), 4=Top(+Y), 5=Bottom(-Y)
            const PresetBtn btns[] = {
                { "##vpFront", "Front view",  CameraViewPreset::Front,  0 },
                { "##vpBack",  "Back view",   CameraViewPreset::Back,   1 },
                { "##vpLeft",  "Left view",   CameraViewPreset::Left,   2 },
                { "##vpRight", "Right view",  CameraViewPreset::Right,  3 },
                { "##vpTop",   "Top view",    CameraViewPreset::Top,    4 },
                { "##vpBot",   "Bottom view", CameraViewPreset::Bottom, 5 },
            };

            auto drawCubeIcon = [](ImDrawList* dl, ImVec2 center, float r, int face, bool hovered) {
                // Isometric cube corners around center (hexagon + center vertex)
                const float dx = r * 0.866f;
                const float dy = r * 0.500f;
                const ImVec2 vT (center.x,      center.y - r);
                const ImVec2 vTR(center.x + dx, center.y - dy);
                const ImVec2 vBR(center.x + dx, center.y + dy);
                const ImVec2 vB (center.x,      center.y + r);
                const ImVec2 vBL(center.x - dx, center.y + dy);
                const ImVec2 vTL(center.x - dx, center.y - dy);
                const ImVec2 vC (center.x,      center.y);

                const ImU32 fillFront = hovered ? IM_COL32(115, 198, 255, 235) : IM_COL32(82, 168, 255, 210);
                const ImU32 fillBack  = hovered ? IM_COL32(115, 198, 255, 145) : IM_COL32(82, 168, 255, 115);
                const ImU32 wireCol   = hovered ? IM_COL32(235, 242, 255, 245) : IM_COL32(175, 188, 208, 210);
                const ImU32 backWire  = IM_COL32(115, 128, 150, 120);

                // Back-side faces drawn lightly inside the wireframe cube
                if (face == 1) { // Back
                    ImVec2 q[4] = { vT, vTR, vBR, vC };
                    dl->AddQuadFilled(q[0], q[1], q[2], q[3], fillBack);
                    dl->AddLine(vT, vC, backWire, 1.0f);
                }
                else if (face == 2) { // Left
                    ImVec2 q[4] = { vT, vTL, vBL, vC };
                    dl->AddQuadFilled(q[0], q[1], q[2], q[3], fillBack);
                    dl->AddLine(vT, vC, backWire, 1.0f);
                }
                else if (face == 5) { // Bottom
                    ImVec2 q[4] = { vBL, vC, vBR, vB };
                    dl->AddQuadFilled(q[0], q[1], q[2], q[3], fillBack);
                    dl->AddLine(vBL, vBR, backWire, 1.0f);
                }

                // Visible front cube faces
                if (face == 4) { // Top
                    dl->AddQuadFilled(vT, vTR, vC, vTL, fillFront);
                }
                else if (face == 0) { // Front
                    dl->AddQuadFilled(vTL, vC, vB, vBL, fillFront);
                }
                else if (face == 3) { // Right
                    dl->AddQuadFilled(vC, vTR, vBR, vB, fillFront);
                }

                // Subtle back-inner edges for hidden faces
                if (face == 1 || face == 2 || face == 5) {
                    dl->AddLine(vTL, vTR, backWire, 0.9f);
                }

                // Outer hexagon silhouette + inner Y edges
                dl->AddLine(vT, vTR, wireCol, 1.2f);
                dl->AddLine(vTR, vBR, wireCol, 1.2f);
                dl->AddLine(vBR, vB, wireCol, 1.2f);
                dl->AddLine(vB, vBL, wireCol, 1.2f);
                dl->AddLine(vBL, vTL, wireCol, 1.2f);
                dl->AddLine(vTL, vT, wireCol, 1.2f);

                dl->AddLine(vTL, vC, wireCol, 1.1f);
                dl->AddLine(vTR, vC, wireCol, 1.1f);
                dl->AddLine(vB, vC, wireCol, 1.1f);
            };

            ImDrawList* dl = ImGui::GetWindowDrawList();
            for (int i = 0; i < 6; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 3.0f);
                ImVec2 pos = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton(btns[i].id, ImVec2(btnSz, btnSz))) {
                    ctx.camera.setViewPreset(btns[i].preset);
                }
                bool hovered = ImGui::IsItemHovered();
                bool active = ImGui::IsItemActive();
                if (hovered || active) {
                    dl->AddRectFilled(pos, ImVec2(pos.x + btnSz, pos.y + btnSz),
                                      active ? IM_COL32(60, 100, 150, 160) : IM_COL32(255, 255, 255, 28), 4.0f);
                }
                drawCubeIcon(dl, ImVec2(pos.x + btnSz * 0.5f, pos.y + btnSz * 0.5f), 7.4f, btns[i].face, hovered);
                if (hovered) ImGui::SetTooltip("%s", btns[i].tip);
            }

            ImGui::SameLine(0.0f, 6.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("|");
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5.0f, 3.0f));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.16f, 0.21f, 0.85f));
            if (ImGui::Button(ICON_FA_CAMERA "##vpScreenshot", ImVec2(0.0f, btnSz))) {
                ImGui::OpenPopup("##vpScreenshotMenu");
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Save 1:1 viewport screenshot (.png)");
            if (ImGui::BeginPopup("##vpScreenshotMenu")) {
                if (ImGui::MenuItem(ICON_FA_IMAGE " Save Screenshot")) {
                    if (ctx.onSaveScreenshot) ctx.onSaveScreenshot(false);
                }
                if (ImGui::MenuItem(ICON_FA_CHESS_BOARD " Save Without Background")) {
                    if (ctx.onSaveScreenshot) ctx.onSaveScreenshot(true);
                }
                ImGui::EndPopup();
            }
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();
    }

    // Top-left floating pill: shown only when isolated
    if (ctx.sceneData.isolated) {
        ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + pad, canvasPos.y + pad));
        if (ImGui::BeginChild("##ViewportTopLeftHUD", ImVec2(0, 0),
                              ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders)) {
            ImGui::TextColored(ImVec4(0.35f, 0.78f, 1.0f, 1.0f), ICON_FA_CROSSHAIRS " %s", ctx.sceneData.isolatedLabel.c_str());
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.28f, 0.38f, 0.75f));
            if (ImGui::SmallButton(ICON_FA_XMARK "##ExitIso")) {
                ctx.sceneData.clearIsolation();
                if (ctx.onResetCamera) ctx.onResetCamera();
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Exit isolation and show full scene");
            }
        }
        ImGui::EndChild();
    }

    // Bottom-left floating pill: Selection info & quick actions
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

        const float estHudH = 56.0f;
        ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + pad, canvasPos.y + availSize.y - estHudH - pad));
        if (ImGui::BeginChild("##ViewportSelectionHUD", ImVec2(0, 0),
                              ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders)) {
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.24f, 1.0f), ICON_FA_VECTOR_SQUARE " %s", sel.label.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("(%zu mesh%s, %u tris, %u verts)",
                                sel.meshIndices.size(), sel.meshIndices.size() == 1 ? "" : "es",
                                selTris, selVerts);

            if (ImGui::SmallButton(ICON_FA_FILE_EXPORT " Export")) {
                if (ctx.onExportSelectedFbx) ctx.onExportSelectedFbx();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Export selected object to .fbx");
            ImGui::SameLine();
            if (ImGui::SmallButton(ICON_FA_CROSSHAIRS " Isolate")) {
                ctx.sceneData.isolateSelection();
                if (ctx.sceneData.hasIsolatedBounds) {
                    ctx.camera.frameBounds(ctx.sceneData.isolatedMin, ctx.sceneData.isolatedMax, ctx.renderSettings.rotateZtoY);
                }
            }

            size_t groupCount = ctx.sceneData.getGroupMeshCount(sel.groupBlockIndex);
            if (groupCount > 1) {
                ImGui::SameLine();
                if (sel.selectWholeGroup) {
                    if (ImGui::SmallButton("Single")) {
                        ctx.sceneData.selectMesh(sel.primaryMeshIndex, false);
                    }
                }
                else {
                    char grpBtn[48];
                    snprintf(grpBtn, sizeof(grpBtn), "Group (%zu)", groupCount);
                    if (ImGui::SmallButton(grpBtn)) {
                        ctx.sceneData.selectMesh(sel.primaryMeshIndex, true);
                    }
                }
            }

            if (sel.hasValidBounds) {
                ImGui::SameLine();
                if (ImGui::SmallButton(ICON_FA_EXPAND " Frame")) {
                    ctx.camera.frameBounds(sel.worldMin, sel.worldMax, ctx.renderSettings.rotateZtoY);
                }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(ICON_FA_XMARK "##ClearSel")) {
                ctx.sceneData.selection.clear();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear selection (Esc)");
        }
        ImGui::EndChild();
    }

    // Selected Light floating HUD
    if (ctx.renderSettings.selectedLightIndex >= 0 &&
        ctx.renderSettings.selectedLightIndex < static_cast<int>(ctx.sceneData.lights.size())) {
        auto& light = ctx.sceneData.lights[ctx.renderSettings.selectedLightIndex];
        ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + pad, canvasPos.y + availSize.y - 68.0f - pad));
        if (ImGui::BeginChild("##ViewportLightHUD", ImVec2(0, 0),
                              ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders)) {
            ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.42f, 1.0f), "%s %s",
                               light.type == SceneLightType::Directional ? ICON_FA_SUN : ICON_FA_LIGHTBULB,
                               light.name.c_str());
            ImGui::Checkbox("Enabled", &light.enabled);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(90.0f);
            ImGui::SliderFloat("Dimmer", &light.dimmer, 0.0f, 4.0f, "%.2f");
            if (ImGui::SmallButton("In Tree")) {
                if (ctx.onJumpToNode) ctx.onJumpToNode(light.blockIndex);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("In Blocks")) {
                if (ctx.onJumpToBlock) ctx.onJumpToBlock(light.blockIndex);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(ICON_FA_XMARK "##clrLgt")) {
                ctx.renderSettings.selectedLightIndex = -1;
            }
        }
        ImGui::EndChild();
    }
    // Selected Particle Emitter floating HUD
    else if (ctx.renderSettings.selectedEmitterIndex >= 0 &&
             ctx.renderSettings.selectedEmitterIndex < static_cast<int>(ctx.sceneData.particleSystems.size())) {
        const auto& ps = ctx.sceneData.particleSystems[ctx.renderSettings.selectedEmitterIndex];
        ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + pad, canvasPos.y + availSize.y - 62.0f - pad));
        if (ImGui::BeginChild("##ViewportEmitterHUD", ImVec2(0, 0),
                              ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders)) {
            ImGui::TextColored(ImVec4(1.0f, 0.58f, 0.30f, 1.0f), ICON_FA_FIRE_FLAME_CURVED " %s", ps.name.c_str());
            ImGui::TextDisabled("%u particles  |  Speed %.1f  |  Life %.2fs", ps.maxParticles, ps.speed, ps.lifeSpan);
            if (ImGui::SmallButton("In Tree")) {
                if (ctx.onJumpToNode) ctx.onJumpToNode(ps.blockIndex);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("In Blocks")) {
                if (ctx.onJumpToBlock) ctx.onJumpToBlock(ps.blockIndex);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(ICON_FA_XMARK "##clrEm")) {
                ctx.renderSettings.selectedEmitterIndex = -1;
            }
        }
        ImGui::EndChild();
    }

    // Bottom-right floating pill: FPS & mesh count
    {
        char statsBuf[96];
        snprintf(statsBuf, sizeof(statsBuf), "%.0f FPS  |  %zu meshes",
                 io.Framerate, ctx.sceneData.meshes.size());
        ImVec2 statsSize = ImGui::CalcTextSize(statsBuf);
        float pillW = statsSize.x + 18.0f;
        float pillH = statsSize.y + 10.0f;
        ImGui::SetCursorScreenPos(ImVec2(canvasPos.x + availSize.x - pillW - pad,
                                         canvasPos.y + availSize.y - pillH - pad));
        if (ImGui::BeginChild("##ViewportStatsHUD", ImVec2(pillW, pillH), ImGuiChildFlags_Borders)) {
            ImGui::TextDisabled("%s", statsBuf);
        }
        ImGui::EndChild();
    }

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    ImGui::End();
}
