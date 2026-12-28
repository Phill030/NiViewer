#include "AnimationTimelineView.hpp"
#include "UI/ViewerContext.hpp"
#include <IconsFontAwesome6.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
ImU32 getTrackColor(AnimTrackKind kind) {
    switch (kind) {
        case AnimTrackKind::TextKeys:         return IM_COL32(250, 204, 80, 255);  // Amber
        case AnimTrackKind::Transform:        return IM_COL32(95, 190, 255, 255);  // Sky blue
        case AnimTrackKind::TextureTransform: return IM_COL32(105, 225, 145, 255); // Green
        case AnimTrackKind::FloatExtraData:   return IM_COL32(195, 150, 255, 255); // Violet
        case AnimTrackKind::MorphWeights:     return IM_COL32(255, 140, 120, 255); // Coral
        case AnimTrackKind::MaterialColor:    return IM_COL32(255, 120, 195, 255); // Pink
        case AnimTrackKind::Flipbook:         return IM_COL32(85, 225, 225, 255);  // Cyan
        case AnimTrackKind::Visibility:       return IM_COL32(255, 190, 95, 255);  // Orange
        case AnimTrackKind::LightDimmer:      return IM_COL32(255, 235, 130, 255); // Warm yellow
        case AnimTrackKind::Path:             return IM_COL32(120, 210, 255, 255); // Light cyan
        case AnimTrackKind::MaterialAlpha:    return IM_COL32(180, 200, 255, 255); // Periwinkle
        default:                              return IM_COL32(180, 185, 195, 255);
    }
}

const char* getTrackIcon(AnimTrackKind kind) {
    switch (kind) {
        case AnimTrackKind::TextKeys:         return ICON_FA_TAG;
        case AnimTrackKind::Transform:        return ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT;
        case AnimTrackKind::TextureTransform: return ICON_FA_IMAGE;
        case AnimTrackKind::FloatExtraData:   return ICON_FA_SLIDERS;
        case AnimTrackKind::MorphWeights:     return ICON_FA_WAVE_SQUARE;
        case AnimTrackKind::MaterialColor:    return ICON_FA_PALETTE;
        case AnimTrackKind::Flipbook:         return ICON_FA_FILM;
        case AnimTrackKind::Visibility:       return ICON_FA_EYE;
        case AnimTrackKind::LightDimmer:      return ICON_FA_LIGHTBULB;
        case AnimTrackKind::Path:             return ICON_FA_ROUTE;
        case AnimTrackKind::MaterialAlpha:    return ICON_FA_DROPLET;
        default:                              return ICON_FA_CIRCLE_DOT;
    }
}

const char* getCycleModeLabel(uint16_t flags) {
    uint16_t cycle = (flags >> 1) & 0x3u;
    switch (cycle) {
        case 0:  return "LOOP";
        case 1:  return "REV";
        case 2:  return "CLAMP";
        default: return "LOOP";
    }
}

bool isCurveTrack(const SceneAnimationTrack& tr) {
    return (tr.kind == AnimTrackKind::TextureTransform ||
            tr.kind == AnimTrackKind::MaterialColor ||
            tr.kind == AnimTrackKind::MaterialAlpha ||
            tr.kind == AnimTrackKind::Flipbook ||
            tr.kind == AnimTrackKind::Visibility ||
            tr.kind == AnimTrackKind::LightDimmer ||
            tr.kind == AnimTrackKind::FloatExtraData ||
            tr.kind == AnimTrackKind::MorphWeights ||
            tr.kind == AnimTrackKind::Path) &&
           tr.keys.size() >= 2;
}

float sampleTrackValue(const SceneAnimationTrack& tr, float t, bool& outInRange) {
    outInRange = false;
    const auto& keys = tr.keys;
    if (keys.empty()) return 0.0f;

    float kStart = keys.front().time;
    float kEnd = keys.back().time;
    float kDur = kEnd - kStart;

    if (kDur <= 1e-5f) {
        outInRange = (t >= tr.startTime && t <= tr.stopTime);
        return keys.front().value;
    }

    uint16_t cycle = (tr.flags >> 1) & 0x3u;
    float localT = t;
    if (t < kStart) {
        if (cycle == 2) {
            localT = kStart;
        }
        else {
            return keys.front().value;
        }
    }
    else if (t > kEnd) {
        if (cycle == 0) {
            localT = kStart + std::fmod(t - kStart, kDur);
        }
        else if (cycle == 1) {
            float m = std::fmod(t - kStart, kDur * 2.0f);
            localT = (m <= kDur) ? (kStart + m) : (kEnd - (m - kDur));
        }
        else {
            localT = kEnd;
        }
    }

    outInRange = true;
    if (localT <= kStart) return keys.front().value;
    if (localT >= kEnd) return keys.back().value;

    auto it = std::upper_bound(keys.begin(), keys.end(), localT,
                               [](float val, const AnimKeyPoint& kp) { return val < kp.time; });
    size_t idx = (it == keys.begin()) ? 0 : static_cast<size_t>((it - keys.begin()) - 1);
    if (idx + 1 >= keys.size()) return keys.back().value;

    const auto& a = keys[idx];
    const auto& b = keys[idx + 1];
    float seg = b.time - a.time;
    float u = (seg > 1e-6f) ? ((localT - a.time) / seg) : 0.0f;
    return a.value + (b.value - a.value) * u;
}
} // namespace

