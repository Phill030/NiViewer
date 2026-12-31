#include "KfLoader.hpp"
#include "Core/NiFile.hpp"
#include "Blocks/Animation/NiBSplineBasisData.hpp"
#include "Blocks/Animation/NiBSplineCompTransformEvaluator.hpp"
#include "Blocks/Animation/NiBSplineCompTransformInterpolator.hpp"
#include "Blocks/Animation/NiBSplineData.hpp"
#include "Blocks/Animation/NiControllerSequence.hpp"
#include "Blocks/Animation/NiSequenceData.hpp"
#include "Blocks/Animation/NiTransformEvaluator.hpp"
#include "Blocks/Animation/NiTransformInterpolator.hpp"
#include "Blocks/Data/NiTextKeyExtraData.hpp"
#include "Blocks/Data/NiTransformData.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;

namespace {

inline bool isValidPoseFloat(float v) {
    return std::isfinite(v) && std::abs(v) < 1e30f;
}

// Evaluates a uniform cubic (degree 3) B-spline at normalized parameter u in [0, 1].
template<int DIM>
void evalCompactBSpline(const std::vector<int16_t>& cpData,
                        uint32_t handle,
                        uint32_t numCP,
                        float offset,
                        float halfRange,
                        float u,
                        float outVals[DIM]) {
    const int kDegree = 3;
    if (numCP < 4 || handle == 0xFFFFu || handle == 0xFFFFFFFFu) return;

    u = std::clamp(u, 0.0f, 1.0f);
    const int nSpans = static_cast<int>(numCP) - kDegree;
    float scaled = u * static_cast<float>(nSpans);
    int i0 = static_cast<int>(std::floor(scaled));
    if (i0 >= nSpans) i0 = nSpans - 1;
    if (i0 < 0) i0 = 0;
    float t = scaled - static_cast<float>(i0);
    float t2 = t * t;
    float t3 = t2 * t;

    // Uniform cubic B-spline basis weights
    const float b0 = (-t3 + 3.0f * t2 - 3.0f * t + 1.0f) * (1.0f / 6.0f);
    const float b1 = (3.0f * t3 - 6.0f * t2 + 4.0f) * (1.0f / 6.0f);
    const float b2 = (-3.0f * t3 + 3.0f * t2 + 3.0f * t + 1.0f) * (1.0f / 6.0f);
    const float b3 = t3 * (1.0f / 6.0f);
    const float weights[4] = { b0, b1, b2, b3 };

    for (int d = 0; d < DIM; ++d) outVals[d] = 0.0f;

    const size_t cpCount = cpData.size();
    for (int k = 0; k < 4; ++k) {
        size_t idx = static_cast<size_t>(handle) + static_cast<size_t>(i0 + k) * DIM;
        if (idx + DIM > cpCount) return;
        for (int d = 0; d < DIM; ++d) {
            float v = (static_cast<float>(cpData[idx + d]) / 32767.0f) * halfRange + offset;
            outVals[d] += weights[k] * v;
        }
    }
}

void sampleBSplineTransformToTrack(const NiBSplineData* splineData,
                                   const NiBSplineBasisData* basisData,
                                   const NiQuatTransform& pose,
                                   uint32_t posHandle, float posOffset, float posHalfRange,
                                   uint32_t rotHandle, float rotOffset, float rotHalfRange,
                                   uint32_t scaleHandle, float scaleOffset, float scaleHalfRange,
                                   float startTime,
                                   float stopTime,
                                   SceneAnimationTrack& track) {
    auto& tk = track.transformKeys;
    if (isValidPoseFloat(pose.translation.x) && isValidPoseFloat(pose.translation.y) && isValidPoseFloat(pose.translation.z)) {
        tk.hasPosePos = true;
        tk.posePos = glm::vec3(pose.translation.x, pose.translation.y, pose.translation.z);
    }
    if (isValidPoseFloat(pose.rotation.w) && isValidPoseFloat(pose.rotation.x) &&
        isValidPoseFloat(pose.rotation.y) && isValidPoseFloat(pose.rotation.z)) {
        glm::quat q(pose.rotation.w, pose.rotation.x, pose.rotation.y, pose.rotation.z);
        float len2 = glm::dot(q, q);
        if (len2 > 1e-8f && std::isfinite(len2)) {
            tk.hasPoseRot = true;
            tk.poseRot = glm::normalize(q);
        }
    }
    if (isValidPoseFloat(pose.scale) && pose.scale != 0.0f) {
        tk.hasPoseScale = true;
        tk.poseScale = pose.scale;
    }

    if (!splineData || !basisData || basisData->numControlPoints < 4) {
        return;
    }
    const auto& cps = splineData->compactControlPoints;
    const uint32_t numCP = basisData->numControlPoints;
    const bool hasPos = (posHandle != 0xFFFFu && posHandle != 0xFFFFFFFFu);
    const bool hasRot = (rotHandle != 0xFFFFu && rotHandle != 0xFFFFFFFFu);
    const bool hasScale = (scaleHandle != 0xFFFFu && scaleHandle != 0xFFFFFFFFu);
    if (!hasPos && !hasRot && !hasScale) return;

    const float dur = std::max(stopTime - startTime, 1e-5f);
    // Resample uniformly onto linear keys (clamped to keep memory and playback fast)
    const int numSamples = std::clamp(static_cast<int>(numCP) * 2, 16, 128);

    if (hasPos) {
        tk.posInterp = 1; // linear
        tk.posKeys.reserve(numSamples);
    }
    if (hasRot) {
        tk.rotInterp = 1;
        tk.rotKeys.reserve(numSamples);
    }
    if (hasScale) {
        tk.scaleInterp = 1;
        tk.scaleKeys.reserve(numSamples);
    }

    glm::quat prevQ(1.0f, 0.0f, 0.0f, 0.0f);
    bool havePrevQ = false;

    for (int s = 0; s < numSamples; ++s) {
        float u = (numSamples > 1) ? static_cast<float>(s) / static_cast<float>(numSamples - 1) : 0.0f;
        float t = startTime + u * dur;

        if (hasPos) {
            float pv[3] = { 0, 0, 0 };
            evalCompactBSpline<3>(cps, posHandle, numCP, posOffset, posHalfRange, u, pv);
            Vec3KeySample k;
            k.time = t;
            k.value = glm::vec3(pv[0], pv[1], pv[2]);
            tk.posKeys.push_back(k);
        }
        if (hasRot) {
            float rv[4] = { 1, 0, 0, 0 };
            evalCompactBSpline<4>(cps, rotHandle, numCP, rotOffset, rotHalfRange, u, rv);
            glm::quat q(rv[0], rv[1], rv[2], rv[3]);
            float len2 = glm::dot(q, q);
            q = (len2 > 1e-8f && std::isfinite(len2)) ? glm::normalize(q) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            if (havePrevQ && glm::dot(prevQ, q) < 0.0f) q = -q;
            prevQ = q;
            havePrevQ = true;
            tk.rotKeys.emplace_back(t, q);
        }
        if (hasScale) {
            float sv[1] = { 1.0f };
            evalCompactBSpline<1>(cps, scaleHandle, numCP, scaleOffset, scaleHalfRange, u, sv);
            FloatKeySample k;
            k.time = t;
            k.value = sv[0];
            tk.scaleKeys.push_back(k);
        }
        track.keys.push_back({ t, u, 0.0f, 0.0f, true, "" });
    }
}

void fillTransformDataToTrack(const NiTransformData* tData,
                              const NiQuatTransform& pose,
                              SceneAnimationTrack& track) {
    auto& tk = track.transformKeys;
    if (isValidPoseFloat(pose.translation.x) && isValidPoseFloat(pose.translation.y) && isValidPoseFloat(pose.translation.z)) {
        tk.hasPosePos = true;
        tk.posePos = glm::vec3(pose.translation.x, pose.translation.y, pose.translation.z);
    }
    if (isValidPoseFloat(pose.rotation.w) && isValidPoseFloat(pose.rotation.x) &&
        isValidPoseFloat(pose.rotation.y) && isValidPoseFloat(pose.rotation.z)) {
        glm::quat q(pose.rotation.w, pose.rotation.x, pose.rotation.y, pose.rotation.z);
        float len2 = glm::dot(q, q);
        if (len2 > 1e-8f && std::isfinite(len2)) {
            tk.hasPoseRot = true;
            tk.poseRot = glm::normalize(q);
        }
    }
    if (isValidPoseFloat(pose.scale) && pose.scale != 0.0f) {
        tk.hasPoseScale = true;
        tk.poseScale = pose.scale;
    }

    if (!tData) return;

    // Translations
    if (!tData->translations.keys.empty()) {
        tk.posInterp = static_cast<uint32_t>(tData->translations.interpolation);
        tk.posKeys.reserve(tData->translations.keys.size());
        for (const auto& pk : tData->translations.keys) {
            Vec3KeySample k;
            k.time = pk.time;
            k.value = glm::vec3(pk.value.x, pk.value.y, pk.value.z);
            k.forward = glm::vec3(pk.forward.x, pk.forward.y, pk.forward.z);
            k.backward = glm::vec3(pk.backward.x, pk.backward.y, pk.backward.z);
            tk.posKeys.push_back(k);
            track.keys.push_back({ pk.time, 0.0f, 0.0f, 0.0f, false, "" });
        }
    }

    // Scales
    if (!tData->scales.keys.empty()) {
        tk.scaleInterp = static_cast<uint32_t>(tData->scales.interpolation);
        tk.scaleKeys.reserve(tData->scales.keys.size());
        for (const auto& sk : tData->scales.keys) {
            FloatKeySample k;
            k.time = sk.time;
            k.value = sk.value;
            k.forward = sk.forward;
            k.backward = sk.backward;
            tk.scaleKeys.push_back(k);
            track.keys.push_back({ sk.time, sk.value, 0.0f, 0.0f, true, "" });
        }
    }

    // Rotations
    if (tData->quaternionKeys && !tData->quaternionKeys->empty()) {
        tk.rotInterp = tData->rotationType ? static_cast<uint32_t>(*tData->rotationType) : 1u;
        tk.rotKeys.reserve(tData->quaternionKeys->size());
        for (const auto& rk : *tData->quaternionKeys) {
            glm::quat q(rk.value.w, rk.value.x, rk.value.y, rk.value.z);
            float len2 = glm::dot(q, q);
            q = (len2 > 1e-8f && std::isfinite(len2)) ? glm::normalize(q) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            tk.rotKeys.emplace_back(rk.time, q);
            track.keys.push_back({ rk.time, 0.0f, 0.0f, 0.0f, false, "" });
        }
    }
    else if (tData->rotationType && *tData->rotationType == KeyType::XYZ_ROTATION_KEY) {
        tk.hasXyzRot = true;
        auto fillAxis = [&](const KeyGroup<float>& grp, uint32_t& outInterp, std::vector<FloatKeySample>& outKeys) {
            outInterp = static_cast<uint32_t>(grp.interpolation);
            outKeys.reserve(grp.keys.size());
            for (const auto& fk : grp.keys) {
                FloatKeySample k;
                k.time = fk.time;
                k.value = fk.value;
                k.forward = fk.forward;
                k.backward = fk.backward;
                outKeys.push_back(k);
            }
        };
        fillAxis(tData->xyzRotations[0], tk.rotXInterp, tk.rotXKeys);
        fillAxis(tData->xyzRotations[1], tk.rotYInterp, tk.rotYKeys);
        fillAxis(tData->xyzRotations[2], tk.rotZInterp, tk.rotZKeys);
    }
}

void addTextKeysTrack(const NiTextKeyExtraData* tkData, float startT, float stopT, std::vector<SceneAnimationTrack>& outTracks) {
    if (!tkData || tkData->textKeys.empty()) return;
    SceneAnimationTrack tr;
    tr.kind = AnimTrackKind::TextKeys;
    tr.name = "Text Keys";
    tr.startTime = startT;
    tr.stopTime = stopT;
    tr.flags = 0x0008;
    for (const auto& tk : tkData->textKeys) {
        tr.keys.push_back({ tk.time, 0.0f, 0.0f, 0.0f, false, tk.value });
    }
    outTracks.push_back(std::move(tr));
}

} // namespace

