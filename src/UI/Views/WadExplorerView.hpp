#pragma once
#include "UI/IViewerWindow.hpp"
#include <string>
#include <unordered_set>

class WadExplorerView : public IViewerWindow
{
public:
    const char* getTitle() const override { return "WAD Archive"; }
    void render(ViewerContext& ctx, ImGuiCond layoutCond) override;
    void focusRecord(int recordIndex);

private:
    char m_filter[128] = "";
    bool m_supportedOnly = true;
    int m_selectedRecord = -1;
    int m_pendingFocusRecord = -1;
    int m_scrollTargetRecord = -1;
    std::unordered_set<std::string> m_expandDirs;

    void renderTreeNode(const struct WadTreeNode& node, ViewerContext& ctx);
};
