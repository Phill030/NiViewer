#include "ViewerControlsView.hpp"
#include "UI/ViewerContext.hpp"
#include <IconsFontAwesome6.h>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

void ViewerControlsView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowSizeConstraints(ImVec2(240.0f, 200.0f), ImVec2(FLT_MAX, FLT_MAX));
    if (ImGui::Begin(getTitle(), openPtr())) {
        const float availW = ImGui::GetContentRegionAvail().x;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float halfW = std::max(40.0f, (availW - spacing) * 0.5f);

        // --- Camera & Export ---
        if (ImGui::CollapsingHeader(ICON_FA_CUBE "  Camera & Export", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Button(ICON_FA_CROSSHAIRS " Reset Camera", ImVec2(halfW, 0))) {
                if (ctx.onResetCamera) ctx.onResetCamera();
            }
            ImGui::SameLine();
            if (ImGui::Button(ICON_FA_FILE_EXPORT " Export", ImVec2(halfW, 0))) {
                if (ctx.onExportSceneFbx) ctx.onExportSceneFbx();
            }
            ImGui::Checkbox("Turntable", &ctx.camera.turntableEnabled);
            if (ctx.camera.turntableEnabled) {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::SliderFloat("##turntableSpeed", &ctx.camera.turntableSpeed, -180.0f, 180.0f, "%.0f deg/s");
            }
            if (ctx.sceneData.selection.hasSelection()) {
                if (ImGui::Button(ICON_FA_OBJECT_GROUP " Export Selected", ImVec2(-FLT_MIN, 0))) {
                    if (ctx.onExportSelectedFbx) ctx.onExportSelectedFbx();
                }
            }
            if (ImGui::TreeNode("FBX Export Options")) {
                ImGui::Checkbox("Skeleton & Skinning", &ctx.fbxOptions.includeSkin);
                ImGui::Checkbox("Detail Textures", &ctx.fbxOptions.includeDetailTextures);
                ImGui::Checkbox("Lights", &ctx.fbxOptions.includeLights);
                ImGui::Checkbox("Recenter Selected", &ctx.fbxOptions.recenterSelected);
                ImGui::Checkbox("Hidden Meshes", &ctx.fbxOptions.includeHidden);
                ImGui::Checkbox("Blender Setup Script (.py)", &ctx.fbxOptions.generateBlenderScript);
                ImGui::TreePop();
            }
        }

        // --- Textures ---
        if (ImGui::CollapsingHeader(ICON_FA_IMAGE "  Textures", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::BeginTable("##TexToggles", 2, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Checkbox("Enable", &ctx.renderSettings.enableTextures);
                ImGui::TableSetColumnIndex(1);
                if (ImGui::Checkbox("Hash Fallback", &ctx.renderSettings.fallbackHashlessTextures)) {
                    if (ctx.onReloadTextures) ctx.onReloadTextures();
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("When enabled, missing textures fall back to matching by base name without the __<hash> suffix.");
                }
                ImGui::EndTable();
            }

            ImGui::TextDisabled("Texture Directory");
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##texDirInput", "Drop folder or enter path...", m_customTextureDir, sizeof(m_customTextureDir));

            const float curAvailW = ImGui::GetContentRegionAvail().x;
            const float curHalfW = std::max(40.0f, (curAvailW - spacing) * 0.5f);
            if (ImGui::Button(ICON_FA_ROTATE_RIGHT " Reload", ImVec2(curHalfW, 0))) {
                if (ctx.onReloadTextures) ctx.onReloadTextures();
            }
            ImGui::SameLine();
            if (ImGui::Button(ICON_FA_XMARK " Clear Dir", ImVec2(curHalfW, 0))) {
                m_customTextureDir[0] = '\0';
                if (ctx.onReloadTextures) ctx.onReloadTextures();
            }

            const size_t loadedCount = ctx.textureManager.getLoadedTextureCount();
            const size_t missingCount = ctx.textureManager.getMissingTextureCount();
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.55f, 0.90f, 0.65f, 1.0f), ICON_FA_CIRCLE_CHECK " %zu loaded", loadedCount);
            if (missingCount > 0) {
                ImGui::SameLine(0.0f, 12.0f);
                ImGui::TextColored(ImVec4(1.0f, 0.48f, 0.42f, 1.0f), ICON_FA_TRIANGLE_EXCLAMATION " %zu missing", missingCount);
            }

            if (loadedCount > 0) {
                if (ImGui::Button(ICON_FA_IMAGES " Preview", ImVec2(curHalfW, 0))) {
                    if (ctx.onOpenTexturesWindow) ctx.onOpenTexturesWindow();
                }
                ImGui::SameLine();
                if (ImGui::Button(ICON_FA_DOWNLOAD " Export All", ImVec2(curHalfW, 0))) {
                    if (ctx.onExportAllTexturesPng) ctx.onExportAllTexturesPng();
                }
            }
            else {
                if (ImGui::Button(ICON_FA_IMAGES " Preview Textures", ImVec2(-FLT_MIN, 0))) {
                    if (ctx.onOpenTexturesWindow) ctx.onOpenTexturesWindow();
                }
            }

            if (missingCount > 0) {
                char hdr[64];
                snprintf(hdr, sizeof(hdr), ICON_FA_TRIANGLE_EXCLAMATION " Missing Textures (%zu)##missTexHdr", missingCount);
                if (ImGui::TreeNode(hdr)) {
                    const float maxH = std::min(190.0f, static_cast<float>(missingCount) * 24.0f + 10.0f);
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.11f, 0.08f, 0.09f, 0.65f));
                    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.65f, 0.28f, 0.24f, 0.45f));
                    if (ImGui::BeginChild("##MissingTexList", ImVec2(-FLT_MIN, maxH), ImGuiChildFlags_Borders)) {
                        if (ImGui::BeginTable("##MissingTexTbl", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
                            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn("Copy", ImGuiTableColumnFlags_WidthFixed, 24.0f);
                            int mIdx = 0;
                            for (const auto& missing : ctx.textureManager.getMissingTextures()) {
                                ImGui::PushID(mIdx++);
                                size_t slash = missing.find_last_of("/\\");
                                const std::string base = (slash == std::string::npos) ? missing : missing.substr(slash + 1);

                                ImGui::TableNextRow();
                                ImGui::TableSetColumnIndex(0);
                                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.56f, 0.48f, 1.0f));
                                ImGui::TextUnformatted(ICON_FA_IMAGE);
                                ImGui::PopStyleColor();
                                ImGui::SameLine(0.0f, 6.0f);
                                const float availW = ImGui::GetContentRegionAvail().x;
                                std::string display = base;
                                if (ImGui::CalcTextSize(display.c_str()).x > availW && availW > 18.0f) {
                                    const float ellW = ImGui::CalcTextSize("...").x;
                                    while (!display.empty() && ImGui::CalcTextSize(display.c_str()).x + ellW > availW) {
                                        display.pop_back();
                                    }
                                    display += "...";
                                }
                                ImGui::TextUnformatted(display.c_str());
                                if (ImGui::IsItemHovered()) {
                                    ImGui::SetTooltip("%s", missing.c_str());
                                }

                                ImGui::TableSetColumnIndex(1);
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                                if (ImGui::SmallButton(ICON_FA_COPY "##copyMiss")) {
                                    ImGui::SetClipboardText(missing.c_str());
                                }
                                ImGui::PopStyleColor();
                                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copy path");
                                ImGui::PopID();
                            }
                            ImGui::EndTable();
                        }
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor(2);
                    ImGui::TreePop();
                }
            }
        }

        // --- Rendering ---
        if (ImGui::CollapsingHeader(ICON_FA_SLIDERS "  Rendering", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::BeginTable("##RenderToggles", 2, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Checkbox("Wireframe", &ctx.renderSettings.wireframe);
                ImGui::TableSetColumnIndex(1);
                ImGui::Checkbox("Backface Cull", &ctx.renderSettings.culling);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Checkbox("Normal Colors", &ctx.renderSettings.useNormalsColor);
                ImGui::TableSetColumnIndex(1);
                ImGui::Checkbox("Floor Grid", &ctx.renderSettings.showFloorGrid);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Checkbox("Show Hidden", &ctx.renderSettings.showHidden);
                if (ctx.sceneData.hiddenMeshCount > 0 && ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%zu hidden mesh(es) in scene", ctx.sceneData.hiddenMeshCount);
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::Checkbox("Scene Lights", &ctx.renderSettings.useSceneLights);

                if (!ctx.sceneData.lights.empty()) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Checkbox("Light Gizmos", &ctx.renderSettings.showLightGizmos);
                }
                ImGui::EndTable();
            }

            ImGui::Spacing();
            ImGui::TextDisabled("Background Preset");
            const char* bgPresets[] = { "Dark Slate", "Midnight", "Neutral Gray", "Black", "Magenta (Alpha)" };
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::Combo("##bgPresetCombo", &ctx.renderSettings.bgPreset, bgPresets, IM_ARRAYSIZE(bgPresets));

            if (!ctx.sceneData.lights.empty()) {
                char lightsHdr[64];
                snprintf(lightsHdr, sizeof(lightsHdr), "Scene Lights (%zu)", ctx.sceneData.lights.size());
                if (ImGui::TreeNode(lightsHdr)) {
                    for (size_t i = 0; i < ctx.sceneData.lights.size(); ++i) {
                        auto& light = ctx.sceneData.lights[i];
                        ImGui::PushID(static_cast<int>(i));
                        ImGui::Checkbox("##en", &light.enabled);
                        ImGui::SameLine(0.0f, 4.0f);
                        const glm::vec3& swatchCol = (light.type == SceneLightType::Ambient) ? light.ambientColor : light.diffuseColor;
                        ImGui::ColorButton("##col",
                                           ImVec4(swatchCol.r, swatchCol.g, swatchCol.b, 1.0f),
                                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker,
                                           ImVec2(12, 12));
                        ImGui::SameLine(0.0f, 5.0f);
                        const char* icon = ICON_FA_LIGHTBULB;
                        if (light.type == SceneLightType::Directional) icon = ICON_FA_SUN;
                        else if (light.type == SceneLightType::Ambient) icon = ICON_FA_CIRCLE_HALF_STROKE;
                        ImGui::TextUnformatted(icon);
                        ImGui::SameLine(0.0f, 5.0f);
                        ImGui::Text("%s", light.name.c_str());
                        if (ImGui::IsItemHovered()) {
                            if (light.type == SceneLightType::Directional) {
                                ImGui::SetTooltip("NiDirectionalLight #%d\nDimmer: %.2f\nDir: (%.2f, %.2f, %.2f)\nDiffuse: (%.2f, %.2f, %.2f)",
                                                  light.blockIndex, light.dimmer,
                                                  light.worldDirection.x, light.worldDirection.y, light.worldDirection.z,
                                                  light.diffuseColor.r, light.diffuseColor.g, light.diffuseColor.b);
                            }
                            else if (light.type == SceneLightType::Ambient) {
                                ImGui::SetTooltip("NiAmbientLight #%d\nDimmer: %.2f\nAmbient: (%.2f, %.2f, %.2f)",
                                                  light.blockIndex, light.dimmer,
                                                  light.ambientColor.r, light.ambientColor.g, light.ambientColor.b);
                            }
                            else {
                                ImGui::SetTooltip("NiPointLight #%d\nDimmer: %.2f\nPos: (%.1f, %.1f, %.1f)\nDiffuse: (%.2f, %.2f, %.2f)\nAtten: (C=%.2f, L=%.4f, Q=%.5f)",
                                                  light.blockIndex, light.dimmer,
                                                  light.worldPosition.x, light.worldPosition.y, light.worldPosition.z,
                                                  light.diffuseColor.r, light.diffuseColor.g, light.diffuseColor.b,
                                                  light.constantAttenuation, light.linearAttenuation, light.quadraticAttenuation);
                            }
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
            }
        }

        // --- Statistics ---
        if (ImGui::CollapsingHeader(ICON_FA_CHART_SIMPLE "  Statistics", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::BeginTable("##StatsTable", 2, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Metric", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 96.0f);

                auto statRow = [](const char* k, const char* fmt, ...) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextDisabled("%s", k);
                    ImGui::TableSetColumnIndex(1);
                    char buf[64];
                    va_list args;
                    va_start(args, fmt);
                    vsnprintf(buf, sizeof(buf), fmt, args);
                    va_end(args);
                    float rw = ImGui::CalcTextSize(buf).x;
                    float colW = ImGui::GetContentRegionAvail().x;
                    if (colW > rw) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + colW - rw);
                    ImGui::TextUnformatted(buf);
                };

                const size_t visMeshes = (ctx.sceneData.meshes.size() >= ctx.sceneData.hiddenMeshCount)
                    ? (ctx.sceneData.meshes.size() - ctx.sceneData.hiddenMeshCount)
                    : 0;
                statRow("NIF Blocks", "%zu", ctx.sceneData.allBlocks.size());
                statRow("Meshes", "%zu (%zu hid)", visMeshes, ctx.sceneData.hiddenMeshCount);
                statRow("Vertices", "%u", ctx.sceneData.totalVertices);
                statRow("Triangles", "%u", ctx.sceneData.totalTriangles);
                statRow("Framerate", "%.0f FPS", io.Framerate);
                ImGui::EndTable();
            }
        }
    }
    ImGui::End();
}