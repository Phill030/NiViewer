#include "SceneHierarchyView.hpp"
#include "UI/ViewerContext.hpp"
#include <IconsFontAwesome6.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string_view>

namespace {
bool containsCaseInsensitive(std::string_view haystack, std::string_view needleLower) {
    if (needleLower.empty()) return true;
    if (needleLower.size() > haystack.size()) return false;
    const size_t limit = haystack.size() - needleLower.size();
    for (size_t i = 0; i <= limit; ++i) {
        size_t j = 0;
        while (j < needleLower.size() &&
               static_cast<char>(std::tolower(static_cast<unsigned char>(haystack[i + j]))) == needleLower[j]) {
            ++j;
        }
        if (j == needleLower.size()) return true;
    }
    return false;
}

const char* getNodeTypeIcon(const std::string& typeName) {
    if (typeName == "NiMesh" || typeName == "NiTriShape" || typeName == "NiTriStrips") return ICON_FA_CUBE;
    if (typeName == "NiPSParticleSystem" || typeName == "NiPSMeshParticleSystem") return ICON_FA_FIRE_FLAME_CURVED;
    if (typeName == "NiDirectionalLight") return ICON_FA_SUN;
    if (typeName == "NiPointLight") return ICON_FA_LIGHTBULB;
    if (typeName == "NiAmbientLight") return ICON_FA_CIRCLE_HALF_STROKE;
    if (typeName == "NiTextureEffect") return ICON_FA_WAND_MAGIC_SPARKLES;
    if (typeName == "NiBillboardNode") return ICON_FA_IMAGE;
    if (typeName == "NiSortAdjustNode") return ICON_FA_LAYER_GROUP;
    if (typeName == "NiNode" || typeName.find("Node") != std::string::npos) return ICON_FA_FOLDER;
    return ICON_FA_CIRCLE_DOT;
}

bool findAncestorPath(const SceneNodeInfo& node, int targetBlockIndex, std::unordered_set<int>& outAncestors) {
    if (node.blockIndex == targetBlockIndex) {
        return true;
    }
    for (const auto& child : node.children) {
        if (findAncestorPath(child, targetBlockIndex, outAncestors)) {
            if (node.blockIndex >= 0) {
                outAncestors.insert(node.blockIndex);
            }
            return true;
        }
    }
    return false;
}
} // namespace

