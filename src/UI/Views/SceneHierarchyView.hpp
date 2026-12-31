#pragma once
#include "UI/IViewerWindow.hpp"
#include "Core/SceneTypes.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class SceneHierarchyView : public IViewerWindow
{
public:
    const char* getTitle() const override { return "Scene Hierarchy"; }

    void render(ViewerContext& ctx, ImGuiCond layoutCond) override;
    void focusNode(int blockIndex);

private:
    char m_meshFilter[128] = "";
    uint32_t m_typeFilterMask = 0; // bitmask of node types when filtering tree
    uint32_t m_meshFilterMask = 0; // 1=Tex, 2=Miss, 4=Hid, 8=Glow
    std::vector<uint8_t> m_animTargetMask;
    std::vector<uint8_t> m_skinnedMask;
    std::vector<std::vector<int>> m_subtreeMeshesFlat;
    std::vector<uint8_t> m_subtreeMeshesBuilt;
    uint64_t m_cachedSubtreeVersion = UINT64_MAX;
    uint64_t m_cachedAnimVersion = UINT64_MAX;
    std::vector<int> m_filteredMeshIndices;
    uint64_t m_cachedSceneVersion = UINT64_MAX;
    bool m_meshFilterDirty = true;

    int m_pendingFocusBlock = -1;
    int m_scrollTargetBlockIndex = -1;
    int m_scrollFramesLeft = 0;
    std::unordered_set<int> m_expandAncestorBlocks;
    float m_clipMinY = -1e9f;
    float m_clipMaxY = 1e9f;
    float m_textLineH = 13.0f;
    float m_treeSplitRatio = 0.52f;

    void renderTreeNode(const SceneNodeInfo& node, ViewerContext& ctx);
    void renderMeshList(ViewerContext& ctx);
};