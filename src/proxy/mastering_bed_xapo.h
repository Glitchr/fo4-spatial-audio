#pragma once

#include "core/resampler.h"
#include "proxy/quantum_staging.h"
#include "proxy/xapo_base.h"

#include <atomic>
#include <cstdint>

namespace fo4_spatial {

// {7E42A101-2B4C-4F90-8E11-A1B2C3D40002}
inline constexpr GUID kClsidMasteringBedXapo = {
    0x7e42a101u, 0x2b4cu, 0x4f90u, {0x8eu, 0x11u, 0xa1u, 0xb2u, 0xc3u, 0xd4u, 0x00u, 0x02u}};

// In-place MasteringVoice tap XAPO.
// Captures the 2.0/5.1/7.1 static bed into QuantumStagingContext and mutes
// XAudio2's hardware output (zeros pBuffer + sets XAPO_BUFFER_SILENT) when
// Unified Spatial Mode is active.
class MasteringBedXAPO final : public DualIidXapoBase {
public:
    explicit MasteringBedXAPO(QuantumStagingContext* staging) noexcept;

    void STDMETHODCALLTYPE Reset() override;

    void STDMETHODCALLTYPE Process(
        UINT32 InputProcessParameterCount,
        const XAPO_PROCESS_BUFFER_PARAMETERS_27* pInputProcessParameters,
        UINT32 OutputProcessParameterCount,
        XAPO_PROCESS_BUFFER_PARAMETERS_27* pOutputProcessParameters,
        BOOL IsEnabled) override;

    uint32_t ObservedChannels() const noexcept {
        return observedChannels_.load(std::memory_order_acquire);
    }
    uint32_t ObservedSampleRate() const noexcept {
        return observedSampleRate_.load(std::memory_order_acquire);
    }

protected:
    void OnLocked(uint32_t channels, uint32_t sampleRate, uint32_t maxFrames) noexcept override;

private:
    QuantumStagingContext* staging_ = nullptr;
    StatefulResampler resamplers_[kMaxBedChannels]{};
    float scratchIn_[kMaxQuantumFrames] = {};
    std::atomic<uint32_t> observedChannels_{0};
    std::atomic<uint32_t> observedSampleRate_{0};
};

} // namespace fo4_spatial