void SceneHierarchyView::renderTreeNode(const SceneNodeInfo& node, ViewerContext& ctx) {
    // Fast off-screen culling for leaf nodes when not actively scrolling to a target
    if (node.children.empty() && m_scrollTargetBlockIndex < 0) {
        float curY = ImGui::GetCursorScreenPos().y;
        if (curY + m_textLineH < m_clipMinY || curY > m_clipMaxY) {
            ImGui::Dummy(ImVec2(0.0f, m_textLineH));
            return;
        }
    }

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanAvailWidth |
                               ImGuiTreeNodeFlags_DrawLinesToNodes;
    if (node.children.empty()) {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }
    if (ctx.sceneData.selection.hasSelection() &&
        node.blockIndex >= 0 &&
        ctx.sceneData.selection.groupBlockIndex == node.blockIndex) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }

    const char* icon = getNodeTypeIcon(node.typeName);
    const char* hiddenSuffix = node.isHidden ? " (Hidden)" : "";
    char labelBuf[320];
    if (!node.children.empty()) {
        snprintf(labelBuf, sizeof(labelBuf), "%s  %s (%zu)%s",
                 icon, node.name.c_str(), node.children.size(), hiddenSuffix);
    }
    else {
        snprintf(labelBuf, sizeof(labelBuf), "%s  %s%s",
                 icon, node.name.c_str(), hiddenSuffix);
    }

    ImGui::PushID(node.blockIndex >= 0 ? node.blockIndex : (int)(intptr_t)&node);

    ImVec4 textColor;
    if (node.isHidden) {
        textColor = ImVec4(0.55f, 0.55f, 0.58f, 1.0f);
    }
    else if (node.typeName == "NiMesh" || node.typeName == "NiTriShape" || node.typeName == "NiTriStrips") {
        textColor = ImVec4(0.82f, 0.95f, 1.0f, 1.0f);
    }
    else if (node.typeName == "NiDirectionalLight" || node.typeName == "NiPointLight" || node.typeName == "NiAmbientLight") {
        textColor = ImVec4(1.0f, 0.90f, 0.45f, 1.0f);
    }
    else if (node.typeName == "NiTextureEffect") {
        textColor = ImVec4(0.65f, 0.95f, 0.85f, 1.0f);
    }
    else if (node.typeName == "NiBillboardNode" || node.typeName == "NiSortAdjustNode") {
        textColor = ImVec4(0.92f, 0.84f, 1.0f, 1.0f);
    }
    else {
        textColor = ImVec4(0.95f, 0.95f, 0.97f, 1.0f);
    }

    if (m_scrollTargetBlockIndex >= 0 && node.blockIndex >= 0 &&
        m_expandAncestorBlocks.count(node.blockIndex) > 0) {
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    }

    ImGui::PushStyleColor(ImGuiCol_Text, textColor);
    bool nodeOpen = ImGui::TreeNodeEx(labelBuf, flags);
    ImGui::PopStyleColor();

    if (m_scrollTargetBlockIndex >= 0 && node.blockIndex == m_scrollTargetBlockIndex) {
        ImGui::SetScrollHereY(0.5f);
    }

    // Subtle right-aligned block ID tag if space permits
    if (node.blockIndex >= 0) {
        ImVec2 itemMin = ImGui::GetItemRectMin();
        ImVec2 itemMax = ImGui::GetItemRectMax();
        float rowH = itemMax.y - itemMin.y;
        char idTag[32];
        snprintf(idTag, sizeof(idTag), "#%d", node.blockIndex);
        ImVec2 idSize = ImGui::CalcTextSize(idTag);
        if (itemMax.x - itemMin.x > 160.0f) {
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(itemMax.x - idSize.x - 6.0f, itemMin.y + (rowH - idSize.y) * 0.5f),
                IM_COL32(130, 140, 155, 160), idTag);
        }
    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) {
        ctx.sceneData.selectSubtree(node);
    }

    if (ImGui::BeginPopupContextItem()) {
        std::vector<int> subMeshes = ctx.sceneData.getSubtreeMeshIndices(node);
        bool hasMeshes = !subMeshes.empty();

        ImGui::TextDisabled("%s [%s #%d] (%zu mesh%s)",
                            node.name.c_str(), node.typeName.c_str(), node.blockIndex,
                            subMeshes.size(), subMeshes.size() == 1 ? "" : "es");
        ImGui::Separator();

        if (ImGui::MenuItem("Select in Viewport", nullptr, false, hasMeshes)) {
            ctx.sceneData.selectSubtree(node);
        }
        if (ImGui::MenuItem("View Only This Node (Isolate)", nullptr, false, hasMeshes)) {
            if (ctx.sceneData.selectSubtree(node)) {
                ctx.sceneData.isolateSelection();
                if (ctx.sceneData.hasIsolatedBounds) {
                    ctx.camera.frameBounds(ctx.sceneData.isolatedMin, ctx.sceneData.isolatedMax, ctx.renderSettings.rotateZtoY);
                }
            }
        }
        if (ctx.sceneData.isolated) {
            if (ImGui::MenuItem("Show Full Scene (Exit Isolation)")) {
                ctx.sceneData.clearIsolation();
                if (ctx.onResetCamera) ctx.onResetCamera();
            }
        }
        if (ImGui::MenuItem("Frame Camera", nullptr, false, hasMeshes)) {
            if (ctx.sceneData.selectSubtree(node) && ctx.sceneData.selection.hasValidBounds) {
                ctx.camera.frameBounds(ctx.sceneData.selection.worldMin, ctx.sceneData.selection.worldMax, ctx.renderSettings.rotateZtoY);
            }
        }
        if (ImGui::MenuItem("Export Node as .fbx...", nullptr, false, hasMeshes)) {
            if (ctx.sceneData.selectSubtree(node) && ctx.onExportSelectedFbx) {
                ctx.onExportSelectedFbx();
            }
        }
        if (hasMeshes) {
            ImGui::Separator();
            if (ImGui::MenuItem("Show All Meshes")) {
                for (int idx : subMeshes) {
                    ctx.sceneData.meshes[idx].visible = true;
                }
            }
            if (ImGui::MenuItem("Hide All Meshes")) {
                for (int idx : subMeshes) {
                    ctx.sceneData.meshes[idx].visible = false;
                }
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Copy Name")) {
            ImGui::SetClipboardText(node.name.c_str());
        }
        ImGui::EndPopup();
    }

    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Block: %d\nTranslation: (%.2f, %.2f, %.2f)\nScale: %.2f\nFlags: 0x%04X%s\n(Right-click for options)",
                          node.blockIndex,
                          node.translation.x, node.translation.y, node.translation.z, node.scale,
                          node.flags, node.isHidden ? " [Bit 0 Hidden]" : "");
    }

    if (nodeOpen) {
        for (const auto& child : node.children) {
            renderTreeNode(child, ctx);
        }
        ImGui::TreePop();
    }

    ImGui::PopID();
}

