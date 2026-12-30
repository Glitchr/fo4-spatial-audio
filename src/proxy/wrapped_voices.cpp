#include "proxy/wrapped_voices.h"
#include "proxy/wrapped_xaudio2.h"
#include "core/math_spatial.h"

#include <cstring>

namespace fo4_spatial {

// ============================================================================
// WrappedMasteringVoice
// ============================================================================

WrappedMasteringVoice::WrappedMasteringVoice(
    WrappedIXAudio2* owner,
    IXAudio2MasteringVoice27* realVoice,
    uint64_t voiceId,
    uint32_t channels,
    uint32_t sampleRate,
    uint32_t channelMask,
    MasteringBedXAPO* bedXapo) noexcept
    : owner_(owner),
      realVoice_(realVoice),
      voiceId_(voiceId),
      channels_(channels),
      sampleRate_(sampleRate),
      channelMask_(channelMask),
      bedXapo_(bedXapo) {}

void STDMETHODCALLTYPE WrappedMasteringVoice::GetVoiceDetails(XAUDIO2_VOICE_DETAILS_27* pVoiceDetails) {
    realVoice_->GetVoiceDetails(pVoiceDetails);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetOutputVoices(const XAUDIO2_VOICE_SENDS_27* pSendList) {
    return realVoice_->SetOutputVoices(pSendList);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetEffectChain(const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) {
    const uint32_t fallbackCh = (channels_ > 0u) ? channels_ : 2u;
    std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> descs =
        WrappedIXAudio2::BuildAppendedEffectDescriptors(pEffectChain, bedXapo_, fallbackCh);
    XAUDIO2_EFFECT_CHAIN_27 chain{static_cast<UINT32>(descs.size()), descs.empty() ? nullptr : descs.data()};

    const HRESULT hr = realVoice_->SetEffectChain(&chain);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetEffectChain(voiceId_, WrappedIXAudio2::InspectEffectChainMetadata(pEffectChain), transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->EnableEffect(EffectIndex, OperationSet);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().EnableEffect(voiceId_, EffectIndex, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->DisableEffect(EffectIndex, OperationSet);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().DisableEffect(voiceId_, EffectIndex, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedMasteringVoice::GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) {
    realVoice_->GetEffectState(EffectIndex, pEnabled);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetEffectParameters(
    UINT32 EffectIndex, const void* pParameters, UINT32 ParametersByteSize, UINT32 OperationSet) {
    return realVoice_->SetEffectParameters(EffectIndex, pParameters, ParametersByteSize, OperationSet);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::GetEffectParameters(
    UINT32 EffectIndex, void* pParameters, UINT32 ParametersByteSize) {
    return realVoice_->GetEffectParameters(EffectIndex, pParameters, ParametersByteSize);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetFilterParameters(
    const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) {
    return realVoice_->SetFilterParameters(pParameters, OperationSet);
}

void STDMETHODCALLTYPE WrappedMasteringVoice::GetFilterParameters(XAUDIO2_FILTER_PARAMETERS_27* pParameters) {
    realVoice_->GetFilterParameters(pParameters);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetOutputFilterParameters(
    IXAudio2Voice27* pDestinationVoice, const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) {
    return realVoice_->SetOutputFilterParameters(
        owner_->UnwrapVoice(pDestinationVoice), pParameters, OperationSet);
}

void STDMETHODCALLTYPE WrappedMasteringVoice::GetOutputFilterParameters(
    IXAudio2Voice27* pDestinationVoice, XAUDIO2_FILTER_PARAMETERS_27* pParameters) {
    realVoice_->GetOutputFilterParameters(owner_->UnwrapVoice(pDestinationVoice), pParameters);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetVolume(float Volume, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->SetVolume(Volume, OperationSet);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetVolume(voiceId_, Volume, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedMasteringVoice::GetVolume(float* pVolume) {
    realVoice_->GetVolume(pVolume);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetChannelVolumes(
    UINT32 Channels, const float* pVolumes, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->SetChannelVolumes(Channels, pVolumes, OperationSet);
    if (SUCCEEDED(hr) && pVolumes != nullptr && Channels > 0u && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<float> vols(pVolumes, pVolumes + Channels);
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetChannelVolumes(voiceId_, vols, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedMasteringVoice::GetChannelVolumes(UINT32 Channels, float* pVolumes) {
    realVoice_->GetChannelVolumes(Channels, pVolumes);
}

HRESULT STDMETHODCALLTYPE WrappedMasteringVoice::SetOutputMatrix(
    IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
    const float* pLevelMatrix, UINT32 OperationSet) {
    return realVoice_->SetOutputMatrix(
        owner_->UnwrapVoice(pDestinationVoice), SourceChannels, DestinationChannels, pLevelMatrix, OperationSet);
}

void STDMETHODCALLTYPE WrappedMasteringVoice::GetOutputMatrix(
    IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
    float* pLevelMatrix) {
    realVoice_->GetOutputMatrix(
        owner_->UnwrapVoice(pDestinationVoice), SourceChannels, DestinationChannels, pLevelMatrix);
}

void STDMETHODCALLTYPE WrappedMasteringVoice::DestroyVoice() {
    // 3-step race-free, deadlock-free Addictol Swap teardown:
    // 1. Detach from registry & SubmixGraph under RegistryMutex and release mutex
    if (owner_ != nullptr) {
        owner_->DetachVoiceBeforeDestroy(voiceId_, this, true);
    }
    // 2. Call real DestroyVoice with NO mutex held (drains realtime XAudio2 audio thread)
    if (realVoice_ != nullptr) {
        realVoice_->DestroyVoice();
        realVoice_ = nullptr;
    }
    if (owner_ != nullptr) {
        owner_->NotifyMasteringDestroyedAfterRealDestroy();
    }
    // 3. Release XAPO & free wrapper
    if (bedXapo_ != nullptr) {
        bedXapo_->Release();
        bedXapo_ = nullptr;
    }
    delete this;
}

// ============================================================================
// WrappedSubmixVoice
// ============================================================================

WrappedSubmixVoice::WrappedSubmixVoice(
    WrappedIXAudio2* owner,
    IXAudio2SubmixVoice27* realVoice,
    uint64_t voiceId,
    uint32_t inputChannels) noexcept
    : owner_(owner),
      realVoice_(realVoice),
      voiceId_(voiceId),
      inputChannels_(inputChannels) {}

void STDMETHODCALLTYPE WrappedSubmixVoice::GetVoiceDetails(XAUDIO2_VOICE_DETAILS_27* pVoiceDetails) {
    realVoice_->GetVoiceDetails(pVoiceDetails);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetOutputVoices(const XAUDIO2_VOICE_SENDS_27* pSendList) {
    std::vector<XAUDIO2_SEND_DESCRIPTOR_27> realSends;
    XAUDIO2_VOICE_SENDS_27 realList{};
    std::vector<SendDescriptor> graphSends;
    const XAUDIO2_VOICE_SENDS_27* forwardPtr = nullptr;

    if (pSendList != nullptr) {
        owner_->UnwrapSendList(pSendList, realSends, realList, graphSends);
        forwardPtr = &realList;
    }

    const HRESULT hr = realVoice_->SetOutputVoices(forwardPtr);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetOutputVoices(voiceId_, graphSends, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetEffectChain(const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) {
    const HRESULT hr = realVoice_->SetEffectChain(pEffectChain);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetEffectChain(voiceId_, WrappedIXAudio2::InspectEffectChainMetadata(pEffectChain), transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->EnableEffect(EffectIndex, OperationSet);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().EnableEffect(voiceId_, EffectIndex, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->DisableEffect(EffectIndex, OperationSet);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().DisableEffect(voiceId_, EffectIndex, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSubmixVoice::GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) {
    realVoice_->GetEffectState(EffectIndex, pEnabled);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetEffectParameters(
    UINT32 EffectIndex, const void* pParameters, UINT32 ParametersByteSize, UINT32 OperationSet) {
    return realVoice_->SetEffectParameters(EffectIndex, pParameters, ParametersByteSize, OperationSet);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::GetEffectParameters(
    UINT32 EffectIndex, void* pParameters, UINT32 ParametersByteSize) {
    return realVoice_->GetEffectParameters(EffectIndex, pParameters, ParametersByteSize);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetFilterParameters(
    const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) {
    return realVoice_->SetFilterParameters(pParameters, OperationSet);
}

void STDMETHODCALLTYPE WrappedSubmixVoice::GetFilterParameters(XAUDIO2_FILTER_PARAMETERS_27* pParameters) {
    realVoice_->GetFilterParameters(pParameters);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetOutputFilterParameters(
    IXAudio2Voice27* pDestinationVoice, const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) {
    return realVoice_->SetOutputFilterParameters(
        owner_->UnwrapVoice(pDestinationVoice), pParameters, OperationSet);
}

void STDMETHODCALLTYPE WrappedSubmixVoice::GetOutputFilterParameters(
    IXAudio2Voice27* pDestinationVoice, XAUDIO2_FILTER_PARAMETERS_27* pParameters) {
    realVoice_->GetOutputFilterParameters(owner_->UnwrapVoice(pDestinationVoice), pParameters);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetVolume(float Volume, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->SetVolume(Volume, OperationSet);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetVolume(voiceId_, Volume, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSubmixVoice::GetVolume(float* pVolume) {
    realVoice_->GetVolume(pVolume);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetChannelVolumes(
    UINT32 Channels, const float* pVolumes, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->SetChannelVolumes(Channels, pVolumes, OperationSet);
    if (SUCCEEDED(hr) && pVolumes != nullptr && Channels > 0u && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<float> vols(pVolumes, pVolumes + Channels);
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetChannelVolumes(voiceId_, vols, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSubmixVoice::GetChannelVolumes(UINT32 Channels, float* pVolumes) {
    realVoice_->GetChannelVolumes(Channels, pVolumes);
}

HRESULT STDMETHODCALLTYPE WrappedSubmixVoice::SetOutputMatrix(
    IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
    const float* pLevelMatrix, UINT32 OperationSet) {
    IXAudio2Voice27* realDest = owner_->UnwrapVoice(pDestinationVoice);
    const HRESULT hr = realVoice_->SetOutputMatrix(
        realDest, SourceChannels, DestinationChannels, pLevelMatrix, OperationSet);
    if (SUCCEEDED(hr) && pLevelMatrix != nullptr && owner_ != nullptr) {
        const uint64_t destId = owner_->ResolveDestinationVoice(voiceId_, pDestinationVoice);
        const int32_t lfeIdx = FindLfeChannelIndex(owner_->MasteringChannelMask(), DestinationChannels);
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetSubmixOutputMatrix(
            voiceId_, destId, pLevelMatrix, SourceChannels, DestinationChannels, lfeIdx, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSubmixVoice::GetOutputMatrix(
    IXAudio2Voice27* pDestinationVoice, UINT32 SourceChannels, UINT32 DestinationChannels,
    float* pLevelMatrix) {
    realVoice_->GetOutputMatrix(
        owner_->UnwrapVoice(pDestinationVoice), SourceChannels, DestinationChannels, pLevelMatrix);
}

void STDMETHODCALLTYPE WrappedSubmixVoice::DestroyVoice() {
    if (owner_ != nullptr) {
        owner_->DetachVoiceBeforeDestroy(voiceId_, this, false);
    }
    if (realVoice_ != nullptr) {
        realVoice_->DestroyVoice();
        realVoice_ = nullptr;
    }
    delete this;
}

// ============================================================================
// WrappedSourceVoice
// ============================================================================

WrappedSourceVoice::WrappedSourceVoice(
    WrappedIXAudio2* owner,
    IXAudio2SourceVoice27* realVoice,
    uint64_t voiceId,
    uint32_t inputChannels,
    Seqlock<VoiceSnapshot>* snapshotLock,
    SpatialTapXAPO* tapXapo) noexcept
    : owner_(owner),
      realVoice_(realVoice),
      voiceId_(voiceId),
      inputChannels_(inputChannels),
      snapshotLock_(snapshotLock),
      tapXapo_(tapXapo) {}

void WrappedSourceVoice::ApplyMatrixActionLocked(uint64_t dryDestVoiceId, PromotionAction action) noexcept {
    if (realVoice_ == nullptr || owner_ == nullptr) {
        return;
    }
    auto it = cachedMatrices_.find(dryDestVoiceId);
    if (it == cachedMatrices_.end() || it->second.coeffs.empty()) {
        return;
    }
    const CachedSendMatrix& cm = it->second;
    IXAudio2Voice27* realDest = owner_->FindRealVoiceByIdLocked(dryDestVoiceId);

    if (action == PromotionAction::RestoreMatrix) {
        realVoice_->SetOutputMatrix(realDest, cm.srcCh, cm.dstCh, cm.coeffs.data(), kXAudio2CommitNow27);
    } else {
        std::vector<float> zeroed(cm.coeffs.size(), 0.0f);
        BuildLfePreservingZeroMatrix(cm.coeffs.data(), zeroed.data(), cm.srcCh, cm.dstCh, cm.lfeIdx);
        realVoice_->SetOutputMatrix(realDest, cm.srcCh, cm.dstCh, zeroed.data(), kXAudio2CommitNow27);
    }
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetVoiceDetails(XAUDIO2_VOICE_DETAILS_27* pVoiceDetails) {
    realVoice_->GetVoiceDetails(pVoiceDetails);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetOutputVoices(const XAUDIO2_VOICE_SENDS_27* pSendList) {
    std::vector<XAUDIO2_SEND_DESCRIPTOR_27> realSends;
    XAUDIO2_VOICE_SENDS_27 realList{};
    std::vector<SendDescriptor> graphSends;
    const XAUDIO2_VOICE_SENDS_27* forwardPtr = nullptr;

    if (pSendList != nullptr) {
        owner_->UnwrapSendList(pSendList, realSends, realList, graphSends);
        forwardPtr = &realList;
    }

    const HRESULT hr = realVoice_->SetOutputVoices(forwardPtr);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        // Clear stale sticky binding if dryDestKey is no longer in the new send list
        if (stickyBinding_.bound) {
            bool keep = false;
            if (graphSends.empty()) {
                keep = (owner_->ResolveDestinationVoice(voiceId_, nullptr) == stickyBinding_.dryDestKey);
            } else {
                for (const auto& s : graphSends) {
                    if (s.destVoiceId == stickyBinding_.dryDestKey) {
                        keep = true;
                        break;
                    }
                }
            }
            if (!keep) {
                stickyBinding_.Clear();
            }
        }
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetOutputVoices(voiceId_, graphSends, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetEffectChain(const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) {
    if (tapXapo_ == nullptr) {
        return realVoice_->SetEffectChain(pEffectChain);
    }
    const uint32_t fallbackCh = (inputChannels_ > 0u) ? inputChannels_ : 1u;
    std::vector<XAUDIO2_EFFECT_DESCRIPTOR_27> descs =
        WrappedIXAudio2::BuildAppendedEffectDescriptors(pEffectChain, tapXapo_, fallbackCh);
    XAUDIO2_EFFECT_CHAIN_27 chain{static_cast<UINT32>(descs.size()), descs.empty() ? nullptr : descs.data()};
    return realVoice_->SetEffectChain(&chain);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) {
    return realVoice_->EnableEffect(EffectIndex, OperationSet);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) {
    return realVoice_->DisableEffect(EffectIndex, OperationSet);
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) {
    realVoice_->GetEffectState(EffectIndex, pEnabled);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetEffectParameters(
    UINT32 EffectIndex, const void* pParameters, UINT32 ParametersByteSize, UINT32 OperationSet) {
    return realVoice_->SetEffectParameters(EffectIndex, pParameters, ParametersByteSize, OperationSet);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::GetEffectParameters(
    UINT32 EffectIndex, void* pParameters, UINT32 ParametersByteSize) {
    return realVoice_->GetEffectParameters(EffectIndex, pParameters, ParametersByteSize);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetFilterParameters(
    const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) {
    return realVoice_->SetFilterParameters(pParameters, OperationSet);
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetFilterParameters(XAUDIO2_FILTER_PARAMETERS_27* pParameters) {
    realVoice_->GetFilterParameters(pParameters);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetOutputFilterParameters(
    IXAudio2Voice27* pDestinationVoice, const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet) {
    IXAudio2Voice27* realDest = owner_->UnwrapVoice(pDestinationVoice);
    const HRESULT hr = realVoice_->SetOutputFilterParameters(realDest, pParameters, OperationSet);
    if (SUCCEEDED(hr) && pParameters != nullptr && owner_ != nullptr) {
        const uint64_t destId = owner_->ResolveDestinationVoice(voiceId_, pDestinationVoice);
        FilterParams fp{};
        fp.type = static_cast<uint32_t>(pParameters->Type);
        fp.frequency = pParameters->Frequency;
        fp.oneOverQ = pParameters->OneOverQ;
        fp.enabled = true;

        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetOutputFilterParameters(voiceId_, destId, fp, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetOutputFilterParameters(
    IXAudio2Voice27* pDestinationVoice, XAUDIO2_FILTER_PARAMETERS_27* pParameters) {
    realVoice_->GetOutputFilterParameters(owner_->UnwrapVoice(pDestinationVoice), pParameters);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetVolume(float Volume, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->SetVolume(Volume, OperationSet);
    if (SUCCEEDED(hr) && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetVolume(voiceId_, Volume, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetVolume(float* pVolume) {
    realVoice_->GetVolume(pVolume);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetChannelVolumes(
    UINT32 Channels, const float* pVolumes, UINT32 OperationSet) {
    const HRESULT hr = realVoice_->SetChannelVolumes(Channels, pVolumes, OperationSet);
    if (SUCCEEDED(hr) && pVolumes != nullptr && Channels > 0u && owner_ != nullptr) {
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        std::vector<float> vols(pVolumes, pVolumes + Channels);
        std::vector<PromotionTransition> transitions;
        owner_->Graph().SetChannelVolumes(voiceId_, vols, OperationSet, transitions);
        owner_->ApplyTransitionsLocked(transitions);
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetChannelVolumes(UINT32 Channels, float* pVolumes) {
    realVoice_->GetChannelVolumes(Channels, pVolumes);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetOutputMatrix(
    IXAudio2Voice27* pDestinationVoice,
    UINT32 SourceChannels,
    UINT32 DestinationChannels,
    const float* pLevelMatrix,
    UINT32 OperationSet) {
    IXAudio2Voice27* realDest = owner_->UnwrapVoice(pDestinationVoice);
    if (pLevelMatrix == nullptr || SourceChannels == 0u || DestinationChannels == 0u ||
        owner_ == nullptr || tapXapo_ == nullptr) {
        return realVoice_->SetOutputMatrix(realDest, SourceChannels, DestinationChannels, pLevelMatrix, OperationSet);
    }

    const uint64_t destId = owner_->ResolveDestinationVoice(voiceId_, pDestinationVoice);
    const int32_t lfeIdx = FindLfeChannelIndex(owner_->MasteringChannelMask(), DestinationChannels);
    const SubmixDestFlags destFlags = owner_->Graph().GetDestinationFlags(destId);

    std::lock_guard<std::mutex> lock(owner_->RegistryMutex());

    // Always cache exact vanilla matrix for GetOutputMatrix consistency & demotion restore
    const size_t elemCount = static_cast<size_t>(SourceChannels) * static_cast<size_t>(DestinationChannels);
    CachedSendMatrix& cm = cachedMatrices_[destId];
    cm.srcCh = SourceChannels;
    cm.dstCh = DestinationChannels;
    cm.lfeIdx = lfeIdx;
    cm.coeffs.assign(pLevelMatrix, pLevelMatrix + elemCount);

    const CorrelationResult corr = MatchOutputMatrix(
        destId,
        destFlags.isReverb,
        destFlags.hasAudibleFx,
        owner_->BypassEffectSubmixes(),
        pLevelMatrix,
        SourceChannels,
        DestinationChannels,
        lfeIdx,
        stickyBinding_);

    if (!corr.matched) {
        return realVoice_->SetOutputMatrix(realDest, SourceChannels, DestinationChannels, pLevelMatrix, OperationSet);
    }

    std::vector<PromotionTransition> transitions;
    owner_->Graph().SetSource3DState(
        voiceId_, destId, corr.channelPosRH, corr.dryGain, OperationSet, transitions);

    const bool isPromotedNow = (snapshotLock_ != nullptr) && snapshotLock_->Load().promoted;

    HRESULT hr = S_OK;
    if (isPromotedNow) {
        std::vector<float> zeroed(elemCount, 0.0f);
        BuildLfePreservingZeroMatrix(pLevelMatrix, zeroed.data(), SourceChannels, DestinationChannels, lfeIdx);
        hr = realVoice_->SetOutputMatrix(realDest, SourceChannels, DestinationChannels, zeroed.data(), OperationSet);
    } else {
        hr = realVoice_->SetOutputMatrix(realDest, SourceChannels, DestinationChannels, pLevelMatrix, OperationSet);
    }

    // Apply overflow transitions for any other voices (skip this voice, already updated above)
    for (const auto& t : transitions) {
        if (t.voiceId != voiceId_) {
            std::vector<PromotionTransition> single{t};
            owner_->ApplyTransitionsLocked(single);
        }
    }
    return hr;
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetOutputMatrix(
    IXAudio2Voice27* pDestinationVoice,
    UINT32 SourceChannels,
    UINT32 DestinationChannels,
    float* pLevelMatrix) {
    if (pLevelMatrix != nullptr && owner_ != nullptr && snapshotLock_ != nullptr &&
        snapshotLock_->Load().promoted) {
        const uint64_t destId = owner_->ResolveDestinationVoice(voiceId_, pDestinationVoice);
        std::lock_guard<std::mutex> lock(owner_->RegistryMutex());
        auto it = cachedMatrices_.find(destId);
        if (it != cachedMatrices_.end() &&
            it->second.srcCh == SourceChannels &&
            it->second.dstCh == DestinationChannels) {
            std::memcpy(pLevelMatrix, it->second.coeffs.data(), it->second.coeffs.size() * sizeof(float));
            return;
        }
    }
    realVoice_->GetOutputMatrix(
        owner_->UnwrapVoice(pDestinationVoice), SourceChannels, DestinationChannels, pLevelMatrix);
}

void STDMETHODCALLTYPE WrappedSourceVoice::DestroyVoice() {
    // 3-step race-free, deadlock-free teardown:
    // 1. Acquire RegistryMutex, detach from registry & SubmixGraph (promoted=false), release mutex
    if (owner_ != nullptr) {
        owner_->DetachVoiceBeforeDestroy(voiceId_, this, false);
    }
    // 2. Call real DestroyVoice with NO mutex held (drains XAudio2 realtime audio thread)
    if (realVoice_ != nullptr) {
        realVoice_->DestroyVoice();
        realVoice_ = nullptr;
    }
    // 3. Free XAPO, Seqlock, and wrapper state
    if (tapXapo_ != nullptr) {
        tapXapo_->Release();
        tapXapo_ = nullptr;
    }
    delete snapshotLock_;
    snapshotLock_ = nullptr;
    delete this;
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::Start(UINT32 Flags, UINT32 OperationSet) {
    return realVoice_->Start(Flags, OperationSet);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::Stop(UINT32 Flags, UINT32 OperationSet) {
    return realVoice_->Stop(Flags, OperationSet);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SubmitSourceBuffer(
    const XAUDIO2_BUFFER_27* pBuffer, const XAUDIO2_BUFFER_WMA_27* pBufferWMA) {
    return realVoice_->SubmitSourceBuffer(pBuffer, pBufferWMA);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::FlushSourceBuffers() {
    return realVoice_->FlushSourceBuffers();
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::Discontinuity() {
    return realVoice_->Discontinuity();
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::ExitLoop(UINT32 OperationSet) {
    return realVoice_->ExitLoop(OperationSet);
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetState(XAUDIO2_VOICE_STATE_27* pVoiceState) {
    realVoice_->GetState(pVoiceState);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetFrequencyRatio(float Ratio, UINT32 OperationSet) {
    return realVoice_->SetFrequencyRatio(Ratio, OperationSet);
}

void STDMETHODCALLTYPE WrappedSourceVoice::GetFrequencyRatio(float* pRatio) {
    realVoice_->GetFrequencyRatio(pRatio);
}

HRESULT STDMETHODCALLTYPE WrappedSourceVoice::SetSourceSampleRate(UINT32 NewSourceSampleRate) {
    return realVoice_->SetSourceSampleRate(NewSourceSampleRate);
}

} // namespace fo4_spatial
