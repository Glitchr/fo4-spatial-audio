#include "spatial/spatial_engine.h"
#include "spatial/device_monitor.h"
#include "config/logger.h"
#include "core/bed_limiter.h"
#include "core/math_spatial.h"

#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <spatialaudioclient.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace fo4_spatial {

namespace {

// Process-wide single active SpatialEngine registry.
// When Addictol (bAudioSwitch) or a game creates a fresh IXAudio2 without
// releasing the previous one, the newer SpatialEngine immediately supersedes
// the older one so two render threads never fight over the Spatial Audio budget.
std::mutex g_activeEngineMutex;
SpatialEngine* g_activeEngine = nullptr;

class StreamBudgetNotify final : public ISpatialAudioObjectRenderStreamNotify {
public:
    StreamBudgetNotify(std::atomic<int32_t>* pendingBudget, HANDLE hNotifyEvent) noexcept
        : pendingBudget_(pendingBudget), hNotifyEvent_(hNotifyEvent) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (ppvObject == nullptr) {
            return E_POINTER;
        }
        if (IsEqualIID(riid, IID_IUnknown) ||
            IsEqualIID(riid, __uuidof(ISpatialAudioObjectRenderStreamNotify))) {
            *ppvObject = static_cast<ISpatialAudioObjectRenderStreamNotify*>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return refCount_.fetch_add(1u, std::memory_order_relaxed) + 1u;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = refCount_.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
        if (n == 0u) {
            delete this;
        }
        return n;
    }

