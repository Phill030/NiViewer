#include "MeshExtractor.hpp"
#include "Core/NiFile.hpp"
#include "Blocks/NiAvObject.hpp"
#include "Blocks/NiNode.hpp"
#include "Blocks/NiBillboardNode.hpp"
#include "Blocks/NiSourceTexture.hpp"
#include "Blocks/Data/NiPixelData.hpp"
#include "Blocks/Data/NiPersistentSrcTextureRendererData.hpp"
#include "Blocks/Property/NiTexturingProperty.hpp"
#include "Blocks/Property/NiMaterialProperty.hpp"
#include "Blocks/Property/NiAlphaProperty.hpp"
#include "Blocks/Property/NiSpecularProperty.hpp"
#include "Blocks/Animation/NiFloatExtraDataController.hpp"
#include "Blocks/Animation/NiTransformController.hpp"
#include "Blocks/Animation/NiTextureTransformController.hpp"
#include "Blocks/Animation/NiMorphWeightsController.hpp"
#include "Blocks/Animation/NiMaterialColorController.hpp"
#include "Blocks/Animation/NiFlipController.hpp"
#include "Blocks/Animation/NiAlphaController.hpp"
#include "Blocks/Animation/NiLightDimmerController.hpp"
#include "Blocks/Animation/NiVisController.hpp"
#include "Blocks/Animation/NiPoint3Interpolator.hpp"
#include "Blocks/Animation/NiLookAtInterpolator.hpp"
#include "Blocks/Animation/NiColorData.hpp"
#include "Blocks/Animation/NiTransformInterpolator.hpp"
#include "Blocks/Animation/NiPathInterpolator.hpp"
#include "Blocks/Animation/NiFloatInterpolator.hpp"
#include "Blocks/Animation/NiBoolInterpolator.hpp"
#include "Blocks/Animation/Particles/NiPSEmitterRadiusCtlr.hpp"
#include "Blocks/Animation/Particles/NiPSEmitterSpeedCtlr.hpp"
#include "Blocks/Animation/Particles/NiPSEmitterLifeSpanCtlr.hpp"
#include "Blocks/Animation/Particles/NiPSResetOnLoopCtlr.hpp"
#include "Blocks/Data/NiBoolData.hpp"
#include "Blocks/Data/NiTransformData.hpp"
#include "Blocks/Data/NiFloatData.hpp"
#include "Blocks/Data/NiPosData.hpp"
#include "Blocks/Data/NiTextKeyExtraData.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_map>

