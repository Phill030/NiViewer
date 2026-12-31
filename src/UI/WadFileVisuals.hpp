#pragma once
#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <utility>

namespace WadFileVisuals
{
inline std::pair<const char*, ImVec4> getIconAndColor(const std::string& path) {
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext == ".nif") return { ICON_FA_CUBE, ImVec4(0.55f, 0.85f, 1.0f, 1.0f) };
    if (ext == ".kf" || ext == ".kfm") return { ICON_FA_FILM, ImVec4(1.0f, 0.80f, 0.38f, 1.0f) };
    if (ext == ".dds" || ext == ".tga" || ext == ".png" || ext == ".bmp") return { ICON_FA_IMAGE, ImVec4(0.52f, 0.90f, 0.62f, 1.0f) };
    if (ext == ".xml") return { ICON_FA_FILE_CODE, ImVec4(0.80f, 0.65f, 1.0f, 1.0f) };
    if (ext == ".dll") return { ICON_FA_PUZZLE_PIECE, ImVec4(0.95f, 0.62f, 0.42f, 1.0f) };
    if (ext == ".exe") return { ICON_FA_TERMINAL, ImVec4(1.0f, 0.48f, 0.45f, 1.0f) };
    if (ext == ".bcd") return { ICON_FA_SHIELD_HALVED, ImVec4(0.45f, 0.82f, 0.85f, 1.0f) };
    if (ext == ".nav") return { ICON_FA_ROUTE, ImVec4(0.72f, 0.92f, 0.48f, 1.0f) };
    return { ICON_FA_FILE, ImVec4(0.62f, 0.65f, 0.72f, 0.85f) };
}
} // namespace WadFileVisuals
