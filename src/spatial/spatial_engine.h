#pragma once

#include "config/ini_config.h"
#include "core/quantum_queue.h"
#include "core/types.h"
#include "proxy/wrapped_xaudio2.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace fo4_spatial {

struct SpatialEngineStats {
    bool streamActive = false;
    uint32_t maxDynamicObjects = 0;
    uint32_t staticBedChannels = 0;
    uint64_t renderPasses = 0;
    bool userBypassed = false;
    uint64_t staticBufOk = 0;
    uint64_t staticBufFail = 0;
    uint32_t maxBedPeakMilli = 0;
    uint32_t maxDynPeakMilli = 0;
    uint64_t streamActivations = 0;
};

// Dedicated Spatial Audio render engine running on its own COINIT_MULTITHREADED
// MMCSS "Pro Audio" thread. Implements ISpatialLifecycleSink to stay synchronized
// with WrappedIXAudio2 and Addictol MasteringVoice Swap.
class SpatialEngine final : public ISpatialLifecycleSink {
public:
    using DistanceScaleCallback = std::function<void(float)>;

    SpatialEngine(
        WrappedIXAudio2* owner,
        const BridgeConfig& initialConfig,
        const std::wstring& rootIniPath = L"",
        const std::wstring& mcmIniPath = L"",
        bool selfDeleteOnEngineRelease = false);
    ~SpatialEngine() override;

    SpatialEngine(const SpatialEngine&) = delete;
    SpatialEngine& operator=(const SpatialEngine&) = delete;

    void SetDistanceScaleCallback(DistanceScaleCallback cb);
    void Start();
    void Stop();
    void Supersede() noexcept;
    bool IsSuperseded() const noexcept {
        return superseded_.load(std::memory_order_acquire);
    }

    // ISpatialLifecycleSink
    void OnMasteringVoiceCreated(uint32_t channels, uint32_t sampleRate, uint32_t channelMask) noexcept override;
    void OnMasteringVoiceDestroyed() noexcept override;
    void OnEngineReleased() noexcept override;

    SpatialEngineStats GetStats() const noexcept;

private:
    void RenderThreadMain();
    void PollHotkeyAndConfig(
        ConfigWatcher& watcher,
        uint64_t& lastConfigPollMs,
        bool& outNeedsRebuild,
        bool& outBypassToggled);

    WrappedIXAudio2* owner_ = nullptr;
    std::wstring rootIniPath_;
    std::wstring mcmIniPath_;
    bool selfDeleteOnEngineRelease_ = false;
    DistanceScaleCallback distanceScaleCb_;

    BridgeConfig config_{};
    std::atomic<bool> userBypassed_{false};
    bool prevHotkeyDown_ = false;

    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> superseded_{false};
    std::atomic<bool> masteringReady_{false};
    std::atomic<uint32_t> masterChannels_{2};
    std::atomic<uint32_t> masterSampleRate_{48000};
    std::atomic<uint32_t> masterChannelMask_{0x3u};

    std::atomic<bool> streamActive_{false};
    std::atomic<uint32_t> activeMaxDynamic_{0};
    std::atomic<uint32_t> activeStaticBedCount_{0};
    std::atomic<uint64_t> renderPasses_{0};
    std::atomic<uint64_t> staticBufOk_{0};
    std::atomic<uint64_t> staticBufFail_{0};
    std::atomic<uint64_t> dynBufOk_{0};
    std::atomic<uint64_t> dynBufFail_{0};
    std::atomic<uint32_t> maxBedPeakMilli_{0};
    std::atomic<uint32_t> maxDynPeakMilli_{0};
    std::atomic<uint64_t> streamActivations_{0};
    std::atomic<uint64_t> underrunCount_{0};
    std::atomic<uint64_t> slippedFrames_{0};
    std::atomic<uint32_t> maxDynActive_{0};
    std::atomic<uint32_t> minDynDistMilli_{0xFFFFFFFFu};
    std::atomic<uint32_t> maxDynJumpMilli_{0};

    HANDLE hStopEvent_ = nullptr;
    HANDLE hRebuildEvent_ = nullptr;
    HANDLE hMasteringChangeEvent_ = nullptr;
    HANDLE hMasteringPausedEvent_ = nullptr;
    std::thread renderThread_;
    bool started_ = false;
};

} // namespace fo4_spatial