void MeshExtractor::extractAnimations(NiFile& file, SceneData& scene) {
    // 6. Extract animation tracks (Text Keys, Controllers, Interpolators, Keyframes)
    {
        float minStart = 1e9f;
        float maxStop = -1e9f;
        auto updateTimeRange = [&](float s, float e) {
            if (std::isfinite(s) && s >= 0.0f && s < 1e6f) minStart = std::min(minStart, s);
            if (std::isfinite(e) && e >= 0.0f && e < 1e6f) maxStop = std::max(maxStop, e);
        };

        // Build reverse map from property block index -> owning NiAVObject name so unnamed property
        // controllers (e.g. UV Rotate / Alpha / Flipbook / Material Color) display the mesh/node name.
        std::unordered_map<int, std::string> propertyOwnerName;
        std::unordered_map<int, int> propertyOwnerCount;
        for (const auto& blk : file.blocks) {
            if (!blk) continue;
            auto avObj = std::dynamic_pointer_cast<NiAvObject>(blk);
            if (!avObj || avObj->name.empty()) continue;
            for (uint32_t propIdxRaw : avObj->properties) {
                int propIdx = static_cast<int>(propIdxRaw);
                if (propIdx < 0) continue;
                auto it = propertyOwnerName.find(propIdx);
                if (it == propertyOwnerName.end()) {
                    propertyOwnerName.emplace(propIdx, avObj->name);
                    propertyOwnerCount[propIdx] = 1;
                }
                else if (it->second != avObj->name) {
                    propertyOwnerCount[propIdx]++;
                }
            }
        }

        auto resolveTargetName = [&](int targetIdx) -> std::string {
            if (targetIdx >= 0 && targetIdx < static_cast<int>(file.blocks.size()) && file.blocks[targetIdx]) {
                if (auto objNet = dynamic_pointer_cast<NiObjectNet>(file.blocks[targetIdx])) {
                    if (!objNet->name.empty()) return objNet->name;
                }
                auto ownerIt = propertyOwnerName.find(targetIdx);
                if (ownerIt != propertyOwnerName.end()) {
                    int cnt = propertyOwnerCount[targetIdx];
                    if (cnt > 1) {
                        return ownerIt->second + " (+" + std::to_string(cnt - 1) + ")";
                    }
                    return ownerIt->second;
                }
            }
            return (targetIdx >= 0) ? ("Block #" + std::to_string(targetIdx)) : "";
        };

        SceneAnimationTrack groupedFloatExtra;
        groupedFloatExtra.kind = AnimTrackKind::FloatExtraData;
        groupedFloatExtra.blockIndex = -1;
        float floatMinS = 1e9f;
        float floatMaxE = -1e9f;
        size_t floatCtrlCount = 0;

        auto convertFloatKeys = [&](const KeyGroup<float>& kg, std::vector<FloatKeySample>& outKeys) {
            const size_t n = kg.keys.size();
            const uint32_t interp = static_cast<uint32_t>(kg.interpolation);
            outKeys.clear();
            outKeys.reserve(n);
            for (size_t k = 0; k < n; ++k) {
                const auto& src = kg.keys[k];
                FloatKeySample s;
                s.time = src.time;
                s.value = src.value;
                if (interp == 2u) {
                    s.forward = src.forward;
                    s.backward = src.backward;
                }
                else if (interp == 3u && n >= 2) {
                    const float t = src.tbc.t;
                    const float b = src.tbc.b;
                    const float c = src.tbc.c;
                    const float dPrev = (k > 0) ? (src.value - kg.keys[k - 1].value) : (kg.keys[k + 1].value - src.value);
                    const float dNext = (k + 1 < n) ? (kg.keys[k + 1].value - src.value) : (src.value - kg.keys[k - 1].value);
                    // outgoing (in-interval start) stored in backward, incoming (end) stored in forward to match float evaluator
                    s.backward = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f - c) * dPrev + (1.0f - b) * (1.0f + c) * dNext);
                    s.forward  = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f + c) * dPrev + (1.0f - b) * (1.0f - c) * dNext);
                }
                outKeys.push_back(s);
            }
        };

        auto convertVec3Keys = [&](const KeyGroup<Vector3>& kg, std::vector<Vec3KeySample>& outKeys) {
            const size_t n = kg.keys.size();
            const uint32_t interp = static_cast<uint32_t>(kg.interpolation);
            outKeys.clear();
            outKeys.reserve(n);
            for (size_t k = 0; k < n; ++k) {
                const auto& src = kg.keys[k];
                Vec3KeySample s;
                s.time = src.time;
                s.value = glm::vec3(src.value.x, src.value.y, src.value.z);
                if (interp == 2u) {
                    s.forward = glm::vec3(src.forward.x, src.forward.y, src.forward.z);
                    s.backward = glm::vec3(src.backward.x, src.backward.y, src.backward.z);
                }
                else if (interp == 3u && n >= 2) {
                    const float t = src.tbc.t;
                    const float b = src.tbc.b;
                    const float c = src.tbc.c;
                    const glm::vec3 vPrev = (k > 0) ? glm::vec3(kg.keys[k - 1].value.x, kg.keys[k - 1].value.y, kg.keys[k - 1].value.z) : s.value;
                    const glm::vec3 vNext = (k + 1 < n) ? glm::vec3(kg.keys[k + 1].value.x, kg.keys[k + 1].value.y, kg.keys[k + 1].value.z) : s.value;
                    const glm::vec3 dPrev = (k > 0) ? (s.value - vPrev) : (vNext - s.value);
                    const glm::vec3 dNext = (k + 1 < n) ? (vNext - s.value) : (s.value - vPrev);
                    s.backward = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f - c) * dPrev + (1.0f - b) * (1.0f + c) * dNext);
                    s.forward  = 0.5f * (1.0f - t) * ((1.0f + b) * (1.0f + c) * dPrev + (1.0f - b) * (1.0f - c) * dNext);
                }
                outKeys.push_back(s);
            }
        };

        for (size_t i = 0; i < file.blocks.size(); ++i) {
            const auto& blk = file.blocks[i];
            if (!blk) continue;

            if (auto tk = dynamic_pointer_cast<NiTextKeyExtraData>(blk)) {
                if (tk->textKeys.empty()) continue;
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::TextKeys;
                track.name = tk->name.empty() ? ("Text Keys #" + std::to_string(i)) : tk->name;
                track.blockIndex = static_cast<int>(i);
                track.startTime = 1e9f;
                track.stopTime = -1e9f;
                for (const auto& k : tk->textKeys) {
                    AnimKeyPoint kp;
                    kp.time = k.time;
                    kp.label = k.value;
                    track.keys.push_back(std::move(kp));
                    track.startTime = std::min(track.startTime, k.time);
                    track.stopTime = std::max(track.stopTime, k.time);
                    updateTimeRange(k.time, k.time);
                }
                if (track.startTime > track.stopTime) track.startTime = track.stopTime = 0.0f;
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto tc = dynamic_pointer_cast<NiTransformController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::Transform;
                track.targetName = resolveTargetName(tc->target);
                track.name = track.targetName.empty() ? ("Transform #" + std::to_string(i)) : track.targetName;
                track.blockIndex = static_cast<int>(i);
                track.targetBlockIndex = tc->target;
                track.flags = tc->flags;
                track.frequency = tc->frequency;
                track.phase = tc->phase;
                track.startTime = tc->startTime;
                track.stopTime = tc->stopTime;
                updateTimeRange(tc->startTime, tc->stopTime);

                if (tc->interpolator.value >= 0 && tc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto tInterp = dynamic_pointer_cast<NiTransformInterpolator>(file.blocks[tc->interpolator.value])) {
                        // Gamebryo uses -FLT_MAX (0xFF7FFFFF) as a per-channel sentinel for "unset / keep bind transform".
                        auto isValidPoseFloat = [](float v) {
                            return std::isfinite(v) && std::abs(v) < 1e30f;
                        };
                        const auto& pt = tInterp->transform.translation;
                        if (isValidPoseFloat(pt.x) && isValidPoseFloat(pt.y) && isValidPoseFloat(pt.z)) {
                            track.transformKeys.hasPosePos = true;
                            track.transformKeys.posePos = glm::vec3(pt.x, pt.y, pt.z);
                        }
                        const auto& pr = tInterp->transform.rotation;
                        if (isValidPoseFloat(pr.w) && isValidPoseFloat(pr.x) && isValidPoseFloat(pr.y) && isValidPoseFloat(pr.z)) {
                            glm::quat pq(pr.w, pr.x, pr.y, pr.z);
                            float len2 = glm::dot(pq, pq);
                            if (len2 > 1e-8f && std::isfinite(len2)) {
                                track.transformKeys.hasPoseRot = true;
                                track.transformKeys.poseRot = glm::normalize(pq);
                            }
                        }
                        const float ps = tInterp->transform.scale;
                        if (isValidPoseFloat(ps) && ps != 0.0f) {
                            track.transformKeys.hasPoseScale = true;
                            track.transformKeys.poseScale = ps;
                        }

                        if (tInterp->data.value >= 0 && tInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto tData = dynamic_pointer_cast<NiTransformData>(file.blocks[tInterp->data.value])) {
                                std::vector<float> keyTimes;
                                size_t approxKeys = (tData->quaternionKeys ? tData->quaternionKeys->size() : 0) +
                                                    tData->translations.keys.size() +
                                                    tData->scales.keys.size();
                                keyTimes.reserve(approxKeys);

                                if (tData->quaternionKeys && tData->rotationType) {
                                    track.transformKeys.rotInterp = static_cast<uint32_t>(*tData->rotationType);
                                    track.transformKeys.rotKeys.reserve(tData->quaternionKeys->size());
                                    for (const auto& rk : *tData->quaternionKeys) {
                                        glm::quat q(rk.value.w, rk.value.x, rk.value.y, rk.value.z);
                                        if (glm::dot(q, q) > 1e-8f) q = glm::normalize(q);
                                        else q = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                                        track.transformKeys.rotKeys.emplace_back(rk.time, q);
                                        keyTimes.push_back(rk.time);
                                        updateTimeRange(rk.time, rk.time);
                                    }
                                }
                                else if (tData->rotationType && static_cast<uint32_t>(*tData->rotationType) == 4u) {
                                    track.transformKeys.hasXyzRot = true;
                                    auto copyAxis = [&](const KeyGroup<float>& kg, uint32_t& outInterp, std::vector<FloatKeySample>& outKeys) {
                                        outInterp = static_cast<uint32_t>(kg.interpolation);
                                        convertFloatKeys(kg, outKeys);
                                        for (const auto& ak : outKeys) {
                                            keyTimes.push_back(ak.time);
                                            updateTimeRange(ak.time, ak.time);
                                        }
                                    };
                                    copyAxis(tData->xyzRotations[0], track.transformKeys.rotXInterp, track.transformKeys.rotXKeys);
                                    copyAxis(tData->xyzRotations[1], track.transformKeys.rotYInterp, track.transformKeys.rotYKeys);
                                    copyAxis(tData->xyzRotations[2], track.transformKeys.rotZInterp, track.transformKeys.rotZKeys);
                                }
                                track.transformKeys.posInterp = static_cast<uint32_t>(tData->translations.interpolation);
                                convertVec3Keys(tData->translations, track.transformKeys.posKeys);
                                for (const auto& pk : track.transformKeys.posKeys) {
                                    keyTimes.push_back(pk.time);
                                    updateTimeRange(pk.time, pk.time);
                                }
                                track.transformKeys.scaleInterp = static_cast<uint32_t>(tData->scales.interpolation);
                                convertFloatKeys(tData->scales, track.transformKeys.scaleKeys);
                                for (const auto& sk : track.transformKeys.scaleKeys) {
                                    keyTimes.push_back(sk.time);
                                    updateTimeRange(sk.time, sk.time);
                                }

                                if (!keyTimes.empty()) {
                                    std::sort(keyTimes.begin(), keyTimes.end());
                                    track.keys.reserve(keyTimes.size());
                                    float lastT = -1e30f;
                                    for (float kt : keyTimes) {
                                        if (kt - lastT > 1e-4f) {
                                            track.keys.push_back({ kt, 0.0f, 0.0f, 0.0f, false, {} });
                                            lastT = kt;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    else if (auto pInterp = dynamic_pointer_cast<NiPathInterpolator>(file.blocks[tc->interpolator.value])) {
                        track.kind = AnimTrackKind::Path;
                        track.pathFlags = static_cast<uint16_t>(pInterp->flags);
                        track.pathFollowAxis = pInterp->followAxis;
                        track.name = (track.targetName.empty() ? ("Path #" + std::to_string(i)) : track.targetName) + " (Path)";
                        if (pInterp->pathData.value >= 0 && pInterp->pathData.value < static_cast<int>(file.blocks.size())) {
                            if (auto pData = dynamic_pointer_cast<NiPosData>(file.blocks[pInterp->pathData.value])) {
                                track.pathInterp = static_cast<uint32_t>(pData->data.interpolation);
                                convertVec3Keys(pData->data, track.pathPosKeys);
                                for (const auto& pk : track.pathPosKeys) {
                                    updateTimeRange(pk.time, pk.time);
                                }
                            }
                        }
                        if (pInterp->percentData.value >= 0 && pInterp->percentData.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[pInterp->percentData.value])) {
                                track.percentInterp = static_cast<uint32_t>(fData->data.interpolation);
                                convertFloatKeys(fData->data, track.pathPercentKeys);
                                for (const auto& fk : track.pathPercentKeys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Path %" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto ttc = dynamic_pointer_cast<NiTextureTransformController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::TextureTransform;
                track.targetName = resolveTargetName(ttc->target);
                const char* opName = "UV";
                switch (ttc->operation) {
                    case TransformMember::TT_TRANSLATE_U: opName = "UV Trans U"; break;
                    case TransformMember::TT_TRANSLATE_V: opName = "UV Trans V"; break;
                    case TransformMember::TT_ROTATE:      opName = "UV Rotate"; break;
                    case TransformMember::TT_SCALE_U:     opName = "UV Scale U"; break;
                    case TransformMember::TT_SCALE_V:     opName = "UV Scale V"; break;
                }
                track.name = track.targetName.empty() ? opName : (track.targetName + " (" + opName + ")");
                track.blockIndex = static_cast<int>(i);
                track.targetBlockIndex = ttc->target;
                track.textureSlot = static_cast<int>(ttc->textureSlot);
                track.transformOp = static_cast<int>(ttc->operation);
                track.flags = ttc->flags;
                track.frequency = ttc->frequency;
                track.phase = ttc->phase;
                track.startTime = ttc->startTime;
                track.stopTime = ttc->stopTime;
                updateTimeRange(ttc->startTime, ttc->stopTime);

                if (ttc->interpolator.value >= 0 && ttc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[ttc->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, opName });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto mc = dynamic_pointer_cast<NiMaterialColorController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::MaterialColor;
                track.targetName = resolveTargetName(mc->target);
                track.targetBlockIndex = mc->target;
                track.materialColorTarget = mc->targetColor;
                const char* cName = (mc->targetColor == 3) ? "Emissive"
                    : (mc->targetColor == 2 ? "Specular" : (mc->targetColor == 1 ? "Diffuse" : "Ambient"));
                track.name = (track.targetName.empty() ? ("Mat #" + std::to_string(mc->target)) : track.targetName) +
                    " (" + cName + ")";
                track.blockIndex = static_cast<int>(i);
                track.flags = mc->flags;
                track.frequency = mc->frequency;
                track.phase = mc->phase;
                track.startTime = mc->startTime;
                track.stopTime = mc->stopTime;
                updateTimeRange(mc->startTime, mc->stopTime);

                if (mc->interpolator.value >= 0 && mc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto p3i = dynamic_pointer_cast<NiPoint3Interpolator>(file.blocks[mc->interpolator.value])) {
                        track.hasColorPose = true;
                        track.colorPose = glm::vec3(p3i->value.x, p3i->value.y, p3i->value.z);
                        if (p3i->data.value >= 0 && p3i->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto pData = dynamic_pointer_cast<NiPosData>(file.blocks[p3i->data.value])) {
                                track.colorInterp = static_cast<uint32_t>(pData->data.interpolation);
                                for (const auto& pk : pData->data.keys) {
                                    glm::vec3 col(pk.value.x, pk.value.y, pk.value.z);
                                    track.colorKeys.emplace_back(pk.time, col);
                                    float lum = col.r * 0.299f + col.g * 0.587f + col.b * 0.114f;
                                    track.keys.push_back({ pk.time, lum, 0.0f, 0.0f, true, cName });
                                    updateTimeRange(pk.time, pk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto fcFlip = dynamic_pointer_cast<NiFlipController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::Flipbook;
                track.targetName = resolveTargetName(fcFlip->target);
                track.targetBlockIndex = fcFlip->target;
                track.textureSlot = static_cast<int>(fcFlip->textureSlot);
                track.name = (track.targetName.empty() ? ("Tex #" + std::to_string(fcFlip->target)) : track.targetName) +
                    " (Flipbook " + std::to_string(fcFlip->sources.size()) + "f)";
                track.blockIndex = static_cast<int>(i);
                track.flags = fcFlip->flags;
                track.frequency = fcFlip->frequency;
                track.phase = fcFlip->phase;
                track.startTime = fcFlip->startTime;
                track.stopTime = fcFlip->stopTime;
                updateTimeRange(fcFlip->startTime, fcFlip->stopTime);

                for (const auto& srcRef : fcFlip->sources) {
                    std::string sPath;
                    int embIdx = -1;
                    if (srcRef.value >= 0 && srcRef.value < static_cast<int>(file.blocks.size())) {
                        if (auto srcTex = dynamic_pointer_cast<NiSourceTexture>(file.blocks[srcRef.value])) {
                            sPath = srcTex->filePath;
                            if (srcTex->unknownLink >= 0 && srcTex->unknownLink < static_cast<int>(file.blocks.size())) {
                                if (dynamic_pointer_cast<NiPixelData>(file.blocks[srcTex->unknownLink]) ||
                                    dynamic_pointer_cast<NiPersistentSrcTextureRendererData>(file.blocks[srcTex->unknownLink])) {
                                    embIdx = srcTex->unknownLink;
                                }
                            }
                        }
                    }
                    track.flipSourcePaths.push_back(std::move(sPath));
                    track.flipEmbeddedIndices.push_back(embIdx);
                }

                if (fcFlip->interpolator.value >= 0 && fcFlip->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[fcFlip->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Frame" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto visCtrl = dynamic_pointer_cast<NiVisController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::Visibility;
                track.targetName = resolveTargetName(visCtrl->target);
                track.targetBlockIndex = visCtrl->target;
                track.name = (track.targetName.empty() ? ("Node #" + std::to_string(visCtrl->target)) : track.targetName) + " (Visibility)";
                track.blockIndex = static_cast<int>(i);
                track.flags = visCtrl->flags;
                track.frequency = visCtrl->frequency;
                track.phase = visCtrl->phase;
                track.startTime = visCtrl->startTime;
                track.stopTime = visCtrl->stopTime;
                track.interpolation = 5u; // CONST_KEY step curve
                updateTimeRange(visCtrl->startTime, visCtrl->stopTime);

                if (visCtrl->interpolator.value >= 0 && visCtrl->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto bInterp = dynamic_pointer_cast<NiBoolInterpolator>(file.blocks[visCtrl->interpolator.value])) {
                        if (bInterp->data.value >= 0 && bInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto bData = dynamic_pointer_cast<NiBoolData>(file.blocks[bInterp->data.value])) {
                                track.keys.reserve(bData->data.keys.size());
                                for (const auto& bk : bData->data.keys) {
                                    float v = (bk.value != 0) ? 1.0f : 0.0f;
                                    track.keys.push_back({ bk.time, v, 0.0f, 0.0f, true, bk.value ? "Visible" : "Hidden" });
                                    updateTimeRange(bk.time, bk.time);
                                }
                            }
                        }
                        if (track.keys.empty()) {
                            float v = (bInterp->value != 0) ? 1.0f : 0.0f;
                            track.keys.push_back({ visCtrl->startTime, v, 0.0f, 0.0f, true, bInterp->value ? "Visible" : "Hidden" });
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto aCtrl = dynamic_pointer_cast<NiAlphaController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::MaterialAlpha;
                track.targetName = resolveTargetName(aCtrl->target);
                track.targetBlockIndex = aCtrl->target;
                track.name = (track.targetName.empty() ? ("Material #" + std::to_string(aCtrl->target)) : track.targetName) + " (Alpha)";
                track.blockIndex = static_cast<int>(i);
                track.flags = aCtrl->flags;
                track.frequency = aCtrl->frequency;
                track.phase = aCtrl->phase;
                track.startTime = aCtrl->startTime;
                track.stopTime = aCtrl->stopTime;
                updateTimeRange(aCtrl->startTime, aCtrl->stopTime);

                if (aCtrl->interpolator.value >= 0 && aCtrl->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[aCtrl->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Alpha" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                        if (track.keys.empty() && std::isfinite(fInterp->value)) {
                            track.keys.push_back({ aCtrl->startTime, fInterp->value, 0.0f, 0.0f, true, "Alpha" });
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto ldCtrl = dynamic_pointer_cast<NiLightDimmerController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::LightDimmer;
                track.targetName = resolveTargetName(ldCtrl->target);
                track.targetBlockIndex = ldCtrl->target;
                track.name = (track.targetName.empty() ? ("Light #" + std::to_string(ldCtrl->target)) : track.targetName) + " (Dimmer)";
                track.blockIndex = static_cast<int>(i);
                track.flags = ldCtrl->flags;
                track.frequency = ldCtrl->frequency;
                track.phase = ldCtrl->phase;
                track.startTime = ldCtrl->startTime;
                track.stopTime = ldCtrl->stopTime;
                updateTimeRange(ldCtrl->startTime, ldCtrl->stopTime);

                if (ldCtrl->interpolator.value >= 0 && ldCtrl->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[ldCtrl->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                track.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                for (const auto& fk : fData->data.keys) {
                                    track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Dimmer" });
                                    updateTimeRange(fk.time, fk.time);
                                }
                            }
                        }
                        if (track.keys.empty() && std::isfinite(fInterp->value)) {
                            track.keys.push_back({ ldCtrl->startTime, fInterp->value, 0.0f, 0.0f, true, "Dimmer" });
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto mc = dynamic_pointer_cast<NiMorphWeightsController>(blk)) {
                SceneAnimationTrack track;
                track.kind = AnimTrackKind::MorphWeights;
                track.targetName = resolveTargetName(mc->target);
                track.targetBlockIndex = mc->target;
                track.name = track.targetName.empty() ? ("Morph #" + std::to_string(i)) : (track.targetName + " (Morph)");
                track.blockIndex = static_cast<int>(i);
                track.flags = mc->flags;
                track.frequency = mc->frequency;
                track.phase = mc->phase;
                track.startTime = mc->startTime;
                track.stopTime = mc->stopTime;
                updateTimeRange(mc->startTime, mc->stopTime);

                track.morphWeightKeys.resize(mc->interpolators.size());
                track.morphWeightInterps.resize(mc->interpolators.size(), 1u);
                track.morphWeightPoses.resize(mc->interpolators.size(), 0.0f);
                for (size_t mi = 0; mi < mc->interpolators.size(); ++mi) {
                    int iIdx = mc->interpolators[mi].value;
                    if (iIdx >= 0 && iIdx < static_cast<int>(file.blocks.size())) {
                        if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[iIdx])) {
                            track.morphWeightPoses[mi] = std::isfinite(fInterp->value) ? fInterp->value : 0.0f;
                            if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                                if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                    track.morphWeightInterps[mi] = static_cast<uint32_t>(fData->data.interpolation);
                                    convertFloatKeys(fData->data, track.morphWeightKeys[mi]);
                                    if (track.keys.empty() && !track.morphWeightKeys[mi].empty()) {
                                        for (const auto& fk : track.morphWeightKeys[mi]) {
                                            track.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, "Weight" });
                                            updateTimeRange(fk.time, fk.time);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                scene.animations.tracks.push_back(std::move(track));
            }
            else if (auto fc = dynamic_pointer_cast<NiFloatExtraDataController>(blk)) {
                ++floatCtrlCount;
                if (std::isfinite(fc->startTime) && fc->startTime >= 0.0f && fc->startTime < 1e6f) {
                    floatMinS = std::min(floatMinS, fc->startTime);
                }
                if (std::isfinite(fc->stopTime) && fc->stopTime >= 0.0f && fc->stopTime < 1e6f) {
                    floatMaxE = std::max(floatMaxE, fc->stopTime);
                }
                updateTimeRange(fc->startTime, fc->stopTime);

                if (fc->interpolator.value >= 0 && fc->interpolator.value < static_cast<int>(file.blocks.size())) {
                    if (auto fInterp = dynamic_pointer_cast<NiFloatInterpolator>(file.blocks[fc->interpolator.value])) {
                        if (fInterp->data.value >= 0 && fInterp->data.value < static_cast<int>(file.blocks.size())) {
                            if (auto fData = dynamic_pointer_cast<NiFloatData>(file.blocks[fInterp->data.value])) {
                                if (!fData->data.keys.empty()) {
                                    SceneAnimationTrack fTrack;
                                    fTrack.kind = AnimTrackKind::FloatExtraData;
                                    fTrack.targetName = resolveTargetName(fc->target);
                                    fTrack.targetBlockIndex = fc->target;
                                    fTrack.extraDataName = fc->extraDataName;
                                    fTrack.name = (fTrack.targetName.empty() ? ("Extra #" + std::to_string(fc->target)) : fTrack.targetName) +
                                                  " (" + (fc->extraDataName.empty() ? "Float" : fc->extraDataName) + ")";
                                    fTrack.blockIndex = static_cast<int>(i);
                                    fTrack.flags = fc->flags;
                                    fTrack.frequency = fc->frequency;
                                    fTrack.phase = fc->phase;
                                    fTrack.startTime = fc->startTime;
                                    fTrack.stopTime = fc->stopTime;
                                    fTrack.interpolation = static_cast<uint32_t>(fData->data.interpolation);
                                    for (const auto& fk : fData->data.keys) {
                                        fTrack.keys.push_back({ fk.time, fk.value, fk.forward, fk.backward, true, fc->extraDataName });
                                        updateTimeRange(fk.time, fk.time);
                                    }
                                    scene.animations.tracks.push_back(std::move(fTrack));
                                }
                            }
                        }
                    }
                }
            }
        }

        scene.animations.floatExtraDataControllerCount = floatCtrlCount;
        if (floatCtrlCount > 0) {
            groupedFloatExtra.name = "Float Extra Data (" + std::to_string(floatCtrlCount) + " ctrls)";
            groupedFloatExtra.startTime = (floatMinS <= floatMaxE) ? floatMinS : 0.0f;
            groupedFloatExtra.stopTime = (floatMinS <= floatMaxE) ? floatMaxE : 0.0f;
            scene.animations.tracks.push_back(std::move(groupedFloatExtra));
        }

        for (auto& tr : scene.animations.tracks) {
            if (!tr.keys.empty()) {
                float vMin = tr.keys[0].value;
                float vMax = tr.keys[0].value;
                for (const auto& k : tr.keys) {
                    vMin = std::min(vMin, k.value);
                    vMax = std::max(vMax, k.value);
                }
                tr.minVal = vMin;
                tr.maxVal = vMax;
            }
        }

        if (minStart <= maxStop && maxStop > minStart) {
            scene.animations.startTime = minStart;
            scene.animations.stopTime = maxStop;
            scene.animations.duration = maxStop - minStart;
        }
        else if (maxStop >= 0.0f) {
            scene.animations.startTime = 0.0f;
            scene.animations.stopTime = std::max(maxStop, 1.0f);
            scene.animations.duration = scene.animations.stopTime;
        }
        else {
            scene.animations.startTime = 0.0f;
            scene.animations.stopTime = 1.0f;
            scene.animations.duration = 1.0f;
        }
        scene.animations.embeddedTracks = scene.animations.tracks;
        scene.animations.embeddedStartTime = scene.animations.startTime;
        scene.animations.embeddedStopTime = scene.animations.stopTime;
        scene.animations.embeddedDuration = scene.animations.duration;
    }

    // Resolve bone NiNode block indices -> transformNodeIndices for all skinned meshes
    for (auto& m : scene.meshes) {
        if (!m.skin) continue;
        auto& sd = *m.skin;
        if (sd.skeletonRootBlockIndex >= 0 &&
            static_cast<size_t>(sd.skeletonRootBlockIndex) < scene.blockToTransformNode.size()) {
            sd.skeletonRootNodeIdx = scene.blockToTransformNode[sd.skeletonRootBlockIndex];
        }
        sd.boneNodeIndices.resize(sd.boneBlockIndices.size(), -1);
        for (size_t b = 0; b < sd.boneBlockIndices.size(); ++b) {
            int blkIdx = sd.boneBlockIndices[b];
            if (blkIdx >= 0 && static_cast<size_t>(blkIdx) < scene.blockToTransformNode.size()) {
                sd.boneNodeIndices[b] = scene.blockToTransformNode[blkIdx];
            }
        }
    }

    // Record each billboard mesh's owning NiBillboardNode transformNodeIdx
    for (auto& m : scene.meshes) {
        if (!m.isBillboard || m.transformNodeIdx < 0) continue;
        int cur = m.transformNodeIdx;
        while (cur >= 0 && static_cast<size_t>(cur) < scene.transformNodes.size()) {
            const auto& tn = scene.transformNodes[cur];
            if (tn.blockIndex >= 0 && static_cast<size_t>(tn.blockIndex) < file.blocks.size() &&
                std::dynamic_pointer_cast<NiBillboardNode>(file.blocks[tn.blockIndex])) {
                m.billboardNodeIdx = cur;
                break;
            }
            cur = tn.parentNodeIdx;
        }
    }

    // Resolve inherited NiSpecularProperty (bit 0 = SPECULAR_ENABLE; default false in Gamebryo)
    for (auto& m : scene.meshes) {
        int cur = m.transformNodeIdx;
        while (cur >= 0 && static_cast<size_t>(cur) < scene.transformNodes.size()) {
            const auto& tn = scene.transformNodes[cur];
            bool found = false;
            if (tn.blockIndex >= 0 && static_cast<size_t>(tn.blockIndex) < file.blocks.size()) {
                if (auto av = std::dynamic_pointer_cast<NiAvObject>(file.blocks[tn.blockIndex])) {
                    for (uint32_t propIdx : av->properties) {
                        if (propIdx < file.blocks.size() && file.blocks[propIdx]) {
                            if (auto sp = std::dynamic_pointer_cast<NiSpecularProperty>(file.blocks[propIdx])) {
                                m.hasSpecular = (sp->flags & 0x0001) != 0;
                                found = true;
                                break;
                            }
                        }
                    }
                }
            }
            if (found) break;
            cur = tn.parentNodeIdx;
        }
    }

}
