#pragma once
#include "UI/IViewerWindow.hpp"
#include <string>

class ViewportView : public IViewerWindow
{
public:
    const char* getTitle() const override { return "3D Viewport"; }

    void render(ViewerContext& ctx, ImGuiCond layoutCond) override;

private:
    std::string m_cachedFilePath;
    std::string m_cachedFileName;
};