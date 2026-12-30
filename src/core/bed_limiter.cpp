#include "core/bed_limiter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fo4_spatial {

void StaticBedLimiter::Configure(uint32_t channels, float ceiling, uint32_t sampleRate) noexcept {
    channels_ = std::min(channels, kMaxBedChannels);
    ceiling_ = (std::isfinite(ceiling) && ceiling > 0.05f) ? ceiling : 0.90f;
    const uint32_t sr = (sampleRate > 0u) ? sampleRate : kSpatialSampleRate;
    holdFrames_ = std::max(1u, (sr * 2u) / 1000u); // 2.0 ms peak hold
    // 45 ms smooth exponential release
    releaseCoeff_ = 1.0f - std::exp(-1.0f / (0.045f * static_cast<float>(sr)));
    Reset();
}

void StaticBedLimiter::Reset() noexcept {
    std::memset(delay_, 0, sizeof(delay_));
    delayIdx_ = 0u;
    for (uint32_t i = 0; i < kWindowFrames; ++i) {
        targetWin_[i] = 1.0f;
        smoothWin_[i] = 1.0f;
    }
    targetIdx_ = 0u;
    smoothIdx_ = 0u;
    envGain_ = 1.0f;
    holdRemaining_ = 0u;
}

void StaticBedLimiter::ProcessInPlace(
    float* const* channelPtrs,
    uint32_t channels,
    uint32_t frameCount) noexcept {
    if (channelPtrs == nullptr || frameCount == 0u) {
        return;
    }
    const uint32_t activeCh = std::min(channels, std::min(channels_, kMaxBedChannels));
    if (activeCh == 0u) {
        return;
    }

    constexpr float kInvWindow = 1.0f / static_cast<float>(kWindowFrames);

    for (uint32_t i = 0; i < frameCount; ++i) {
        // 1. Read linked peak across all active bed channels and advance delay line
        float inPeak = 0.0f;
        float delayed[kMaxBedChannels];
        for (uint32_t c = 0; c < activeCh; ++c) {
            float x = (channelPtrs[c] != nullptr) ? channelPtrs[c][i] : 0.0f;
            if (!std::isfinite(x)) {
                x = 0.0f;
            }
            const float ax = std::fabs(x);
            if (ax > inPeak) {
                inPeak = ax;
            }
            delayed[c] = delay_[c][delayIdx_];
            delay_[c][delayIdx_] = x;
        }
        delayIdx_ = (delayIdx_ + 1u) % kDelayFrames;

        // 2. Instantaneous required gain to keep incoming peak <= ceiling
        const float instTarget = (inPeak > ceiling_) ? (ceiling_ / inPeak) : 1.0f;
        targetWin_[targetIdx_] = instTarget;
        targetIdx_ = (targetIdx_ + 1u) % kWindowFrames;

        // Sliding minimum over the look-ahead window guarantees envGain <= instTarget
        // across all kWindowFrames samples while the peak traverses the delay line.
        float winMin = 1.0f;
        for (uint32_t k = 0; k < kWindowFrames; ++k) {
            if (targetWin_[k] < winMin) {
                winMin = targetWin_[k];
            }
        }

        // 3. Peak hold + smooth exponential release
        if (winMin <= envGain_) {
            envGain_ = winMin;
            holdRemaining_ = holdFrames_;
        } else if (holdRemaining_ > 0u) {
            --holdRemaining_;
        } else {
            envGain_ += (winMin - envGain_) * releaseCoeff_;
            if (envGain_ > 0.99999f && winMin >= 1.0f) {
                envGain_ = 1.0f;
            }
        }

        // 4. kWindowFrames boxcar FIR average gives a smooth 1 ms attack ramp with
        // mathematically zero overshoot when the peak exits the delay line.
        smoothWin_[smoothIdx_] = envGain_;
        smoothIdx_ = (smoothIdx_ + 1u) % kWindowFrames;

        float sum = 0.0f;
        for (uint32_t k = 0; k < kWindowFrames; ++k) {
            sum += smoothWin_[k];
        }
        const float gain = sum * kInvWindow;

        for (uint32_t c = 0; c < activeCh; ++c) {
            if (channelPtrs[c] != nullptr) {
                channelPtrs[c][i] = delayed[c] * gain;
            }
        }
    }
}

} // namespace fo4_spatial
