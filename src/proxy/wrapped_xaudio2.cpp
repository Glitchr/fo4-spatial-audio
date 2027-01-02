#include "proxy/wrapped_xaudio2.h"
#include "proxy/xapo_base.h"
#include "proxy/x3daudio17_abi.h"
#include "config/logger.h"

#include <bit>

namespace fo4_spatial {

namespace {

constexpr HRESULT kXAudio2EDeviceInvalidated = static_cast<HRESULT>(0x88960004);

uint32_t DefaultMaskForChannels(uint32_t channels) noexcept {
    switch (channels) {
        case 1u: return kSpeakerMono;
        case 6u: return kSpeaker5Point1;
        case 8u: return kSpeaker7Point1Surround;
        default: return kSpeakerStereo;
    }
}

} // namespace

void STDMETHODCALLTYPE WrappedIXAudio2::EngineQuantumCallback::OnProcessingPassStart() {
    if (owner_ != nullptr) {
        const uint32_t bedCh = owner_->MasteringChannels();
        owner_->Staging()->BeginQuantum(480u, bedCh);
    }
}

void STDMETHODCALLTYPE WrappedIXAudio2::EngineQuantumCallback::OnProcessingPassEnd() {
    if (owner_ != nullptr) {
        owner_->Staging()->CommitQuantum();
    }
}

void STDMETHODCALLTYPE WrappedIXAudio2::EngineQuantumCallback::OnCriticalError(HRESULT Error) {
    if (owner_ != nullptr) {
        owner_->OnEngineCriticalError(Error);
    }
}

WrappedIXAudio2::WrappedIXAudio2(IXAudio2_27* realXAudio2, const BridgeConfig& initialConfig)
    : realXAudio2_(realXAudio2),
      engineCallback_(this),
      ringBuffer_(std::make_unique<QuantumRingBuffer>()),
      staging_(ringBuffer_.get()) {
    ApplyConfig(initialConfig);
    // Start in passthrough until SpatialEngine confirms GetMaxDynamicObjectCount() > 0
    // (or tests explicitly call SetSpatialActive(true)).
    std::vector<PromotionTransition> ignored;
    graph_.SetSpatialActive(false, ignored);
}

WrappedIXAudio2::~WrappedIXAudio2() {
    if (realXAudio2_ != nullptr) {
        if (callbackRegistered_) {
            realXAudio2_->UnregisterForCallbacks(&engineCallback_);
            callbackRegistered_ = false;
        }
    }
    if (lifecycleSink_ != nullptr) {
        lifecycleSink_->OnEngineReleased();
    }
    if (realXAudio2_ != nullptr) {
        realXAudio2_->Release();
        realXAudio2_ = nullptr;
    }
    // ringBuffer_ destroyed last, after realXAudio2_ & SpatialEngine are completely stopped.
}

void WrappedIXAudio2::SetLifecycleSink(ISpatialLifecycleSink* sink) noexcept {
    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    lifecycleSink_ = sink;
}

void WrappedIXAudio2::ApplyConfig(const BridgeConfig& cfg) {
    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    bridgeMode_.store(cfg.mode, std::memory_order_release);
    bypassEffectSubmixes_.store(cfg.bypassEffectSubmixes, std::memory_order_release);

    std::vector<PromotionTransition> transitions;
    graph_.SetStereoEmitterMode(cfg.stereoEmitterMode, transitions);
    graph_.SetBypassEffectSubmixes(cfg.bypassEffectSubmixes, transitions);
    ApplyTransitionsLocked(transitions);
    UpdateStagingFlagsLocked();
}

void WrappedIXAudio2::SetSpatialActive(bool active, bool allowUnifiedBedMute) {
    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    const bool effectiveActive = active && !engineInvalidated_.load(std::memory_order_acquire);
    spatialActive_.store(effectiveActive, std::memory_order_release);
    allowUnifiedBedMute_.store(allowUnifiedBedMute, std::memory_order_release);
    std::vector<PromotionTransition> transitions;
    graph_.SetSpatialActive(effectiveActive, transitions);
    if (!engineInvalidated_.load(std::memory_order_acquire)) {
        ApplyTransitionsLocked(transitions);
    }
    UpdateStagingFlagsLocked();
}

void WrappedIXAudio2::PauseSpatialCaptureWithoutMatrixRestore() noexcept {
    staging_.SetSpatialCaptureEnabled(false);
    staging_.SetUnifiedMuteActive(false);
}

void WrappedIXAudio2::OnEngineCriticalError(HRESULT error) noexcept {
    const bool first = !engineInvalidated_.exchange(true, std::memory_order_acq_rel);
    spatialActive_.store(false, std::memory_order_release);
    staging_.SetSpatialCaptureEnabled(false);
    staging_.SetUnifiedMuteActive(false);
    if (first) {
        GlobalLogger().Log(
            LogLevel::Warn,
            "XAudio2 OnCriticalError(hr=0x%08X); shielding invalidated engine from XAudio2_7 CommitChanges null-deref",
            static_cast<unsigned>(error));
    }
}

void WrappedIXAudio2::MarkEngineSuperseded() noexcept {
    engineInvalidated_.store(true, std::memory_order_release);
    spatialActive_.store(false, std::memory_order_release);
    staging_.SetSpatialCaptureEnabled(false);
    staging_.SetUnifiedMuteActive(false);
}

void WrappedIXAudio2::SetDynamicBudget(uint32_t maxDynamicSlots) {
    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    std::vector<PromotionTransition> transitions;
    graph_.SetDynamicBudget(maxDynamicSlots, transitions);
    ApplyTransitionsLocked(transitions);
}

void WrappedIXAudio2::UpdateStagingFlagsLocked() noexcept {
    const bool active =
        !engineInvalidated_.load(std::memory_order_acquire) &&
        spatialActive_.load(std::memory_order_acquire) &&
        (activeMastering_ != nullptr);
    staging_.SetSpatialCaptureEnabled(active);
    const bool unified =
        active &&
        allowUnifiedBedMute_.load(std::memory_order_acquire) &&
        (bridgeMode_.load(std::memory_order_acquire) == BridgeMode::Unified);
    staging_.SetUnifiedMuteActive(unified);
}

IXAudio2Voice27* WrappedIXAudio2::UnwrapVoice(IXAudio2Voice27* maybeWrapped) const {
    if (maybeWrapped == nullptr) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    auto it = wrapperToEntry_.find(maybeWrapped);
    if (it != wrapperToEntry_.end()) {
        return it->second.realVoice;
    }
    return maybeWrapped;
}

IXAudio2Voice27* WrappedIXAudio2::FindRealVoiceByIdLocked(uint64_t voiceId) const {
    auto it = idToEntry_.find(voiceId);
    if (it != idToEntry_.end()) {
        return it->second.realVoice;
    }
    return nullptr;
}

uint64_t WrappedIXAudio2::LookupVoiceId(IXAudio2Voice27* maybeWrapped) const {
    if (maybeWrapped == nullptr) {
        return 0u;
    }
    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    auto it = wrapperToEntry_.find(maybeWrapped);
    return (it != wrapperToEntry_.end()) ? it->second.voiceId : 0u;
}

uint64_t WrappedIXAudio2::ResolveDestinationVoice(
    uint64_t callerVoiceId, IXAudio2Voice27* pDestinationVoice) const {
    const uint64_t requestedId = LookupVoiceId(pDestinationVoice);
    return graph_.ResolveDestinationVoice(callerVoiceId, requestedId);
}

void WrappedIXAudio2::UnwrapSendList(
    const XAUDIO2_VOICE_SENDS_27* pInSends,
    std::vector<XAUDIO2_SEND_DESCRIPTOR_27>& outRealSends,
    XAUDIO2_VOICE_SENDS_27& outRealList,
    std::vector<SendDescriptor>& outGraphSends) const {
    outRealSends.clear();
    outGraphSends.clear();
    outRealList.SendCount = 0u;
    outRealList.pSends = nullptr;

    if (pInSends == nullptr || pInSends->SendCount == 0u || pInSends->pSends == nullptr) {
        return;
    }

    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    outRealSends.reserve(pInSends->SendCount);
    outGraphSends.reserve(pInSends->SendCount);

    for (UINT32 i = 0; i < pInSends->SendCount; ++i) {
        const XAUDIO2_SEND_DESCRIPTOR_27& src = pInSends->pSends[i];
        IXAudio2Voice27* realDest = src.pOutputVoice;
        uint64_t destId = 0u;
        auto it = wrapperToEntry_.find(src.pOutputVoice);
        if (it != wrapperToEntry_.end()) {
            realDest = it->second.realVoice;
            destId = it->second.voiceId;
        }
        outRealSends.push_back(XAUDIO2_SEND_DESCRIPTOR_27{src.Flags, realDest});
        outGraphSends.push_back(SendDescriptor{destId, (src.Flags & kXAudio2SendUseFilter) != 0u});
    }

    outRealList.SendCount = static_cast<UINT32>(outRealSends.size());
    outRealList.pSends = outRealSends.data();
}

void WrappedIXAudio2::ApplyTransitionsLocked(const std::vector<PromotionTransition>& transitions) noexcept {
    if (engineInvalidated_.load(std::memory_order_acquire)) {
        return;
    }
    for (const auto& t : transitions) {
        auto it = idToEntry_.find(t.voiceId);
        if (it != idToEntry_.end() && it->second.sourcePtr != nullptr) {
            it->second.sourcePtr->ApplyMatrixActionLocked(t.dryDestVoiceId, t.action);
        }
    }
}

void WrappedIXAudio2::DetachVoiceBeforeDestroy(
    uint64_t voiceId, IXAudio2Voice27* wrapperPtr, bool isMastering) {
    std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
    if (isMastering && activeMastering_ == static_cast<WrappedMasteringVoice*>(wrapperPtr)) {
        activeMastering_ = nullptr;
        UpdateStagingFlagsLocked();
    }
    wrapperToEntry_.erase(wrapperPtr);
    idToEntry_.erase(voiceId);

    std::vector<PromotionTransition> transitions;
    graph_.RemoveVoice(voiceId, transitions);
    ApplyTransitionsLocked(transitions);
}

void WrappedIXAudio2::NotifyMasteringDestroyedAfterRealDestroy() noexcept {
    ISpatialLifecycleSink* sink = nullptr;
    {
        std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
        sink = lifecycleSink_;
    }
    if (sink != nullptr) {
        sink->OnMasteringVoiceDestroyed();
    }
}

std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> WrappedIXAudio2::BuildAppendedEffectDescriptors(
    const XAUDIO2_EFFECT_CHAIN_27* pGameChain,
    IUnknown* appendedXapo,
    uint32_t fallbackChannels) {
    std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> descs;
    uint32_t outCh = (fallbackChannels > 0u) ? fallbackChannels : 1u;

    if (pGameChain != nullptr && pGameChain->EffectCount > 0u && pGameChain->pEffectDescriptors != nullptr) {
        descs.reserve(static_cast<size_t>(pGameChain->EffectCount) + (appendedXapo ? 1u : 0u));
        for (UINT32 i = 0; i < pGameChain->EffectCount; ++i) {
            descs.push_back(pGameChain->pEffectDescriptors[i]);
            if (pGameChain->pEffectDescriptors[i].OutputChannels > 0u) {
                outCh = pGameChain->pEffectDescriptors[i].OutputChannels;
            }
        }
    }

    if (appendedXapo != nullptr) {
        XAUDIO2_EFFECT_DESCRIPTOR_27 ours{};
        ours.pEffect = appendedXapo;
        ours.InitialState = TRUE;
        ours.OutputChannels = outCh;
        descs.push_back(ours);
    }
    return descs;
}

std::vector<EffectSlotDesc> WrappedIXAudio2::InspectEffectChainMetadata(
    const XAUDIO2_EFFECT_CHAIN_27* pGameChain) {
    std::vector<EffectSlotDesc> out;
    if (pGameChain == nullptr || pGameChain->EffectCount == 0u || pGameChain->pEffectDescriptors == nullptr) {
        return out;
    }
    out.reserve(pGameChain->EffectCount);
    for (UINT32 i = 0; i < pGameChain->EffectCount; ++i) {
        const XAUDIO2_EFFECT_DESCRIPTOR_27& d = pGameChain->pEffectDescriptors[i];
        out.push_back(EffectSlotDesc{d.InitialState != FALSE, InspectEffectMetadata(d.pEffect)});
    }
    return out;
}

// ============================================================================
// IUnknown & IXAudio2_27
// ============================================================================

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::QueryInterface(REFIID riid, void** ppvObject) {
    if (ppvObject == nullptr) {
        return E_POINTER;
    }
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, kIidIXAudio2_27)) {
        *ppvObject = static_cast<IXAudio2_27*>(this);
        AddRef();
        return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE WrappedIXAudio2::AddRef() {
    return refCount_.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

ULONG STDMETHODCALLTYPE WrappedIXAudio2::Release() {
    const ULONG count = refCount_.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
    if (count == 0u) {
        delete this;
    }
    return count;
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::GetDeviceCount(UINT32* pCount) {
    return realXAudio2_->GetDeviceCount(pCount);
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::GetDeviceDetails(
    UINT32 Index, XAUDIO2_DEVICE_DETAILS_27* pDeviceDetails) {
    return realXAudio2_->GetDeviceDetails(Index, pDeviceDetails);
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::Initialize(UINT32 Flags, UINT32 XAudio2Processor) {
    const HRESULT hr = realXAudio2_->Initialize(Flags, XAudio2Processor);
    if (SUCCEEDED(hr) && !callbackRegistered_) {
        if (SUCCEEDED(realXAudio2_->RegisterForCallbacks(&engineCallback_))) {
            callbackRegistered_ = true;
        }
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::RegisterForCallbacks(IXAudio2EngineCallback27* pCallback) {
    return realXAudio2_->RegisterForCallbacks(pCallback);
}

void STDMETHODCALLTYPE WrappedIXAudio2::UnregisterForCallbacks(IXAudio2EngineCallback27* pCallback) {
    realXAudio2_->UnregisterForCallbacks(pCallback);
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::CreateSourceVoice(
    IXAudio2SourceVoice27** ppSourceVoice,
    const WAVEFORMATEX* pSourceFormat,
    UINT32 Flags,
    float MaxFrequencyRatio,
    IXAudio2VoiceCallback27* pCallback,
    const XAUDIO2_VOICE_SENDS_27* pSendList,
    const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) {
    if (ppSourceVoice == nullptr) {
        return E_POINTER;
    }
    *ppSourceVoice = nullptr;
    if (engineInvalidated_.load(std::memory_order_acquire)) {
        return kXAudio2EDeviceInvalidated;
    }

    std::vector<XAUDIO2_SEND_DESCRIPTOR_27> realSends;
    XAUDIO2_VOICE_SENDS_27 realList{};
    std::vector<SendDescriptor> graphSends;
    const XAUDIO2_VOICE_SENDS_27* forwardSends = nullptr;
    if (pSendList != nullptr) {
        UnwrapSendList(pSendList, realSends, realList, graphSends);
        forwardSends = &realList;
    }

    const uint32_t inputCh = (pSourceFormat != nullptr && pSourceFormat->nChannels > 0u)
        ? pSourceFormat->nChannels
        : 1u;

    auto* snapLock = new Seqlock<VoiceSnapshot>();
    auto* tapXapo = new SpatialTapXAPO(&staging_, snapLock);

    std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> descs =
        BuildAppendedEffectDescriptors(pEffectChain, tapXapo, inputCh);
    XAUDIO2_EFFECT_CHAIN_27 appendedChain{
        static_cast<UINT32>(descs.size()), descs.empty() ? nullptr : descs.data()};

    IXAudio2SourceVoice27* realVoice = nullptr;
    HRESULT hr = realXAudio2_->CreateSourceVoice(
        &realVoice, pSourceFormat, Flags, MaxFrequencyRatio, pCallback, forwardSends, &appendedChain);

    if (FAILED(hr) || realVoice == nullptr) {
        // Retry once without SpatialTapXAPO -> permanently bed-only fallback
        tapXapo->Release();
        tapXapo = nullptr;
        hr = realXAudio2_->CreateSourceVoice(
            &realVoice, pSourceFormat, Flags, MaxFrequencyRatio, pCallback, forwardSends, pEffectChain);
        if (FAILED(hr) || realVoice == nullptr) {
            delete snapLock;
            return hr;
        }
    }

    const uint64_t voiceId = nextVoiceId_.fetch_add(1u, std::memory_order_relaxed);
    const bool initialHasGameFx =
        (pEffectChain != nullptr && pEffectChain->EffectCount > 0u && pEffectChain->pEffectDescriptors != nullptr);
    auto* wrapped = new WrappedSourceVoice(
        this, realVoice, voiceId, inputCh, snapLock, tapXapo,
        initialHasGameFx, (pSendList != nullptr), graphSends);

    {
        std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
        VoiceEntry entry{voiceId, VoiceKind::Source, realVoice, wrapped};
        wrapperToEntry_[static_cast<IXAudio2Voice27*>(wrapped)] = entry;
        idToEntry_[voiceId] = entry;

        graph_.AddVoice(voiceId, VoiceKind::Source, inputCh, snapLock);
        std::vector<PromotionTransition> transitions;
        if (!graphSends.empty()) {
            graph_.SetOutputVoices(voiceId, graphSends, transitions);
        }
        ApplyTransitionsLocked(transitions);
    }

    *ppSourceVoice = wrapped;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::CreateSubmixVoice(
    IXAudio2SubmixVoice27** ppSubmixVoice,
    UINT32 InputChannels,
    UINT32 InputSampleRate,
    UINT32 Flags,
    UINT32 ProcessingStage,
    const XAUDIO2_VOICE_SENDS_27* pSendList,
    const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) {
    if (ppSubmixVoice == nullptr) {
        return E_POINTER;
    }
    *ppSubmixVoice = nullptr;
    if (engineInvalidated_.load(std::memory_order_acquire)) {
        return kXAudio2EDeviceInvalidated;
    }

    std::vector<XAUDIO2_SEND_DESCRIPTOR_27> realSends;
    XAUDIO2_VOICE_SENDS_27 realList{};
    std::vector<SendDescriptor> graphSends;
    const XAUDIO2_VOICE_SENDS_27* forwardSends = nullptr;
    if (pSendList != nullptr) {
        UnwrapSendList(pSendList, realSends, realList, graphSends);
        forwardSends = &realList;
    }

    IXAudio2SubmixVoice27* realVoice = nullptr;
    const HRESULT hr = realXAudio2_->CreateSubmixVoice(
        &realVoice, InputChannels, InputSampleRate, Flags, ProcessingStage, forwardSends, pEffectChain);
    if (FAILED(hr) || realVoice == nullptr) {
        return hr;
    }

    const uint64_t voiceId = nextVoiceId_.fetch_add(1u, std::memory_order_relaxed);
    auto* wrapped = new WrappedSubmixVoice(this, realVoice, voiceId, InputChannels);

    {
        std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
        VoiceEntry entry{voiceId, VoiceKind::Submix, realVoice, nullptr};
        wrapperToEntry_[static_cast<IXAudio2Voice27*>(wrapped)] = entry;
        idToEntry_[voiceId] = entry;

        graph_.AddVoice(voiceId, VoiceKind::Submix, InputChannels);
        std::vector<PromotionTransition> transitions;
        if (!graphSends.empty()) {
            graph_.SetOutputVoices(voiceId, graphSends, transitions);
        }
        if (pEffectChain != nullptr) {
            graph_.SetEffectChain(voiceId, InspectEffectChainMetadata(pEffectChain), transitions);
        }
        ApplyTransitionsLocked(transitions);
    }

    *ppSubmixVoice = wrapped;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::CreateMasteringVoice(
    IXAudio2MasteringVoice27** ppMasteringVoice,
    UINT32 InputChannels,
    UINT32 InputSampleRate,
    UINT32 Flags,
    UINT32 DeviceIndex,
    const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) {
    if (ppMasteringVoice == nullptr) {
        return E_POINTER;
    }
    *ppMasteringVoice = nullptr;
    if (engineInvalidated_.load(std::memory_order_acquire)) {
        return kXAudio2EDeviceInvalidated;
    }

    uint32_t devChannels = 2u;
    uint32_t devMask = 0u;
    char devNameUtf8[128] = "unknown";
    XAUDIO2_DEVICE_DETAILS_27 devDetails{};
    if (SUCCEEDED(realXAudio2_->GetDeviceDetails(DeviceIndex, &devDetails))) {
        if (devDetails.OutputFormat.Format.nChannels > 0u) {
            devChannels = devDetails.OutputFormat.Format.nChannels;
        }
        devMask = devDetails.OutputFormat.dwChannelMask;
        WideCharToMultiByte(
            CP_UTF8, 0, devDetails.DisplayName, -1, devNameUtf8, sizeof(devNameUtf8) - 1, nullptr, nullptr);
    }

    const uint32_t initialOutCh = (InputChannels > 0u) ? InputChannels : devChannels;
    auto* bedXapo = new MasteringBedXAPO(&staging_);

    std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> descs =
        BuildAppendedEffectDescriptors(pEffectChain, bedXapo, initialOutCh);
    XAUDIO2_EFFECT_CHAIN_27 appendedChain{
        static_cast<UINT32>(descs.size()), descs.empty() ? nullptr : descs.data()};

    IXAudio2MasteringVoice27* realMaster = nullptr;
    HRESULT hr = realXAudio2_->CreateMasteringVoice(
        &realMaster, InputChannels, InputSampleRate, Flags, DeviceIndex, &appendedChain);

    if (FAILED(hr) || realMaster == nullptr) {
        // Fallback: create without our XAPO, inspect non-zero GetVoiceDetails, then attach via SetEffectChain
        hr = realXAudio2_->CreateMasteringVoice(
            &realMaster, InputChannels, InputSampleRate, Flags, DeviceIndex, pEffectChain);
        if (FAILED(hr) || realMaster == nullptr) {
            bedXapo->Release();
            return hr;
        }
        XAUDIO2_VOICE_DETAILS_27 vd{};
        realMaster->GetVoiceDetails(&vd);
        const uint32_t postCh = (vd.InputChannels > 0u) ? vd.InputChannels : 2u;
        std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> postDescs =
            BuildAppendedEffectDescriptors(pEffectChain, bedXapo, postCh);
        XAUDIO2_EFFECT_CHAIN_27 postChain{
            static_cast<UINT32>(postDescs.size()), postDescs.empty() ? nullptr : postDescs.data()};
        if (FAILED(realMaster->SetEffectChain(&postChain))) {
            bedXapo->Release();
            bedXapo = nullptr;
        }
    }

    XAUDIO2_VOICE_DETAILS_27 vd{};
    realMaster->GetVoiceDetails(&vd);
    const uint32_t finalCh = (vd.InputChannels > 0u) ? vd.InputChannels : initialOutCh;
    const uint32_t finalRate = (vd.InputSampleRate > 0u) ? vd.InputSampleRate : 48000u;
    const uint32_t finalMask =
        (devMask != 0u && static_cast<uint32_t>(std::popcount(devMask)) == finalCh)
            ? devMask
            : DefaultMaskForChannels(finalCh);

    GlobalLogger().Log(
        LogLevel::Info,
        "CreateMasteringVoice(dev=%u '%s', ch=%u, rate=%u, mask=0x%08X, bedXapo=%s)",
        DeviceIndex,
        devNameUtf8,
        finalCh,
        finalRate,
        finalMask,
        (bedXapo != nullptr) ? "ok" : "null");

    const uint64_t voiceId = nextVoiceId_.fetch_add(1u, std::memory_order_relaxed);
    const bool initialHasGameFx =
        (pEffectChain != nullptr && pEffectChain->EffectCount > 0u && pEffectChain->pEffectDescriptors != nullptr);
    auto* wrapped = new WrappedMasteringVoice(
        this, realMaster, voiceId, finalCh, finalRate, finalMask, bedXapo, initialHasGameFx);

    ISpatialLifecycleSink* sink = nullptr;
    {
        std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
        VoiceEntry entry{voiceId, VoiceKind::Mastering, realMaster, nullptr};
        wrapperToEntry_[static_cast<IXAudio2Voice27*>(wrapped)] = entry;
        idToEntry_[voiceId] = entry;
        activeMastering_ = wrapped;
        masteringChannels_.store(finalCh, std::memory_order_release);
        masteringSampleRate_.store(finalRate, std::memory_order_release);
        masteringChannelMask_.store(finalMask, std::memory_order_release);

        graph_.AddVoice(voiceId, VoiceKind::Mastering, finalCh);
        std::vector<PromotionTransition> transitions;
        if (pEffectChain != nullptr) {
            graph_.SetEffectChain(voiceId, InspectEffectChainMetadata(pEffectChain), transitions);
        }
        ApplyTransitionsLocked(transitions);
        UpdateStagingFlagsLocked();
        sink = lifecycleSink_;
    }

    if (sink != nullptr) {
        sink->OnMasteringVoiceCreated(finalCh, finalRate, finalMask);
    }

    *ppMasteringVoice = wrapped;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::StartEngine() {
    if (engineInvalidated_.load(std::memory_order_acquire)) {
        return kXAudio2EDeviceInvalidated;
    }
    return realXAudio2_->StartEngine();
}

void STDMETHODCALLTYPE WrappedIXAudio2::StopEngine() {
    if (engineInvalidated_.load(std::memory_order_acquire)) {
        return;
    }
    realXAudio2_->StopEngine();
}

HRESULT STDMETHODCALLTYPE WrappedIXAudio2::CommitChanges(UINT32 OperationSet) {
    if (engineInvalidated_.load(std::memory_order_acquire)) {
        return S_OK;
    }
    const HRESULT hr = realXAudio2_->CommitChanges(OperationSet);
    if (SUCCEEDED(hr)) {
        std::lock_guard<std::mutex> lock(voiceRegistryMutex_);
        std::vector<PromotionTransition> transitions;
        graph_.CommitChanges(OperationSet, transitions);
        ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedIXAudio2::GetPerformanceData(XAUDIO2_PERFORMANCE_DATA_27* pPerfData) {
    realXAudio2_->GetPerformanceData(pPerfData);
}

void STDMETHODCALLTYPE WrappedIXAudio2::SetDebugConfiguration(
    const XAUDIO2_DEBUG_CONFIGURATION_27* pDebugConfiguration,
    void* pReserved) {
    realXAudio2_->SetDebugConfiguration(pDebugConfiguration, pReserved);
}

} // namespace fo4_spatial
