#pragma once

#include "core/filter_svf.h"
#include "core/resampler.h"
#include "core/voice_snapshot.h"
#include "proxy/quantum_staging.h"
#include "proxy/xapo_base.h"

#include <cstdint>

namespace fo4_spatial {

// {7E42A101-2B4C-4F90-8E11-A1B2C3D40001}
inline constexpr GUID kClsidSpatialTapXapo = {
    0x7e42a101u, 0x2b4cu, 0x4f90u, {0x8eu, 0x11u, 0xa1u, 0xb2u, 0xc3u, 0xd4u, 0x00u, 0x01u}};

// In-place SourceVoice tap XAPO.
// Lock-free, alloc-free on XAudio2's realtime audio thread.
// Leaves XAudio2's audio buffer bit-identical for downstream reverb sends.
class SpatialTapXAPO final : public DualIidXapoBase {
public:
    SpatialTapXAPO(
        QuantumStagingContext* staging,
        const Seqlock<VoiceSnapshot>* snapshotLock) noexcept;

    void STDMETHODCALLTYPE Reset() override;

    void STDMETHODCALLTYPE Process(
        UINT32 InputProcessParameterCount,
        const XAPO_PROCESS_BUFFER_PARAMETERS_27* pInputProcessParameters,
        UINT32 OutputProcessParameterCount,
        XAPO_PROCESS_BUFFER_PARAMETERS_27* pOutputProcessParameters,
        BOOL IsEnabled) override;

protected:
    void OnLocked(uint32_t channels, uint32_t sampleRate, uint32_t maxFrames) noexcept override;

private:
    static float ClampSafeGain(float g) noexcept;

    QuantumStagingContext* staging_ = nullptr;
    const Seqlock<VoiceSnapshot>* snapshotLock_ = nullptr;

    FilterSvf filters_[2]{};
    StatefulResampler resamplers_[2]{};
    float prevGain_[2] = {0.0f, 0.0f};
    bool hasPrevGain_ = false;

    float scratchIn_[2][kMaxQuantumFrames] = {};
    float scratchOut_[2][kMaxQuantumFrames] = {};
};

} // namespace fo4_spatial
