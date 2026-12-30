#include "core/submix_graph.h"
#include "core/math_spatial.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace fo4_spatial {

namespace {

constexpr uint32_t kMaxGraphDepth = 16u;
constexpr float kOverflowHysteresisBoost = 1.15f;

bool ContainsCaseInsensitive(const std::wstring& haystack, const std::wstring& needle) noexcept {
    if (needle.empty() || haystack.size() < needle.size()) {
        return false;
    }
    const size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (std::towlower(haystack[i + j]) != std::towlower(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

float SanitizeGain(float v) noexcept {
    if (!std::isfinite(v) || v < 0.0f) {
        return 0.0f;
    }
    return v;
}

float AverageChannelVolumes(const std::vector<float>& vols) noexcept {
    if (vols.empty()) {
        return 1.0f;
    }
    float sum = 0.0f;
    for (float v : vols) {
        sum += SanitizeGain(v);
    }
    return sum / static_cast<float>(vols.size());
}

} // namespace

EffectClassification ClassifyEffect(const EffectGuid& clsid, const std::wstring& friendlyName) noexcept {
    if (clsid == kClsidAudioVolumeMeter27 ||
        clsid == kClsidAudioVolumeMeter29 ||
        ContainsCaseInsensitive(friendlyName, L"volumemeter")) {
        return EffectClassification{true, false, false};
    }

    if (clsid == kClsidAudioReverb27 ||
        clsid == kClsidAudioReverb20 ||
        clsid == kClsidAudioReverb29 ||
        clsid == kClsidFxReverb27 ||
        clsid == kClsidFxReverb29 ||
        ContainsCaseInsensitive(friendlyName, L"reverb")) {
        return EffectClassification{false, true, true};
    }

    return EffectClassification{false, false, true};
}

void SubmixGraph::SetSpatialActive(bool active, std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (spatialActive_ != active) {
        spatialActive_ = active;
        RecomputeAndPublishLocked(outTransitions);
    }
}

void SubmixGraph::SetDynamicBudget(uint32_t maxDynamicSlots, std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (dynamicBudget_ != maxDynamicSlots) {
        dynamicBudget_ = maxDynamicSlots;
        RecomputeAndPublishLocked(outTransitions);
    }
}

void SubmixGraph::SetStereoEmitterMode(StereoEmitterMode mode, std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stereoEmitterMode_ != mode) {
        stereoEmitterMode_ = mode;
        RecomputeAndPublishLocked(outTransitions);
    }
}

void SubmixGraph::SetBypassEffectSubmixes(bool bypass, std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (bypassEffectSubmixes_ != bypass) {
        bypassEffectSubmixes_ = bypass;
        RecomputeAndPublishLocked(outTransitions);
    }
}

void SubmixGraph::AddVoice(
    uint64_t voiceId,
    VoiceKind kind,
    uint32_t channelCount,
    Seqlock<VoiceSnapshot>* snapshotTarget) {
    std::lock_guard<std::mutex> lock(mutex_);
    VoiceNode node{};
    node.id = voiceId;
    node.kind = kind;
    node.channelCount = (channelCount == 0u) ? 1u : channelCount;
    node.volume = 1.0f;
    node.channelVolumes.assign(node.channelCount, 1.0f);
    node.snapshotTarget = snapshotTarget;
    node.lastSnapshot.voiceId = voiceId;
    node.lastSnapshot.channelCount = node.channelCount;

    if (kind == VoiceKind::Mastering) {
        masteringVoiceId_ = voiceId;
    }

    if (snapshotTarget != nullptr) {
        snapshotTarget->Store(node.lastSnapshot);
    }
    nodes_[voiceId] = std::move(node);
}

void SubmixGraph::RemoveVoice(uint64_t voiceId, std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(voiceId);
    if (it == nodes_.end()) {
        return;
    }

    if (it->second.kind == VoiceKind::Mastering && masteringVoiceId_ == voiceId) {
        masteringVoiceId_ = 0u;
    }

    if (it->second.snapshotTarget != nullptr) {
        VoiceSnapshot cleared{};
        cleared.voiceId = voiceId;
        cleared.promoted = false;
        it->second.snapshotTarget->Store(cleared);
    }

    nodes_.erase(it);

    pendingOps_.erase(
        std::remove_if(pendingOps_.begin(), pendingOps_.end(), [voiceId](const DeferredOp& op) {
            return op.voiceId == voiceId;
        }),
        pendingOps_.end());

    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::SetOutputVoices(
    uint64_t voiceId,
    const std::vector<SendDescriptor>& sends,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(voiceId);
    if (it == nodes_.end()) {
        return;
    }

    VoiceNode& node = it->second;
    node.sends.clear();
    node.sends.reserve(sends.size());
    for (const auto& s : sends) {
        SendEdge edge{};
        edge.destVoiceId = s.destVoiceId;
        edge.useFilter = s.useFilter;
        edge.edgeMatrixGain = 1.0f;
        node.sends.push_back(edge);
    }

    // If dryDestVoiceId is no longer in the send list, clear 3D binding cleanly
    if (node.kind == VoiceKind::Source && node.is3D) {
        bool stillPresent = false;
        if (node.sends.empty()) {
            stillPresent = (node.dryDestVoiceId == masteringVoiceId_ || node.dryDestVoiceId == 0u);
        } else {
            for (const auto& e : node.sends) {
                if (e.destVoiceId == node.dryDestVoiceId) {
                    stillPresent = true;
                    break;
                }
            }
        }
        if (!stillPresent) {
            node.is3D = false;
            node.dryDestVoiceId = 0u;
            node.dryGain[0] = 0.0f;
            node.dryGain[1] = 0.0f;
        }
    }
    node.defaultOutputFilter = FilterParams{};

    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::SetEffectChain(
    uint64_t voiceId,
    const std::vector<EffectSlotDesc>& effects,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(voiceId);
    if (it == nodes_.end()) {
        return;
    }
    it->second.effects = effects;
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::SetVolume(
    uint64_t voiceId,
    float volume,
    uint32_t operationSet,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    DeferredOp op{};
    op.operationSet = operationSet;
    op.kind = DeferredOpKind::SetVolume;
    op.voiceId = voiceId;
    op.volume = SanitizeGain(volume);

    if (operationSet != kXAudio2CommitNow) {
        pendingOps_.push_back(std::move(op));
        return;
    }
    ApplyDeferredOpLocked(op);
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::SetChannelVolumes(
    uint64_t voiceId,
    const std::vector<float>& channelVolumes,
    uint32_t operationSet,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    DeferredOp op{};
    op.operationSet = operationSet;
    op.kind = DeferredOpKind::SetChannelVolumes;
    op.voiceId = voiceId;
    op.channelVolumes = channelVolumes;

    if (operationSet != kXAudio2CommitNow) {
        pendingOps_.push_back(std::move(op));
        return;
    }
    ApplyDeferredOpLocked(op);
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::EnableEffect(
    uint64_t voiceId,
    uint32_t effectIndex,
    uint32_t operationSet,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    DeferredOp op{};
    op.operationSet = operationSet;
    op.kind = DeferredOpKind::EnableEffect;
    op.voiceId = voiceId;
    op.effectIndex = effectIndex;

    if (operationSet != kXAudio2CommitNow) {
        pendingOps_.push_back(std::move(op));
        return;
    }
    ApplyDeferredOpLocked(op);
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::DisableEffect(
    uint64_t voiceId,
    uint32_t effectIndex,
    uint32_t operationSet,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    DeferredOp op{};
    op.operationSet = operationSet;
    op.kind = DeferredOpKind::DisableEffect;
    op.voiceId = voiceId;
    op.effectIndex = effectIndex;

    if (operationSet != kXAudio2CommitNow) {
        pendingOps_.push_back(std::move(op));
        return;
    }
    ApplyDeferredOpLocked(op);
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::SetSubmixOutputMatrix(
    uint64_t submixVoiceId,
    uint64_t destVoiceId,
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    uint32_t operationSet,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    DeferredOp op{};
    op.operationSet = operationSet;
    op.kind = DeferredOpKind::SetSubmixMatrix;
    op.voiceId = submixVoiceId;
    op.destVoiceId = destVoiceId;
    op.edgeMatrixGain = ExtractDryGainL1Average(matrix, srcCh, dstCh, lfeIdx);

    if (operationSet != kXAudio2CommitNow) {
        pendingOps_.push_back(std::move(op));
        return;
    }
    ApplyDeferredOpLocked(op);
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::SetSource3DState(
    uint64_t sourceVoiceId,
    uint64_t dryDestVoiceId,
    const Vec3 channelPosRH[2],
    const float dryGain[2],
    uint32_t operationSet,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    DeferredOp op{};
    op.operationSet = operationSet;
    op.kind = DeferredOpKind::SetSource3D;
    op.voiceId = sourceVoiceId;
    op.destVoiceId = dryDestVoiceId;
    if (channelPosRH != nullptr) {
        op.channelPosRH[0] = channelPosRH[0];
        op.channelPosRH[1] = channelPosRH[1];
    }
    if (dryGain != nullptr) {
        op.dryGain[0] = SanitizeGain(dryGain[0]);
        op.dryGain[1] = SanitizeGain(dryGain[1]);
    }

    if (operationSet != kXAudio2CommitNow) {
        pendingOps_.push_back(std::move(op));
        return;
    }
    ApplyDeferredOpLocked(op);
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::ClearSource3DState(
    uint64_t sourceVoiceId,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(sourceVoiceId);
    if (it == nodes_.end()) {
        return;
    }
    it->second.is3D = false;
    it->second.dryDestVoiceId = 0u;
    it->second.dryGain[0] = 0.0f;
    it->second.dryGain[1] = 0.0f;
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::SetOutputFilterParameters(
    uint64_t sourceVoiceId,
    uint64_t destVoiceId,
    const FilterParams& filter,
    uint32_t operationSet,
    std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    DeferredOp op{};
    op.operationSet = operationSet;
    op.kind = DeferredOpKind::SetOutputFilter;
    op.voiceId = sourceVoiceId;
    op.destVoiceId = destVoiceId;
    op.filter = filter;

    if (operationSet != kXAudio2CommitNow) {
        pendingOps_.push_back(std::move(op));
        return;
    }
    ApplyDeferredOpLocked(op);
    RecomputeAndPublishLocked(outTransitions);
}

void SubmixGraph::CommitChanges(uint32_t operationSet, std::vector<PromotionTransition>& outTransitions) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pendingOps_.empty()) {
        return;
    }

    bool appliedAny = false;
    if (operationSet == kXAudio2CommitAll) {
        for (const auto& op : pendingOps_) {
            ApplyDeferredOpLocked(op);
            appliedAny = true;
        }
        pendingOps_.clear();
    } else {
        std::vector<DeferredOp> remaining;
        remaining.reserve(pendingOps_.size());
        for (auto& op : pendingOps_) {
            if (op.operationSet == operationSet) {
                ApplyDeferredOpLocked(op);
                appliedAny = true;
            } else {
                remaining.push_back(std::move(op));
            }
        }
        pendingOps_ = std::move(remaining);
    }

    if (appliedAny) {
        RecomputeAndPublishLocked(outTransitions);
    }
}

uint64_t SubmixGraph::ResolveDestinationVoice(uint64_t voiceId, uint64_t requestedDestId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return ResolveDestinationLocked(voiceId, requestedDestId);
}

SubmixDestFlags SubmixGraph::GetDestinationFlags(uint64_t destVoiceId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    uint64_t visited[kMaxGraphDepth] = {};
    const uint64_t resolved = (destVoiceId == 0u) ? masteringVoiceId_ : destVoiceId;
    const PathEval eval = EvaluatePathToMasterLocked(resolved, visited, 0u);
    return SubmixDestFlags{eval.hasReverb, eval.hasAudibleFx};
}

VoiceSnapshot SubmixGraph::GetLiveSnapshot(uint64_t sourceVoiceId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(sourceVoiceId);
    if (it == nodes_.end()) {
        return VoiceSnapshot{};
    }
    return it->second.lastSnapshot;
}

uint64_t SubmixGraph::ResolveDestinationLocked(uint64_t voiceId, uint64_t requestedDestId) const {
    if (requestedDestId != 0u) {
        return requestedDestId;
    }
    auto it = nodes_.find(voiceId);
    if (it != nodes_.end() && !it->second.sends.empty()) {
        return it->second.sends.front().destVoiceId;
    }
    return masteringVoiceId_;
}

SubmixGraph::PathEval SubmixGraph::EvaluatePathToMasterLocked(
    uint64_t startVoiceId,
    uint64_t* visited,
    uint32_t depth) const {
    if (startVoiceId == 0u || depth >= kMaxGraphDepth) {
        return PathEval{0.0f, false, false, false};
    }

    for (uint32_t i = 0; i < depth; ++i) {
        if (visited[i] == startVoiceId) {
            return PathEval{0.0f, false, false, false};
        }
    }

    auto it = nodes_.find(startVoiceId);
    if (it == nodes_.end()) {
        return PathEval{0.0f, false, false, false};
    }

    const VoiceNode& node = it->second;
    bool nodeReverb = false;
    bool nodeAudibleFx = false;
    for (const auto& fx : node.effects) {
        if (!fx.enabled) {
            continue;
        }
        if (fx.classification.isReverb) {
            nodeReverb = true;
        } else if (!fx.classification.isMeter && fx.classification.hasAudibleEffect) {
            nodeAudibleFx = true;
        }
    }

    const float nodeScale = SanitizeGain(node.volume) * AverageChannelVolumes(node.channelVolumes);

    if (node.kind == VoiceKind::Mastering) {
        return PathEval{nodeScale, nodeReverb, nodeAudibleFx, true};
    }

    visited[depth] = startVoiceId;

    if (node.sends.empty()) {
        if (masteringVoiceId_ == 0u) {
            return PathEval{0.0f, nodeReverb, nodeAudibleFx, false};
        }
        PathEval sub = EvaluatePathToMasterLocked(masteringVoiceId_, visited, depth + 1u);
        if (!sub.reachedMaster) {
            return PathEval{0.0f, nodeReverb || sub.hasReverb, nodeAudibleFx || sub.hasAudibleFx, false};
        }
        return PathEval{
            nodeScale * sub.gain,
            nodeReverb || sub.hasReverb,
            nodeAudibleFx || sub.hasAudibleFx,
            true};
    }

    float dryGainSum = 0.0f;
    bool anyDryReached = false;
    bool anyDryAudibleFx = false;
    bool anyReverb = false;

    for (const auto& edge : node.sends) {
        const uint64_t nextId = (edge.destVoiceId == 0u) ? masteringVoiceId_ : edge.destVoiceId;
        PathEval sub = EvaluatePathToMasterLocked(nextId, visited, depth + 1u);
        if (sub.hasReverb) {
            anyReverb = true;
            continue;
        }
        if (sub.reachedMaster) {
            anyDryReached = true;
            dryGainSum += SanitizeGain(edge.edgeMatrixGain) * sub.gain;
            anyDryAudibleFx = anyDryAudibleFx || sub.hasAudibleFx;
        }
    }

    if (anyDryReached) {
        return PathEval{
            nodeScale * dryGainSum,
            nodeReverb,
            nodeAudibleFx || anyDryAudibleFx,
            true};
    }

    return PathEval{0.0f, nodeReverb || anyReverb, nodeAudibleFx || anyReverb, false};
}

void SubmixGraph::ApplyDeferredOpLocked(const DeferredOp& op) {
    auto it = nodes_.find(op.voiceId);
    if (it == nodes_.end()) {
        return;
    }
    VoiceNode& node = it->second;

    switch (op.kind) {
        case DeferredOpKind::SetVolume:
            node.volume = SanitizeGain(op.volume);
            break;
        case DeferredOpKind::SetChannelVolumes:
            node.channelVolumes = op.channelVolumes;
            break;
        case DeferredOpKind::EnableEffect:
            if (op.effectIndex < node.effects.size()) {
                node.effects[op.effectIndex].enabled = true;
            }
            break;
        case DeferredOpKind::DisableEffect:
            if (op.effectIndex < node.effects.size()) {
                node.effects[op.effectIndex].enabled = false;
            }
            break;
        case DeferredOpKind::SetSubmixMatrix: {
            const uint64_t resolvedDest = ResolveDestinationLocked(op.voiceId, op.destVoiceId);
            if (node.sends.empty() && resolvedDest != 0u) {
                node.sends.push_back(SendEdge{resolvedDest, false, SanitizeGain(op.edgeMatrixGain)});
            } else {
                for (auto& edge : node.sends) {
                    if (edge.destVoiceId == resolvedDest) {
                        edge.edgeMatrixGain = SanitizeGain(op.edgeMatrixGain);
                        break;
                    }
                }
            }
            break;
        }
        case DeferredOpKind::SetSource3D: {
            const uint64_t resolvedDest = ResolveDestinationLocked(op.voiceId, op.destVoiceId);
            node.is3D = true;
            node.dryDestVoiceId = resolvedDest;
            node.channelPosRH[0] = op.channelPosRH[0];
            node.channelPosRH[1] = op.channelPosRH[1];
            node.dryGain[0] = SanitizeGain(op.dryGain[0]);
            node.dryGain[1] = SanitizeGain(op.dryGain[1]);
            break;
        }
        case DeferredOpKind::SetOutputFilter: {
            const uint64_t resolvedDest = ResolveDestinationLocked(op.voiceId, op.destVoiceId);
            if (node.sends.empty()) {
                node.defaultOutputFilter = op.filter;
            } else {
                for (auto& edge : node.sends) {
                    if (edge.destVoiceId == resolvedDest) {
                        if (edge.useFilter) {
                            edge.outputFilter = op.filter;
                        }
                        break;
                    }
                }
            }
            break;
        }
    }
}

void SubmixGraph::RecomputeAndPublishLocked(std::vector<PromotionTransition>& outTransitions) {
    struct SourceEval {
        VoiceNode* node = nullptr;
        uint64_t resolvedDryDest = 0;
        float effGain[2] = {0.0f, 0.0f};
        bool eligible = false;
        uint32_t slotCost = 1;
        float rankScore = 0.0f;
        bool newPromoted = false;
    };

    std::vector<SourceEval> evals;
    evals.reserve(nodes_.size());

    for (auto& kv : nodes_) {
        VoiceNode& node = kv.second;
        if (node.kind != VoiceKind::Source) {
            continue;
        }

        SourceEval ev{};
        ev.node = &node;
        ev.resolvedDryDest = ResolveDestinationLocked(node.id, node.dryDestVoiceId);

        uint64_t visited[kMaxGraphDepth] = {};
        const PathEval path = EvaluatePathToMasterLocked(ev.resolvedDryDest, visited, 0u);

        const float srcVol = SanitizeGain(node.volume);
        const float ch0 = (!node.channelVolumes.empty()) ? SanitizeGain(node.channelVolumes[0]) : 1.0f;
        const float ch1 = (node.channelVolumes.size() > 1u) ? SanitizeGain(node.channelVolumes[1]) : ch0;

        ev.effGain[0] = srcVol * ch0 * SanitizeGain(node.dryGain[0]) * path.gain;
        ev.effGain[1] = srcVol * ch1 * SanitizeGain(node.dryGain[1]) * path.gain;

        const bool stereoBlockedByMode =
            (node.channelCount == 2u && stereoEmitterMode_ == StereoEmitterMode::Bed);
        const bool fxBlocked = path.hasAudibleFx && !bypassEffectSubmixes_;

        ev.eligible = spatialActive_ &&
            (dynamicBudget_ > 0u) &&
            node.is3D &&
            (node.channelCount >= 1u && node.channelCount <= 2u) &&
            !stereoBlockedByMode &&
            path.reachedMaster &&
            !path.hasReverb &&
            !fxBlocked;

        ev.slotCost = (node.channelCount == 2u && stereoEmitterMode_ == StereoEmitterMode::Split) ? 2u : 1u;
        const float rawScore = std::max(ev.effGain[0], ev.effGain[1]);
        ev.rankScore = node.currentlyPromoted ? (rawScore * kOverflowHysteresisBoost) : rawScore;
        evals.push_back(ev);
    }

    // Rank eligible candidates by descending hysteresis-adjusted score
    std::vector<size_t> order;
    order.reserve(evals.size());
    for (size_t i = 0; i < evals.size(); ++i) {
        if (evals[i].eligible) {
            order.push_back(i);
        }
    }

    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const SourceEval& ea = evals[a];
        const SourceEval& eb = evals[b];
        if (ea.rankScore != eb.rankScore) {
            return ea.rankScore > eb.rankScore;
        }
        if (ea.node->currentlyPromoted != eb.node->currentlyPromoted) {
            return ea.node->currentlyPromoted;
        }
        return ea.node->id < eb.node->id;
    });

    uint32_t usedSlots = 0u;
    for (size_t idx : order) {
        SourceEval& ev = evals[idx];
        if (usedSlots + ev.slotCost <= dynamicBudget_) {
            ev.newPromoted = true;
            usedSlots += ev.slotCost;
        }
    }

    for (auto& ev : evals) {
        VoiceNode& node = *ev.node;
        if (!node.currentlyPromoted && ev.newPromoted) {
            outTransitions.push_back(PromotionTransition{
                node.id,
                ev.resolvedDryDest,
                PromotionAction::ZeroNonLfeMatrix});
        } else if (node.currentlyPromoted && !ev.newPromoted) {
            outTransitions.push_back(PromotionTransition{
                node.id,
                ev.resolvedDryDest,
                PromotionAction::RestoreMatrix});
        }
        node.currentlyPromoted = ev.newPromoted;

        VoiceSnapshot snap{};
        snap.voiceId = node.id;
        snap.promoted = ev.newPromoted;
        snap.stereoMode = stereoEmitterMode_;
        snap.channelCount = node.channelCount;
        snap.channelPosRH[0] = node.channelPosRH[0];
        snap.channelPosRH[1] = node.channelPosRH[1];
        snap.channelGain[0] = ev.effGain[0];
        snap.channelGain[1] = ev.effGain[1];
        if (node.sends.empty()) {
            snap.outputFilter = node.defaultOutputFilter;
        } else {
            FilterParams dryFilter{};
            for (const auto& edge : node.sends) {
                if (edge.destVoiceId == ev.resolvedDryDest) {
                    dryFilter = edge.outputFilter;
                    break;
                }
            }
            snap.outputFilter = dryFilter;
        }

        node.lastSnapshot = snap;
        if (node.snapshotTarget != nullptr) {
            node.snapshotTarget->Store(snap);
        }
    }
}

} // namespace fo4_spatial