bool KfLoader::loadIntoScene(const std::string& kfPath, SceneData& scene, std::string& outError) {
    outError.clear();
    if (scene.nodeNameToBlockIndex.empty()) {
        outError = "Load a .nif character model first before attaching a .kf animation.";
        return false;
    }

    try {
        NiFile kf(kfPath);
        std::vector<SceneAnimationTrack> newTracks;
        std::string clipName = fs::path(kfPath).stem().string();
        float startTime = 0.0f;
        float stopTime = 1.0f;
        uint32_t cycleType = 0;
        float frequency = 1.0f;
        int boundCount = 0;

        for (size_t i = 0; i < kf.blocks.size(); ++i) {
            auto& blk = kf.blocks[i];
            if (!blk) continue;

            if (auto seqData = std::dynamic_pointer_cast<NiSequenceData>(blk)) {
                if (!seqData->name.empty()) clipName = seqData->name;
                startTime = 0.0f;
                stopTime = std::max(seqData->duration, 0.01f);
                cycleType = seqData->cycleType;
                frequency = (std::isfinite(seqData->frequency) && seqData->frequency > 0.0f) ? seqData->frequency : 1.0f;
                uint16_t ctrlFlags = static_cast<uint16_t>(0x0008u | ((cycleType & 0x3u) << 1));

                if (seqData->textKeys.value >= 0 && static_cast<size_t>(seqData->textKeys.value) < kf.blocks.size()) {
                    if (auto tkd = std::dynamic_pointer_cast<NiTextKeyExtraData>(kf.blocks[seqData->textKeys.value])) {
                        addTextKeysTrack(tkd.get(), startTime, stopTime, newTracks);
                    }
                }

                for (int32_t evalIdx : seqData->evaluators) {
                    if (evalIdx < 0 || static_cast<size_t>(evalIdx) >= kf.blocks.size() || !kf.blocks[evalIdx]) continue;
                    auto& evalBlk = kf.blocks[evalIdx];

                    if (auto bsEval = std::dynamic_pointer_cast<NiBSplineCompTransformEvaluator>(evalBlk)) {
                        if (!bsEval->ctrlType.empty() && bsEval->ctrlType != "NiTransformController") continue;
                        auto it = scene.nodeNameToBlockIndex.find(bsEval->avObjectName);
                        if (it == scene.nodeNameToBlockIndex.end()) continue;

                        SceneAnimationTrack tr;
                        tr.kind = AnimTrackKind::Transform;
                        tr.name = bsEval->avObjectName + " (KF B-Spline)";
                        tr.targetName = bsEval->avObjectName;
                        tr.targetBlockIndex = it->second;
                        tr.blockIndex = evalIdx;
                        tr.flags = ctrlFlags;
                        tr.frequency = frequency;
                        tr.startTime = bsEval->startTime;
                        tr.stopTime = (bsEval->stopTime > bsEval->startTime) ? bsEval->stopTime : stopTime;

                        const NiBSplineData* spData = (bsEval->splineData.value >= 0 && static_cast<size_t>(bsEval->splineData.value) < kf.blocks.size())
                            ? std::dynamic_pointer_cast<NiBSplineData>(kf.blocks[bsEval->splineData.value]).get() : nullptr;
                        const NiBSplineBasisData* baData = (bsEval->basisData.value >= 0 && static_cast<size_t>(bsEval->basisData.value) < kf.blocks.size())
                            ? std::dynamic_pointer_cast<NiBSplineBasisData>(kf.blocks[bsEval->basisData.value]).get() : nullptr;

                        sampleBSplineTransformToTrack(spData, baData, bsEval->transform,
                            bsEval->translationHandle, bsEval->translationOffset, bsEval->translationHalfRange,
                            bsEval->rotationHandle, bsEval->rotationOffset, bsEval->rotationHalfRange,
                            bsEval->scaleHandle, bsEval->scaleOffset, bsEval->scaleHalfRange,
                            tr.startTime, tr.stopTime, tr);
                        if (tr.transformKeys.hasAnyKeys() || tr.transformKeys.hasPosePos || tr.transformKeys.hasPoseRot || tr.transformKeys.hasPoseScale) {
                            newTracks.push_back(std::move(tr));
                            ++boundCount;
                        }
                    }
                    else if (auto tEval = std::dynamic_pointer_cast<NiTransformEvaluator>(evalBlk)) {
                        if (!tEval->ctrlType.empty() && tEval->ctrlType != "NiTransformController") continue;
                        auto it = scene.nodeNameToBlockIndex.find(tEval->avObjectName);
                        if (it == scene.nodeNameToBlockIndex.end()) continue;

                        SceneAnimationTrack tr;
                        tr.kind = AnimTrackKind::Transform;
                        tr.name = tEval->avObjectName + " (KF)";
                        tr.targetName = tEval->avObjectName;
                        tr.targetBlockIndex = it->second;
                        tr.blockIndex = evalIdx;
                        tr.flags = ctrlFlags;
                        tr.frequency = frequency;
                        tr.startTime = startTime;
                        tr.stopTime = stopTime;

                        const NiTransformData* td = (tEval->data.value >= 0 && static_cast<size_t>(tEval->data.value) < kf.blocks.size())
                            ? std::dynamic_pointer_cast<NiTransformData>(kf.blocks[tEval->data.value]).get() : nullptr;
                        fillTransformDataToTrack(td, tEval->transform, tr);
                        if (tr.transformKeys.hasAnyKeys() || tr.transformKeys.hasPosePos || tr.transformKeys.hasPoseRot || tr.transformKeys.hasPoseScale) {
                            newTracks.push_back(std::move(tr));
                            ++boundCount;
                        }
                    }
                }
                break;
            }
            else if (auto cs = std::dynamic_pointer_cast<NiControllerSequence>(blk)) {
                if (!cs->name.empty()) clipName = cs->name;
                startTime = cs->startTime;
                stopTime = (cs->stopTime > cs->startTime) ? cs->stopTime : (startTime + 1.0f);
                cycleType = cs->cycleType;
                frequency = (std::isfinite(cs->frequency) && cs->frequency > 0.0f) ? cs->frequency : 1.0f;
                uint16_t ctrlFlags = static_cast<uint16_t>(0x0008u | ((cycleType & 0x3u) << 1));

                if (cs->textKeys.value >= 0 && static_cast<size_t>(cs->textKeys.value) < kf.blocks.size()) {
                    if (auto tkd = std::dynamic_pointer_cast<NiTextKeyExtraData>(kf.blocks[cs->textKeys.value])) {
                        addTextKeysTrack(tkd.get(), startTime, stopTime, newTracks);
                    }
                }

                for (const auto& cb : cs->controlledBlocks) {
                    if (cb.interpolator < 0 || static_cast<size_t>(cb.interpolator) >= kf.blocks.size() || !kf.blocks[cb.interpolator]) continue;
                    if (!cb.controllerType.empty() && cb.controllerType != "NiTransformController") continue;
                    auto it = scene.nodeNameToBlockIndex.find(cb.nodeName);
                    if (it == scene.nodeNameToBlockIndex.end()) continue;

                    auto& interpBlk = kf.blocks[cb.interpolator];
                    if (auto bsInterp = std::dynamic_pointer_cast<NiBSplineCompTransformInterpolator>(interpBlk)) {
                        SceneAnimationTrack tr;
                        tr.kind = AnimTrackKind::Transform;
                        tr.name = cb.nodeName + " (KF B-Spline)";
                        tr.targetName = cb.nodeName;
                        tr.targetBlockIndex = it->second;
                        tr.blockIndex = cb.interpolator;
                        tr.flags = ctrlFlags;
                        tr.frequency = frequency;
                        tr.startTime = bsInterp->startTime;
                        tr.stopTime = (bsInterp->stopTime > bsInterp->startTime) ? bsInterp->stopTime : stopTime;

                        const NiBSplineData* spData = (bsInterp->splineData.value >= 0 && static_cast<size_t>(bsInterp->splineData.value) < kf.blocks.size())
                            ? std::dynamic_pointer_cast<NiBSplineData>(kf.blocks[bsInterp->splineData.value]).get() : nullptr;
                        const NiBSplineBasisData* baData = (bsInterp->basisData.value >= 0 && static_cast<size_t>(bsInterp->basisData.value) < kf.blocks.size())
                            ? std::dynamic_pointer_cast<NiBSplineBasisData>(kf.blocks[bsInterp->basisData.value]).get() : nullptr;

                        sampleBSplineTransformToTrack(spData, baData, bsInterp->transform,
                            bsInterp->translationHandle, bsInterp->translationOffset, bsInterp->translationHalfRange,
                            bsInterp->rotationHandle, bsInterp->rotationOffset, bsInterp->rotationHalfRange,
                            bsInterp->scaleHandle, bsInterp->scaleOffset, bsInterp->scaleHalfRange,
                            tr.startTime, tr.stopTime, tr);
                        if (tr.transformKeys.hasAnyKeys() || tr.transformKeys.hasPosePos || tr.transformKeys.hasPoseRot || tr.transformKeys.hasPoseScale) {
                            newTracks.push_back(std::move(tr));
                            ++boundCount;
                        }
                    }
                    else if (auto tInterp = std::dynamic_pointer_cast<NiTransformInterpolator>(interpBlk)) {
                        SceneAnimationTrack tr;
                        tr.kind = AnimTrackKind::Transform;
                        tr.name = cb.nodeName + " (KF)";
                        tr.targetName = cb.nodeName;
                        tr.targetBlockIndex = it->second;
                        tr.blockIndex = cb.interpolator;
                        tr.flags = ctrlFlags;
                        tr.frequency = frequency;
                        tr.startTime = startTime;
                        tr.stopTime = stopTime;

                        const NiTransformData* td = (tInterp->data.value >= 0 && static_cast<size_t>(tInterp->data.value) < kf.blocks.size())
                            ? std::dynamic_pointer_cast<NiTransformData>(kf.blocks[tInterp->data.value]).get() : nullptr;
                        fillTransformDataToTrack(td, tInterp->transform, tr);
                        if (tr.transformKeys.hasAnyKeys() || tr.transformKeys.hasPosePos || tr.transformKeys.hasPoseRot || tr.transformKeys.hasPoseScale) {
                            newTracks.push_back(std::move(tr));
                            ++boundCount;
                        }
                    }
                }
                break;
            }
        }

        if (boundCount == 0) {
            outError = "No bone/node tracks in '" + clipName + "' matched any node in the loaded .nif.";
            return false;
        }

        scene.animations.tracks = std::move(newTracks);
        scene.animations.startTime = startTime;
        scene.animations.stopTime = stopTime;
        scene.animations.duration = std::max(stopTime - startTime, 0.01f);
        scene.animations.currentTime = startTime;
        scene.animations.playing = true;
        scene.animations.hasPlayed = true;
        scene.animations.scrubbing = false;
        scene.animations.hasExternalClip = true;
        scene.animations.externalClipName = clipName;
        scene.animations.externalClipPath = kfPath;
        ++scene.animations.animVersion;
        return true;
    }
    catch (const std::exception& e) {
        outError = std::string("Failed to load KF: ") + e.what();
        return false;
    }
}

void KfLoader::restoreEmbeddedTracks(SceneData& scene) {
    scene.animations.tracks = scene.animations.embeddedTracks;
    scene.animations.startTime = scene.animations.embeddedStartTime;
    scene.animations.stopTime = scene.animations.embeddedStopTime;
    scene.animations.duration = scene.animations.embeddedDuration;
    scene.animations.currentTime = scene.animations.startTime;
    scene.animations.playing = false;
    scene.animations.hasPlayed = false;
    scene.animations.scrubbing = false;
    scene.animations.hasExternalClip = false;
    scene.animations.externalClipName.clear();
    scene.animations.externalClipPath.clear();
    ++scene.animations.animVersion;
}
