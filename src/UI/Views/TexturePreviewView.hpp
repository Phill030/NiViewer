#pragma once
#include "UI/IViewerWindow.hpp"
#include <cstdint>

class TexturePreviewView : public IViewerWindow
{
public:
    const char* getTitle() const override { return "Textures"; }

    void render(ViewerContext& ctx, ImGuiCond layoutCond) override;

private:
    char m_filter[128] = "";
    int m_selectedIndex = 0;
    float m_zoom = 1.0f;
    bool m_fitToView = true;
    uint64_t m_cachedSceneVersion = UINT64_MAX;
};
