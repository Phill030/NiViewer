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
    if (typeName == "NiPSParticleSystem" || typeName == "NiPSMeshParticleSystem" || typeName == "NiParticleSystem" || typeName == "NiMeshParticleSystem") return ICON_FA_FIRE_FLAME_CURVED;
    if (typeName == "NiDirectionalLight") return ICON_FA_SUN;
    if (typeName == "NiPointLight" || typeName == "NiSpotLight") return ICON_FA_LIGHTBULB;
    if (typeName == "NiCamera") return ICON_FA_VIDEO;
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

uint32_t getNodeTypeFilterBit(const SceneNodeInfo& node) {
    if (node.typeName == "NiMesh" || node.typeName == "NiTriShape" || node.typeName == "NiTriStrips") return 1u << 0;
    if (node.typeName == "NiDirectionalLight" || node.typeName == "NiPointLight" || node.typeName == "NiSpotLight" || node.typeName == "NiAmbientLight") return 1u << 1;
    if (node.typeName == "NiBillboardNode") return 1u << 2;
    if (node.typeName == "NiPSParticleSystem" || node.typeName == "NiPSMeshParticleSystem" || node.typeName == "NiParticleSystem" || node.typeName == "NiMeshParticleSystem") return 1u << 3;
    return 0u;
}

bool nodeMatchesTypeFilter(const SceneNodeInfo& node, uint32_t mask) {
    if (mask == 0) return true;
    uint32_t bit = getNodeTypeFilterBit(node);
    if (node.isHidden && (mask & (1u << 4)) != 0) return true;
    if (bit != 0 && (mask & bit) != 0) return true;
    for (const auto& child : node.children) {
        if (nodeMatchesTypeFilter(child, mask)) return true;
    }
    return false;
}

// Truncate long names in the middle (e.g. "Shadow_Rect..._042") so unique suffixes stay readable.
std::string middleTruncate(const std::string& text, float maxWidth) {
    if (text.empty() || maxWidth <= 8.0f) return text;
    if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth) return text;
    const char* ell = "...";
    const float ellW = ImGui::CalcTextSize(ell).x;
    if (maxWidth <= ellW + 6.0f) return ell;

    const size_t n = text.size();
    size_t bestLeft = 1;
    size_t bestRight = 1;
    // Binary search total kept characters, biasing ~55% to prefix and ~45% to suffix
    size_t lo = 2, hi = (n > 2 ? n - 1 : 2);
    while (lo <= hi) {
        size_t mid = (lo + hi) / 2;
        size_t left = (mid * 55 + 50) / 100;
        if (left < 1) left = 1;
        if (left >= mid) left = mid - 1;
        size_t right = mid - left;
        std::string cand;
        cand.reserve(mid + 3);
        cand.append(text, 0, left);
        cand.append(ell);
        cand.append(text, n - right, right);
        if (ImGui::CalcTextSize(cand.c_str()).x <= maxWidth) {
            bestLeft = left;
            bestRight = right;
            lo = mid + 1;
        }
        else {
            if (mid == 0) break;
            hi = mid - 1;
        }
    }
    std::string out;
    out.reserve(bestLeft + 3 + bestRight);
    out.append(text, 0, bestLeft);
    out.append(ell);
    out.append(text, n - bestRight, bestRight);
    return out;
}

std::string shortTextureName(const std::string& filename) {
    if (filename.empty()) return "";
    size_t slash = filename.find_last_of("/\\");
    size_t start = (slash == std::string::npos) ? 0 : slash + 1;
    size_t dot = filename.find_last_of('.');
    size_t end = (dot != std::string::npos && dot > start) ? dot : filename.size();
    return filename.substr(start, end - start);
}

void pushPillStyle(bool active, const ImVec4& col) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(col.x * 0.48f, col.y * 0.48f, col.z * 0.48f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(col.x * 0.60f, col.y * 0.60f, col.z * 0.60f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(col.x, col.y, col.z, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.5f);
    }
    else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.12f, 0.15f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.20f, 0.25f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.28f, 0.31f, 0.38f, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.60f, 0.64f, 0.72f, 0.85f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    }
}

void popPillStyle() {
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
}
} // namespace

