#pragma once

#include "core/types.h"
#include "core/voice_snapshot.h"

#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace fo4_spatial {

constexpr uint32_t kXAudio2CommitNow = 0u;
constexpr uint32_t kXAudio2CommitAll = 0u;

struct EffectGuid {
    uint32_t data1 = 0;
    uint16_t data2 = 0;
    uint16_t data3 = 0;
    std::array<uint8_t, 8> data4{};

    bool operator==(const EffectGuid& o) const noexcept {
        return data1 == o.data1 && data2 == o.data2 && data3 == o.data3 && data4 == o.data4;
    }
};

// Known XAudio2 / XAPOFX CLSIDs
constexpr EffectGuid kClsidAudioVolumeMeter27{
    0xCAC1105Fu, 0x619Bu, 0x4D04u, {0x83u, 0x1Au, 0x44u, 0xE1u, 0xCBu, 0xF1u, 0x2Du, 0x57u}};
constexpr EffectGuid kClsidAudioVolumeMeter29{
    0x4FC3B166u, 0x972Au, 0x40CFu, {0xBCu, 0x37u, 0x7Du, 0xB0u, 0x3Du, 0xB2u, 0xFBu, 0xA3u}};
constexpr EffectGuid kClsidAudioReverb27{
    0x6A93130Eu, 0x1D53u, 0x41D1u, {0xA9u, 0xCFu, 0xE7u, 0x58u, 0x80u, 0x0Bu, 0xB1u, 0x79u}};
constexpr EffectGuid kClsidAudioReverb20{
    0x6F6EA3A9u, 0x2CF5u, 0x41CFu, {0x91u, 0xC1u, 0x21u, 0x70u, 0xB1u, 0x54u, 0x00u, 0x63u}};
constexpr EffectGuid kClsidAudioReverb29{
    0xC2633B16u, 0x471Bu, 0x4498u, {0xB8u, 0xC5u, 0x4Fu, 0x09u, 0x59u, 0xE2u, 0xECu, 0x09u}};
constexpr EffectGuid kClsidFxReverb27{
    0x6CE3B584u, 0x19B6u, 0x45C4u, {0xB6u, 0x18u, 0x0Bu, 0x28u, 0xF0u, 0x1Eu, 0x85u, 0x3Du}};
constexpr EffectGuid kClsidFxReverb29{
    0x7D9ACA56u, 0xCB68u, 0x4807u, {0xB6u, 0x32u, 0xB1u, 0x37u, 0x35u, 0x2Eu, 0x85u, 0x96u}};

struct EffectClassification {
    bool isMeter = false;
    bool isReverb = false;
    bool hasAudibleEffect = false;
};

EffectClassification ClassifyEffect(const EffectGuid& clsid, const std::wstring& friendlyName) noexcept;

enum class VoiceKind : uint8_t {
    Mastering = 0,
    Submix = 1,
    Source = 2,
};

struct EffectSlotDesc {
    bool enabled = true;
    EffectClassification classification{};
};

struct SendDescriptor {
    uint64_t destVoiceId = 0;
    bool useFilter = false;
};

enum class PromotionAction : uint8_t {
    ZeroNonLfeMatrix = 0,
    RestoreMatrix = 1,
};

struct PromotionTransition {
    uint64_t voiceId = 0;
    uint64_t dryDestVoiceId = 0;
    PromotionAction action = PromotionAction::RestoreMatrix;
};

struct SubmixDestFlags {
    bool isReverb = false;
    bool hasAudibleFx = false;
};

// Control-thread send graph, gain chain evaluator, deferred OperationSet staging,
// and dynamic object overflow budget + hysteresis solver.
// Audio thread NEVER touches SubmixGraph; it only reads flat VoiceSnapshot from Seqlock.
class SubmixGraph {
public:
    SubmixGraph() = default;

    void SetSpatialActive(bool active, std::vector<PromotionTransition>& outTransitions);
    void SetDynamicBudget(uint32_t maxDynamicSlots, std::vector<PromotionTransition>& outTransitions);
    void SetStereoEmitterMode(StereoEmitterMode mode, std::vector<PromotionTransition>& outTransitions);
    void SetBypassEffectSubmixes(bool bypass, std::vector<PromotionTransition>& outTransitions);

    void AddVoice(
        uint64_t voiceId,
        VoiceKind kind,
        uint32_t channelCount,
        Seqlock<VoiceSnapshot>* snapshotTarget = nullptr);

    void RemoveVoice(uint64_t voiceId, std::vector<PromotionTransition>& outTransitions);

    void SetOutputVoices(
        uint64_t voiceId,
        const std::vector<SendDescriptor>& sends,
        std::vector<PromotionTransition>& outTransitions);

    void SetEffectChain(
        uint64_t voiceId,
        const std::vector<EffectSlotDesc>& effects,
        std::vector<PromotionTransition>& outTransitions);

    // The 6 OperationSet-capable XAudio2 operations (opSet == 0 commits immediately)
    void SetVolume(
        uint64_t voiceId,
        float volume,
        uint32_t operationSet,
        std::vector<PromotionTransition>& outTransitions);