void AnimationTimelineView::render(ViewerContext& ctx, ImGuiCond layoutCond) {
    (void)layoutCond;
    ImGuiIO& io = ImGui::GetIO();

    if (!ImGui::Begin(getTitle(), openPtr())) {
        ImGui::End();
        return;
    }

    const float rulerH = 20.0f;
    const float rowH = 24.0f;
    const float curveRowH = 42.0f;

    SceneAnimationData& anim = ctx.sceneData.animations;
    const size_t numTracks = anim.tracks.size();

    if (m_lastSceneVersion != ctx.sceneData.version || m_selectedMask.size() != numTracks) {
        m_lastSceneVersion = ctx.sceneData.version;
        m_currentTime = anim.startTime;
        anim.currentTime = anim.startTime;
        anim.playing = false;
        anim.scrubbing = false;
        anim.hasPlayed = false;
        m_playing = false;
        m_selectedMask.assign(numTracks, 0);
        m_filterMask.assign(numTracks, 0);
        m_selectedCount = 0;
        m_hasFilter = false;
        m_displayDirty = true;
        m_lastClickedTrack = -1;
    }

    if (m_displayDirty) {
        m_displayedIndices.clear();
        m_displayedIndices.reserve(numTracks);
        float tracksH = 0.0f;
        for (size_t i = 0; i < numTracks; ++i) {
            if (!m_hasFilter || m_filterMask[i] != 0) {
                m_displayedIndices.push_back(static_cast<int>(i));
                tracksH += isCurveTrack(anim.tracks[i]) ? curveRowH : rowH;
            }
        }
        m_cachedTracksHeight = tracksH;
        m_displayDirty = false;
    }

    const float startT = anim.startTime;
    const float stopT = (anim.stopTime > anim.startTime) ? anim.stopTime : (startT + 1.0f);
    const float duration = std::max(stopT - startT, 0.001f);

    m_currentTime = anim.currentTime;
    m_playing = anim.playing;
    m_loop = anim.loop;
    anim.playbackSpeed = getSpeed();

    // --- Top-center transport controls bar ---
    {
        float speed = getSpeed();
        char timeBuf[64];
        snprintf(timeBuf, sizeof(timeBuf), "%.2fs / %.2fs", m_currentTime, stopT);
        char speedBuf[32];
        snprintf(speedBuf, sizeof(speedBuf), "%.2fx", speed);

        const float btnW = 28.0f;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float totalBarW =
            (btnW * 5.0f) + (spacing * 6.0f) +
            ImGui::CalcTextSize(timeBuf).x +
            ImGui::CalcTextSize(speedBuf).x + 28.0f;

        float availW = ImGui::GetContentRegionAvail().x;
        float offsetX = std::max(0.0f, (availW - totalBarW) * 0.5f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offsetX);

        if (ImGui::Button(ICON_FA_BACKWARD_FAST "##animReset", ImVec2(btnW, 0))) {
            m_currentTime = startT;
            anim.currentTime = startT;
            m_playing = false;
            anim.playing = false;
            anim.hasPlayed = false;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reset to Start");

        ImGui::SameLine();
        if (ImGui::Button(ICON_FA_BACKWARD "##animSlowDown", ImVec2(btnW, 0))) {
            m_speedIndex = std::max(0, m_speedIndex - 1);
            anim.playbackSpeed = getSpeed();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Slow Down (%.2fx)", speed);

        ImGui::SameLine();
        if (ImGui::Button(m_playing ? (ICON_FA_PAUSE "##animPlayPause") : (ICON_FA_PLAY "##animPlayPause"), ImVec2(btnW + 6.0f, 0))) {
            if (!m_playing && m_currentTime >= stopT) {
                m_currentTime = startT;
                anim.currentTime = startT;
            }
            m_playing = !m_playing;
            anim.playing = m_playing;
            if (m_playing) {
                anim.hasPlayed = true;
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(m_playing ? "Pause" : "Play");

        ImGui::SameLine();
        if (ImGui::Button(ICON_FA_FORWARD "##animSpeedUp", ImVec2(btnW, 0))) {
            m_speedIndex = std::min(kNumSpeedSteps - 1, m_speedIndex + 1);
            anim.playbackSpeed = getSpeed();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Speed Up (%.2fx)", speed);

        ImGui::SameLine();
        bool wasLoop = m_loop;
        if (wasLoop) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.48f, 0.78f, 1.0f));
        }
        if (ImGui::Button(ICON_FA_REPEAT "##animLoop", ImVec2(btnW, 0))) {
            m_loop = !m_loop;
            anim.loop = m_loop;
        }
        if (wasLoop) {
            ImGui::PopStyleColor();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(m_loop ? "Loop: ON" : "Loop: OFF");

        ImGui::SameLine(0.0f, 14.0f);
        ImGui::Text("%s", timeBuf);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextDisabled("[%s]", speedBuf);

        if (m_hasFilter) {
            char filtLbl[64];
            snprintf(filtLbl, sizeof(filtLbl), "Show All (%zu/%zu)", m_displayedIndices.size(), numTracks);
            float bw = ImGui::CalcTextSize(filtLbl).x + 16.0f;
            float rightX = ImGui::GetWindowContentRegionMax().x - bw;
            if (rightX > ImGui::GetCursorPosX() + 12.0f) {
                ImGui::SameLine();
                ImGui::SetCursorPosX(rightX);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.42f, 0.30f, 1.0f));
                if (ImGui::SmallButton(filtLbl)) {
                    m_hasFilter = false;
                    m_displayDirty = true;
                }
                ImGui::PopStyleColor();
            }
        }
    }

    ImGui::Separator();

    if (anim.empty()) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        const char* msg = "No embedded animation tracks found in this .nif file.";
        ImVec2 textSz = ImGui::CalcTextSize(msg);
        ImGui::SetCursorPos(ImVec2(
            ImGui::GetCursorPosX() + std::max(0.0f, (avail.x - textSz.x) * 0.5f),
            ImGui::GetCursorPosY() + std::max(0.0f, (avail.y - textSz.y) * 0.4f)));
        ImGui::TextDisabled("%s", msg);
        ImGui::End();
        return;
    }

    // --- Scrollable Graph Area ---
    const float labelColW = 280.0f;

    ImGui::BeginChild("##AnimTimelineScroll", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 origin = ImGui::GetCursorScreenPos();
        float fullW = std::max(ImGui::GetContentRegionAvail().x, labelColW + 240.0f);
        float graphX = origin.x + labelColW;
        float graphW = std::max(100.0f, fullW - labelColW - 4.0f);
        const float invDuration = 1.0f / duration;

        auto timeToX = [&](float t) -> float {
            float u = (t - startT) * invDuration;
            return graphX + std::clamp(u, 0.0f, 1.0f) * graphW;
        };
        auto xToTime = [&](float x) -> float {
            float u = std::clamp((x - graphX) / graphW, 0.0f, 1.0f);
            return startT + u * duration;
        };

        float totalH = std::max(rulerH + m_cachedTracksHeight, ImGui::GetContentRegionAvail().y);

        // Background
        dl->AddRectFilled(origin, ImVec2(origin.x + fullW, origin.y + totalH), IM_COL32(20, 22, 27, 255));
        dl->AddRectFilled(origin, ImVec2(graphX, origin.y + totalH), IM_COL32(27, 30, 36, 255));

        // Ruler background
        dl->AddRectFilled(origin, ImVec2(origin.x + fullW, origin.y + rulerH), IM_COL32(36, 40, 48, 255));
        dl->AddLine(ImVec2(origin.x, origin.y + rulerH), ImVec2(origin.x + fullW, origin.y + rulerH), IM_COL32(70, 76, 88, 255));
        char hdrLbl[64];
        if (m_hasFilter) {
            snprintf(hdrLbl, sizeof(hdrLbl), "Track (%zu/%zu)", m_displayedIndices.size(), numTracks);
        }
        else {
            snprintf(hdrLbl, sizeof(hdrLbl), "Track (%zu)", numTracks);
        }
        dl->AddText(ImVec2(origin.x + 8.0f, origin.y + 3.0f), IM_COL32(190, 198, 210, 255), hdrLbl);

        // Compute nice time tick interval
        int targetTicks = std::max(4, static_cast<int>(graphW / 90.0f));
        float rawStep = duration / static_cast<float>(targetTicks);
        float pow10 = std::pow(10.0f, std::floor(std::log10(std::max(rawStep, 1e-4f))));
        float normStep = rawStep / pow10;
        float tickStep = (normStep < 1.5f) ? (1.0f * pow10) : (normStep < 3.5f ? (2.0f * pow10) : (normStep < 7.5f ? (5.0f * pow10) : (10.0f * pow10)));
        if (tickStep <= 1e-4f) tickStep = 0.5f;

        float firstTick = std::ceil(startT / tickStep) * tickStep;
        for (float t = firstTick; t <= stopT + tickStep * 0.001f; t += tickStep) {
            float x = timeToX(t);
            dl->AddLine(ImVec2(x, origin.y + rulerH * 0.55f), ImVec2(x, origin.y + rulerH), IM_COL32(130, 140, 155, 255));
            dl->AddLine(ImVec2(x, origin.y + rulerH), ImVec2(x, origin.y + totalH), IM_COL32(45, 50, 60, 140));
            char tickLbl[24];
            snprintf(tickLbl, sizeof(tickLbl), "%.2fs", t);
            dl->AddText(ImVec2(x + 3.0f, origin.y + 2.0f), IM_COL32(170, 178, 192, 255), tickLbl);
        }

        // Tracks
        float curY = origin.y + rulerH;
        const ImVec2 mouse = ImGui::GetMousePos();
        const bool winHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        const float scrollClipTop = ImGui::GetWindowPos().y - 16.0f;
        const float scrollClipBot = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y + 16.0f;
        std::string hoverTip;
        bool openTrackCtx = false;

        auto clearSelection = [&]() {
            std::fill(m_selectedMask.begin(), m_selectedMask.end(), uint8_t(0));
            m_selectedCount = 0;
        };
        auto setTrackSelected = [&](int idx, bool sel) {
            if (idx < 0 || static_cast<size_t>(idx) >= m_selectedMask.size()) return;
            uint8_t want = sel ? 1 : 0;
            if (m_selectedMask[idx] != want) {
                m_selectedMask[idx] = want;
                if (sel) ++m_selectedCount;
                else if (m_selectedCount > 0) --m_selectedCount;
            }
        };

        const int* dispPtr = m_displayedIndices.data();
        const size_t dispCount = m_displayedIndices.size();
        const float fontSize = ImGui::GetFontSize();

        for (size_t row = 0; row < dispCount; ++row) {
            int trackIdx = dispPtr[row];
            const auto& tr = anim.tracks[trackIdx];
            bool hasCurve = isCurveTrack(tr);
            float h = hasCurve ? curveRowH : rowH;
            if (curY + h < scrollClipTop || curY > scrollClipBot) {
                curY += h;
                continue;
            }

            ImU32 col = getTrackColor(tr.kind);
            bool isSelected = (m_selectedMask[trackIdx] != 0);
            const bool mouseInRow = winHovered && mouse.y >= curY && mouse.y <= curY + h;

            // Row background (alternating + selection highlight)
            if (isSelected) {
                dl->AddRectFilled(ImVec2(origin.x, curY), ImVec2(origin.x + fullW, curY + h), IM_COL32(68, 118, 185, 58));
                dl->AddRectFilled(ImVec2(origin.x, curY), ImVec2(origin.x + 3.0f, curY + h), col);
            }
            else if (row % 2 == 1) {
                dl->AddRectFilled(ImVec2(origin.x, curY), ImVec2(origin.x + fullW, curY + h), IM_COL32(255, 255, 255, 6));
            }
            dl->AddLine(ImVec2(origin.x, curY + h), ImVec2(origin.x + fullW, curY + h), IM_COL32(42, 46, 54, 255));

            // Invisible button over label column for click / Ctrl+click / Shift+click / right-click
            ImGui::SetCursorScreenPos(ImVec2(origin.x, curY));
            ImGui::PushID(trackIdx);
            ImGui::InvisibleButton("##track_row_sel", ImVec2(labelColW, h));
            bool lblHovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                if (io.KeyShift && m_lastClickedTrack >= 0) {
                    int anchorRow = -1;
                    for (size_t r = 0; r < dispCount; ++r) {
                        if (dispPtr[r] == m_lastClickedTrack) {
                            anchorRow = static_cast<int>(r);
                            break;
                        }
                    }
                    if (!io.KeyCtrl) clearSelection();
                    if (anchorRow >= 0) {
                        int lo = std::min(anchorRow, static_cast<int>(row));
                        int hi = std::max(anchorRow, static_cast<int>(row));
                        for (int r = lo; r <= hi; ++r) {
                            setTrackSelected(dispPtr[r], true);
                        }
                    }
                    else {
                        setTrackSelected(trackIdx, true);
                    }
                }
                else if (io.KeyCtrl) {
                    setTrackSelected(trackIdx, !isSelected);
                    m_lastClickedTrack = trackIdx;
                }
                else {
                    clearSelection();
                    setTrackSelected(trackIdx, true);
                    m_lastClickedTrack = trackIdx;
                }
                isSelected = (m_selectedMask[trackIdx] != 0);
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                if (!isSelected) {
                    clearSelection();
                    setTrackSelected(trackIdx, true);
                    m_lastClickedTrack = trackIdx;
                    isSelected = true;
                }
                openTrackCtx = true;
            }
            ImGui::PopID();

            if (lblHovered && !isSelected) {
                dl->AddRectFilled(ImVec2(origin.x, curY), ImVec2(graphX, curY + h), IM_COL32(255, 255, 255, 12));
            }

            // Track label + compact metadata tag
            char metaBuf[48];
            if (tr.kind == AnimTrackKind::TextKeys) {
                snprintf(metaBuf, sizeof(metaBuf), "%zu key%s", tr.keys.size(), tr.keys.size() == 1 ? "" : "s");
            }
            else if (tr.kind == AnimTrackKind::FloatExtraData) {
                snprintf(metaBuf, sizeof(metaBuf), "%.2fs", std::max(0.0f, tr.stopTime - tr.startTime));
            }
            else {
                snprintf(metaBuf, sizeof(metaBuf), "%zuk %s", tr.keys.size(), getCycleModeLabel(tr.flags));
            }
            ImVec2 metaSz = ImGui::CalcTextSize(metaBuf);
            float metaX = graphX - metaSz.x - 8.0f;
            float textY = curY + (h - fontSize) * 0.5f;

            dl->PushClipRect(ImVec2(origin.x + 4.0f, curY), ImVec2(metaX - 6.0f, curY + h), true);
            char lbl[256];
            snprintf(lbl, sizeof(lbl), "%s  %s", getTrackIcon(tr.kind), tr.name.c_str());
            dl->AddText(ImVec2(origin.x + 9.0f, textY), isSelected ? IM_COL32(245, 250, 255, 255) : col, lbl);
            dl->PopClipRect();

            dl->AddText(ImVec2(metaX, textY), IM_COL32(140, 150, 165, 220), metaBuf);

            // Active span bar (controllers)
            if (tr.kind != AnimTrackKind::TextKeys && tr.stopTime > tr.startTime) {
                float x0 = timeToX(tr.startTime);
                float x1 = timeToX(tr.stopTime);
                if (x1 - x0 < 2.0f) x1 = x0 + 2.0f;
                ImU32 fillCol = (col & 0x00FFFFFF) | (0x2Cu << 24);
                ImU32 borderCol = (col & 0x00FFFFFF) | (0x98u << 24);
                float barTop = curY + 3.0f;
                float barBot = curY + h - 3.0f;
                dl->AddRectFilled(ImVec2(x0, barTop), ImVec2(x1, barBot), fillCol, 2.0f);
                dl->AddRect(ImVec2(x0, barTop), ImVec2(x1, barBot), borderCol, 2.0f);
            }

            // Keyframe curve for float / color / flipbook tracks (pixel-decimated LOD for dense baked tracks)
            if (hasCurve) {
                const float vMin = tr.minVal;
                const float vMax = tr.maxVal;
                const float vRange = std::max(vMax - vMin, 1e-4f);
                const float padTop = 7.0f;
                const float padBot = 7.0f;
                const float plotH = h - padTop - padBot;
                const float fillFloorY = curY + h - padBot;
                auto valToY = [&](float v) -> float {
                    float u = (v - vMin) / vRange;
                    return fillFloorY - u * plotH;
                };

                float baseVal = (vMin <= 0.0f && vMax >= 0.0f) ? 0.0f : (vMin + vMax) * 0.5f;
                float baseY = valToY(baseVal);
                dl->AddLine(ImVec2(timeToX(tr.startTime), baseY), ImVec2(timeToX(tr.stopTime), baseY),
                            IM_COL32(255, 255, 255, 35), 1.0f);

                const size_t nKeys = tr.keys.size();
                const AnimKeyPoint* kPtr = tr.keys.data();
                ImU32 areaCol = (col & 0x00FFFFFF) | (0x36u << 24);

                // Subtle dimmed cycle ghost repeats (capped total segment budget so 500-key baked tracks stay O(1))
                float kStart = kPtr[0].time;
                float kEnd = kPtr[nKeys - 1].time;
                float kDur = kEnd - kStart;
                uint16_t cycle = (tr.flags >> 1) & 0x3u;
                if (cycle == 0 && kDur > 0.01f && kEnd < stopT - 0.01f) {
                    ImU32 ghostCol = (col & 0x00FFFFFF) | (0x48u << 24);
                    int numReps = std::min(24, static_cast<int>(std::ceil((stopT - kEnd) / kDur)));
                    size_t maxSegsPerRep = std::max<size_t>(2, 96 / std::max(1, numReps));
                    size_t ghostStride = (nKeys > maxSegsPerRep) ? ((nKeys - 1 + maxSegsPerRep - 1) / maxSegsPerRep) : 1;

                    for (int rep = 1; rep <= numReps; ++rep) {
                        float repOffset = rep * kDur;
                        if (kStart + repOffset >= stopT) break;
                        size_t prevK = 0;
                        for (size_t k = ghostStride; k < nKeys; k += ghostStride) {
                            float t0 = kPtr[prevK].time + repOffset;
                            float t1 = kPtr[k].time + repOffset;
                            if (t0 > stopT) break;
                            ImVec2 p0(timeToX(t0), valToY(kPtr[prevK].value));
                            ImVec2 p1(timeToX(std::min(t1, stopT)), valToY(kPtr[k].value));
                            dl->AddLine(p0, p1, ghostCol, 1.0f);
                            prevK = k;
                        }
                        if (prevK < nKeys - 1) {
                            float t0 = kPtr[prevK].time + repOffset;
                            float t1 = kPtr[nKeys - 1].time + repOffset;
                            if (t0 <= stopT) {
                                ImVec2 p0(timeToX(t0), valToY(kPtr[prevK].value));
                                ImVec2 p1(timeToX(std::min(t1, stopT)), valToY(kPtr[nKeys - 1].value));
                                dl->AddLine(p0, p1, ghostCol, 1.0f);
                            }
                        }
                    }
                }

                // Single pass pixel-decimated area fill + primary curve stroke
                float prevX = timeToX(kPtr[0].time);
                float prevY = valToY(kPtr[0].value);
                for (size_t k = 1; k < nKeys; ++k) {
                    float curX = timeToX(kPtr[k].time);
                    if (k + 1 < nKeys && (curX - prevX) < 2.0f) {
                        continue;
                    }
                    float curValY = valToY(kPtr[k].value);
                    dl->AddQuadFilled(ImVec2(prevX, prevY), ImVec2(curX, curValY),
                                      ImVec2(curX, fillFloorY), ImVec2(prevX, fillFloorY), areaCol);
                    dl->AddLine(ImVec2(prevX, prevY), ImVec2(curX, curValY), col, 2.0f);
                    prevX = curX;
                    prevY = curValY;
                }

                // Inline min / max range labels inside left edge of graph
                char maxLbl[24], minLbl[24];
                snprintf(maxLbl, sizeof(maxLbl), "%.2f", vMax);
                snprintf(minLbl, sizeof(minLbl), "%.2f", vMin);
                dl->AddText(ImVec2(graphX + 4.0f, curY + 2.0f), IM_COL32(200, 212, 224, 150), maxLbl);
                dl->AddText(ImVec2(graphX + 4.0f, curY + h - fontSize - 1.0f), IM_COL32(200, 212, 224, 150), minLbl);

                // Keyframe dots (pixel-spaced >= 6px so dense baked curves stay crisp & fast)
                float lastDotX = -1e9f;
                for (size_t k = 0; k < nKeys; ++k) {
                    float kx = timeToX(kPtr[k].time);
                    if (k > 0 && k + 1 < nKeys && (kx - lastDotX) < 6.0f) {
                        continue;
                    }
                    float ky = valToY(kPtr[k].value);
                    dl->AddCircleFilled(ImVec2(kx, ky), 3.8f, IM_COL32(15, 17, 22, 255), 6);
                    dl->AddCircleFilled(ImVec2(kx, ky), 2.6f, col, 6);
                    lastDotX = kx;
                }

                // O(log N) hover hit-test on curve keys
                if (mouseInRow && mouse.x >= graphX - 6.0f && mouse.x <= graphX + graphW + 6.0f) {
                    float mouseT = xToTime(mouse.x);
                    auto it = std::lower_bound(tr.keys.begin(), tr.keys.end(), mouseT,
                                               [](const AnimKeyPoint& kp, float t) { return kp.time < t; });
                    size_t candIdx = (it == tr.keys.end()) ? (nKeys - 1) : static_cast<size_t>(it - tr.keys.begin());
                    if (candIdx > 0 && it != tr.keys.end()) {
                        if (std::abs(kPtr[candIdx - 1].time - mouseT) < std::abs(kPtr[candIdx].time - mouseT)) {
                            --candIdx;
                        }
                    }
                    ImVec2 pt(timeToX(kPtr[candIdx].time), valToY(kPtr[candIdx].value));
                    if (std::abs(mouse.x - pt.x) < 6.0f && std::abs(mouse.y - pt.y) < 6.0f) {
                        char tip[256];
                        snprintf(tip, sizeof(tip), "%s\nt = %.3fs  value = %.4f\nRange: %.2f .. %.2f  (%s)\nBlock #%d",
                                 tr.name.c_str(), kPtr[candIdx].time, kPtr[candIdx].value,
                                 vMin, vMax, getCycleModeLabel(tr.flags), tr.blockIndex);
                        hoverTip = tip;
                    }
                }

                // Live playhead value indicator on the curve
                bool inRange = false;
                float curVal = sampleTrackValue(tr, m_currentTime, inRange);
                if (inRange) {
                    float px = timeToX(m_currentTime);
                    float py = valToY(curVal);
                    dl->AddCircleFilled(ImVec2(px, py), 4.6f, IM_COL32(255, 255, 255, 255), 6);
                    dl->AddCircleFilled(ImVec2(px, py), 2.9f, col, 6);
                    char curLbl[24];
                    snprintf(curLbl, sizeof(curLbl), "%.2f", curVal);
                    ImVec2 csz = ImGui::CalcTextSize(curLbl);
                    float lx = (px + 8.0f + csz.x < graphX + graphW) ? (px + 8.0f) : (px - csz.x - 8.0f);
                    float ly = std::clamp(py - csz.y * 0.5f, curY + 2.0f, curY + h - csz.y - 2.0f);
                    dl->AddRectFilled(ImVec2(lx - 2.0f, ly - 1.0f), ImVec2(lx + csz.x + 2.0f, ly + csz.y + 1.0f), IM_COL32(18, 20, 26, 220), 2.0f);
                    dl->AddText(ImVec2(lx, ly), IM_COL32(240, 248, 255, 255), curLbl);
                }
            }
            else if (!tr.keys.empty()) {
                // Text keys or transform keyframes as diamond / flag markers (pixel-spaced LOD)
                float midY = curY + h * 0.5f;
                const size_t nKeys = tr.keys.size();
                const AnimKeyPoint* kPtr = tr.keys.data();
                float lastMarkerX = -1e9f;
                const float minSpacing = (tr.kind == AnimTrackKind::TextKeys) ? 2.0f : 4.5f;

                for (size_t k = 0; k < nKeys; ++k) {
                    float kx = timeToX(kPtr[k].time);
                    if (k > 0 && k + 1 < nKeys && (kx - lastMarkerX) < minSpacing) {
                        continue;
                    }
                    lastMarkerX = kx;
                    const float r = 3.8f;
                    if (tr.kind == AnimTrackKind::TextKeys) {
                        dl->AddLine(ImVec2(kx, curY + 1.0f), ImVec2(kx, curY + h - 1.0f), col, 1.5f);
                        ImVec2 tri[3] = { ImVec2(kx, curY + 3.0f), ImVec2(kx + 7.0f, curY + 7.5f), ImVec2(kx, curY + 12.0f) };
                        dl->AddTriangleFilled(tri[0], tri[1], tri[2], col);
                        if (!kPtr[k].label.empty()) {
                            dl->AddText(ImVec2(kx + 9.0f, curY + (h - fontSize) * 0.5f), IM_COL32(250, 224, 150, 255), kPtr[k].label.c_str());
                        }
                    }
                    else {
                        ImVec2 pts[4] = {
                            ImVec2(kx, midY - r),
                            ImVec2(kx + r, midY),
                            ImVec2(kx, midY + r),
                            ImVec2(kx - r, midY)
                        };
                        dl->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], col);
                    }
                }

                // O(log N) hover hit-test for markers
                if (mouseInRow && mouse.x >= graphX - 6.0f && mouse.x <= graphX + graphW + 6.0f) {
                    float mouseT = xToTime(mouse.x);
                    auto it = std::lower_bound(tr.keys.begin(), tr.keys.end(), mouseT,
                                               [](const AnimKeyPoint& kp, float t) { return kp.time < t; });
                    size_t candIdx = (it == tr.keys.end()) ? (nKeys - 1) : static_cast<size_t>(it - tr.keys.begin());
                    if (candIdx > 0 && it != tr.keys.end()) {
                        if (std::abs(kPtr[candIdx - 1].time - mouseT) < std::abs(kPtr[candIdx].time - mouseT)) {
                            --candIdx;
                        }
                    }
                    float kx = timeToX(kPtr[candIdx].time);
                    if (std::abs(mouse.x - kx) < 6.0f) {
                        const auto& hk = kPtr[candIdx];
                        char tip[256];
                        if (hk.hasValue) {
                            snprintf(tip, sizeof(tip), "%s\n%s @ %.3fs\nvalue = %.3f",
                                     tr.name.c_str(), hk.label.c_str(), hk.time, hk.value);
                        }
                        else {
                            snprintf(tip, sizeof(tip), "%s\n%s @ %.3fs",
                                     tr.name.c_str(), hk.label.empty() ? "Key" : hk.label.c_str(), hk.time);
                        }
                        hoverTip = tip;
                    }
                }
            }
            else if (mouseInRow && mouse.x >= graphX && mouse.x <= graphX + graphW) {
                char tip[256];
                snprintf(tip, sizeof(tip), "%s\nRange: %.2fs - %.2fs  (%s)\nFreq: %.2f  Phase: %.2f\nBlock #%d",
                         tr.name.c_str(), tr.startTime, tr.stopTime, getCycleModeLabel(tr.flags),
                         tr.frequency, tr.phase, tr.blockIndex);
                hoverTip = tip;
            }

            if (lblHovered && hoverTip.empty()) {
                char tip[256];
                snprintf(tip, sizeof(tip), "%s\nRange: %.2fs - %.2fs (%.2fs)\nKeys: %zu  Cycle: %s  Freq: %.2f\nBlock #%d\n(Click / Ctrl+Click / Shift+Click, Right-click for menu)",
                         tr.name.c_str(), tr.startTime, tr.stopTime, std::max(0.0f, tr.stopTime - tr.startTime),
                         tr.keys.size(), getCycleModeLabel(tr.flags), tr.frequency, tr.blockIndex);
                hoverTip = tip;
            }

            curY += h;
        }

        if (openTrackCtx) {
            ImGui::OpenPopup("AnimTrackCtx");
        }
        if (ImGui::BeginPopup("AnimTrackCtx")) {
            char onlyLbl[64];
            snprintf(onlyLbl, sizeof(onlyLbl), "Show Only Selected (%zu)", m_selectedCount);
            if (ImGui::MenuItem(onlyLbl, nullptr, false, m_selectedCount > 0)) {
                m_filterMask = m_selectedMask;
                m_hasFilter = true;
                m_displayDirty = true;
            }
            if (ImGui::MenuItem("Show All Tracks", nullptr, false, m_hasFilter)) {
                m_hasFilter = false;
                m_displayDirty = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Select All Tracks")) {
                for (size_t r = 0; r < dispCount; ++r) {
                    setTrackSelected(dispPtr[r], true);
                }
            }
            if (ImGui::MenuItem("Clear Selection", nullptr, false, m_selectedCount > 0)) {
                clearSelection();
            }
            ImGui::EndPopup();
        }

        // Divider between Track Labels and Graph
        dl->AddLine(ImVec2(graphX, origin.y), ImVec2(graphX, origin.y + totalH), IM_COL32(72, 78, 90, 255));

        // Playhead line
        float phX = timeToX(m_currentTime);
        dl->AddLine(ImVec2(phX, origin.y), ImVec2(phX, origin.y + totalH), IM_COL32(255, 85, 85, 255), 2.0f);
        ImVec2 phHead[3] = {
            ImVec2(phX - 5.5f, origin.y),
            ImVec2(phX + 5.5f, origin.y),
            ImVec2(phX, origin.y + 9.0f)
        };
        dl->AddTriangleFilled(phHead[0], phHead[1], phHead[2], IM_COL32(255, 85, 85, 255));

        // Invisible interactive button over the graph area for click/drag scrubbing
        ImGui::SetCursorScreenPos(ImVec2(graphX, origin.y));
        ImGui::InvisibleButton("##timeline_scrub", ImVec2(graphW, totalH));
        if (ImGui::IsItemActive()) {
            m_scrubbing = true;
            anim.scrubbing = true;
            anim.hasPlayed = true;
            m_currentTime = xToTime(mouse.x);
            anim.currentTime = m_currentTime;
        }
        else {
            m_scrubbing = false;
            anim.scrubbing = false;
        }

        if (!hoverTip.empty() && !m_scrubbing && !ImGui::IsPopupOpen("AnimTrackCtx")) {
            ImGui::SetTooltip("%s", hoverTip.c_str());
        }
    }
    ImGui::EndChild();

    ImGui::End();
}