    HRESULT STDMETHODCALLTYPE OnAvailableDynamicObjectCountChange(
        ISpatialAudioObjectRenderStreamBase*,
        LONGLONG,
        UINT32 availableDynamicObjectCountChange) override {
        if (pendingBudget_ != nullptr) {
            pendingBudget_->store(
                static_cast<int32_t>(availableDynamicObjectCountChange),
                std::memory_order_release);
        }
        if (hNotifyEvent_ != nullptr) {
            SetEvent(hNotifyEvent_);
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> refCount_{1};
    std::atomic<int32_t>* pendingBudget_ = nullptr;
    HANDLE hNotifyEvent_ = nullptr;
};

template <typename T>
void SafeRelease(T*& ptr) noexcept {
    if (ptr != nullptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

bool SelectPreferredMono48kFloatFormat(
    ISpatialAudioClient* client,
    WAVEFORMATEX& outFmt) noexcept {
    IAudioFormatEnumerator* enumerator = nullptr;
    if (FAILED(client->GetSupportedAudioObjectFormatEnumerator(&enumerator)) || enumerator == nullptr) {
        return false;
    }

    UINT32 count = 0;
    bool found = false;
    if (SUCCEEDED(enumerator->GetCount(&count)) && count > 0u) {
        WAVEFORMATEX* fallback = nullptr;
        for (UINT32 i = 0; i < count; ++i) {
            WAVEFORMATEX* fmt = nullptr;
            if (FAILED(enumerator->GetFormat(i, &fmt)) || fmt == nullptr) {
                continue;
            }
            if (fallback == nullptr) {
                fallback = fmt;
            }
            if (fmt->nChannels == 1u &&
                fmt->nSamplesPerSec == kSpatialSampleRate &&
                fmt->wBitsPerSample == 32u) {
                outFmt = *fmt;
                found = true;
                break;
            }
        }
        if (!found && fallback != nullptr) {
            outFmt = *fallback;
            found = true;
        }
    }

    enumerator->Release();
    return found;
}

} // namespace

SpatialEngine::SpatialEngine(
    WrappedIXAudio2* owner,
    const BridgeConfig& initialConfig,
    const std::wstring& rootIniPath,
    const std::wstring& mcmIniPath,
    bool selfDeleteOnEngineRelease)
    : owner_(owner),
      rootIniPath_(rootIniPath),
      mcmIniPath_(mcmIniPath),
      selfDeleteOnEngineRelease_(selfDeleteOnEngineRelease),
      config_(initialConfig) {
    hStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    hRebuildEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    hMasteringChangeEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    hMasteringPausedEvent_ = CreateEventW(nullptr, TRUE, TRUE, nullptr);
}

SpatialEngine::~SpatialEngine() {
    Stop();
    if (hStopEvent_) CloseHandle(hStopEvent_);
    if (hRebuildEvent_) CloseHandle(hRebuildEvent_);
    if (hMasteringChangeEvent_) CloseHandle(hMasteringChangeEvent_);
    if (hMasteringPausedEvent_) CloseHandle(hMasteringPausedEvent_);
}

void SpatialEngine::SetDistanceScaleCallback(DistanceScaleCallback cb) {
    distanceScaleCb_ = std::move(cb);
}

void SpatialEngine::Start() {
    if (started_) {
        return;
    }
    stopRequested_.store(false, std::memory_order_release);
    superseded_.store(false, std::memory_order_release);
    if (hStopEvent_) {
        ResetEvent(hStopEvent_);
    }

    SpatialEngine* previous = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_activeEngineMutex);
        previous = g_activeEngine;
        g_activeEngine = this;
    }
    if (previous != nullptr && previous != this) {
        previous->Supersede();
    }

    started_ = true;
    renderThread_ = std::thread(&SpatialEngine::RenderThreadMain, this);
}

void SpatialEngine::Stop() {
    {
        std::lock_guard<std::mutex> lock(g_activeEngineMutex);
        if (g_activeEngine == this) {
            g_activeEngine = nullptr;
        }
    }
    if (!started_) {
        return;
    }
    stopRequested_.store(true, std::memory_order_release);
    if (hStopEvent_) SetEvent(hStopEvent_);
    if (hMasteringPausedEvent_) SetEvent(hMasteringPausedEvent_);
    if (renderThread_.joinable()) {
        renderThread_.join();
    }
    started_ = false;
}

void SpatialEngine::Supersede() noexcept {
    superseded_.store(true, std::memory_order_release);
    if (owner_ != nullptr) {
        owner_->MarkEngineSuperseded();
    }
    if (hRebuildEvent_) SetEvent(hRebuildEvent_);
    if (hMasteringChangeEvent_) SetEvent(hMasteringChangeEvent_);
}

void SpatialEngine::OnMasteringVoiceCreated(
    uint32_t channels, uint32_t sampleRate, uint32_t channelMask) noexcept {
    masterChannels_.store(channels, std::memory_order_release);
    masterSampleRate_.store(sampleRate, std::memory_order_release);
    masterChannelMask_.store(channelMask, std::memory_order_release);
    if (hMasteringPausedEvent_) {
        ResetEvent(hMasteringPausedEvent_);
    }
    masteringReady_.store(true, std::memory_order_release);
    if (hMasteringChangeEvent_) {
        SetEvent(hMasteringChangeEvent_);
    }
}

void SpatialEngine::OnMasteringVoiceDestroyed() noexcept {
    masteringReady_.store(false, std::memory_order_release);
    if (hMasteringChangeEvent_) {
        SetEvent(hMasteringChangeEvent_);
    }
    if (started_ && hMasteringPausedEvent_ != nullptr) {
        WaitForSingleObject(hMasteringPausedEvent_, 2000u);
    }
}

void SpatialEngine::OnEngineReleased() noexcept {
    Stop();
    if (selfDeleteOnEngineRelease_) {
        delete this;
    }
}

SpatialEngineStats SpatialEngine::GetStats() const noexcept {
    return SpatialEngineStats{
        streamActive_.load(std::memory_order_acquire),
        activeMaxDynamic_.load(std::memory_order_acquire),
        activeStaticBedCount_.load(std::memory_order_acquire),
        renderPasses_.load(std::memory_order_acquire),
        userBypassed_.load(std::memory_order_acquire),
        staticBufOk_.load(std::memory_order_acquire),
        staticBufFail_.load(std::memory_order_acquire),
        maxBedPeakMilli_.load(std::memory_order_relaxed),
        maxDynPeakMilli_.load(std::memory_order_relaxed),
        streamActivations_.load(std::memory_order_relaxed),
    };
}

void SpatialEngine::PollHotkeyAndConfig(
    ConfigWatcher& watcher,
    uint64_t& lastConfigPollMs,
    bool& outNeedsRebuild,
    bool& outBypassToggled) {
    outNeedsRebuild = false;
    outBypassToggled = false;

    // 1. Edge-triggered live A/B toggle hotkey (default Shift+F11)
    if (config_.toggleHotkey != 0u) {
        const bool keyDown = (GetAsyncKeyState(static_cast<int>(config_.toggleHotkey)) & 0x8000) != 0;
        const bool shiftOk = !config_.toggleHotkeyShift ||
            ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
        const bool comboDown = keyDown && shiftOk;
        if (comboDown && !prevHotkeyDown_) {
            const bool nowBypassed = !userBypassed_.load(std::memory_order_acquire);
            userBypassed_.store(nowBypassed, std::memory_order_release);
            outBypassToggled = true;
            GlobalLogger().Log(
                LogLevel::Info,
                "Hotkey A/B toggle: %s (passes=%llu, dropped=%llu, underruns=%llu, slipped=%llu, "
                "bedPeakMilli=%u, dynPeakMilli=%u, dynJumpMilli=%u, dynActiveMax=%u, dynMinDistMm=%u, "
                "voiceFlt=%llu, outFlt=%llu)",
                nowBypassed ? "Bypass (Vanilla XAudio2)" : "Spatial Audio Active",
                static_cast<unsigned long long>(renderPasses_.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>((owner_ && owner_->RingBuffer()) ? owner_->RingBuffer()->DroppedCount() : 0u),
                static_cast<unsigned long long>(underrunCount_.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(slippedFrames_.load(std::memory_order_relaxed)),
                maxBedPeakMilli_.load(std::memory_order_relaxed),
                maxDynPeakMilli_.load(std::memory_order_relaxed),
                maxDynJumpMilli_.load(std::memory_order_relaxed),
                maxDynActive_.load(std::memory_order_relaxed),
                minDynDistMilli_.load(std::memory_order_relaxed),
                static_cast<unsigned long long>(owner_ ? owner_->VoiceFilterCalls() : 0u),
                static_cast<unsigned long long>(owner_ ? owner_->OutputFilterCalls() : 0u));
        }
        prevHotkeyDown_ = comboDown;
    }

    // 2. Poll INI / MCM mtime every 500 ms
    const uint64_t nowMs = GetTickCount64();
    if (!rootIniPath_.empty() || !mcmIniPath_.empty()) {
        if ((nowMs - lastConfigPollMs) >= 500ull) {
            lastConfigPollMs = nowMs;
            BridgeConfig reloaded{};
            bool needsRebuild = false;
            if (watcher.PollIfChanged(reloaded, needsRebuild)) {
                const bool enabledChanged = (reloaded.enabled != config_.enabled);
                config_ = reloaded;
                GlobalLogger().SetLevel(config_.logLevel);
                if (owner_ != nullptr) {
                    owner_->ApplyConfig(config_);
                }
                if (distanceScaleCb_) {
                    distanceScaleCb_(config_.distanceScale);
                }
                GlobalLogger().Log(
                    LogLevel::Info,
                    "Hot-reloaded INI config (enabled=%d, mode=%s, stereoBed=%s, maxDyn=%u, distScale=%.3f)",
                    config_.enabled ? 1 : 0,
                    config_.mode == BridgeMode::Unified ? "unified" : "split",
                    config_.stereoBedMode == StereoBedMode::Stereo ? "stereo" : "speakers",
                    config_.maxDynamicObjects,
                    config_.distanceScale);
                outNeedsRebuild = needsRebuild || enabledChanged;
            }
        }
    }
}

void SpatialEngine::RenderThreadMain() {
    // Strictly initialize COM MTA on our dedicated render thread (never game threads!)
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    DWORD mmcssTaskIdx = 0;
    HANDLE hMmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcssTaskIdx);

    IMMDeviceEnumerator* enumerator = nullptr;
    DeviceMonitor* deviceMonitor = nullptr;
    if (SUCCEEDED(CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) &&
        enumerator != nullptr) {
        deviceMonitor = new DeviceMonitor(hRebuildEvent_);
        enumerator->RegisterEndpointNotificationCallback(deviceMonitor);
    }

    ConfigWatcher watcher;
    if (!rootIniPath_.empty() || !mcmIniPath_.empty()) {
        watcher.Initialize(rootIniPath_, mcmIniPath_);
    }
    uint64_t lastConfigPollMs = GetTickCount64();

    // Heap-allocate PulledSpatialBlock once for the thread lifetime (~560 KB)
    auto pulledBlock = std::make_unique<PulledSpatialBlock>();
    SpatialSampleFifo fifo;

    HANDLE hSpatialEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bool loggedUnavailable = false;
    bool loggedSuperseded = false;
    bool forceSplitBedFallback = false;

    while (!stopRequested_.load(std::memory_order_acquire)) {
        if (superseded_.load(std::memory_order_acquire)) {
            if (!loggedSuperseded) {
                loggedSuperseded = true;
                GlobalLogger().Log(
                    LogLevel::Info,
                    "SpatialEngine superseded by newer XAudio2 instance; parking legacy engine");
            }
            streamActive_.store(false, std::memory_order_release);
            activeMaxDynamic_.store(0u, std::memory_order_release);
            activeStaticBedCount_.store(0u, std::memory_order_release);
            if (owner_ != nullptr) {
                owner_->SetSpatialActive(false);
            }
            fifo.Reset();
            if (hMasteringPausedEvent_ != nullptr) {
                SetEvent(hMasteringPausedEvent_);
            }
            WaitForSingleObject(hStopEvent_, 100u);
            continue;
        }

        bool cfgRebuild = false;
        bool bypassToggled = false;
        PollHotkeyAndConfig(watcher, lastConfigPollMs, cfgRebuild, bypassToggled);
        if (cfgRebuild) {
            forceSplitBedFallback = false;
        }

        const bool shouldRun =
            masteringReady_.load(std::memory_order_acquire) &&
            config_.enabled &&
            !userBypassed_.load(std::memory_order_acquire) &&
            owner_ != nullptr &&
            enumerator != nullptr &&
            hSpatialEvent != nullptr;

        if (!shouldRun) {
            loggedUnavailable = false;
            forceSplitBedFallback = false;
            streamActive_.store(false, std::memory_order_release);
            activeMaxDynamic_.store(0u, std::memory_order_release);
            activeStaticBedCount_.store(0u, std::memory_order_release);
            if (owner_ != nullptr) {
                owner_->SetSpatialActive(false);
            }
            fifo.Reset();
            if (!masteringReady_.load(std::memory_order_acquire) && hMasteringPausedEvent_ != nullptr) {
                SetEvent(hMasteringPausedEvent_);
            }

            HANDLE waitHandles[3] = {hStopEvent_, hRebuildEvent_, hMasteringChangeEvent_};
            WaitForMultipleObjects(3, waitHandles, FALSE, 20u);
            continue;
        }

        // Probe default eRender / eConsole endpoint for Spatial Audio capability
        IMMDevice* device = nullptr;
        ISpatialAudioClient* spatialClient = nullptr;
        UINT32 endpointMaxDyn = 0u;
        AudioObjectType nativeStaticMask = AudioObjectType_None;

        HRESULT hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        if (SUCCEEDED(hr) && device != nullptr) {
            hr = device->Activate(
                __uuidof(ISpatialAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                reinterpret_cast<void**>(&spatialClient));
        }
        if (SUCCEEDED(hr) && spatialClient != nullptr) {
            hr = spatialClient->GetMaxDynamicObjectCount(&endpointMaxDyn);
            spatialClient->GetNativeStaticObjectTypeMask(&nativeStaticMask);
        }

        // Mandatory gate: activate Spatial Audio ONLY when GetMaxDynamicObjectCount() > 0
        if (FAILED(hr) || spatialClient == nullptr || endpointMaxDyn == 0u) {
            if (!loggedUnavailable) {
                loggedUnavailable = true;
                GlobalLogger().Log(
                    LogLevel::Info,
                    "Spatial Audio unavailable on default endpoint (hr=0x%08X, maxDynamic=%u); XAudio2 passthrough active",
                    static_cast<unsigned>(hr),
                    endpointMaxDyn);
            }
            SafeRelease(spatialClient);
            SafeRelease(device);
            streamActive_.store(false, std::memory_order_release);
            activeMaxDynamic_.store(0u, std::memory_order_release);
            activeStaticBedCount_.store(0u, std::memory_order_release);
            owner_->SetSpatialActive(false);

            HANDLE waitHandles[3] = {hStopEvent_, hRebuildEvent_, hMasteringChangeEvent_};
            WaitForMultipleObjects(3, waitHandles, FALSE, 500u);
            continue;
        }

        WAVEFORMATEX preferredFmt{};
        if (!SelectPreferredMono48kFloatFormat(spatialClient, preferredFmt)) {
            SafeRelease(spatialClient);
            SafeRelease(device);
            owner_->SetSpatialActive(false);
            HANDLE waitHandles[3] = {hStopEvent_, hRebuildEvent_, hMasteringChangeEvent_};
            WaitForMultipleObjects(3, waitHandles, FALSE, 500u);
            continue;
        }

        // Compute static bed mapping from active MasteringVoice channel mask & count
        uint32_t bedTypes[kMaxBedChannels] = {};
        uint32_t bedCount = 0u;
        AudioObjectType staticMask = AudioObjectType_None;
        bool useUnifiedBed = (config_.mode == BridgeMode::Unified) && !forceSplitBedFallback;
        if (useUnifiedBed) {
            const uint32_t mCh = masterChannels_.load(std::memory_order_acquire);
            const uint32_t mMask = masterChannelMask_.load(std::memory_order_acquire);
            bedCount = SpeakerMaskToSpatialBedOrder(mMask, mCh, config_.stereoBedMode, bedTypes);
            for (uint32_t i = 0; i < bedCount; ++i) {
                staticMask = static_cast<AudioObjectType>(
                    static_cast<uint32_t>(staticMask) | bedTypes[i]);
            }
        }

        const uint32_t requestedMaxDyn = std::min(endpointMaxDyn, config_.maxDynamicObjects);
        std::atomic<int32_t> pendingBudgetChange{-1};
        auto* streamNotify = new StreamBudgetNotify(&pendingBudgetChange, hSpatialEvent);

        auto tryActivateStream = [&](AudioObjectType maskToTry, ISpatialAudioObjectRenderStream*& outStream) -> HRESULT {
            SpatialAudioObjectRenderStreamActivationParams params{};
            params.ObjectFormat = &preferredFmt;
            params.StaticObjectTypeMask = maskToTry;
            params.MinDynamicObjectCount = 0u;
            params.MaxDynamicObjectCount = requestedMaxDyn;
            params.Category = AudioCategory_GameEffects;
            params.EventHandle = hSpatialEvent;
            params.NotifyObject = streamNotify;

            PROPVARIANT pv{};
            PropVariantInit(&pv);
            pv.vt = VT_BLOB;
            pv.blob.cbSize = sizeof(params);
            pv.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
            return spatialClient->ActivateSpatialAudioStream(
                &pv, __uuidof(ISpatialAudioObjectRenderStream), reinterpret_cast<void**>(&outStream));
        };

        ISpatialAudioObjectRenderStream* stream = nullptr;
        hr = tryActivateStream(staticMask, stream);

        // Fallback #1: if StereoLeft|StereoRight was rejected, retry with FrontLeft|FrontRight
        if ((FAILED(hr) || stream == nullptr) && useUnifiedBed && bedCount > 0u) {
            const uint32_t fbCount = ResolveFallbackStaticBedTypes(bedCount, bedTypes);
            if (fbCount > 0u) {
                AudioObjectType fbMask = AudioObjectType_None;
                for (uint32_t i = 0; i < fbCount; ++i) {
                    fbMask = static_cast<AudioObjectType>(
                        static_cast<uint32_t>(fbMask) | bedTypes[i]);
                }
                GlobalLogger().Log(
                    LogLevel::Warn,
                    "ActivateSpatialAudioStream failed with staticMask=0x%08X (hr=0x%08X); retrying fallback mask=0x%08X",
                    static_cast<unsigned>(staticMask),
                    static_cast<unsigned>(hr),
                    static_cast<unsigned>(fbMask));
                staticMask = fbMask;
                bedCount = fbCount;
                hr = tryActivateStream(staticMask, stream);
            }
        }

        // Fallback #2: if provider still rejects static bed mask, fall back cleanly to Split mode
        // so XAudio2's bed (dialogue/gunfire) remains unmuted while 3D objects still spatialize!
        if ((FAILED(hr) || stream == nullptr) && useUnifiedBed) {
            GlobalLogger().Log(
                LogLevel::Warn,
                "ActivateSpatialAudioStream rejected staticMask=0x%08X (hr=0x%08X, nativeMask=0x%08X); "
                "falling back to Split mode (XAudio2 bed unmuted)",
                static_cast<unsigned>(staticMask),
                static_cast<unsigned>(hr),
                static_cast<unsigned>(nativeStaticMask));
            useUnifiedBed = false;
            bedCount = 0u;
            staticMask = AudioObjectType_None;
            hr = tryActivateStream(staticMask, stream);
        }

        if (FAILED(hr) || stream == nullptr) {
            GlobalLogger().Log(
                LogLevel::Warn,
                "ActivateSpatialAudioStream failed (hr=0x%08X); falling back to passthrough",
                static_cast<unsigned>(hr));
            streamNotify->Release();
            SafeRelease(spatialClient);
            SafeRelease(device);
            owner_->SetSpatialActive(false);

            HANDLE waitHandles[3] = {hStopEvent_, hRebuildEvent_, hMasteringChangeEvent_};
            WaitForMultipleObjects(3, waitHandles, FALSE, 500u);
            continue;
        }

        // Start stream FIRST; activate static bed objects INSIDE BeginUpdatingAudioObjects
        // (per Microsoft ISpatialAudioObjectRenderStream contract!)
        if (FAILED(stream->Start())) {
            SafeRelease(stream);
            streamNotify->Release();
            SafeRelease(spatialClient);
            SafeRelease(device);
            owner_->SetSpatialActive(false);

            HANDLE waitHandles[3] = {hStopEvent_, hRebuildEvent_, hMasteringChangeEvent_};
            WaitForMultipleObjects(3, waitHandles, FALSE, 500u);
            continue;
        }

        loggedUnavailable = false;
        streamActivations_.fetch_add(1u, std::memory_order_relaxed);

        std::vector<ISpatialAudioObject*> staticObjs(bedCount, nullptr);
        const float bedCeiling = ComputeStaticBedLimiterCeiling(bedCount);
        StaticBedLimiter bedLimiter;
        if (bedCount > 0u) {
            bedLimiter.Configure(bedCount, bedCeiling, preferredFmt.nSamplesPerSec);
        }

        uint32_t currentBudget = requestedMaxDyn;
        fifo.Reset();
        owner_->ApplyConfig(config_);
        owner_->SetDynamicBudget(currentBudget);
        owner_->SetSpatialActive(true, useUnifiedBed);

        streamActive_.store(true, std::memory_order_release);
        activeMaxDynamic_.store(currentBudget, std::memory_order_release);
        activeStaticBedCount_.store(bedCount, std::memory_order_release);

        GlobalLogger().Log(
            LogLevel::Info,
            "Spatial %s Mode active: maxDynamic=%u, staticBedChannels=%u (mask=0x%08X, nativeMask=0x%08X, bedCeiling=%.2f), rate=%u Hz",
            useUnifiedBed ? "Unified" : "Split",
            currentBudget,
            bedCount,
            static_cast<unsigned>(staticMask),
            static_cast<unsigned>(nativeStaticMask),
            bedCeiling,
            preferredFmt.nSamplesPerSec);

        std::unordered_map<uint64_t, ISpatialAudioObject*> activeDynamic;
        QuantumRingBuffer* ring = owner_->RingBuffer();
        uint32_t rebuildCooldownMs = 0u;
        bool staticBedActivationFailed = false;
        bool endpointInvalidatedExit = false;

        // Active streaming loop
        while (!stopRequested_.load(std::memory_order_acquire) &&
               !superseded_.load(std::memory_order_acquire) &&
               masteringReady_.load(std::memory_order_acquire)) {
            HANDLE waitHandles[4] = {
                hSpatialEvent,
                hStopEvent_,
                hRebuildEvent_,
                hMasteringChangeEvent_
            };
            const DWORD waitRes = WaitForMultipleObjects(4, waitHandles, FALSE, 50u);

            PollHotkeyAndConfig(watcher, lastConfigPollMs, cfgRebuild, bypassToggled);
            if (cfgRebuild) {
                forceSplitBedFallback = false;
            }
            if (cfgRebuild || bypassToggled || !config_.enabled ||
                userBypassed_.load(std::memory_order_acquire) ||
                superseded_.load(std::memory_order_acquire)) {
                break;
            }

            if (waitRes == WAIT_OBJECT_0 + 1 || waitRes == WAIT_OBJECT_0 + 3) {
                break;
            }
            if (waitRes == WAIT_OBJECT_0 + 2) {
                // Device/provider switch signaled by IMMNotificationClient; allow OS APO swap to settle
                forceSplitBedFallback = false;
                endpointInvalidatedExit = true;
                rebuildCooldownMs = 200u;
                break;
            }

            // Handle dynamic budget reductions from Windows Spatial Audio
            const int32_t budgetNotification = pendingBudgetChange.exchange(-1, std::memory_order_acq_rel);
            if (budgetNotification >= 0) {
                const uint32_t newBudget = std::min(
                    static_cast<uint32_t>(budgetNotification), config_.maxDynamicObjects);
                currentBudget = newBudget;
                activeMaxDynamic_.store(currentBudget, std::memory_order_release);
                owner_->SetDynamicBudget(currentBudget);
                if (currentBudget == 0u) {
                    owner_->SetSpatialActive(false);
                    rebuildCooldownMs = 500u;
                    break;
                }
            }

            // Update dynamic cap if config.maxDynamicObjects changed live
            const uint32_t desiredCap = std::min(endpointMaxDyn, config_.maxDynamicObjects);
            if (desiredCap != currentBudget && budgetNotification < 0) {
                currentBudget = desiredCap;
                activeMaxDynamic_.store(currentBudget, std::memory_order_release);
                owner_->SetDynamicBudget(currentBudget);
            }

            if (waitRes != WAIT_OBJECT_0) {
                continue;
            }

            UINT32 availDyn = 0u;
            UINT32 frameCount = 0u;
            hr = stream->BeginUpdatingAudioObjects(&availDyn, &frameCount);
            if (FAILED(hr)) {
                if (hr == SPTLAUDCLNT_E_RESOURCES_INVALIDATED || hr == AUDCLNT_E_DEVICE_INVALIDATED) {
                    GlobalLogger().Log(
                        LogLevel::Info,
                        "Spatial Audio endpoint/resources invalidated (hr=0x%08X); rebuilding stream",
                        static_cast<unsigned>(hr));
                    forceSplitBedFallback = false;
                    endpointInvalidatedExit = true;
                } else {
                    GlobalLogger().Log(
                        LogLevel::Warn,
                        "BeginUpdatingAudioObjects failed (hr=0x%08X); rebuilding stream",
                        static_cast<unsigned>(hr));
                    endpointInvalidatedExit = true;
                }
                rebuildCooldownMs = 200u;
                break;
            }

            if (ring != nullptr && frameCount > 0u) {
                fifo.Pull(*ring, frameCount, *pulledBlock);
                underrunCount_.store(fifo.UnderrunCount(), std::memory_order_relaxed);
                slippedFrames_.store(fifo.TotalSlippedFrames(), std::memory_order_relaxed);
            } else {
                pulledBlock->frameCount = std::min(frameCount, kMaxQuantumFrames);
                pulledBlock->bedChannels = 0u;
                pulledBlock->voiceCount = 0u;
            }

            const uint32_t pulledFrames = pulledBlock->frameCount;

            // 1. Run channel-linked 1 ms look-ahead limiter on static bed before writing to Spatial Audio
            if (!staticObjs.empty() && pulledFrames > 0u) {
                const uint32_t activeBedCh = std::min(
                    static_cast<uint32_t>(staticObjs.size()), kMaxBedChannels);
                float* bedPtrs[kMaxBedChannels] = {};
                for (uint32_t ch = 0; ch < activeBedCh; ++ch) {
                    if (ch >= pulledBlock->bedChannels) {
                        std::memset(pulledBlock->bed[ch], 0, static_cast<size_t>(pulledFrames) * sizeof(float));
                    }
                    bedPtrs[ch] = pulledBlock->bed[ch];
                }
                bedLimiter.ProcessInPlace(bedPtrs, activeBedCh, pulledFrames);
            }

            // 2. Activate (once) and write static bed channels inside Begin/EndUpdatingAudioObjects
            for (uint32_t ch = 0; ch < staticObjs.size(); ++ch) {
                if (staticObjs[ch] != nullptr) {
                    BOOL isActive = FALSE;
                    if (FAILED(staticObjs[ch]->IsActive(&isActive)) || !isActive) {
                        staticObjs[ch]->Release();
                        staticObjs[ch] = nullptr;
                    }
                }
                if (staticObjs[ch] == nullptr) {
                    ISpatialAudioObject* obj = nullptr;
                    const HRESULT actHr = stream->ActivateSpatialAudioObject(
                        static_cast<AudioObjectType>(bedTypes[ch]), &obj);
                    if (SUCCEEDED(actHr) && obj != nullptr) {
                        staticObjs[ch] = obj;
                    } else {
                        staticBufFail_.fetch_add(1u, std::memory_order_relaxed);
                        GlobalLogger().Log(
                            LogLevel::Warn,
                            "ActivateSpatialAudioObject failed for static bed ch=%u (type=0x%08X, hr=0x%08X); "
                            "switching to Split fallback so XAudio2 bed stays unmuted",
                            ch,
                            bedTypes[ch],
                            static_cast<unsigned>(actHr));
                        staticBedActivationFailed = true;
                        break;
                    }
                }
                BYTE* buf = nullptr;
                UINT32 bufBytes = 0u;
                if (SUCCEEDED(staticObjs[ch]->GetBuffer(&buf, &bufBytes)) && buf != nullptr) {
                    staticBufOk_.fetch_add(1u, std::memory_order_relaxed);
                    const uint32_t maxSamples = bufBytes / sizeof(float);
                    const uint32_t copyN = std::min(pulledFrames, maxSamples);
                    if (ch < kMaxBedChannels && copyN > 0u) {
                        std::memcpy(buf, pulledBlock->bed[ch], static_cast<size_t>(copyN) * sizeof(float));
                        float pk = 0.0f;
                        for (uint32_t i = 0; i < copyN; ++i) {
                            const float a = std::fabs(pulledBlock->bed[ch][i]);
                            if (a > pk) pk = a;
                        }
                        const uint32_t m = static_cast<uint32_t>(std::min(pk, 100.0f) * 1000.0f);
                        if (m > maxBedPeakMilli_.load(std::memory_order_relaxed)) {
                            maxBedPeakMilli_.store(m, std::memory_order_relaxed);
                        }
                    } else if (copyN > 0u) {
                        std::memset(buf, 0, static_cast<size_t>(copyN) * sizeof(float));
                    }
                    if (maxSamples > copyN) {
                        std::memset(
                            buf + static_cast<size_t>(copyN) * sizeof(float),
                            0,
                            static_cast<size_t>(maxSamples - copyN) * sizeof(float));
                    }
                } else {
                    staticBufFail_.fetch_add(1u, std::memory_order_relaxed);
                }
            }

            // 2. Retire missing, inactive, or over-budget dynamic objects
            for (auto it = activeDynamic.begin(); it != activeDynamic.end(); ) {
                ISpatialAudioObject* obj = it->second;
                BOOL isActive = FALSE;
                if (FAILED(obj->IsActive(&isActive)) || !isActive) {
                    obj->Release();
                    it = activeDynamic.erase(it);
                    continue;
                }

                bool presentInBlock = false;
                for (uint32_t v = 0; v < pulledBlock->voiceCount; ++v) {
                    if (pulledBlock->voices[v].voiceId == it->first) {
                        presentInBlock = true;
                        break;
                    }
                }

                if (!presentInBlock || activeDynamic.size() > currentBudget) {
                    obj->SetEndOfStream(0u);
                    obj->Release();
                    it = activeDynamic.erase(it);
                    continue;
                }
                ++it;
            }

            // 3. Update or activate dynamic objects for active voices
            for (uint32_t v = 0; v < pulledBlock->voiceCount; ++v) {
                const PulledVoiceBlock& vb = pulledBlock->voices[v];
                if (vb.voiceId == 0u) {
                    continue;
                }

                ISpatialAudioObject* obj = nullptr;
                auto it = activeDynamic.find(vb.voiceId);
                if (it != activeDynamic.end()) {
                    obj = it->second;
                } else {
                    if (availDyn == 0u || activeDynamic.size() >= currentBudget) {
                        continue;
                    }
                    if (SUCCEEDED(stream->ActivateSpatialAudioObject(AudioObjectType_Dynamic, &obj)) &&
                        obj != nullptr) {
                        activeDynamic[vb.voiceId] = obj;
                        --availDyn;
                    } else {
                        continue;
                    }
                }

                obj->SetPosition(vb.posRH.x, vb.posRH.y, vb.posRH.z);
                obj->SetVolume(1.0f); // Smoothed linear gain is already applied in float32 PCM

                const float distM = std::sqrt(
                    vb.posRH.x * vb.posRH.x + vb.posRH.y * vb.posRH.y + vb.posRH.z * vb.posRH.z);
                const uint32_t distMm = static_cast<uint32_t>(std::min(distM, 10000.0f) * 1000.0f);
                if (distMm < minDynDistMilli_.load(std::memory_order_relaxed)) {
                    minDynDistMilli_.store(distMm, std::memory_order_relaxed);
                }

                BYTE* buf = nullptr;
                UINT32 bufBytes = 0u;
                if (SUCCEEDED(obj->GetBuffer(&buf, &bufBytes)) && buf != nullptr) {
                    dynBufOk_.fetch_add(1u, std::memory_order_relaxed);
                    const uint32_t maxSamples = bufBytes / sizeof(float);
                    const uint32_t copyN = std::min(pulledFrames, maxSamples);
                    if (copyN > 0u) {
                        std::memcpy(buf, vb.samples, static_cast<size_t>(copyN) * sizeof(float));
                        float pk = 0.0f;
                        float maxJ = 0.0f;
                        for (uint32_t i = 0; i < copyN; ++i) {
                            const float a = std::fabs(vb.samples[i]);
                            if (a > pk) pk = a;
                            if (i > 0u) {
                                const float j = std::fabs(vb.samples[i] - vb.samples[i - 1u]);
                                if (j > maxJ) maxJ = j;
                            }
                        }
                        const uint32_t m = static_cast<uint32_t>(std::min(pk, 100.0f) * 1000.0f);
                        if (m > maxDynPeakMilli_.load(std::memory_order_relaxed)) {
                            maxDynPeakMilli_.store(m, std::memory_order_relaxed);
                        }
                        const uint32_t jm = static_cast<uint32_t>(std::min(maxJ, 100.0f) * 1000.0f);
                        if (jm > maxDynJumpMilli_.load(std::memory_order_relaxed)) {
                            maxDynJumpMilli_.store(jm, std::memory_order_relaxed);
                        }
                    }
                    if (maxSamples > copyN) {
                        std::memset(
                            buf + static_cast<size_t>(copyN) * sizeof(float),
                            0,
                            static_cast<size_t>(maxSamples - copyN) * sizeof(float));
                    }
                } else {
                    dynBufFail_.fetch_add(1u, std::memory_order_relaxed);
                }
            }

            const uint32_t activeDynNow = static_cast<uint32_t>(activeDynamic.size());
            if (activeDynNow > maxDynActive_.load(std::memory_order_relaxed)) {
                maxDynActive_.store(activeDynNow, std::memory_order_relaxed);
            }

            hr = stream->EndUpdatingAudioObjects();
            if (FAILED(hr)) {
                GlobalLogger().Log(
                    LogLevel::Warn,
                    "EndUpdatingAudioObjects failed (hr=0x%08X); rebuilding stream",
                    static_cast<unsigned>(hr));
                rebuildCooldownMs = 200u;
                break;
            }
            if (staticBedActivationFailed) {
                forceSplitBedFallback = true;
                rebuildCooldownMs = 50u;
                break;
            }
            renderPasses_.fetch_add(1u, std::memory_order_relaxed);
        }

        // Clean stream teardown
        streamActive_.store(false, std::memory_order_release);
        activeMaxDynamic_.store(0u, std::memory_order_release);
        activeStaticBedCount_.store(0u, std::memory_order_release);
        // On endpoint/device invalidation or supersede, pause capture WITHOUT calling
        // realVoice_->SetOutputMatrix(..., 0) on a dying XAudio2_7 engine (avoids queueing
        // 0x1337F001 CommitChanges ops that trigger XAudio2_7.dll+0034C29 during Addictol Swap).
        if (endpointInvalidatedExit || superseded_.load(std::memory_order_acquire) ||
            owner_->IsEngineInvalidated()) {
            owner_->PauseSpatialCaptureWithoutMatrixRestore();
        } else {
            owner_->SetSpatialActive(false);
        }

        for (auto& kv : activeDynamic) {
            if (kv.second != nullptr) {
                kv.second->Release();
            }
        }
        activeDynamic.clear();

        for (auto* obj : staticObjs) {
            if (obj != nullptr) {
                obj->Release();
            }
        }
        staticObjs.clear();

        stream->Stop();
        SafeRelease(stream);
        streamNotify->Release();
        SafeRelease(spatialClient);
        SafeRelease(device);
        fifo.Reset();

        if (!masteringReady_.load(std::memory_order_acquire) && hMasteringPausedEvent_ != nullptr) {
            SetEvent(hMasteringPausedEvent_);
        }

        // Cooldown prevents 12 ms rebuild storms during OS spatial provider switches
        // (DTS:X <-> Windows Sonic <-> Atmos) and coalesces bursty device notifications.
        if (rebuildCooldownMs > 0u &&
            !stopRequested_.load(std::memory_order_acquire) &&
            !superseded_.load(std::memory_order_acquire) &&
            masteringReady_.load(std::memory_order_acquire)) {
            HANDLE coolHandles[2] = {hStopEvent_, hMasteringChangeEvent_};
            WaitForMultipleObjects(2, coolHandles, FALSE, rebuildCooldownMs);
            if (hRebuildEvent_ != nullptr) {
                ResetEvent(hRebuildEvent_);
            }
        }
    }

    if (hSpatialEvent != nullptr) {
        CloseHandle(hSpatialEvent);
    }
    if (enumerator != nullptr && deviceMonitor != nullptr) {
        enumerator->UnregisterEndpointNotificationCallback(deviceMonitor);
    }
    SafeRelease(deviceMonitor);
    SafeRelease(enumerator);

    if (hMmcss != nullptr) {
        AvRevertMmThreadCharacteristics(hMmcss);
    }
    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
}

} // namespace fo4_spatial
