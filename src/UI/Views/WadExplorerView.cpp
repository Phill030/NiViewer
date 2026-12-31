#include "UI/Views/WadExplorerView.hpp"
#include "UI/ViewerContext.hpp"
#include "UI/WadFileVisuals.hpp"
#include "AssetExtraction/Wad/WadReader.hpp"
#include <IconsFontAwesome6.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

namespace
{
std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::pair<const char*, ImVec4> getFileIconAndColor(const std::string& path) {
    return WadFileVisuals::getIconAndColor(path);
}

bool findRecordAncestors(const WadTreeNode& node, int targetIdx, std::unordered_set<std::string>& outDirs) {
    if (!node.isDir) {
        return node.recordIndex == targetIdx;
    }
    for (const auto& ch : node.children) {
        if (findRecordAncestors(ch, targetIdx, outDirs)) {
            if (!node.fullPath.empty()) outDirs.insert(node.fullPath);
            return true;
        }
    }
    return false;
}
} // namespace

void WadExplorerView::focusRecord(int recordIndex) {
    m_pendingFocusRecord = recordIndex;
    m_selectedRecord = recordIndex;
    m_filter[0] = '\0';
}

void WadExplorerView::renderTreeNode(const WadTreeNode& node, ViewerContext& ctx) {
    ImGui::PushID(node.isDir ? node.fullPath.c_str() : std::to_string(node.recordIndex).c_str());

    if (node.isDir) {
        if (!m_expandDirs.empty() && m_expandDirs.count(node.fullPath) > 0) {
            ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        }
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                                   ImGuiTreeNodeFlags_OpenOnDoubleClick |
                                   ImGuiTreeNodeFlags_SpanAvailWidth;
        char lbl[256];
        snprintf(lbl, sizeof(lbl), ICON_FA_FOLDER "  %s (%zu)", node.name.c_str(), node.children.size());
        bool open = ImGui::TreeNodeEx(lbl, flags);
        if (open) {
            for (const auto& ch : node.children) {
                renderTreeNode(ch, ctx);
            }
            ImGui::TreePop();
        }
    }
    else {
        auto [icon, col] = getFileIconAndColor(node.fullPath);
        const bool supported = WadReader::isSupportedExtension(node.fullPath);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        char lbl[256];
        snprintf(lbl, sizeof(lbl), "%s  %s", icon, node.name.c_str());
        bool clicked = ImGui::Selectable(lbl, m_selectedRecord == node.recordIndex, ImGuiSelectableFlags_None);
        ImGui::PopStyleColor();
        if (m_scrollTargetRecord >= 0 && node.recordIndex == m_scrollTargetRecord) {
            ImGui::SetScrollHereY(0.5f);
        }
        if (clicked && supported && ctx.onOpenWadEntry) {
            m_selectedRecord = node.recordIndex;
            ctx.onOpenWadEntry(node.recordIndex);
        }
        std::string ext = toLowerAscii(fs::path(node.fullPath).extension().string());
        const bool isAnim = (ext == ".kf" || ext == ".kfm");
        if (supported && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            int recIdx = node.recordIndex;
            const char* payloadType = isAnim ? "WAD_ANIM_ENTRY" : "WAD_NIF_ENTRY";
            ImGui::SetDragDropPayload(payloadType, &recIdx, sizeof(int));
            ImGui::Text("%s %s", icon, node.name.c_str());
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginPopupContextItem("WadFileCtx")) {
            if (isAnim && ImGui::MenuItem(ICON_FA_FILM " Load into Current Model")) {
                if (ctx.onOpenWadEntry) ctx.onOpenWadEntry(node.recordIndex);
            }
            if (ext == ".nif" && ImGui::MenuItem(ICON_FA_CUBE " Open Model")) {
                if (ctx.onOpenWadEntry) ctx.onOpenWadEntry(node.recordIndex);
            }
            if (ImGui::MenuItem(ICON_FA_DOWNLOAD " Extract File...")) {
                if (ctx.onExtractWadEntry) ctx.onExtractWadEntry(node.recordIndex);
            }
            if (ImGui::MenuItem(ICON_FA_COPY " Copy Path")) {
                ImGui::SetClipboardText(node.fullPath.c_str());
            }
            ImGui::EndPopup();
        }
        if (ImGui::IsItemHovered() && ctx.wadReader && node.recordIndex >= 0 &&
            static_cast<size_t>(node.recordIndex) < ctx.wadReader->getRecords().size()) {
            const auto& rec = ctx.wadReader->getRecords()[node.recordIndex];
            ImGui::SetTooltip("%s\nSize: %u B  (%s %u B)\n%s",
                              rec.filename.c_str(), rec.size,
                              rec.zipped ? "Compressed" : "Raw", rec.zipSize,
                              supported ? "Click to load" : "Unsupported type");
        }
    }

    ImGui::PopID();
}

