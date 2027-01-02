#pragma once

#include "core/quantum_queue.h"
#include "core/submix_graph.h"
#include "core/types.h"
#include "proxy/quantum_staging.h"
#include "proxy/wrapped_voices.h"
#include "proxy/xaudio27_abi.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace fo4_spatial {

// Optional lifecycle sink wired to SpatialEngine in Task 2.5.
struct ISpatialLifecycleSink {
    virtual ~ISpatialLifecycleSink() = default;
    virtual void OnMasteringVoiceCreated(
        uint32_t channels, uint32_t sampleRate, uint32_t channelMask) noexcept = 0;
    virtual void OnMasteringVoiceDestroyed() noexcept = 0;
    virtual void OnEngineReleased() noexcept = 0;
};

// Full June 2010 XAudio2.7 COM delegator wrapping a real IXAudio2_27*.
class WrappedIXAudio2 final : public IXAudio2_27 {
public:
    explicit WrappedIXAudio2(
        IXAudio2_27* realXAudio2,
        const BridgeConfig& initialConfig = BridgeConfig{});

    // Control-plane Spatial Engine API
    void SetLifecycleSink(ISpatialLifecycleSink* sink) noexcept;
    void ApplyConfig(const BridgeConfig& cfg);
    void SetSpatialActive(bool active, bool allowUnifiedBedMute = true);
    void PauseSpatialCaptureWithoutMatrixRestore() noexcept;
    void SetDynamicBudget(uint32_t maxDynamicSlots);
    void OnEngineCriticalError(HRESULT error) noexcept;
    void MarkEngineSuperseded() noexcept;
    bool IsEngineInvalidated() const noexcept {
        return engineInvalidated_.load(std::memory_order_acquire);
    }

    QuantumRingBuffer* RingBuffer() const noexcept { return ringBuffer_.get(); }
    QuantumStagingContext* Staging() noexcept { return &staging_; }
    SubmixGraph& Graph() noexcept { return graph_; }
    std::mutex& RegistryMutex() noexcept { return voiceRegistryMutex_; }

    uint32_t MasteringChannels() const noexcept {
        return masteringChannels_.load(std::memory_order_acquire);
    }
    uint32_t MasteringSampleRate() const noexcept {
        return masteringSampleRate_.load(std::memory_order_acquire);
    }
    uint32_t MasteringChannelMask() const noexcept {
        return masteringChannelMask_.load(std::memory_order_acquire);
    }
    bool BypassEffectSubmixes() const noexcept {
        return bypassEffectSubmixes_.load(std::memory_order_acquire);
    }
    bool IsSpatialActive() const noexcept {
        return spatialActive_.load(std::memory_order_acquire);
    }

    // Internal voice helpers (used by Wrapped*Voice)
    IXAudio2Voice27* UnwrapVoice(IXAudio2Voice27* maybeWrapped) const;
    IXAudio2Voice27* FindRealVoiceByIdLocked(uint64_t voiceId) const;
    uint64_t LookupVoiceId(IXAudio2Voice27* maybeWrapped) const;
    uint64_t ResolveDestinationVoice(uint64_t callerVoiceId, IXAudio2Voice27* pDestinationVoice) const;
    void UnwrapSendList(
        const XAUDIO2_VOICE_SENDS_27* pInSends,
        std::vector<XAUDIO2_SEND_DESCRIPTOR_27>& outRealSends,
        XAUDIO2_VOICE_SENDS_27& outRealList,
        std::vector<SendDescriptor>& outGraphSends) const;

    void ApplyTransitionsLocked(const std::vector<PromotionTransition>& transitions) noexcept;

    void DetachVoiceBeforeDestroy(uint64_t voiceId, IXAudio2Voice27* wrapperPtr, bool isMastering);
    void NotifyMasteringDestroyedAfterRealDestroy() noexcept;

    static std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> BuildAppendedEffectDescriptors(
        const XAUDIO2_EFFECT_CHAIN_27* pGameChain,
        IUnknown* appendedXapo,
        uint32_t fallbackChannels);

    static std::vector<EffectSlotDesc> InspectEffectChainMetadata(
        const XAUDIO2_EFFECT_CHAIN_27* pGameChain);

