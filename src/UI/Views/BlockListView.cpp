#include "BlockListView.hpp"
#include "UI/ViewerContext.hpp"
#include <IconsFontAwesome6.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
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

std::string readBlockHexPreview(const std::string& filePath, const NifBlockEntry& block) {
    if (filePath.empty() || block.sizeBytes == 0) return "";
    std::ifstream in(filePath, std::ios::binary);
    if (!in.is_open()) return "";
    in.seekg(static_cast<std::streamoff>(block.fileOffset), std::ios::beg);
    std::vector<uint8_t> bytes(block.sizeBytes);
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(block.sizeBytes));
    std::streamsize n = in.gcount();
    if (n <= 0) return "";

    std::string out;
    out.reserve(static_cast<size_t>(n) * 3);
    char hex[4];
    for (std::streamsize i = 0; i < n; ++i) {
        snprintf(hex, sizeof(hex), "%02X", bytes[static_cast<size_t>(i)]);
        if (i > 0) out.push_back((i % 16 == 0) ? '\n' : ' ');
        out.append(hex);
    }
    return out;
}
} // namespace

void BlockListView::rebuildAvailableTypes(const SceneData& sceneData) {
    m_availableTypes.clear();
    std::map<std::string, TypeFilterEntry> typeMap;
    for (const auto& b : sceneData.allBlocks) {
        auto& entry = typeMap[b.typeName];
        if (entry.typeName.empty()) {
            entry.typeName = b.typeName;
            entry.isImplemented = b.isImplemented;
        }
        else {
            entry.isImplemented = entry.isImplemented || b.isImplemented;
        }
        ++entry.count;
    }

    m_availableTypes.reserve(typeMap.size());
    for (auto& [k, v] : typeMap) {
        m_availableTypes.push_back(std::move(v));
    }

    // If previously selected type no longer exists in the new file, reset to ALL
    if (m_selectedTypeFilter != "ALL" && typeMap.find(m_selectedTypeFilter) == typeMap.end()) {
        m_selectedTypeFilter = "ALL";
        m_filterDirty = true;
    }
    m_cachedTypesVersion = sceneData.version;
}

void BlockListView::renderFilterBar(const SceneData& sceneData) {
    if (m_cachedTypesVersion != sceneData.version) {
        rebuildAvailableTypes(sceneData);
    }

    ImGui::SetNextItemWidth(240.0f);
    if (ImGui::InputTextWithHint("##blockSearch", "Search by type, name, or ID...", m_blockFilter, sizeof(m_blockFilter))) {
        m_filterDirty = true;
    }
    ImGui::SameLine();

    // Dynamic dropdown of all block types present in the current NIF file
    bool selectedIsUnimplemented = false;
    char comboPreview[160];
    if (m_selectedTypeFilter == "ALL") {
        snprintf(comboPreview, sizeof(comboPreview), "Type: ALL (%zu)", sceneData.allBlocks.size());
    }
    else {
        size_t selCount = 0;
        for (const auto& t : m_availableTypes) {
            if (t.typeName == m_selectedTypeFilter) {
                selCount = t.count;
                selectedIsUnimplemented = !t.isImplemented;
                break;
            }
        }
        snprintf(comboPreview, sizeof(comboPreview), "%s%s (%zu)",
                 selectedIsUnimplemented ? ICON_FA_TRIANGLE_EXCLAMATION " " : "",
                 m_selectedTypeFilter.c_str(), selCount);
    }

    ImGui::SetNextItemWidth(260.0f);
    if (selectedIsUnimplemented) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.72f, 0.25f, 1.0f));
    }
    if (ImGui::BeginCombo("##typeFilterCombo", comboPreview)) {
        if (selectedIsUnimplemented) {
            ImGui::PopStyleColor();
            selectedIsUnimplemented = false; // popped before drawing items
        }

        char allLabel[64];
        snprintf(allLabel, sizeof(allLabel), "ALL (%zu)", sceneData.allBlocks.size());
        bool isAll = (m_selectedTypeFilter == "ALL");
        if (ImGui::Selectable(allLabel, isAll)) {
            if (!isAll) {
                m_selectedTypeFilter = "ALL";
                m_filterDirty = true;
            }
        }
        if (isAll) ImGui::SetItemDefaultFocus();

        ImGui::Separator();

        for (const auto& t : m_availableTypes) {
            bool isSel = (m_selectedTypeFilter == t.typeName);
            char itemLabel[192];
            if (t.isImplemented) {
                snprintf(itemLabel, sizeof(itemLabel), "%s (%zu)", t.typeName.c_str(), t.count);
                if (ImGui::Selectable(itemLabel, isSel)) {
                    if (!isSel) {
                        m_selectedTypeFilter = t.typeName;
                        m_filterDirty = true;
                    }
                }
            }
            else {
                snprintf(itemLabel, sizeof(itemLabel), ICON_FA_TRIANGLE_EXCLAMATION " %s (%zu) - Unimplemented", t.typeName.c_str(), t.count);
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.72f, 0.25f, 1.0f));
                if (ImGui::Selectable(itemLabel, isSel)) {
                    if (!isSel) {
                        m_selectedTypeFilter = t.typeName;
                        m_filterDirty = true;
                    }
                }
                ImGui::PopStyleColor();
            }
            if (isSel) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    else if (selectedIsUnimplemented) {
        ImGui::PopStyleColor();
    }

    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        if (m_blockFilter[0] != '\0' || m_selectedTypeFilter != "ALL") {
            m_blockFilter[0] = '\0';
            m_selectedTypeFilter = "ALL";
            m_filterDirty = true;
        }
    }

    // Show inline warning if filtering an unimplemented type
    if (m_selectedTypeFilter != "ALL") {
        for (const auto& t : m_availableTypes) {
            if (t.typeName == m_selectedTypeFilter && !t.isImplemented) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f), ICON_FA_TRIANGLE_EXCLAMATION " Parser not implemented (right-click a block to export HEX)");
                break;
            }
        }
    }
}

