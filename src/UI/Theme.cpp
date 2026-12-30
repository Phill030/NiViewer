#include "UI/Theme.hpp"
#include <imgui.h>
#include <IconsFontAwesome6.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace NiViewerTheme
{

void applyDarkSlateTheme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 4.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 5.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 4.0f;
    style.TabRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(8.0f, 8.0f);
    style.FramePadding = ImVec2(7.0f, 4.0f);
    style.ItemSpacing = ImVec2(7.0f, 5.0f);
    style.ItemInnerSpacing = ImVec2(5.0f, 4.0f);
    style.ScrollbarSize = 11.0f;
    style.GrabMinSize = 10.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.91f, 0.93f, 0.96f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.52f, 0.56f, 0.64f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.11f, 0.12f, 0.14f, 1.00f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.09f, 0.10f, 0.12f, 1.00f);
    c[ImGuiCol_PopupBg]              = ImVec4(0.12f, 0.13f, 0.16f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.22f, 0.25f, 0.30f, 0.85f);
    c[ImGuiCol_BorderShadow]         = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.16f, 0.18f, 0.22f, 1.00f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.21f, 0.24f, 0.29f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.25f, 0.29f, 0.36f, 1.00f);
    c[ImGuiCol_TitleBg]              = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
    c[ImGuiCol_TitleBgCollapsed]     = ImVec4(0.08f, 0.09f, 0.11f, 0.85f);
    c[ImGuiCol_MenuBarBg]            = ImVec4(0.09f, 0.10f, 0.13f, 1.00f);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.07f, 0.08f, 0.10f, 0.80f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.26f, 0.29f, 0.36f, 1.00f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.35f, 0.40f, 0.48f, 1.00f);
    c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(0.42f, 0.49f, 0.60f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(0.36f, 0.68f, 1.00f, 1.00f);
    c[ImGuiCol_SliderGrab]           = ImVec4(0.32f, 0.62f, 0.96f, 1.00f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.46f, 0.75f, 1.00f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.18f, 0.21f, 0.26f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.25f, 0.30f, 0.38f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.20f, 0.42f, 0.70f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.20f, 0.33f, 0.50f, 0.65f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.26f, 0.42f, 0.62f, 0.75f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.24f, 0.48f, 0.76f, 0.95f);
    c[ImGuiCol_Separator]            = ImVec4(0.22f, 0.25f, 0.30f, 0.85f);
    c[ImGuiCol_SeparatorHovered]     = ImVec4(0.36f, 0.64f, 0.95f, 0.85f);
    c[ImGuiCol_SeparatorActive]      = ImVec4(0.42f, 0.72f, 1.00f, 1.00f);
    c[ImGuiCol_Tab]                  = ImVec4(0.11f, 0.12f, 0.15f, 1.00f);
    c[ImGuiCol_TabHovered]           = ImVec4(0.20f, 0.26f, 0.35f, 1.00f);
    c[ImGuiCol_TabSelected]          = ImVec4(0.17f, 0.22f, 0.30f, 1.00f);
    c[ImGuiCol_TabSelectedOverline]  = ImVec4(0.32f, 0.65f, 1.00f, 1.00f);
    c[ImGuiCol_TabDimmed]            = ImVec4(0.09f, 0.10f, 0.12f, 1.00f);
    c[ImGuiCol_TabDimmedSelected]    = ImVec4(0.14f, 0.16f, 0.20f, 1.00f);
    c[ImGuiCol_DockingPreview]       = ImVec4(0.30f, 0.62f, 0.98f, 0.45f);
    c[ImGuiCol_TableHeaderBg]        = ImVec4(0.14f, 0.16f, 0.20f, 1.00f);
    c[ImGuiCol_TableBorderStrong]    = ImVec4(0.24f, 0.27f, 0.33f, 1.00f);
    c[ImGuiCol_TableBorderLight]     = ImVec4(0.18f, 0.20f, 0.25f, 0.75f);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.00f, 1.00f, 1.00f, 0.025f);
    c[ImGuiCol_TextSelectedBg]       = ImVec4(0.26f, 0.56f, 0.92f, 0.35f);
}

std::vector<ViewerUI::FontChoice> loadAvailableFonts(ImGuiIO& io) {
    std::vector<ViewerUI::FontChoice> loadedFonts;

    fs::path faPath = "fonts/fa-solid-900.ttf";
#ifdef _WIN32
    if (!fs::exists(faPath)) {
        char exePath[MAX_PATH] = "";
        if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) > 0) {
            faPath = fs::path(exePath).parent_path() / "fonts" / "fa-solid-900.ttf";
        }
    }
#endif
    const bool hasFa = fs::exists(faPath);
    static const ImWchar iconRanges[] = { ICON_MIN_FA, ICON_MAX_16_FA, 0 };

    auto mergeIcons = [&](float iconSize, float yOffset) {
        if (!hasFa) return;
        ImFontConfig iconsConfig;
        iconsConfig.MergeMode = true;
        iconsConfig.PixelSnapH = true;
        iconsConfig.GlyphMinAdvanceX = iconSize;
        iconsConfig.GlyphOffset = ImVec2(0.0f, yOffset);
        io.Fonts->AddFontFromFileTTF(faPath.string().c_str(), iconSize, &iconsConfig, iconRanges);
    };

    ImFontConfig defaultConfig;
    defaultConfig.SizePixels = 13.0f;
    defaultConfig.PixelSnapH = true;
    ImFont* defaultFont = io.Fonts->AddFontDefault(&defaultConfig);
    mergeIcons(13.0f, 1.5f);
    loadedFonts.push_back({ "Default (ProggyClean)", defaultFont });

    auto tryAddFontFile = [&](const std::string& label, const fs::path& fontPath, float sizePx, float iconYOff) {
        for (const auto& existing : loadedFonts) {
            if (existing.name == label) return;
        }
        std::error_code ec;
        if (!fs::is_regular_file(fontPath, ec)) return;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH = true;
        ImFont* f = io.Fonts->AddFontFromFileTTF(fontPath.string().c_str(), sizePx, &cfg);
        if (f) {
            mergeIcons(std::max(12.0f, sizePx - 1.5f), iconYOff);
            loadedFonts.push_back({ label, f });
        }
    };

#ifdef _WIN32
    if (const char* env = std::getenv("LOCALAPPDATA")) {
        tryAddFontFile("Geist", fs::path(env) / "Microsoft" / "Windows" / "Fonts" / "GeistVF.ttf", 14.5f, 1.5f);
    }
    tryAddFontFile("Geist", fs::path("fonts/GeistVF.ttf"), 14.5f, 1.5f);
    tryAddFontFile("Segoe UI", fs::path("C:/Windows/Fonts/segoeui.ttf"), 15.0f, 1.5f);
    tryAddFontFile("Cascadia Code", fs::path("C:/Windows/Fonts/CascadiaCode.ttf"), 13.5f, 1.5f);
    tryAddFontFile("Consolas", fs::path("C:/Windows/Fonts/consola.ttf"), 13.5f, 1.5f);
    tryAddFontFile("Arial", fs::path("C:/Windows/Fonts/arial.ttf"), 14.0f, 1.5f);
#endif

    return loadedFonts;
}

} // namespace NiViewerTheme
