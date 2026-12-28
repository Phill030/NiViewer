#pragma once
#include "UI/IViewerWindow.hpp"
#include <cstdint>
#include <vector>

class AnimationTimelineView : public IViewerWindow
{
public:
    const char* getTitle() const override { return "Animation"; }

    void render(ViewerContext& ctx, ImGuiCond layoutCond) override;

private:
    bool m_playing = false;
    bool m_loop = true;
    float m_currentTime = 0.0f;
    int m_speedIndex = 4; // 1.0x
    uint64_t m_lastSceneVersion = UINT64_MAX;
    bool m_scrubbing = false;

    // Flat O(1) multi-selection & track visibility filter (zero hash lookups per frame)
    std::vector<uint8_t> m_selectedMask;
    std::vector<uint8_t> m_filterMask;
    std::vector<int> m_displayedIndices;
    size_t m_selectedCount = 0;
    bool m_hasFilter = false;
    bool m_displayDirty = true;
    float m_cachedTracksHeight = 0.0f;
    int m_lastClickedTrack = -1;

    static constexpr float kSpeedSteps[] = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
    static constexpr int kNumSpeedSteps = static_cast<int>(sizeof(kSpeedSteps) / sizeof(kSpeedSteps[0]));

    float getSpeed() const { return kSpeedSteps[m_speedIndex]; }
};
