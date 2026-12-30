#pragma once

#include <cstdint>

namespace fo4_spatial {

// Per-channel stateful cubic-Hermite resampler maintaining exact rational phase
// and 4-sample overlap across quanta. Zero allocations, zero drift, realtime-safe.
class StatefulResampler {
public:
    void Configure(uint32_t inputSampleRate, uint32_t outputSampleRate) noexcept;
    void Reset() noexcept;

    // Resamples `inFrames` samples from `in` into `out` (up to `maxOutFrames`).
    // Returns number of output frames written.
    uint32_t Process(
        const float* in,
        uint32_t inFrames,
        float* out,
        uint32_t maxOutFrames) noexcept;

    uint32_t InputSampleRate() const noexcept { return inputRate_; }
    uint32_t OutputSampleRate() const noexcept { return outputRate_; }

private:
    uint32_t inputRate_ = 48000;
    uint32_t outputRate_ = 48000;
    uint32_t stepNum_ = 1;
    uint32_t stepDen_ = 1;
    uint32_t intPos_ = 1;
    uint64_t fracNum_ = 0;
    float tail_[3] = {0.0f, 0.0f, 0.0f};
};

} // namespace fo4_spatial
