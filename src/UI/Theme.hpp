#pragma once
#include "UI/ViewerUI.hpp"
#include <vector>

struct ImGuiIO;

namespace NiViewerTheme
{
    void applyDarkSlateTheme();
    std::vector<ViewerUI::FontChoice> loadAvailableFonts(ImGuiIO& io);
}