void SceneHierarchyView::renderMeshList(ViewerContext& ctx) {
    SceneData& sceneData = ctx.sceneData;
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::InputTextWithHint("##meshFilter", "Filter meshes...", m_meshFilter, sizeof(m_meshFilter))) {
        m_meshFilterDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear##meshFilter")) {
        if (m_meshFilter[0] != '\0') {
            m_meshFilter[0] = '\0';
            m_meshFilterDirty = true;
        }
    }

    bool hasFilter = m_meshFilter[0] != '\0';
    if (hasFilter) {
        if (m_meshFilterDirty || m_cachedSceneVersion != sceneData.version) {
            m_filteredMeshIndices.clear();
            m_filteredMeshIndices.reserve(sceneData.meshes.size());

            std::string filterLower = m_meshFilter;
            for (char& c : filterLower) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }

            char idxBuf[32];
            for (size_t i = 0; i < sceneData.meshes.size(); ++i) {
                const auto& mesh = sceneData.meshes[i];
                int idxLen = snprintf(idxBuf, sizeof(idxBuf), "%zu", i);
                std::string_view idxView(idxBuf, idxLen > 0 ? static_cast<size_t>(idxLen) : 0);
                if (containsCaseInsensitive(mesh.name, filterLower) ||
                    containsCaseInsensitive(mesh.textureFilename, filterLower) ||
                    containsCaseInsensitive(mesh.glowTextureFilename, filterLower) ||
                    idxView.find(filterLower) != std::string_view::npos) {
                    m_filteredMeshIndices.push_back(static_cast<int>(i));
                }
            }
            m_cachedSceneVersion = sceneData.version;
            m_meshFilterDirty = false;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(%zu / %zu)", m_filteredMeshIndices.size(), sceneData.meshes.size());
    }

    int itemCount = hasFilter ? static_cast<int>(m_filteredMeshIndices.size()) : static_cast<int>(sceneData.meshes.size());
    ImGuiListClipper clipper;
    clipper.Begin(itemCount);
    while (clipper.Step()) {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            int i = hasFilter ? m_filteredMeshIndices[row] : row;
            auto& mesh = sceneData.meshes[i];
            ImGui::PushID(i);
            ImGui::Checkbox("##vis", &mesh.visible);
            ImGui::SameLine();
            ImGui::ColorEdit3("##col", &mesh.baseColor.x, ImGuiColorEditFlags_NoInputs);
            ImGui::SameLine();

            char glowTag[256];
            if (mesh.hasGlowTexture) {
                snprintf(glowTag, sizeof(glowTag), " [Glow: %s%s]",
                         mesh.glowTextureFilename.c_str(),
                         mesh.glowTextureId != 0 ? "" : " (missing)");
            }
            else {
                glowTag[0] = '\0';
            }

            if (mesh.hasTexture) {
                if (mesh.textureId != 0) {
                    ImGui::TextColored(mesh.isHidden ? ImVec4(0.55f, 0.85f, 0.55f, 1.0f) : ImVec4(0.4f, 1.0f, 0.4f, 1.0f),
                                       "%s (%u tris)%s [Tex: %s]%s",
                                       mesh.name.c_str(), mesh.indexCount / 3, mesh.hiddenTag.c_str(),
                                       mesh.textureFilename.c_str(), glowTag);
                }
                else {
                    ImGui::TextColored(mesh.isHidden ? ImVec4(0.75f, 0.55f, 0.35f, 1.0f) : ImVec4(1.0f, 0.6f, 0.2f, 1.0f),
                                       "%s (%u tris)%s [Missing: %s]%s",
                                       mesh.name.c_str(), mesh.indexCount / 3, mesh.hiddenTag.c_str(),
                                       mesh.textureFilename.c_str(), glowTag);
                }
            }
            else if (mesh.hasGlowTexture) {
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f),
                                   "%s (%u tris)%s%s",
                                   mesh.name.c_str(), mesh.indexCount / 3, mesh.hiddenTag.c_str(), glowTag);
            }
            else {
                if (mesh.isHidden) {
                    ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), "%s (%u tris)%s",
                                       mesh.name.c_str(), mesh.indexCount / 3, mesh.hiddenTag.c_str());
                }
                else {
                    ImGui::Text("%s (%u tris)", mesh.name.c_str(), mesh.indexCount / 3);
                }
            }

            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                sceneData.selectMesh(i, false);
            }

            if (ImGui::BeginPopupContextItem("MeshCtx")) {
                ImGui::TextDisabled("%s", mesh.name.c_str());
                ImGui::Separator();
                if (ImGui::MenuItem("Select Mesh")) {
                    sceneData.selectMesh(i, false);
                }
                if (ImGui::MenuItem("View Only This Mesh (Isolate)")) {
                    sceneData.selectMesh(i, false);
                    sceneData.isolateSelection();
                    if (sceneData.hasIsolatedBounds) {
                        ctx.camera.frameBounds(sceneData.isolatedMin, sceneData.isolatedMax, ctx.renderSettings.rotateZtoY);
                    }
                }
                if (sceneData.isolated) {
                    if (ImGui::MenuItem("Show Full Scene (Exit Isolation)")) {
                        sceneData.clearIsolation();
                        if (ctx.onResetCamera) ctx.onResetCamera();
                    }
                }
                if (sceneData.getGroupMeshCount(mesh.objectGroupBlockIndex) > 1) {
                    if (ImGui::MenuItem("Select Whole Object")) {
                        sceneData.selectMesh(i, true);
                    }
                }
                if (ImGui::MenuItem("Frame Camera", nullptr, false, mesh.hasValidBounds)) {
                    sceneData.selectMesh(i, false);
                    ctx.camera.frameBounds(mesh.worldMin, mesh.worldMax, ctx.renderSettings.rotateZtoY);
                }
                if (ImGui::MenuItem("Export Mesh as .fbx...")) {
                    sceneData.selectMesh(i, false);
                    if (ctx.onExportSelectedFbx) ctx.onExportSelectedFbx();
                }
                ImGui::Separator();
                if (ImGui::MenuItem(mesh.visible ? "Hide Mesh" : "Show Mesh")) {
                    mesh.visible = !mesh.visible;
                }
                if (ImGui::MenuItem("Copy Name")) {
                    ImGui::SetClipboardText(mesh.name.c_str());
                }
                ImGui::EndPopup();
            }

            if (mesh.isHidden && !mesh.tooltipReason.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", mesh.tooltipReason.c_str());
            }

            ImGui::PopID();
        }
    }
}

