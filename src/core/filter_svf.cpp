#include "core/filter_svf.h"

#include <algorithm>
#include <cmath>

namespace fo4_spatial {

namespace {

inline float FlushDenormal(float v) noexcept {
    return (std::fabs(v) < 1e-20f) ? 0.0f : v;
}

} // namespace

void FilterSvf::Reset() noexcept {
    low_ = 0.0f;
    band_ = 0.0f;
    onePoleState_ = 0.0f;
    prevInput_ = 0.0f;
}

bool FilterSvf::IsUnityBypass(const FilterParams& params) const noexcept {
    if (!params.enabled) {
        return true;
    }
    if (params.type == kFilterLowPass && params.frequency >= 1.0f && params.oneOverQ == 1.0f) {
        return true;
    }
    if (params.type == kFilterLowPassOnePole && params.frequency >= 1.0f) {
        return true;
    }
    return false;
}

void FilterSvf::ProcessInPlace(float* samples, uint32_t frameCount, const FilterParams& params) noexcept {
    if (samples == nullptr || frameCount == 0u || IsUnityBypass(params)) {
        return;
    }

    const float rawFreq = std::isfinite(params.frequency) ? params.frequency : 1.0f;
    const float freq = std::clamp(rawFreq, 0.0f, 1.0f);

    if (params.type == kFilterLowPassOnePole || params.type == kFilterHighPassOnePole) {
        const bool isHighPass = (params.type == kFilterHighPassOnePole);
        for (uint32_t i = 0; i < frameCount; ++i) {
            const float x = std::isfinite(samples[i]) ? samples[i] : 0.0f;
            onePoleState_ += freq * (x - onePoleState_);
            if (!std::isfinite(onePoleState_)) {
                onePoleState_ = 0.0f;
            } else {
                onePoleState_ = FlushDenormal(onePoleState_);
            }
            samples[i] = isHighPass ? (x - onePoleState_) : onePoleState_;
        }
        return;
    }

    const float rawQ = std::isfinite(params.oneOverQ) ? params.oneOverQ : 1.0f;
    const float q = std::clamp(rawQ, 0.05f, 1.5f);

    // 2x oversampled Chamberlin SVF coefficient matched to XAudio2 F = 2*sin(pi*fc/fs)
    const float halfAngle = 0.5f * std::asin(std::clamp(freq * 0.5f, 0.0f, 0.5f));
    const float idealFos = 2.0f * std::sin(halfAngle);
    const float maxStableFos = (std::sqrt(q * q + 4.0f) - q) * 0.95f;
    const float fOs = std::min(idealFos, std::min(1.0f, maxStableFos));

    for (uint32_t i = 0; i < frameCount; ++i) {
        const float x = std::isfinite(samples[i]) ? samples[i] : 0.0f;
        const float mid = 0.5f * (prevInput_ + x);
        prevInput_ = x;

        // Oversample step 1
        low_ += fOs * band_;
        float high = mid - low_ - q * band_;
        band_ += fOs * high;

        // Oversample step 2
        low_ += fOs * band_;
        high = x - low_ - q * band_;
        band_ += fOs * high;

        if (!std::isfinite(low_) || !std::isfinite(band_) || !std::isfinite(high)) {
            low_ = 0.0f;
            band_ = 0.0f;
            samples[i] = 0.0f;
            continue;
        }

        low_ = FlushDenormal(low_);
        band_ = FlushDenormal(band_);

        switch (params.type) {
            case kFilterLowPass:
                samples[i] = low_;
                break;
            case kFilterBandPass:
                samples[i] = band_;
                break;
            case kFilterHighPass:
                samples[i] = high;
                break;
            case kFilterNotch:
                samples[i] = high + low_;
                break;
            default:
                samples[i] = x;
                break;
        }
    }
}

} // namespace fo4_spatial