void SceneHierarchyView::focusNode(int blockIndex) {
    m_typeFilterMask = 0;
    m_pendingFocusBlock = blockIndex;
    m_scrollFramesLeft = 2;
}

void SceneHierarchyView::renderTreeNode(const SceneNodeInfo& node, ViewerContext& ctx) {
    if (m_typeFilterMask != 0 && !nodeMatchesTypeFilter(node, m_typeFilterMask)) {
        return;
    }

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
                               ImGuiTreeNodeFlags_AllowOverlap |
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
    else if (node.typeName == "NiDirectionalLight" || node.typeName == "NiPointLight" || node.typeName == "NiSpotLight" || node.typeName == "NiAmbientLight") {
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
    bool nodeOpen = ImGui::TreeNodeEx("##node", flags);
    ImGui::PopStyleColor();

    if (m_scrollTargetBlockIndex >= 0 && node.blockIndex == m_scrollTargetBlockIndex) {
        ImGui::SetScrollHereY(0.5f);
    }

    // Capture row bounds & draw non-interactive badges + clipped label (never overlaps #id or icons!)
    ImVec2 itemMin = ImGui::GetItemRectMin();
    ImVec2 itemMax = ImGui::GetItemRectMax();
    float rowH = itemMax.y - itemMin.y;
    const std::vector<int>* subMeshesPtr = nullptr;
    bool hasEye = false;
    bool anyVisible = false;
    float eyeX = itemMax.x;
    const float eyeW = 22.0f;
    float labelRightLimit = itemMax.x - 6.0f;

    if (node.blockIndex >= 0) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float rightX = itemMax.x - 6.0f;

        if (static_cast<size_t>(node.blockIndex) >= m_subtreeMeshesFlat.size()) {
            m_subtreeMeshesFlat.resize(static_cast<size_t>(node.blockIndex) + 1);
            m_subtreeMeshesBuilt.resize(static_cast<size_t>(node.blockIndex) + 1, 0);
        }
        if (m_subtreeMeshesBuilt[node.blockIndex] == 0) {
            m_subtreeMeshesFlat[node.blockIndex] = ctx.sceneData.getSubtreeMeshIndices(node);
            m_subtreeMeshesBuilt[node.blockIndex] = 1;
        }
        subMeshesPtr = &m_subtreeMeshesFlat[node.blockIndex];
        if (!subMeshesPtr->empty()) {
            hasEye = true;
            for (int idx : *subMeshesPtr) {
                if (idx >= 0 && idx < static_cast<int>(ctx.sceneData.meshes.size()) && ctx.sceneData.meshes[idx].visible) {
                    anyVisible = true;
                    break;
                }
            }
            eyeX = rightX - eyeW;
            rightX = eyeX - 4.0f;
        }

        // Animated / Skinned subtle badges (flat O(1) array lookups)
        if (static_cast<size_t>(node.blockIndex) < m_animTargetMask.size() && m_animTargetMask[node.blockIndex] != 0) {
            ImVec2 bsz = ImGui::CalcTextSize(ICON_FA_FILM);
            rightX -= (bsz.x + 4.0f);
            dl->AddText(ImVec2(rightX, itemMin.y + (rowH - bsz.y) * 0.5f), IM_COL32(95, 195, 255, 230), ICON_FA_FILM);
        }
        if (static_cast<size_t>(node.blockIndex) < m_skinnedMask.size() && m_skinnedMask[node.blockIndex] != 0) {
            ImVec2 bsz = ImGui::CalcTextSize(ICON_FA_PERSON);
            rightX -= (bsz.x + 4.0f);
            dl->AddText(ImVec2(rightX, itemMin.y + (rowH - bsz.y) * 0.5f), IM_COL32(195, 150, 255, 230), ICON_FA_PERSON);
        }

        char idTag[32];
        snprintf(idTag, sizeof(idTag), "#%d", node.blockIndex);
        ImVec2 idSize = ImGui::CalcTextSize(idTag);
        if (rightX - itemMin.x > 110.0f) {
            rightX -= (idSize.x + 4.0f);
            dl->AddText(
                ImVec2(rightX, itemMin.y + (rowH - idSize.y) * 0.5f),
                IM_COL32(130, 140, 155, 155), idTag);
        }
        labelRightLimit = rightX - 6.0f;
    }

    // Draw node icon + middle-truncated name so unique suffixes (e.g. _042) remain visible
    {
        float curX = itemMin.x + ImGui::GetTreeNodeToLabelSpacing();
        if (labelRightLimit > curX + 4.0f) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImU32 colU32 = ImGui::ColorConvertFloat4ToU32(textColor);
            float textY = itemMin.y + (rowH - ImGui::GetFontSize()) * 0.5f;

            char suffixBuf[64] = "";
            if (!node.children.empty()) {
                snprintf(suffixBuf, sizeof(suffixBuf), " (%zu)%s", node.children.size(), hiddenSuffix);
            }
            else if (node.isHidden) {
                snprintf(suffixBuf, sizeof(suffixBuf), "%s", hiddenSuffix);
            }

            char iconBuf[24];
            snprintf(iconBuf, sizeof(iconBuf), "%s  ", icon);
            float iconW = ImGui::CalcTextSize(iconBuf).x;
            float suffixW = suffixBuf[0] ? ImGui::CalcTextSize(suffixBuf).x : 0.0f;
            float availNameW = (labelRightLimit - curX) - iconW - suffixW;

            dl->PushClipRect(ImVec2(curX, itemMin.y), ImVec2(labelRightLimit, itemMax.y), true);
            dl->AddText(ImVec2(curX, textY), colU32, iconBuf);
            std::string displayName = middleTruncate(node.name, availNameW);
            dl->AddText(ImVec2(curX + iconW, textY), colU32, displayName.c_str());
            if (suffixBuf[0]) {
                float nameW = ImGui::CalcTextSize(displayName.c_str()).x;
                dl->AddText(ImVec2(curX + iconW + nameW, textY), IM_COL32(150, 158, 175, 190), suffixBuf);
            }
            dl->PopClipRect();
        }
    }

    const bool mouseOverEye = hasEye && ImGui::GetMousePos().x >= eyeX - 2.0f;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen() && !mouseOverEye) {
        ctx.renderSettings.selectedBoneBlockIndex = node.blockIndex;
        ctx.sceneData.selectSubtree(node);
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !mouseOverEye) {
        if (ctx.sceneData.selectSubtree(node) && ctx.sceneData.selection.hasValidBounds) {
            ctx.camera.frameBounds(ctx.sceneData.selection.worldMin, ctx.sceneData.selection.worldMax, ctx.renderSettings.rotateZtoY);
        }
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
        if (ImGui::MenuItem("Export Node...", nullptr, false, hasMeshes)) {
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

    if (ImGui::IsItemHovered() && !mouseOverEye) {
        ImGui::SetTooltip("%s\nType: %s  (#%d)\nTranslation: (%.2f, %.2f, %.2f)\nScale: %.2f\nFlags: 0x%04X%s\n(Right-click for options)",
                          node.name.c_str(), node.typeName.c_str(), node.blockIndex,
                          node.translation.x, node.translation.y, node.translation.z, node.scale,
                          node.flags, node.isHidden ? " [Bit 0 Hidden]" : "");
    }

    // Inline eye toggle button drawn AFTER TreeNodeEx's click/context/tooltip handlers
    if (hasEye) {
        ImVec2 prevCursor = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(eyeX, itemMin.y));
        const char* eyeBtnId = anyVisible ? (ICON_FA_EYE "##eye") : (ICON_FA_EYE_SLASH "##eye");
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.14f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.24f));
        ImGui::PushStyleColor(ImGuiCol_Text, anyVisible ? ImVec4(0.72f, 0.82f, 0.94f, 0.90f) : ImVec4(0.45f, 0.45f, 0.50f, 0.72f));
        if (ImGui::Button(eyeBtnId, ImVec2(eyeW, rowH))) {
            const bool targetVis = !anyVisible;
            if (subMeshesPtr) {
                for (int idx : *subMeshesPtr) {
                    if (idx >= 0 && idx < static_cast<int>(ctx.sceneData.meshes.size())) {
                        ctx.sceneData.meshes[idx].visible = targetVis;
                    }
                }
            }
        }
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(2);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(anyVisible ? "Hide node meshes" : "Show node meshes");
        }
        ImGui::SetCursorScreenPos(prevCursor);
        // Clear ImGui's IsSetPos flag without adding vertical spacing so EndChild() won't assert.
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopStyleVar();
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

    // Responsive search bar (no horizontal overflow)
    const float clearW = 24.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x - clearW - spacing));
    if (ImGui::InputTextWithHint("##meshFilter", ICON_FA_MAGNIFYING_GLASS " Filter meshes...", m_meshFilter, sizeof(m_meshFilter))) {
        m_meshFilterDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(ICON_FA_XMARK "##meshClear", ImVec2(clearW, 0))) {
        if (m_meshFilter[0] != '\0' || m_meshFilterMask != 0) {
            m_meshFilter[0] = '\0';
            m_meshFilterMask = 0;
            m_meshFilterDirty = true;
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear mesh search & filters");

    // Quick status filter pills
    struct MeshPill { const char* lbl; uint32_t bit; ImVec4 col; };
    const MeshPill mpills[] = {
        { "Tex",  1u << 0, ImVec4(0.45f, 0.90f, 0.55f, 1.0f) },
        { "Miss", 1u << 1, ImVec4(1.00f, 0.62f, 0.25f, 1.0f) },
        { "Glow", 1u << 3, ImVec4(1.00f, 0.85f, 0.40f, 1.0f) },
        { "Hid",  1u << 2, ImVec4(0.68f, 0.68f, 0.72f, 1.0f) },
    };
    for (int i = 0; i < 4; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 3.0f);
        bool active = (m_meshFilterMask & mpills[i].bit) != 0;
        pushPillStyle(active, mpills[i].col);
        if (ImGui::SmallButton(mpills[i].lbl)) {
            m_meshFilterMask ^= mpills[i].bit;
            m_meshFilterDirty = true;
        }
        popPillStyle();
    }

    const bool hasFilter = (m_meshFilter[0] != '\0') || (m_meshFilterMask != 0);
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
                if (m_meshFilterMask != 0) {
                    bool ok = false;
                    if ((m_meshFilterMask & (1u << 0)) && mesh.hasTexture && mesh.textureId != 0) ok = true;
                    if ((m_meshFilterMask & (1u << 1)) && mesh.hasTexture && mesh.textureId == 0) ok = true;
                    if ((m_meshFilterMask & (1u << 2)) && mesh.isHidden) ok = true;
                    if ((m_meshFilterMask & (1u << 3)) && mesh.hasGlowTexture) ok = true;
                    if (!ok) continue;
                }
                if (!filterLower.empty()) {
                    int idxLen = snprintf(idxBuf, sizeof(idxBuf), "%zu", i);
                    std::string_view idxView(idxBuf, idxLen > 0 ? static_cast<size_t>(idxLen) : 0);
                    if (!containsCaseInsensitive(mesh.name, filterLower) &&
                        !containsCaseInsensitive(mesh.textureFilename, filterLower) &&
                        !containsCaseInsensitive(mesh.glowTextureFilename, filterLower) &&
                        idxView.find(filterLower) == std::string_view::npos) {
                        continue;
                    }
                }
                m_filteredMeshIndices.push_back(static_cast<int>(i));
            }
            m_cachedSceneVersion = sceneData.version;
            m_meshFilterDirty = false;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%zu/%zu", m_filteredMeshIndices.size(), sceneData.meshes.size());
    }

    const int itemCount = hasFilter ? static_cast<int>(m_filteredMeshIndices.size()) : static_cast<int>(sceneData.meshes.size());
    const float tableH = std::max(100.0f, ImGui::GetContentRegionAvail().y);

    if (ImGui::BeginTable("##MeshesTable", 4,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerH,
                          ImVec2(0.0f, tableH))) {
        ImGui::TableSetupColumn("Vis", ImGuiTableColumnFlags_WidthFixed, 24.0f);
        ImGui::TableSetupColumn("Mesh", ImGuiTableColumnFlags_WidthStretch, 0.56f);
        ImGui::TableSetupColumn("Material", ImGuiTableColumnFlags_WidthStretch, 0.44f);
        ImGui::TableSetupColumn("Tris", ImGuiTableColumnFlags_WidthFixed, 44.0f);

        ImGuiListClipper clipper;
        clipper.Begin(itemCount);
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                int i = hasFilter ? m_filteredMeshIndices[row] : row;
                auto& mesh = sceneData.meshes[i];
                const bool isSelected = sceneData.selection.hasSelection() &&
                                        sceneData.selection.primaryMeshIndex == i;

                ImGui::PushID(i);
                ImGui::TableNextRow();

                // Col 0: Inline centered eye icon toggle
                ImGui::TableSetColumnIndex(0);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.14f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.24f));
                ImGui::PushStyleColor(ImGuiCol_Text, mesh.visible ? ImVec4(0.72f, 0.82f, 0.94f, 0.90f) : ImVec4(0.45f, 0.45f, 0.50f, 0.65f));
                if (ImGui::Button(mesh.visible ? (ICON_FA_EYE "##mv") : (ICON_FA_EYE_SLASH "##mv"), ImVec2(22.0f, ImGui::GetTextLineHeight() + 2.0f))) {
                    mesh.visible = !mesh.visible;
                }
                ImGui::PopStyleColor(4);
                ImGui::PopStyleVar(2);

                // Col 1: Selectable mesh name (spans remaining columns for easy clicking)
                ImGui::TableSetColumnIndex(1);
                ImVec4 nameCol = mesh.isHidden
                    ? ImVec4(0.55f, 0.57f, 0.62f, 1.0f)
                    : (mesh.hasTexture && mesh.textureId == 0
                        ? ImVec4(1.0f, 0.68f, 0.32f, 1.0f)
                        : ImVec4(0.88f, 0.92f, 0.98f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, nameCol);
                if (ImGui::Selectable(mesh.name.c_str(), isSelected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) {
                    sceneData.selectMesh(i, false);
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && mesh.hasValidBounds) {
                    sceneData.selectMesh(i, false);
                    ctx.camera.frameBounds(mesh.worldMin, mesh.worldMax, ctx.renderSettings.rotateZtoY);
                }
                ImGui::PopStyleColor();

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
                    if (ImGui::MenuItem("Export Mesh...")) {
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

                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::Text("%s  (%u tris, %u verts)", mesh.name.c_str(), mesh.indexCount / 3, mesh.vertexCount);
                    if (mesh.hasTexture) {
                        ImGui::TextColored(mesh.textureId != 0 ? ImVec4(0.45f, 0.90f, 0.55f, 1.0f) : ImVec4(1.0f, 0.60f, 0.25f, 1.0f),
                                           "Tex: %s%s", mesh.textureFilename.c_str(), mesh.textureId != 0 ? "" : " (missing)");
                    }
                    if (mesh.hasGlowTexture) {
                        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.40f, 1.0f),
                                           "Glow: %s%s", mesh.glowTextureFilename.c_str(), mesh.glowTextureId != 0 ? "" : " (missing)");
                    }
                    if (mesh.isBillboard) ImGui::TextColored(ImVec4(0.92f, 0.78f, 1.0f, 1.0f), "Billboard");
                    if (mesh.skin) ImGui::TextColored(ImVec4(0.76f, 0.60f, 1.0f, 1.0f), "Skinned");
                    if (mesh.isHidden && !mesh.tooltipReason.empty()) ImGui::TextDisabled("%s", mesh.tooltipReason.c_str());
                    ImGui::EndTooltip();
                }

                // Col 2: Flag problems/special states first; otherwise show the short texture name (no noisy "TEX" tag)
                ImGui::TableSetColumnIndex(2);
                if (mesh.isHidden) {
                    ImGui::TextColored(ImVec4(0.62f, 0.62f, 0.68f, 0.90f), "HID");
                }
                else if (mesh.hasTexture && mesh.textureId == 0) {
                    std::string shortTex = shortTextureName(mesh.textureFilename);
                    if (!shortTex.empty()) {
                        ImGui::TextColored(ImVec4(1.00f, 0.58f, 0.22f, 1.0f), "MISS %s", shortTex.c_str());
                    }
                    else {
                        ImGui::TextColored(ImVec4(1.00f, 0.58f, 0.22f, 1.0f), "MISS");
                    }
                }
                else if (mesh.skin) {
                    ImGui::TextColored(ImVec4(0.76f, 0.60f, 1.00f, 1.0f), "SKN");
                }
                else if (mesh.isBillboard) {
                    std::string shortTex = shortTextureName(mesh.textureFilename);
                    if (!shortTex.empty()) {
                        ImGui::TextColored(ImVec4(0.45f, 0.82f, 1.00f, 1.0f), "BB");
                        ImGui::SameLine(0.0f, 4.0f);
                        ImGui::TextDisabled("%s", shortTex.c_str());
                    }
                    else {
                        ImGui::TextColored(ImVec4(0.45f, 0.82f, 1.00f, 1.0f), "BB");
                    }
                }
                else if (mesh.hasGlowTexture) {
                    ImGui::TextColored(ImVec4(1.00f, 0.84f, 0.38f, 1.0f), "GLOW");
                    std::string shortGlow = shortTextureName(mesh.glowTextureFilename);
                    if (!shortGlow.empty()) {
                        ImGui::SameLine(0.0f, 4.0f);
                        ImGui::TextDisabled("%s", shortGlow.c_str());
                    }
                }
                else if (mesh.hasTexture && !mesh.textureFilename.empty()) {
                    ImGui::TextDisabled("%s", shortTextureName(mesh.textureFilename).c_str());
                }
                else {
                    ImGui::TextDisabled("-");
                }

                // Col 3: Right-aligned compact triangle count
                ImGui::TableSetColumnIndex(3);
                const unsigned int tris = mesh.indexCount / 3;
                char triBuf[16];
                if (tris >= 1000) snprintf(triBuf, sizeof(triBuf), "%.1fk", tris / 1000.0f);
                else snprintf(triBuf, sizeof(triBuf), "%u", tris);
                float tw = ImGui::CalcTextSize(triBuf).x;
                float cw = ImGui::GetContentRegionAvail().x;
                if (cw > tw) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + cw - tw);
                ImGui::TextDisabled("%s", triBuf);

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

