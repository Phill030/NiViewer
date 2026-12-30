#pragma once
#include "UI/IViewerWindow.hpp"
#include "Core/SceneTypes.hpp"
#include <cstdint>
#include <string>
#include <vector>

class BlockListView : public IViewerWindow
{
public:
    const char* getTitle() const override { return "Block List"; }

    void render(ViewerContext& ctx, ImGuiCond layoutCond) override;
    void focusBlock(int blockIndex);

private:
    struct TypeFilterEntry
    {
        std::string typeName;
        size_t count = 0;
        bool isImplemented = false;
    };

    char m_blockFilter[128] = "";
    std::string m_selectedTypeFilter = "ALL";
    bool m_unimplementedOnly = false;
    int m_selectedBlockIndex = -1;
    bool m_scrollToSelected = false;
    std::vector<int> m_filteredIndices;
    std::vector<TypeFilterEntry> m_availableTypes;
    uint64_t m_cachedSceneVersion = UINT64_MAX;
    uint64_t m_cachedTypesVersion = UINT64_MAX;
    bool m_filterDirty = true;

    void rebuildAvailableTypes(const SceneData& sceneData);
    void renderFilterBar(const SceneData& sceneData);
    void rebuildFilteredIndices(const SceneData& sceneData);
    void renderTable(ViewerContext& ctx);
    void renderInspector(const SceneData& sceneData);
};
