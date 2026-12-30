#include "proxy/xapo_base.h"

#include <objbase.h>

#include <cstring>
#include <cwchar>

namespace fo4_spatial {

namespace {

EffectGuid ToEffectGuid(const GUID& g) noexcept {
    EffectGuid out{};
    out.data1 = g.Data1;
    out.data2 = g.Data2;
    out.data3 = g.Data3;
    std::memcpy(out.data4.data(), g.Data4, 8);
    return out;
}

} // namespace

EffectClassification InspectEffectMetadata(IUnknown* pEffect) noexcept {
    if (pEffect == nullptr) {
        return EffectClassification{false, false, false};
    }

    IXAPO27* xapo = nullptr;
    HRESULT hr = pEffect->QueryInterface(kIidIXAPO_27, reinterpret_cast<void**>(&xapo));
    if (FAILED(hr) || xapo == nullptr) {
        hr = pEffect->QueryInterface(kIidIXAPO_28, reinterpret_cast<void**>(&xapo));
    }
    if (FAILED(hr) || xapo == nullptr) {
        return EffectClassification{false, false, true};
    }

    XAPO_REGISTRATION_PROPERTIES_27* props = nullptr;
    hr = xapo->GetRegistrationProperties(&props);
    xapo->Release();

    if (FAILED(hr) || props == nullptr) {
        return EffectClassification{false, false, true};
    }

    std::wstring friendly;
    props->FriendlyName[255] = L'\0';
    friendly = props->FriendlyName;
    const EffectGuid guid = ToEffectGuid(props->clsid);
    CoTaskMemFree(props);

    return ClassifyEffect(guid, friendly);
}

DualIidXapoBase::DualIidXapoBase(const GUID& clsid, const wchar_t* friendlyName) noexcept {
    regProps_.clsid = clsid;
    if (friendlyName != nullptr) {
        wcsncpy_s(regProps_.FriendlyName, friendlyName, _TRUNCATE);
    }
    wcsncpy_s(regProps_.CopyrightInfo, L"fo4-spatial-audio", _TRUNCATE);
    regProps_.MajorVersion = 1u;
    regProps_.MinorVersion = 0u;
    regProps_.Flags = kXapoAllInplaceFlags;
    regProps_.MinInputBufferCount = 1u;
    regProps_.MaxInputBufferCount = 1u;
    regProps_.MinOutputBufferCount = 1u;
    regProps_.MaxOutputBufferCount = 1u;
}

HRESULT STDMETHODCALLTYPE DualIidXapoBase::QueryInterface(REFIID riid, void** ppvObject) {
    if (ppvObject == nullptr) {
        return E_POINTER;
    }
    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, kIidIXAPO_27) ||
        IsEqualIID(riid, kIidIXAPO_28)) {
        *ppvObject = static_cast<IXAPO27*>(this);
        AddRef();
        return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE DualIidXapoBase::AddRef() {
    return refCount_.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

ULONG STDMETHODCALLTYPE DualIidXapoBase::Release() {
    const ULONG count = refCount_.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
    if (count == 0u) {
        delete this;
    }
    return count;
}

HRESULT STDMETHODCALLTYPE DualIidXapoBase::GetRegistrationProperties(
    XAPO_REGISTRATION_PROPERTIES_27** ppRegistrationProperties) {
    if (ppRegistrationProperties == nullptr) {
        return E_POINTER;
    }
    auto* copy = static_cast<XAPO_REGISTRATION_PROPERTIES_27*>(
        CoTaskMemAlloc(sizeof(XAPO_REGISTRATION_PROPERTIES_27)));
    if (copy == nullptr) {
        return E_OUTOFMEMORY;
    }
    std::memcpy(copy, &regProps_, sizeof(XAPO_REGISTRATION_PROPERTIES_27));
    *ppRegistrationProperties = copy;
    return S_OK;
}

bool DualIidXapoBase::IsIeeeFloat32Format(const WAVEFORMATEX* fmt) noexcept {
    if (fmt == nullptr || fmt->wBitsPerSample != 32u || fmt->nChannels == 0u || fmt->nChannels > 64u) {
        return false;
    }
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
        return true;
    }
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22u) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        return IsEqualGUID(ext->SubFormat, kSubFormatIeeeFloat) != FALSE;
    }
    return false;
}