void SceneHierarchyView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;
    if (ImGui::Begin(getTitle(), openPtr())) {
        // Clear cached subtree mesh index lists whenever scene reloads
        if (m_cachedSubtreeVersion != ctx.sceneData.version) {
            m_cachedSubtreeVersion = ctx.sceneData.version;
            m_subtreeMeshesFlat.assign(ctx.sceneData.allBlocks.size(), {});
            m_subtreeMeshesBuilt.assign(ctx.sceneData.allBlocks.size(), 0);
        }
        // Refresh cached animation target & skinned node masks when scene or animation changes
        if (m_cachedSceneVersion != ctx.sceneData.version || m_cachedAnimVersion != ctx.sceneData.animations.animVersion) {
            m_cachedAnimVersion = ctx.sceneData.animations.animVersion;
            const size_t nBlocks = ctx.sceneData.allBlocks.size();
            m_animTargetMask.assign(nBlocks, 0);
            for (const auto& tr : ctx.sceneData.animations.tracks) {
                if (tr.targetBlockIndex >= 0 && static_cast<size_t>(tr.targetBlockIndex) < nBlocks) {
                    m_animTargetMask[tr.targetBlockIndex] = 1;
                }
            }
            m_skinnedMask.assign(nBlocks, 0);
            for (const auto& m : ctx.sceneData.meshes) {
                if (!m.skin) continue;
                if (m.blockIndex >= 0 && static_cast<size_t>(m.blockIndex) < nBlocks) {
                    m_skinnedMask[m.blockIndex] = 1;
                }
                if (m.objectGroupBlockIndex >= 0 && static_cast<size_t>(m.objectGroupBlockIndex) < nBlocks) {
                    m_skinnedMask[m.objectGroupBlockIndex] = 1;
                }
            }
        }

        // If an object was clicked in the 3D viewport or jumped from Timeline, expand its ancestor chain and scroll to it
        m_scrollTargetBlockIndex = -1;
        m_expandAncestorBlocks.clear();
        if (m_pendingFocusBlock >= 0) {
            bool found = false;
            for (const auto& root : ctx.sceneData.rootNodes) {
                if (findAncestorPath(root, m_pendingFocusBlock, m_expandAncestorBlocks)) {
                    found = true;
                    break;
                }
            }
            if (found) {
                m_scrollTargetBlockIndex = m_pendingFocusBlock;
                if (m_scrollFramesLeft > 0) --m_scrollFramesLeft;
            }
            else {
                m_scrollFramesLeft = 0;
            }
            if (m_scrollFramesLeft <= 0) {
                m_pendingFocusBlock = -1;
            }
        }
        else if (ctx.sceneData.selection.scrollToSelectionInTree && ctx.sceneData.selection.hasSelection()) {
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

        // Fixed split between Node Tree (top) and Meshes List (bottom) with draggable horizontal splitter
        const float totalAvailH = ImGui::GetContentRegionAvail().y;
        const float splitterH = 6.0f;
        const float minPaneH = 90.0f;
        float topH = std::clamp(totalAvailH * m_treeSplitRatio, minPaneH, std::max(minPaneH, totalAvailH - minPaneH - splitterH));
        if (totalAvailH < minPaneH * 2.0f + splitterH) {
            topH = std::max(40.0f, totalAvailH * 0.5f);
        }

        // Top pane: Node Tree (independently scrollable, expanding never pushes Meshes List!)
        if (ImGui::BeginChild("##NodeTreePane", ImVec2(0.0f, topH), ImGuiChildFlags_None)) {
            ImGui::TextDisabled(ICON_FA_SITEMAP "  NODE TREE");
            ImGui::Separator();

            // Compact type filter pills
            struct TreeFilterPill { const char* lbl; uint32_t bit; ImVec4 col; };
            const TreeFilterPill pills[] = {
                { ICON_FA_CUBE " Mesh",     1u << 0, ImVec4(0.65f, 0.88f, 1.0f, 1.0f) },
                { ICON_FA_LIGHTBULB " Light", 1u << 1, ImVec4(1.0f, 0.88f, 0.45f, 1.0f) },
                { ICON_FA_IMAGE " BB",      1u << 2, ImVec4(0.92f, 0.78f, 1.0f, 1.0f) },
                { ICON_FA_FIRE_FLAME_CURVED " FX", 1u << 3, ImVec4(1.0f, 0.62f, 0.42f, 1.0f) },
                { ICON_FA_EYE_SLASH " Hid", 1u << 4, ImVec4(0.68f, 0.68f, 0.72f, 1.0f) },
            };
            for (int i = 0; i < 5; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 3.0f);
                bool active = (m_typeFilterMask & pills[i].bit) != 0;
                pushPillStyle(active, pills[i].col);
                if (ImGui::SmallButton(pills[i].lbl)) {
                    m_typeFilterMask ^= pills[i].bit;
                }
                popPillStyle();
            }
            if (m_typeFilterMask != 0) {
                ImGui::SameLine(0.0f, 4.0f);
                if (ImGui::SmallButton(ICON_FA_XMARK "##clrTreeFilt")) {
                    m_typeFilterMask = 0;
                }
            }

            if (ImGui::BeginChild("##NodeTreeScroll", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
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
            ImGui::EndChild();
        }
        ImGui::EndChild();

        m_scrollTargetBlockIndex = -1;
        m_expandAncestorBlocks.clear();

        // Draggable horizontal splitter between Node Tree and Meshes List
        {
            ImVec2 spPos = ImGui::GetCursorScreenPos();
            float spW = ImGui::GetContentRegionAvail().x;
            ImGui::InvisibleButton("##HierarchySplitter", ImVec2(spW, splitterH));
            const bool hovered = ImGui::IsItemHovered();
            const bool active = ImGui::IsItemActive();
            if (hovered || active) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            }
            if (active && totalAvailH > 1.0f) {
                m_treeSplitRatio = std::clamp(m_treeSplitRatio + (ImGui::GetIO().MouseDelta.y / totalAvailH), 0.15f, 0.85f);
            }
            ImU32 lineCol = active
                ? IM_COL32(82, 165, 255, 255)
                : (hovered ? IM_COL32(130, 155, 190, 220) : IM_COL32(60, 68, 82, 200));
            float midY = spPos.y + splitterH * 0.5f;
            ImGui::GetWindowDrawList()->AddLine(ImVec2(spPos.x, midY), ImVec2(spPos.x + spW, midY), lineCol, active ? 2.0f : 1.0f);
        }

        // Bottom pane: Meshes List
        if (ImGui::BeginChild("##MeshesListPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None)) {
            ImGui::TextDisabled(ICON_FA_CUBE "  MESHES (%zu)", ctx.sceneData.meshes.size());
            ImGui::Separator();
            renderMeshList(ctx);
        }
        ImGui::EndChild();
    }
    ImGui::End();
}