void WadExplorerView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;
    if (!ImGui::Begin(getTitle(), openPtr())) {
        ImGui::End();
        return;
    }

    if (ImGui::Button(ICON_FA_FOLDER_OPEN " Open WAD...")) {
        if (ctx.onOpenWadDialog) ctx.onOpenWadDialog();
    }

    if (!ctx.wadReader || !ctx.wadReader->isOpen()) {
        ImGui::Spacing();
        ImGui::TextDisabled("No WAD archive loaded.\nDrag & drop any .wad file onto the window.");
        ImGui::End();
        return;
    }

    ImGui::SameLine();
    if (ImGui::Button(ICON_FA_FILE_EXPORT " Extract All...")) {
        if (ctx.onExtractAllWad) ctx.onExtractAllWad();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Extract all files in this WAD archive to a folder");
    ImGui::SameLine();
    if (ImGui::SmallButton(m_supportedOnly ? "Supported Only" : "All Files")) {
        m_supportedOnly = !m_supportedOnly;
    }

    ImGui::TextDisabled("%s  (v%u  |  %zu / %u files)",
                        fs::path(ctx.wadReader->getPath()).filename().string().c_str(),
                        ctx.wadReader->getVersion(),
                        ctx.wadReader->getSupportedFileCount(),
                        ctx.wadReader->getTotalRecordCount());

    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##wadSearch", ICON_FA_MAGNIFYING_GLASS " Filter files...", m_filter, sizeof(m_filter));
    ImGui::Separator();

    std::string qLower = toLowerAscii(m_filter);
    m_scrollTargetRecord = -1;
    m_expandDirs.clear();
    if (m_pendingFocusRecord >= 0) {
        const WadTreeNode& baseRoot = m_supportedOnly ? ctx.wadReader->getSupportedTree() : ctx.wadReader->getAllFilesTree();
        if (findRecordAncestors(baseRoot, m_pendingFocusRecord, m_expandDirs)) {
            m_scrollTargetRecord = m_pendingFocusRecord;
        }
        else if (m_supportedOnly && findRecordAncestors(ctx.wadReader->getAllFilesTree(), m_pendingFocusRecord, m_expandDirs)) {
            m_supportedOnly = false;
            m_scrollTargetRecord = m_pendingFocusRecord;
        }
        m_pendingFocusRecord = -1;
    }

    if (ImGui::BeginChild("##wadTreeScroll", ImVec2(0, 0), ImGuiChildFlags_None)) {
        if (qLower.empty()) {
            const WadTreeNode& root = m_supportedOnly ? ctx.wadReader->getSupportedTree() : ctx.wadReader->getAllFilesTree();
            for (const auto& ch : root.children) {
                renderTreeNode(ch, ctx);
            }
        }
        else {
            const auto& recs = ctx.wadReader->getRecords();
            int shown = 0;
            for (int i = 0; i < static_cast<int>(recs.size()) && shown < 500; ++i) {
                const auto& rec = recs[i];
                if (m_supportedOnly && !WadReader::isSupportedExtension(rec.filename)) continue;
                if (toLowerAscii(rec.filename).find(qLower) == std::string::npos) continue;
                auto [icon, col] = getFileIconAndColor(rec.filename);
                ImGui::PushID(i);
                ImGui::PushStyleColor(ImGuiCol_Text, col);
                char lbl[320];
                snprintf(lbl, sizeof(lbl), "%s  %s", icon, rec.filename.c_str());
                if (ImGui::Selectable(lbl, false, ImGuiSelectableFlags_None)) {
                    if (WadReader::isSupportedExtension(rec.filename) && ctx.onOpenWadEntry) {
                        ctx.onOpenWadEntry(i);
                    }
                }
                ImGui::PopStyleColor();
                std::string ext = toLowerAscii(fs::path(rec.filename).extension().string());
                const bool isAnim = (ext == ".kf" || ext == ".kfm");
                if (WadReader::isSupportedExtension(rec.filename) && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                    int recIdx = i;
                    ImGui::SetDragDropPayload(isAnim ? "WAD_ANIM_ENTRY" : "WAD_NIF_ENTRY", &recIdx, sizeof(int));
                    ImGui::Text("%s %s", icon, rec.filename.c_str());
                    ImGui::EndDragDropSource();
                }
                if (ImGui::BeginPopupContextItem("WadSearchFileCtx")) {
                    if (isAnim && ImGui::MenuItem(ICON_FA_FILM " Load into Current Model")) {
                        if (ctx.onOpenWadEntry) ctx.onOpenWadEntry(i);
                    }
                    if (ext == ".nif" && ImGui::MenuItem(ICON_FA_CUBE " Open Model")) {
                        if (ctx.onOpenWadEntry) ctx.onOpenWadEntry(i);
                    }
                    if (ImGui::MenuItem(ICON_FA_DOWNLOAD " Extract File...")) {
                        if (ctx.onExtractWadEntry) ctx.onExtractWadEntry(i);
                    }
                    if (ImGui::MenuItem(ICON_FA_COPY " Copy Path")) {
                        ImGui::SetClipboardText(rec.filename.c_str());
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
                ++shown;
            }
            if (shown == 0) ImGui::TextDisabled("No matching files.");
        }
    }
    ImGui::EndChild();
    m_scrollTargetRecord = -1;
    m_expandDirs.clear();
    ImGui::End();
}
