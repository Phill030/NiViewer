#pragma once
#include "UI/IViewerWindow.hpp"
#include "Core/SceneTypes.hpp"
#include <cstdint>
#include <string>
#include <vector>

class SceneHierarchyView : public IViewerWindow
{
public:
    const char* getTitle() const override { return "Scene Hierarchy"; }

    void render(ViewerContext& ctx, ImGuiCond layoutCond) override;

private:
    char m_meshFilter[128] = "";
    std::vector<int> m_filteredMeshIndices;
    uint64_t m_cachedSceneVersion = UINT64_MAX;
    bool m_meshFilterDirty = true;

    void renderTreeNode(const SceneNodeInfo& node, ViewerContext& ctx);
    void renderMeshList(ViewerContext& ctx);
};