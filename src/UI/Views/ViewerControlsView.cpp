#include "ViewerControlsView.hpp"
#include "UI/ViewerContext.hpp"
#include <IconsFontAwesome6.h>
#include <filesystem>

namespace fs = std::filesystem;

void ViewerControlsView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::Begin(getTitle(), openPtr())) {
        if (ImGui::CollapsingHeader("File & Textures", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (m_cachedFilePath != ctx.currentFilePath) {
                m_cachedFilePath = ctx.currentFilePath;
                m_cachedFilename = ctx.currentFilePath.empty() ? "" : fs::path(ctx.currentFilePath).filename().string();
            }
            ImGui::Text("Model: %s", m_cachedFilename.empty() ? "(none)" : m_cachedFilename.c_str());
            if (!ctx.currentFilePath.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", ctx.currentFilePath.c_str());
            }

            if (ImGui::Button("Reset Camera")) {
                if (ctx.onResetCamera) ctx.onResetCamera();
            }
            ImGui::SameLine();
            if (ImGui::Button("Export as .fbx")) {
                if (ctx.onExportSceneFbx) ctx.onExportSceneFbx();
            }
            if (ctx.sceneData.selection.hasSelection()) {
                ImGui::SameLine();
                if (ImGui::Button("Export Selected (.fbx)")) {
                    if (ctx.onExportSelectedFbx) ctx.onExportSelectedFbx();
                }
            }
            if (!ctx.exportStatusMessage.empty()) {
                ImVec4 statusCol = ctx.exportStatusIsError ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(0.4f, 1.0f, 0.4f, 1.0f);
                ImGui::TextColored(statusCol, "%s", ctx.exportStatusMessage.c_str());
            }

            ImGui::Separator();
            ImGui::Checkbox("Enable Textures", &ctx.renderSettings.enableTextures);
            if (ImGui::Checkbox("Fallback Hash Matching", &ctx.renderSettings.fallbackHashlessTextures)) {
                if (ctx.onReloadTextures) ctx.onReloadTextures();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("When enabled, missing textures fall back to matching by base name without the __<hash> suffix.\nDisabled by default so only exact texture matches are loaded.");
            }
            ImGui::InputTextWithHint("Texture Dir", "Drop folder or enter path...", m_customTextureDir, sizeof(m_customTextureDir));
            if (ImGui::Button("Reload Textures")) {
                if (ctx.onReloadTextures) ctx.onReloadTextures();
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear Dir")) {
                m_customTextureDir[0] = '\0';
                if (ctx.onReloadTextures) ctx.onReloadTextures();
            }

            ImGui::Text("Loaded Textures: %zu", ctx.textureManager.getLoadedTextureCount());
            if (ImGui::Button("Preview / Export Textures")) {
                if (ctx.onOpenTexturesWindow) ctx.onOpenTexturesWindow();
            }
            if (ctx.textureManager.getLoadedTextureCount() > 0) {
                ImGui::SameLine();
                if (ImGui::Button("Export All (.png)")) {
                    if (ctx.onExportAllTexturesPng) ctx.onExportAllTexturesPng();
                }
            }
            if (ctx.textureManager.getMissingTextureCount() > 0) {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Missing Textures: %zu", ctx.textureManager.getMissingTextureCount());
                if (ImGui::TreeNode("Missing Texture List")) {
                    for (const auto& missing : ctx.textureManager.getMissingTextures()) {
                        ImGui::BulletText("%s", missing.c_str());
                    }
                    ImGui::TreePop();
                }
            }
        }

        if (ImGui::CollapsingHeader("External Animations (.kf / .kfm)", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Button("Load .kf...")) {
                if (ctx.onLoadKfDialog) ctx.onLoadKfDialog();
            }
            ImGui::SameLine();
            if (ImGui::Button("Load .kfm...")) {
                if (ctx.onLoadKfmDialog) ctx.onLoadKfmDialog();
            }
            if (ctx.sceneData.animations.hasExternalClip) {
                ImGui::TextColored(ImVec4(0.55f, 0.90f, 1.0f, 1.0f), "Active: %s",
                                   ctx.sceneData.animations.externalClipName.c_str());
                if (ImGui::Button("Clear External Clip")) {
                    if (ctx.onClearExternalClip) ctx.onClearExternalClip();
                }
            }
            if (!ctx.loadedKfm.empty()) {
                ImGui::TextDisabled("KFM Clips: %zu", ctx.loadedKfm.animations.size());
                const char* preview = (ctx.activeKfmClipIndex >= 0 &&
                                       ctx.activeKfmClipIndex < static_cast<int>(ctx.loadedKfm.animations.size()))
                    ? ctx.loadedKfm.animations[ctx.activeKfmClipIndex].sequenceName.c_str()
                    : "Select clip...";
                if (ImGui::BeginCombo("KFM Clip", preview)) {
                    for (int i = 0; i < static_cast<int>(ctx.loadedKfm.animations.size()); ++i) {
                        const auto& anim = ctx.loadedKfm.animations[i];
                        bool isSel = (i == ctx.activeKfmClipIndex);
                        std::string label = "[" + std::to_string(anim.eventCode) + "] " +
                            (anim.sequenceName.empty() ? anim.kfPath : anim.sequenceName);
                        if (ImGui::Selectable(label.c_str(), isSel)) {
                            if (ctx.onSelectKfmClip) ctx.onSelectKfmClip(i);
                        }
                        if (isSel) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }
            }
        }

        if (ImGui::CollapsingHeader("Render Settings", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Checkbox("Wireframe", &ctx.renderSettings.wireframe);
            ImGui::SameLine();
            ImGui::Checkbox("Backface Culling", &ctx.renderSettings.culling);
            ImGui::Checkbox("Show Normal Colors", &ctx.renderSettings.useNormalsColor);

            ImGui::Checkbox("Show Hidden", &ctx.renderSettings.showHidden);
            if (ctx.sceneData.hiddenMeshCount > 0) {
                ImGui::SameLine();
                ImGui::TextDisabled("(%zu hidden)", ctx.sceneData.hiddenMeshCount);
            }

            ImGui::Separator();
            ImGui::Checkbox("Use NIF Scene Lights", &ctx.renderSettings.useSceneLights);
            if (!ctx.sceneData.lights.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("(%zu)", ctx.sceneData.lights.size());
                ImGui::Checkbox("Show Light Gizmos", &ctx.renderSettings.showLightGizmos);

                if (ImGui::TreeNode("Scene Lights")) {
                    for (size_t i = 0; i < ctx.sceneData.lights.size(); ++i) {
                        auto& light = ctx.sceneData.lights[i];
                        ImGui::PushID(static_cast<int>(i));
                        ImGui::Checkbox("##en", &light.enabled);
                        ImGui::SameLine();
                        const glm::vec3& swatchCol = (light.type == SceneLightType::Ambient) ? light.ambientColor : light.diffuseColor;
                        ImGui::ColorButton("##col",
                                           ImVec4(swatchCol.r, swatchCol.g, swatchCol.b, 1.0f),
                                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker,
                                           ImVec2(14, 14));
                        ImGui::SameLine();
                        const char* icon = ICON_FA_LIGHTBULB;
                        if (light.type == SceneLightType::Directional) icon = ICON_FA_SUN;
                        else if (light.type == SceneLightType::Ambient) icon = ICON_FA_CIRCLE_HALF_STROKE;
                        ImGui::Text("%s %s (%.2f)", icon, light.name.c_str(), light.dimmer);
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

        if (ImGui::CollapsingHeader("Statistics", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Text("Total NIF Blocks: %zu", ctx.sceneData.allBlocks.size());
            ImGui::Text("Meshes: %zu (%zu visible, %zu hidden)", ctx.sceneData.meshes.size(),
                        ctx.sceneData.meshes.size() - ctx.sceneData.hiddenMeshCount, ctx.sceneData.hiddenMeshCount);
            ImGui::Text("Vertices: %u", ctx.sceneData.totalVertices);
            ImGui::Text("Triangles: %u", ctx.sceneData.totalTriangles);
            ImGui::Text("Framerate: %.1f FPS (%.2f ms)", io.Framerate, 1000.0f / io.Framerate);
        }
    }
    ImGui::End();
}