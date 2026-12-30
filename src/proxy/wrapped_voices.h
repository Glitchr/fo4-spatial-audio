#pragma once

#include "core/correlation.h"
#include "core/submix_graph.h"
#include "core/voice_snapshot.h"
#include "proxy/mastering_bed_xapo.h"
#include "proxy/spatial_tap_xapo.h"
#include "proxy/xaudio27_abi.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace fo4_spatial {

class WrappedIXAudio2;

struct CachedSendMatrix {
    uint32_t srcCh = 0;
    uint32_t dstCh = 0;
    int32_t lfeIdx = -1;
    std::vector<float> coeffs;
};

// Base delegation helper for WrappedMasteringVoice, WrappedSubmixVoice, WrappedSourceVoice.
// Never call DestroyVoice while holding owner_->RegistryMutex().
class WrappedMasteringVoice final : public IXAudio2MasteringVoice27 {
public:
    WrappedMasteringVoice(
        WrappedIXAudio2* owner,
        IXAudio2MasteringVoice27* realVoice,
        uint64_t voiceId,
        uint32_t channels,
        uint32_t sampleRate,
        uint32_t channelMask,
        MasteringBedXAPO* bedXapo,
        bool hasGameEffects = false) noexcept;

    IXAudio2MasteringVoice27* RealVoice() const noexcept { return realVoice_; }
    uint64_t VoiceId() const noexcept { return voiceId_; }
    uint32_t Channels() const noexcept { return channels_; }
    uint32_t SampleRate() const noexcept { return sampleRate_; }
    uint32_t ChannelMask() const noexcept { return channelMask_; }
    MasteringBedXAPO* BedXapo() const noexcept { return bedXapo_; }

    void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS_27* pVoiceDetails) override;
    HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO2_VOICE_SENDS_27* pSendList) override;
    HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) override;
    HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) override;
    HRESULT STDMETHODCALLTYPE SetEffectParameters(
        UINT32 EffectIndex, const void* pParameters, UINT32 ParametersByteSize, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE GetEffectParameters(
        UINT32 EffectIndex, void* pParameters, UINT32 ParametersByteSize) override;
    HRESULT STDMETHODCALLTYPE SetFilterParameters(
        const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetFilterParameters(XAUDIO2_FILTER_PARAMETERS_27* pParameters) override;
    HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice, const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice, XAUDIO2_FILTER_PARAMETERS_27* pParameters) override;
    HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetVolume(float* pVolume) override;
    HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) override;
    HRESULT STDMETHODCALLTYPE SetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
        const float* pLevelMatrix, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
        float* pLevelMatrix) override;
    void STDMETHODCALLTYPE DestroyVoice() override;

private:
    WrappedIXAudio2* owner_ = nullptr;
    IXAudio2MasteringVoice27* realVoice_ = nullptr;
    uint64_t voiceId_ = 0;
    uint32_t channels_ = 2;
    uint32_t sampleRate_ = 48000;
    uint32_t channelMask_ = 0x3u;
    MasteringBedXAPO* bedXapo_ = nullptr;
    bool hasGameEffects_ = false;
};

class WrappedSubmixVoice final : public IXAudio2SubmixVoice27 {
public:
    WrappedSubmixVoice(
        WrappedIXAudio2* owner,
        IXAudio2SubmixVoice27* realVoice,
        uint64_t voiceId,
        uint32_t inputChannels) noexcept;

    IXAudio2SubmixVoice27* RealVoice() const noexcept { return realVoice_; }
    uint64_t VoiceId() const noexcept { return voiceId_; }

    void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS_27* pVoiceDetails) override;
    HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO2_VOICE_SENDS_27* pSendList) override;
    HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) override;
    HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) override;
    HRESULT STDMETHODCALLTYPE SetEffectParameters(
        UINT32 EffectIndex, const void* pParameters, UINT32 ParametersByteSize, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE GetEffectParameters(
        UINT32 EffectIndex, void* pParameters, UINT32 ParametersByteSize) override;
    HRESULT STDMETHODCALLTYPE SetFilterParameters(
        const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetFilterParameters(XAUDIO2_FILTER_PARAMETERS_27* pParameters) override;
    HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice, const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice, XAUDIO2_FILTER_PARAMETERS_27* pParameters) override;
    HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetVolume(float* pVolume) override;
    HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) override;
    HRESULT STDMETHODCALLTYPE SetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
        const float* pLevelMatrix, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
        float* pLevelMatrix) override;
    void STDMETHODCALLTYPE DestroyVoice() override;