    void SetChannelVolumes(
        uint64_t voiceId,
        const std::vector<float>& channelVolumes,
        uint32_t operationSet,
        std::vector<PromotionTransition>& outTransitions);

    void EnableEffect(
        uint64_t voiceId,
        uint32_t effectIndex,
        uint32_t operationSet,
        std::vector<PromotionTransition>& outTransitions);

    void DisableEffect(
        uint64_t voiceId,
        uint32_t effectIndex,
        uint32_t operationSet,
        std::vector<PromotionTransition>& outTransitions);

    // For SubmixVoice: updates edge matrix scalar gain (destVoiceId == 0 resolves sole send / master).
    // For SourceVoice: updates 3D dry send state (dryDestVoiceId, posRH, dryGain).
    void SetSubmixOutputMatrix(
        uint64_t submixVoiceId,
        uint64_t destVoiceId,
        const float* matrix,
        uint32_t srcCh,
        uint32_t dstCh,
        int32_t lfeIdx,
        uint32_t operationSet,
        std::vector<PromotionTransition>& outTransitions);

    void SetSource3DState(
        uint64_t sourceVoiceId,
        uint64_t dryDestVoiceId,
        const Vec3 channelPosRH[2],
        const float dryGain[2],
        uint32_t operationSet,
        std::vector<PromotionTransition>& outTransitions);

    void ClearSource3DState(
        uint64_t sourceVoiceId,
        std::vector<PromotionTransition>& outTransitions);

    void SetOutputFilterParameters(
        uint64_t sourceVoiceId,
        uint64_t destVoiceId,
        const FilterParams& filter,
        uint32_t operationSet,
        std::vector<PromotionTransition>& outTransitions);

    // Commits staged operations for `operationSet`, or ALL staged operations when `operationSet == 0` (XAUDIO2_COMMIT_ALL).
    void CommitChanges(uint32_t operationSet, std::vector<PromotionTransition>& outTransitions);

    // Resolves pDestinationVoice == 0 to sole output voice (or active MasteringVoice).
    uint64_t ResolveDestinationVoice(uint64_t voiceId, uint64_t requestedDestId) const;

    // Returns destination reverb / audible-FX classification (including downstream submix path).
    SubmixDestFlags GetDestinationFlags(uint64_t destVoiceId) const;

    // Queries current live snapshot for a source voice (mainly for tests / diagnostics).
    VoiceSnapshot GetLiveSnapshot(uint64_t sourceVoiceId) const;

private:
    struct SendEdge {
        uint64_t destVoiceId = 0;
        bool useFilter = false;
        float edgeMatrixGain = 1.0f;
        FilterParams outputFilter = {};
    };

    struct VoiceNode {
        uint64_t id = 0;
        VoiceKind kind = VoiceKind::Source;
        uint32_t channelCount = 1;
        float volume = 1.0f;
        std::vector<float> channelVolumes;
        std::vector<SendEdge> sends;
        std::vector<EffectSlotDesc> effects;
        Seqlock<VoiceSnapshot>* snapshotTarget = nullptr;

        // Source-only 3D state
        bool is3D = false;
        uint64_t dryDestVoiceId = 0;
        Vec3 channelPosRH[2] = {};
        float dryGain[2] = {0.0f, 0.0f};
        FilterParams defaultOutputFilter = {};
        bool currentlyPromoted = false;
        VoiceSnapshot lastSnapshot{};
    };

    enum class DeferredOpKind : uint8_t {
        SetVolume,
        SetChannelVolumes,
        EnableEffect,
        DisableEffect,
        SetSubmixMatrix,
        SetSource3D,
        SetOutputFilter,
    };

    struct DeferredOp {
        uint32_t operationSet = 0;
        DeferredOpKind kind = DeferredOpKind::SetVolume;
        uint64_t voiceId = 0;
        uint64_t destVoiceId = 0;
        float volume = 1.0f;
        std::vector<float> channelVolumes;
        uint32_t effectIndex = 0;
        float edgeMatrixGain = 1.0f;
        Vec3 channelPosRH[2] = {};
        float dryGain[2] = {0.0f, 0.0f};
        FilterParams filter{};
    };

    struct PathEval {
        float gain = 1.0f;
        bool hasReverb = false;
        bool hasAudibleFx = false;
        bool reachedMaster = false;
    };

    uint64_t ResolveDestinationLocked(uint64_t voiceId, uint64_t requestedDestId) const;
    PathEval EvaluatePathToMasterLocked(uint64_t startVoiceId, uint64_t* visited, uint32_t depth) const;
    void ApplyDeferredOpLocked(const DeferredOp& op);
    void RecomputeAndPublishLocked(std::vector<PromotionTransition>& outTransitions);

    mutable std::mutex mutex_;
    std::unordered_map<uint64_t, VoiceNode> nodes_;
    uint64_t masteringVoiceId_ = 0;
    std::vector<DeferredOp> pendingOps_;

    bool spatialActive_ = true;
    uint32_t dynamicBudget_ = kMaxDynamicSlots;
    StereoEmitterMode stereoEmitterMode_ = StereoEmitterMode::Downmix;
    bool bypassEffectSubmixes_ = false;
};

} // namespace fo4_spatial
