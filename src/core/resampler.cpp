#include "core/resampler.h"

#include <algorithm>
#include <cstring>
#include <numeric>

namespace fo4_spatial {

namespace {

inline float CubicHermite(float xm1, float x0, float x1, float x2, float t) noexcept {
    const float c0 = x0;
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

} // namespace

void StatefulResampler::Configure(uint32_t inputSampleRate, uint32_t outputSampleRate) noexcept {
    const uint32_t safeIn = (inputSampleRate == 0u) ? 48000u : inputSampleRate;
    const uint32_t safeOut = (outputSampleRate == 0u) ? 48000u : outputSampleRate;
    const uint32_t g = std::gcd(safeIn, safeOut);
    if (safeIn != inputRate_ || safeOut != outputRate_) {
        inputRate_ = safeIn;
        outputRate_ = safeOut;
        stepNum_ = safeIn / g;
        stepDen_ = safeOut / g;
        Reset();
    }
}

void StatefulResampler::Reset() noexcept {
    intPos_ = 1u;
    fracNum_ = 0u;
    tail_[0] = 0.0f;
    tail_[1] = 0.0f;
    tail_[2] = 0.0f;
}

uint32_t StatefulResampler::Process(
    const float* in,
    uint32_t inFrames,
    float* out,
    uint32_t maxOutFrames) noexcept {
    if (in == nullptr || out == nullptr || inFrames == 0u || maxOutFrames == 0u) {
        return 0u;
    }

    if (inputRate_ == outputRate_) {
        const uint32_t copyFrames = std::min(inFrames, maxOutFrames);
        std::memcpy(out, in, static_cast<size_t>(copyFrames) * sizeof(float));
        return copyFrames;
    }

    const uint32_t limitPos = 1u + inFrames;
    const float invDen = 1.0f / static_cast<float>(stepDen_);
    const auto getSample = [this, in](int idx) noexcept -> float {
        return (idx < 3) ? tail_[idx] : in[idx - 3];
    };

    uint32_t outCount = 0u;
    while (intPos_ < limitPos && outCount < maxOutFrames) {
        const int i = static_cast<int>(intPos_);
        const float t = static_cast<float>(fracNum_) * invDen;
        out[outCount++] = CubicHermite(
            getSample(i - 1),
            getSample(i),
            getSample(i + 1),
            getSample(i + 2),
            t);
        fracNum_ += stepNum_;
        intPos_ += static_cast<uint32_t>(fracNum_ / stepDen_);
        fracNum_ %= stepDen_;
    }

    if (intPos_ >= inFrames) {
        intPos_ -= inFrames;
    } else {
        intPos_ = 1u;
        fracNum_ = 0u;
    }

    // Shift last 3 samples of virtual stream [tail_[0..2], in[0..inFrames-1]] into tail_[0..2]
    if (inFrames >= 3u) {
        tail_[0] = in[inFrames - 3u];
        tail_[1] = in[inFrames - 2u];
        tail_[2] = in[inFrames - 1u];
    } else {
        float newTail[3];
        const int total = 3 + static_cast<int>(inFrames);
        for (int k = 0; k < 3; ++k) {
            newTail[k] = getSample(total - 3 + k);
        }
        tail_[0] = newTail[0];
        tail_[1] = newTail[1];
        tail_[2] = newTail[2];
    }

    return outCount;
}

} // namespace fo4_spatial