private:
    WrappedIXAudio2* owner_ = nullptr;
    IXAudio2SubmixVoice27* realVoice_ = nullptr;
    uint64_t voiceId_ = 0;
    uint32_t inputChannels_ = 2;
};

class WrappedSourceVoice final : public IXAudio2SourceVoice27 {
public:
    WrappedSourceVoice(
        WrappedIXAudio2* owner,
        IXAudio2SourceVoice27* realVoice,
        uint64_t voiceId,
        uint32_t inputChannels,
        Seqlock<VoiceSnapshot>* snapshotLock,
        SpatialTapXAPO* tapXapo,
        bool hasGameEffects = false,
        bool hasExplicitSends = false,
        std::vector<SendDescriptor> initialSends = {}) noexcept;

    IXAudio2SourceVoice27* RealVoice() const noexcept { return realVoice_; }
    uint64_t VoiceId() const noexcept { return voiceId_; }
    Seqlock<VoiceSnapshot>* SnapshotLock() const noexcept { return snapshotLock_; }

    // Called ONLY while holding owner_->RegistryMutex()
    void ApplyMatrixActionLocked(uint64_t dryDestVoiceId, PromotionAction action) noexcept;

    void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS_27* pVoiceDetails) override;
    HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO2_VOICE_SENDS_27* pSendList) override;
    HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) override;
    HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) override;
    HRESULT STDMETHODCALLTYPE SetEffectParameters(
        UINT32 EffectIndex, const void* pParameters, UINT32 ParametersByteSize, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE GetEffectParameters(
        UINT32 EffectIndex, void* pParameters, UINT32 ParametersByteSize) override;
    HRESULT STDMETHODCALLTYPE SetFilterParameters(
        const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetFilterParameters(XAUDIO2_FILTER_PARAMETERS_27* pParameters) override;
    HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice, const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice, XAUDIO2_FILTER_PARAMETERS_27* pParameters) override;
    HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetVolume(float* pVolume) override;
    HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) override;
    HRESULT STDMETHODCALLTYPE SetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
        const float* pLevelMatrix, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
        float* pLevelMatrix) override;
    void STDMETHODCALLTYPE DestroyVoice() override;

    // IXAudio2SourceVoice27 methods
    HRESULT STDMETHODCALLTYPE Start(UINT32 Flags, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE Stop(UINT32 Flags, UINT32 OperationSet) override;
    HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(
        const XAUDIO2_BUFFER_27* pBuffer, const XAUDIO2_BUFFER_WMA_27* pBufferWMA) override;
    HRESULT STDMETHODCALLTYPE FlushSourceBuffers() override;
    HRESULT STDMETHODCALLTYPE Discontinuity() override;
    HRESULT STDMETHODCALLTYPE ExitLoop(UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetState(XAUDIO2_VOICE_STATE_27* pVoiceState) override;
    HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float Ratio, UINT32 OperationSet) override;
    void STDMETHODCALLTYPE GetFrequencyRatio(float* pRatio) override;
    HRESULT STDMETHODCALLTYPE SetSourceSampleRate(UINT32 NewSourceSampleRate) override;

private:
    WrappedIXAudio2* owner_ = nullptr;
    IXAudio2SourceVoice27* realVoice_ = nullptr;
    uint64_t voiceId_ = 0;
    uint32_t inputChannels_ = 1;
    Seqlock<VoiceSnapshot>* snapshotLock_ = nullptr; // owned by WrappedSourceVoice
    SpatialTapXAPO* tapXapo_ = nullptr;
    bool hasGameEffects_ = false;
    bool hasExplicitSends_ = false;
    std::vector<SendDescriptor> cachedSends_; // guarded by owner_->RegistryMutex()
    Sticky3DBinding stickyBinding_{};
    std::unordered_map<uint64_t, CachedSendMatrix> cachedMatrices_; // guarded by owner_->RegistryMutex()
};

} // namespace fo4_spatial