    void RecordVoiceFilterCall() noexcept { voiceFilterCalls_.fetch_add(1u, std::memory_order_relaxed); }
    void RecordOutputFilterCall() noexcept { outputFilterCalls_.fetch_add(1u, std::memory_order_relaxed); }
    uint64_t VoiceFilterCalls() const noexcept { return voiceFilterCalls_.load(std::memory_order_relaxed); }
    uint64_t OutputFilterCalls() const noexcept { return outputFilterCalls_.load(std::memory_order_relaxed); }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IXAudio2_27 (16 vtable slots)
    HRESULT STDMETHODCALLTYPE GetDeviceCount(UINT32* pCount) override;
    HRESULT STDMETHODCALLTYPE GetDeviceDetails(
        UINT32 Index, XAUDIO2_DEVICE_DETAILS_27* pDeviceDetails) override;
    HRESULT STDMETHODCALLTYPE Initialize(UINT32 Flags, UINT32 XAudio2Processor) override;
    HRESULT STDMETHODCALLTYPE RegisterForCallbacks(IXAudio2EngineCallback27* pCallback) override;
    void STDMETHODCALLTYPE UnregisterForCallbacks(IXAudio2EngineCallback27* pCallback) override;
    HRESULT STDMETHODCALLTYPE CreateSourceVoice(
        IXAudio2SourceVoice27** ppSourceVoice,
        const WAVEFORMATEX* pSourceFormat,
        UINT32 Flags,
        float MaxFrequencyRatio,
        IXAudio2VoiceCallback27* pCallback,
        const XAUDIO2_VOICE_SENDS_27* pSendList,
        const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) override;
    HRESULT STDMETHODCALLTYPE CreateSubmixVoice(
        IXAudio2SubmixVoice27** ppSubmixVoice,
        UINT32 InputChannels,
        UINT32 InputSampleRate,
        UINT32 Flags,
        UINT32 ProcessingStage,
        const XAUDIO2_VOICE_SENDS_27* pSendList,
        const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) override;
    HRESULT STDMETHODCALLTYPE CreateMasteringVoice(
        IXAudio2MasteringVoice27** ppMasteringVoice,
        UINT32 InputChannels,
        UINT32 InputSampleRate,
        UINT32 Flags,
        UINT32 DeviceIndex,
        const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) override;
    HRESULT STDMETHODCALLTYPE StartEngine() override;
    void STDMETHODCALLTYPE StopEngine() override;
    HRESULT STDMETHODCALLTYPE CommitChanges(UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetPerformanceData(XAUDIO2_PERFORMANCE_DATA_27* pPerfData) override;
    void STDMETHODCALLTYPE SetDebugConfiguration(
        const XAUDIO2_DEBUG_CONFIGURATION_27* pDebugConfiguration,
        void* pReserved) override;

private:
    ~WrappedIXAudio2();

    class EngineQuantumCallback final : public IXAudio2EngineCallback27 {
    public:
        explicit EngineQuantumCallback(WrappedIXAudio2* owner) noexcept : owner_(owner) {}
        void STDMETHODCALLTYPE OnProcessingPassStart() override;
        void STDMETHODCALLTYPE OnProcessingPassEnd() override;
        void STDMETHODCALLTYPE OnCriticalError(HRESULT Error) override;
    private:
        WrappedIXAudio2* owner_ = nullptr;
    };

    struct VoiceEntry {
        uint64_t voiceId = 0;
        VoiceKind kind = VoiceKind::Source;
        IXAudio2Voice27* realVoice = nullptr;
        WrappedSourceVoice* sourcePtr = nullptr;
    };

    void UpdateStagingFlagsLocked() noexcept;

    std::atomic<ULONG> refCount_{1};
    IXAudio2_27* realXAudio2_ = nullptr;
    bool callbackRegistered_ = false;
    EngineQuantumCallback engineCallback_;

    std::unique_ptr<QuantumRingBuffer> ringBuffer_;
    QuantumStagingContext staging_;
    SubmixGraph graph_;

    mutable std::mutex voiceRegistryMutex_;
    std::unordered_map<IXAudio2Voice27*, VoiceEntry> wrapperToEntry_;
    std::unordered_map<uint64_t, VoiceEntry> idToEntry_;
    std::atomic<uint64_t> nextVoiceId_{1};

    WrappedMasteringVoice* activeMastering_ = nullptr;
    std::atomic<uint64_t> voiceFilterCalls_{0};
    std::atomic<uint64_t> outputFilterCalls_{0};
    std::atomic<uint32_t> masteringChannels_{2};
    std::atomic<uint32_t> masteringSampleRate_{48000};
    std::atomic<uint32_t> masteringChannelMask_{0x3u};

    std::atomic<bool> spatialActive_{false};
    std::atomic<bool> allowUnifiedBedMute_{true};
    std::atomic<bool> engineInvalidated_{false};
    std::atomic<BridgeMode> bridgeMode_{BridgeMode::Unified};
    std::atomic<bool> bypassEffectSubmixes_{false};
    ISpatialLifecycleSink* lifecycleSink_ = nullptr;
};

} // namespace fo4_spatial
