#pragma once

#include "core/types.h"

#include <cstdint>

namespace fo4_spatial {

// Allocation-free, channel-linked 1 ms look-ahead peak limiter for the Spatial Audio
// static bed (modeled after OpenAL Soft's CreateDeviceLimiter).
//
// Guarantees:
// - Below ceiling: exact 1.0x unity pass-through (0.0 dB loudness loss, full dynamic range).
// - Above ceiling: 48-sample (1.0 ms @ 48 kHz) sliding-minimum + moving-average attack
//   with 2.0 ms peak hold and smooth 45 ms exponential release -> zero overshoot, zero click,
//   and strictly linked gain across all bed channels (preserves surround/stereo image).
class StaticBedLimiter {
public:
    static constexpr uint32_t kWindowFrames = 48u; // 1.0 ms at 48 kHz
    static constexpr uint32_t kDelayFrames = kWindowFrames - 1u;

    StaticBedLimiter() noexcept { Reset(); }

    void Configure(uint32_t channels, float ceiling, uint32_t sampleRate = kSpatialSampleRate) noexcept;
    void Reset() noexcept;

    uint32_t LatencyFrames() const noexcept { return kDelayFrames; }
    float Ceiling() const noexcept { return ceiling_; }

    void ProcessInPlace(float* const* channelPtrs, uint32_t channels, uint32_t frameCount) noexcept;

private:
    uint32_t channels_ = 0u;
    float ceiling_ = 0.90f;
    uint32_t holdFrames_ = 96u; // 2.0 ms at 48 kHz
    float releaseCoeff_ = 0.0f;

    float delay_[kMaxBedChannels][kDelayFrames] = {};
    uint32_t delayIdx_ = 0u;

    float targetWin_[kWindowFrames] = {};
    uint32_t targetIdx_ = 0u;

    float smoothWin_[kWindowFrames] = {};
    uint32_t smoothIdx_ = 0u;

    float envGain_ = 1.0f;
    uint32_t holdRemaining_ = 0u;
};

} // namespace fo4_spatial