void BlockListView::rebuildFilteredIndices(const SceneData& sceneData) {
    m_filteredIndices.clear();
    m_filteredIndices.reserve(sceneData.allBlocks.size());

    std::string filterLower = m_blockFilter;
    for (char& c : filterLower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    const bool hasTextFilter = !filterLower.empty();
    const bool hasTypeFilter = (m_selectedTypeFilter != "ALL");

    char idxBuf[32];
    for (size_t i = 0; i < sceneData.allBlocks.size(); ++i) {
        const auto& b = sceneData.allBlocks[i];
        if (hasTypeFilter && b.typeName != m_selectedTypeFilter) {
            continue;
        }
        if (hasTextFilter) {
            int idxLen = snprintf(idxBuf, sizeof(idxBuf), "%d", b.index);
            std::string_view idxView(idxBuf, idxLen > 0 ? static_cast<size_t>(idxLen) : 0);
            if (!containsCaseInsensitive(b.typeName, filterLower) &&
                !containsCaseInsensitive(b.name, filterLower) &&
                !containsCaseInsensitive(b.details, filterLower) &&
                idxView.find(filterLower) == std::string_view::npos) {
                continue;
            }
        }
        m_filteredIndices.push_back(static_cast<int>(i));
    }

    m_cachedSceneVersion = sceneData.version;
    m_filterDirty = false;
}

void BlockListView::renderTable(ViewerContext& ctx) {
    const SceneData& sceneData = ctx.sceneData;
    float inspectorReserve = (m_selectedBlockIndex >= 0 && m_selectedBlockIndex < (int)sceneData.allBlocks.size()) ? 78.0f : 0.0f;
    float tableHeight = std::max(80.0f, ImGui::GetContentRegionAvail().y - inspectorReserve);

    if (ImGui::BeginTable("BlockTable", 5,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                          ImVec2(0, tableHeight))) {

        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 55.0f);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 210.0f);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.35f);
        ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.5f);
        ImGui::TableSetupColumn("Bytes", ImGuiTableColumnFlags_WidthFixed, 75.0f);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(m_filteredIndices.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                int blockIdx = m_filteredIndices[row];
                const auto& block = sceneData.allBlocks[blockIdx];

                ImGui::PushID(block.index);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);

                char label[32];
                snprintf(label, sizeof(label), "[%d]", block.index);
                bool isSelected = (m_selectedBlockIndex == block.index);
                if (ImGui::Selectable(label, isSelected, ImGuiSelectableFlags_SpanAllColumns)) {
                    m_selectedBlockIndex = block.index;
                }

                // Right-click context menu on any block row
                if (ImGui::BeginPopupContextItem("BlockRowCtx")) {
                    m_selectedBlockIndex = block.index;
                    ImGui::TextDisabled("Block [%d] %s (%u bytes @ 0x%llX)",
                                        block.index, block.typeName.c_str(), block.sizeBytes,
                                        static_cast<unsigned long long>(block.fileOffset));
                    if (!block.isImplemented) {
                        ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f), ICON_FA_TRIANGLE_EXCLAMATION " Unimplemented block type");
                    }
                    ImGui::Separator();

                    if (ImGui::MenuItem("Export Bytes as HEX (.txt)...", nullptr, false, block.sizeBytes > 0)) {
                        if (ctx.onExportBlockHex) {
                            ctx.onExportBlockHex(block);
                        }
                    }
                    if (ImGui::MenuItem("Copy HEX Bytes to Clipboard", nullptr, false, block.sizeBytes > 0)) {
                        std::string hexStr = readBlockHexPreview(ctx.currentFilePath, block);
                        if (!hexStr.empty()) {
                            ImGui::SetClipboardText(hexStr.c_str());
                        }
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Copy Block Info")) {
                        char infoBuf[256];
                        snprintf(infoBuf, sizeof(infoBuf), "Block [%d] %s %s (offset=0x%llX, size=%u)",
                                 block.index, block.typeName.c_str(), block.name.c_str(),
                                 static_cast<unsigned long long>(block.fileOffset), block.sizeBytes);
                        ImGui::SetClipboardText(infoBuf);
                    }
                    ImGui::EndPopup();
                }

                ImGui::TableSetColumnIndex(1);
                if (block.isImplemented) {
                    ImGui::TextUnformatted(block.typeName.c_str());
                }
                else {
                    ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f), ICON_FA_TRIANGLE_EXCLAMATION " %s", block.typeName.c_str());
                }

                ImGui::TableSetColumnIndex(2);
                if (!block.name.empty()) {
                    ImGui::TextUnformatted(block.name.c_str());
                }
                else {
                    ImGui::TextDisabled("-");
                }

                ImGui::TableSetColumnIndex(3);
                if (!block.details.empty()) {
                    ImGui::TextUnformatted(block.details.c_str());
                }
                else {
                    ImGui::TextDisabled("-");
                }

                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%u", block.sizeBytes);

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
}

