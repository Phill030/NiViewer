#include "TexturePreviewView.hpp"
#include "UI/ViewerContext.hpp"
#include <algorithm>
#include <cctype>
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

    // Top action bar
    ImGui::SetNextItemWidth(180.0f);
    ImGui::InputTextWithHint("##texFilter", "Filter textures...", m_filter, sizeof(m_filter));
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear##texFilter")) {
        m_filter[0] = '\0';
    }
    ImGui::SameLine();
    if (ImGui::Button("Export All (.png)...") && !textures.empty()) {
        if (ctx.onExportAllTexturesPng) ctx.onExportAllTexturesPng();
    }

    if (!ctx.exportStatusMessage.empty()) {
        ImVec4 col = ctx.exportStatusIsError ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(0.4f, 1.0f, 0.4f, 1.0f);
        ImGui::TextColored(col, "%s", ctx.exportStatusMessage.c_str());
    }

    if (textures.empty()) {
        ImGui::Separator();
        ImGui::TextDisabled("No textures loaded for the current model.");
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

    // Split layout: top list, bottom preview (adapts cleanly whether docked tall or wide)
    ImVec2 avail = ImGui::GetContentRegionAvail();
    bool sideBySide = avail.x > 520.0f;

    float listW = sideBySide ? std::min(240.0f, avail.x * 0.42f) : 0.0f;
    float listH = sideBySide ? 0.0f : std::max(120.0f, avail.y * 0.40f);

    if (ImGui::BeginChild("##TextureList", ImVec2(listW, listH), ImGuiChildFlags_Borders)) {
        for (int i = 0; i < static_cast<int>(textures.size()); ++i) {
            const auto& tex = textures[i];
            if (!filterLower.empty() && !containsCaseInsensitive(tex.name, filterLower)) {
                continue;
            }

            ImGui::PushID(i);
            bool isSel = (m_selectedIndex == i);

            ImGui::Image((ImTextureID)(intptr_t)tex.texId, ImVec2(28, 28));
            ImGui::SameLine();
            if (ImGui::Selectable(tex.name.c_str(), isSel, 0, ImVec2(0, 28))) {
                m_selectedIndex = i;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s\n%dx%d\n%s", tex.name.c_str(), tex.width, tex.height, tex.sourcePath.c_str());
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();

    if (sideBySide) {
        ImGui::SameLine();
    }

    // Preview pane
    if (ImGui::BeginChild("##TexturePreviewPane", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
        const auto& sel = textures[m_selectedIndex];
        ImGui::Text("%s (%dx%d)", sel.name.c_str(), sel.width, sel.height);
        if (ImGui::Button("Export Texture (.png)...")) {
            if (ctx.onExportTexturePng) {
                ctx.onExportTexturePng(sel.texId, sel.name);
            }
        }
        ImGui::SameLine();
        ImGui::Checkbox("Fit", &m_fitToView);
        if (!m_fitToView) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(100.0f);
            ImGui::SliderFloat("Zoom", &m_zoom, 0.25f, 4.0f, "%.2fx");
        }

        ImGui::Separator();

        ImVec2 previewAvail = ImGui::GetContentRegionAvail();
        float imgW = (sel.width > 0) ? static_cast<float>(sel.width) : 256.0f;
        float imgH = (sel.height > 0) ? static_cast<float>(sel.height) : 256.0f;

        ImVec2 drawSize;
        if (m_fitToView && previewAvail.x > 16.0f && previewAvail.y > 16.0f) {
            float scale = std::min(previewAvail.x / imgW, previewAvail.y / imgH);
            drawSize = ImVec2(imgW * scale, imgH * scale);
        }
        else {
            drawSize = ImVec2(imgW * m_zoom, imgH * m_zoom);
        }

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
                ImU32 c = ((row + col) & 1) ? IM_COL32(75, 75, 80, 255) : IM_COL32(50, 50, 55, 255);
                dl->AddRectFilled(ImVec2(x, y), ImVec2(x + cell, y + cell), c);
            }
        }
        dl->PopClipRect();

        ImGui::Image((ImTextureID)(intptr_t)sel.texId, drawSize);
    }
    ImGui::EndChild();

    ImGui::End();
}
