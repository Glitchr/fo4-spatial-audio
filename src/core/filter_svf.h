#pragma once

#include "core/types.h"

#include <cstdint>

namespace fo4_spatial {

// XAudio2 filter type constants matching XAUDIO2_FILTER_TYPE
constexpr uint32_t kFilterLowPass = 0u;
constexpr uint32_t kFilterBandPass = 1u;
constexpr uint32_t kFilterHighPass = 2u;
constexpr uint32_t kFilterNotch = 3u;
constexpr uint32_t kFilterLowPassOnePole = 4u;
constexpr uint32_t kFilterHighPassOnePole = 5u;

// Stateful per-channel replica of XAudio2's 2-pole SVF (types 0..3) and
// defensive 1-pole filters (types 4..5). Zero allocations, realtime-safe.
class FilterSvf {
public:
    void Reset() noexcept;

    bool IsUnityBypass(const FilterParams& params) const noexcept;

    void ProcessInPlace(float* samples, uint32_t frameCount, const FilterParams& params) noexcept;

private:
    float low_ = 0.0f;
    float band_ = 0.0f;
    float onePoleState_ = 0.0f;
    float prevInput_ = 0.0f;
};

} // namespace fo4_spatial