WAVEFORMATEX* DualIidXapoBase::ClonePreferredFloat32Format(const WAVEFORMATEX* refFmt) noexcept {
    if (refFmt == nullptr) {
        return nullptr;
    }
    auto* out = static_cast<WAVEFORMATEX*>(CoTaskMemAlloc(sizeof(WAVEFORMATEX)));
    if (out == nullptr) {
        return nullptr;
    }
    out->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    out->nChannels = (refFmt->nChannels > 0u) ? refFmt->nChannels : 2u;
    out->nSamplesPerSec = (refFmt->nSamplesPerSec > 0u) ? refFmt->nSamplesPerSec : 48000u;
    out->wBitsPerSample = 32u;
    out->nBlockAlign = static_cast<WORD>(out->nChannels * 4u);
    out->nAvgBytesPerSec = out->nSamplesPerSec * out->nBlockAlign;
    out->cbSize = 0u;
    return out;
}

HRESULT STDMETHODCALLTYPE DualIidXapoBase::IsInputFormatSupported(
    const WAVEFORMATEX* pOutputFormat,
    const WAVEFORMATEX* pRequestedInputFormat,
    WAVEFORMATEX** ppSupportedInputFormat) {
    if (pOutputFormat == nullptr || pRequestedInputFormat == nullptr) {
        return E_INVALIDARG;
    }
    if (IsIeeeFloat32Format(pRequestedInputFormat) &&
        pRequestedInputFormat->nChannels == pOutputFormat->nChannels &&
        pRequestedInputFormat->nSamplesPerSec == pOutputFormat->nSamplesPerSec) {
        return S_OK;
    }
    if (ppSupportedInputFormat != nullptr) {
        *ppSupportedInputFormat = ClonePreferredFloat32Format(pOutputFormat);
    }
    return kXapoEFormatUnsupported;
}

HRESULT STDMETHODCALLTYPE DualIidXapoBase::IsOutputFormatSupported(
    const WAVEFORMATEX* pInputFormat,
    const WAVEFORMATEX* pRequestedOutputFormat,
    WAVEFORMATEX** ppSupportedOutputFormat) {
    if (pInputFormat == nullptr || pRequestedOutputFormat == nullptr) {
        return E_INVALIDARG;
    }
    if (IsIeeeFloat32Format(pRequestedOutputFormat) &&
        pRequestedOutputFormat->nChannels == pInputFormat->nChannels &&
        pRequestedOutputFormat->nSamplesPerSec == pInputFormat->nSamplesPerSec) {
        return S_OK;
    }
    if (ppSupportedOutputFormat != nullptr) {
        *ppSupportedOutputFormat = ClonePreferredFloat32Format(pInputFormat);
    }
    return kXapoEFormatUnsupported;
}

HRESULT STDMETHODCALLTYPE DualIidXapoBase::Initialize(const void*, UINT32) {
    return S_OK;
}

void STDMETHODCALLTYPE DualIidXapoBase::Reset() {}

HRESULT STDMETHODCALLTYPE DualIidXapoBase::LockForProcess(
    UINT32 InputLockedParameterCount,
    const XAPO_LOCKFORPROCESS_PARAMETERS_27* pInputLockedParameters,
    UINT32 OutputLockedParameterCount,
    const XAPO_LOCKFORPROCESS_PARAMETERS_27* pOutputLockedParameters) {
    if (InputLockedParameterCount != 1u || OutputLockedParameterCount != 1u ||
        pInputLockedParameters == nullptr || pOutputLockedParameters == nullptr ||
        pInputLockedParameters[0].pFormat == nullptr ||
        pOutputLockedParameters[0].pFormat == nullptr) {
        return E_INVALIDARG;
    }

    const WAVEFORMATEX* inFmt = pInputLockedParameters[0].pFormat;
    const WAVEFORMATEX* outFmt = pOutputLockedParameters[0].pFormat;
    if (!IsIeeeFloat32Format(inFmt) || !IsIeeeFloat32Format(outFmt) ||
        inFmt->nChannels != outFmt->nChannels ||
        inFmt->nSamplesPerSec != outFmt->nSamplesPerSec) {
        return kXapoEFormatUnsupported;
    }

    lockedChannels_ = inFmt->nChannels;
    lockedSampleRate_ = inFmt->nSamplesPerSec;
    lockedMaxFrames_ = pInputLockedParameters[0].MaxFrameCount;
    isLocked_ = true;
    OnLocked(lockedChannels_, lockedSampleRate_, lockedMaxFrames_);
    return S_OK;
}

void STDMETHODCALLTYPE DualIidXapoBase::UnlockForProcess() {
    isLocked_ = false;
    OnUnlocked();
}

UINT32 STDMETHODCALLTYPE DualIidXapoBase::CalcInputFrames(UINT32 OutputFrameCount) {
    return OutputFrameCount;
}

UINT32 STDMETHODCALLTYPE DualIidXapoBase::CalcOutputFrames(UINT32 InputFrameCount) {
    return InputFrameCount;
}

} // namespace fo4_spatial
