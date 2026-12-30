#pragma once

#include "core/submix_graph.h"
#include "proxy/xaudio27_abi.h"

#include <atomic>
#include <cstdint>

namespace fo4_spatial {

// Inspects a game-provided XAPO (IUnknown*) by querying IID_IXAPO_27 first,
// falling back to Windows 8+ IID_IXAPO, reading GetRegistrationProperties,
// classifying via ClassifyEffect, and freeing properties via CoTaskMemFree.
EffectClassification InspectEffectMetadata(IUnknown* pEffect) noexcept;

// Base class for all custom in-place XAPOs in this project.
// Answers IID_IUnknown, IID_IXAPO_27 (XAudio2.7), and IID_IXAPO_28 (Win8+).
class DualIidXapoBase : public IXAPO27 {
public:
    DualIidXapoBase(const GUID& clsid, const wchar_t* friendlyName) noexcept;
    virtual ~DualIidXapoBase() = default;

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IXAPO27
    HRESULT STDMETHODCALLTYPE GetRegistrationProperties(
        XAPO_REGISTRATION_PROPERTIES_27** ppRegistrationProperties) override;
    HRESULT STDMETHODCALLTYPE IsInputFormatSupported(
        const WAVEFORMATEX* pOutputFormat,
        const WAVEFORMATEX* pRequestedInputFormat,
        WAVEFORMATEX** ppSupportedInputFormat) override;
    HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(
        const WAVEFORMATEX* pInputFormat,
        const WAVEFORMATEX* pRequestedOutputFormat,
        WAVEFORMATEX** ppSupportedOutputFormat) override;
    HRESULT STDMETHODCALLTYPE Initialize(const void* pData, UINT32 DataByteSize) override;
    void STDMETHODCALLTYPE Reset() override;
    HRESULT STDMETHODCALLTYPE LockForProcess(
        UINT32 InputLockedParameterCount,
        const XAPO_LOCKFORPROCESS_PARAMETERS_27* pInputLockedParameters,
        UINT32 OutputLockedParameterCount,
        const XAPO_LOCKFORPROCESS_PARAMETERS_27* pOutputLockedParameters) override;
    void STDMETHODCALLTYPE UnlockForProcess() override;
    UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 OutputFrameCount) override;
    UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 InputFrameCount) override;

protected:
    virtual void OnLocked(uint32_t channels, uint32_t sampleRate, uint32_t maxFrames) noexcept {
        (void)channels;
        (void)sampleRate;
        (void)maxFrames;
    }
    virtual void OnUnlocked() noexcept {}

    uint32_t LockedChannels() const noexcept { return lockedChannels_; }
    uint32_t LockedSampleRate() const noexcept { return lockedSampleRate_; }
    uint32_t LockedMaxFrames() const noexcept { return lockedMaxFrames_; }
    bool IsLocked() const noexcept { return isLocked_; }

private:
    static bool IsIeeeFloat32Format(const WAVEFORMATEX* fmt) noexcept;
    static WAVEFORMATEX* ClonePreferredFloat32Format(const WAVEFORMATEX* referenceFmt) noexcept;

    std::atomic<ULONG> refCount_{1};
    XAPO_REGISTRATION_PROPERTIES_27 regProps_{};
    uint32_t lockedChannels_ = 0;
    uint32_t lockedSampleRate_ = 0;
    uint32_t lockedMaxFrames_ = 0;
    bool isLocked_ = false;
};

} // namespace fo4_spatial
