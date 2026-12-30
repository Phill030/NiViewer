#include "TexturePreviewView.hpp"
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
} // namespace

void TexturePreviewView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;

    if (!ImGui::Begin(getTitle(), openPtr())) {
        ImGui::End();
        return;
    }

    if (m_cachedSceneVersion != ctx.sceneData.version) {
        m_cachedSceneVersion = ctx.sceneData.version;
        m_selectedIndex = 0;
    }

    const auto& textures = ctx.textureManager.getLoadedTextures();

    // Responsive top action bar (never overflows horizontally)
    const float btnClearW = 24.0f;
    const float btnExportAllW = 28.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float inputW = std::max(60.0f, ImGui::GetContentRegionAvail().x - btnClearW - btnExportAllW - spacing * 2.0f);
    ImGui::SetNextItemWidth(inputW);
    ImGui::InputTextWithHint("##texFilter", ICON_FA_MAGNIFYING_GLASS " Filter textures...", m_filter, sizeof(m_filter));
    ImGui::SameLine();
    if (ImGui::Button(ICON_FA_XMARK "##texClear", ImVec2(btnClearW, 0))) {
        m_filter[0] = '\0';
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear filter");
    ImGui::SameLine();
    ImGui::BeginDisabled(textures.empty());
    if (ImGui::Button(ICON_FA_DOWNLOAD "##texExportAll", ImVec2(btnExportAllW, 0))) {
        if (ctx.onExportAllTexturesPng) ctx.onExportAllTexturesPng();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Export all textures...");

    if (textures.empty()) {
        ImGui::Separator();
        ImVec2 avail = ImGui::GetContentRegionAvail();
        const char* emptyMsg = "No textures loaded for the current model.";
        ImVec2 esz = ImGui::CalcTextSize(emptyMsg);
        ImGui::SetCursorPos(ImVec2(
            ImGui::GetCursorPosX() + std::max(0.0f, (avail.x - esz.x) * 0.5f),
            ImGui::GetCursorPosY() + std::max(0.0f, (avail.y - esz.y) * 0.35f)));
        ImGui::TextDisabled("%s", emptyMsg);
        ImGui::End();
        return;
    }

    if (m_selectedIndex < 0 || m_selectedIndex >= static_cast<int>(textures.size())) {
        m_selectedIndex = 0;
    }

    std::string filterLower = m_filter;
    for (char& c : filterLower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }

    ImGui::Separator();

    // Adaptive split layout: side-by-side when wide, stacked when docked narrow
    ImVec2 avail = ImGui::GetContentRegionAvail();
    bool sideBySide = avail.x > 520.0f;

    float listW = sideBySide ? std::min(240.0f, avail.x * 0.42f) : 0.0f;
    float listH = sideBySide ? 0.0f : std::max(110.0f, avail.y * 0.42f);

    if (ImGui::BeginChild("##TextureList", ImVec2(listW, listH), ImGuiChildFlags_Borders, ImGuiWindowFlags_None)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int i = 0; i < static_cast<int>(textures.size()); ++i) {
            const auto& tex = textures[i];
            if (!filterLower.empty() && !containsCaseInsensitive(tex.name, filterLower)) {
                continue;
            }

            ImGui::PushID(i);
            const bool isSel = (m_selectedIndex == i);
            const float rowH = 34.0f;
            ImVec2 rowMin = ImGui::GetCursorScreenPos();
            float rowW = ImGui::GetContentRegionAvail().x;
            ImVec2 rowMax(rowMin.x + rowW, rowMin.y + rowH);

            if (ImGui::Selectable("##texRow", isSel, ImGuiSelectableFlags_None, ImVec2(rowW, rowH))) {
                m_selectedIndex = i;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s\n%dx%d\n%s", tex.name.c_str(), tex.width, tex.height, tex.sourcePath.c_str());
            }

            // Thumbnail with subtle border
            ImVec2 imgMin(rowMin.x + 4.0f, rowMin.y + 3.0f);
            ImVec2 imgMax(imgMin.x + 28.0f, imgMin.y + 28.0f);
            dl->AddRectFilled(imgMin, imgMax, IM_COL32(36, 40, 48, 255), 2.0f);
            dl->AddImage((ImTextureID)(intptr_t)tex.texId, imgMin, imgMax);
            dl->AddRect(imgMin, imgMax, isSel ? IM_COL32(95, 175, 255, 220) : IM_COL32(75, 82, 96, 160), 2.0f);

            // Right-aligned resolution pill
            char dimBuf[24];
            snprintf(dimBuf, sizeof(dimBuf), "%dx%d", tex.width, tex.height);
            ImVec2 dsz = ImGui::CalcTextSize(dimBuf);
            float dimX = rowMax.x - dsz.x - 8.0f;
            dl->AddText(ImVec2(dimX, rowMin.y + (rowH - dsz.y) * 0.5f), IM_COL32(140, 150, 168, 210), dimBuf);

            // Clipped texture name
            float nameX = imgMax.x + 8.0f;
            if (dimX > nameX + 20.0f) {
                dl->PushClipRect(ImVec2(nameX, rowMin.y), ImVec2(dimX - 6.0f, rowMax.y), true);
                dl->AddText(ImVec2(nameX, rowMin.y + (rowH - ImGui::GetFontSize()) * 0.5f),
                            isSel ? IM_COL32(240, 248, 255, 255) : IM_COL32(205, 212, 224, 240),
                            tex.name.c_str());
                dl->PopClipRect();
            }

            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    if (sideBySide) {
        ImGui::SameLine();
    }

    // Preview pane (no horizontal scroll when Fit is active)
    ImGuiWindowFlags previewFlags = m_fitToView ? ImGuiWindowFlags_NoScrollbar : ImGuiWindowFlags_HorizontalScrollbar;
    if (ImGui::BeginChild("##TexturePreviewPane", ImVec2(0, 0), ImGuiChildFlags_Borders, previewFlags)) {
        const auto& sel = textures[m_selectedIndex];
        char dimBuf[32];
        snprintf(dimBuf, sizeof(dimBuf), "%dx%d", sel.width, sel.height);

        ImGui::TextColored(ImVec4(0.86f, 0.92f, 1.0f, 1.0f), "%s", sel.name.c_str());
        if (ImGui::IsItemHovered() && !sel.sourcePath.empty()) {
            ImGui::SetTooltip("%s", sel.sourcePath.c_str());
        }
        ImGui::TextDisabled("%s", dimBuf);
        ImGui::SameLine();
        if (ImGui::SmallButton(ICON_FA_DOWNLOAD " Export")) {
            if (ctx.onExportTexturePng) {
                ctx.onExportTexturePng(sel.texId, sel.name);
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox("Fit", &m_fitToView);
        if (!m_fitToView) {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::SliderFloat("##texZoom", &m_zoom, 0.25f, 4.0f, "Zoom: %.2fx");
        }

        ImGui::Separator();

        ImVec2 previewAvail = ImGui::GetContentRegionAvail();
        float imgW = (sel.width > 0) ? static_cast<float>(sel.width) : 256.0f;
        float imgH = (sel.height > 0) ? static_cast<float>(sel.height) : 256.0f;

        ImVec2 drawSize;
        if (m_fitToView && previewAvail.x > 16.0f && previewAvail.y > 16.0f) {
            float scale = std::min(previewAvail.x / imgW, previewAvail.y / imgH);
            drawSize = ImVec2(std::max(1.0f, imgW * scale), std::max(1.0f, imgH * scale));
        }
        else {
            drawSize = ImVec2(imgW * m_zoom, imgH * m_zoom);
        }

        // Center image nicely inside the preview pane
        float offsetX = std::max(0.0f, (previewAvail.x - drawSize.x) * 0.5f);
        float offsetY = std::max(0.0f, (previewAvail.y - drawSize.y) * 0.5f);
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + offsetX, ImGui::GetCursorPosY() + offsetY));

        // Subtle checkerboard behind texture so alpha channel is clearly visible
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 p1 = ImVec2(p0.x + drawSize.x, p0.y + drawSize.y);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float cell = 12.0f;
        dl->PushClipRect(p0, p1, true);
        for (float y = p0.y; y < p1.y; y += cell) {
            int row = static_cast<int>((y - p0.y) / cell);
            for (float x = p0.x; x < p1.x; x += cell) {
                int col = static_cast<int>((x - p0.x) / cell);
                ImU32 c = ((row + col) & 1) ? IM_COL32(72, 76, 84, 255) : IM_COL32(48, 52, 58, 255);
                dl->AddRectFilled(ImVec2(x, y), ImVec2(x + cell, y + cell), c);
            }
        }
        dl->PopClipRect();

        ImGui::Image((ImTextureID)(intptr_t)sel.texId, drawSize);
    }
    ImGui::EndChild();

    ImGui::End();
}