void SceneHierarchyView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;
    if (ImGui::Begin(getTitle(), openPtr())) {
        // If an object was clicked in the 3D viewport, expand its ancestor chain and scroll to it
        m_scrollTargetBlockIndex = -1;
        m_expandAncestorBlocks.clear();
        if (ctx.sceneData.selection.scrollToSelectionInTree && ctx.sceneData.selection.hasSelection()) {
            int targetBlock = ctx.sceneData.selection.groupBlockIndex;
            bool found = false;
            if (targetBlock >= 0) {
                for (const auto& root : ctx.sceneData.rootNodes) {
                    if (findAncestorPath(root, targetBlock, m_expandAncestorBlocks)) {
                        found = true;
                        break;
                    }
                }
            }
            if (!found && ctx.sceneData.selection.primaryMeshIndex >= 0 &&
                ctx.sceneData.selection.primaryMeshIndex < static_cast<int>(ctx.sceneData.meshes.size())) {
                targetBlock = ctx.sceneData.meshes[ctx.sceneData.selection.primaryMeshIndex].blockIndex;
                for (const auto& root : ctx.sceneData.rootNodes) {
                    if (findAncestorPath(root, targetBlock, m_expandAncestorBlocks)) {
                        found = true;
                        break;
                    }
                }
            }
            if (found) {
                m_scrollTargetBlockIndex = targetBlock;
                ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            }
            ctx.sceneData.selection.scrollToSelectionInTree = false;
        }

        if (ImGui::CollapsingHeader("Node Tree", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ctx.sceneData.rootNodes.empty()) {
                ImGui::TextDisabled("No root nodes found.");
            }
            else {
                ImVec2 winPos = ImGui::GetWindowPos();
                ImVec2 winSize = ImGui::GetWindowSize();
                m_clipMinY = winPos.y - 64.0f;
                m_clipMaxY = winPos.y + winSize.y + 64.0f;
                m_textLineH = ImGui::GetTextLineHeight();
                for (const auto& root : ctx.sceneData.rootNodes) {
                    renderTreeNode(root, ctx);
                }
            }
        }

        m_scrollTargetBlockIndex = -1;
        m_expandAncestorBlocks.clear();

        if (ImGui::CollapsingHeader("Meshes List", ImGuiTreeNodeFlags_DefaultOpen)) {
            renderMeshList(ctx);
        }
    }
    ImGui::End();
}