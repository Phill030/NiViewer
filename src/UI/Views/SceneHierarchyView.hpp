#pragma once
#include "UI/IViewerWindow.hpp"
#include "Core/SceneTypes.hpp"
#include <cstdint>
#include <string>
#include <unordered_set>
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

    int m_scrollTargetBlockIndex = -1;
    std::unordered_set<int> m_expandAncestorBlocks;
    float m_clipMinY = -1e9f;
    float m_clipMaxY = 1e9f;
    float m_textLineH = 13.0f;

    void renderTreeNode(const SceneNodeInfo& node, ViewerContext& ctx);
    void renderMeshList(ViewerContext& ctx);
};