void BlockListView::renderInspector(const SceneData& sceneData) {
    if (m_selectedBlockIndex >= 0 && m_selectedBlockIndex < (int)sceneData.allBlocks.size()) {
        const auto& sel = sceneData.allBlocks[m_selectedBlockIndex];
        ImGui::Separator();
        ImGui::TextColored(sel.isImplemented ? ImVec4(0.35f, 0.75f, 1.0f, 1.0f) : ImVec4(1.0f, 0.72f, 0.25f, 1.0f),
                           "%sBlock [%d] - %s", sel.isImplemented ? "" : ICON_FA_TRIANGLE_EXCLAMATION " ", sel.index, sel.typeName.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("(Offset: 0x%llX | Size: %u bytes)",
                            static_cast<unsigned long long>(sel.fileOffset), sel.sizeBytes);
        if (!sel.name.empty()) {
            ImGui::Text("Object Name: %s", sel.name.c_str());
        }
        if (!sel.details.empty()) {
            ImGui::Text("Properties / Info: %s", sel.details.c_str());
        }
    }
}

void BlockListView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;
    const SceneData& sceneData = ctx.sceneData;
    if (ImGui::Begin(getTitle(), openPtr())) {
        renderFilterBar(sceneData);
        if (m_filterDirty || m_cachedSceneVersion != sceneData.version) {
            rebuildFilteredIndices(sceneData);
        }

        ImGui::TextDisabled("Showing %zu / %zu blocks  |  Right-click any row to export HEX",
                            m_filteredIndices.size(), sceneData.allBlocks.size());

        renderTable(ctx);
        renderInspector(sceneData);
    }
    ImGui::End();
}
