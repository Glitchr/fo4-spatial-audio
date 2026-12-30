#pragma once

#include "core/types.h"

#include <cstdint>

namespace fo4_spatial {

constexpr float kMinSpatialRadiusMeters = 0.10f;

int32_t FindLfeChannelIndex(uint32_t speakerChannelMask, uint32_t dstChannels) noexcept;

float ComputeUnitScale(float speedOfSound, float configDistanceScale) noexcept;

Vec3 TransformToSpatialRH(
    const Vec3& listenerPos,
    const Vec3& listenerFront,
    const Vec3& listenerTop,
    const Vec3& emitterPos,
    float unitScale,
    Vec3& inOutLastValidDir) noexcept;

void ComputeEmitterChannelPositionsRH(
    const Vec3& listenerPos,
    const Vec3& listenerFront,
    const Vec3& listenerTop,
    const Vec3& emitterPos,
    const Vec3& emitterFront,
    const Vec3& emitterTop,
    uint32_t channelCount,
    float channelRadius,
    const float* channelAzimuths,
    float unitScale,
    Vec3 outPosRH[2],
    Vec3 inOutLastValidDir[2],
    bool outIsLfe[2] = nullptr) noexcept;

float ExtractDryGainL1(
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    uint32_t srcChannelIndex) noexcept;

float ExtractDryGainL1Average(
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx) noexcept;

void BuildLfePreservingZeroMatrix(
    const float* srcMatrix,
    float* dstMatrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx) noexcept;

uint32_t SpeakerMaskToSpatialBedOrder(
    uint32_t speakerMask,
    uint32_t bedChannels,
    StereoBedMode stereoBedMode,
    uint32_t outAudioObjectTypes[kMaxBedChannels]) noexcept;

// Peak ceiling for the static bed look-ahead limiter so binauralized surround beds
// stay cleanly below DTS:X / Atmos / Windows Sonic's internal brickwall (~0.985)
// while leaving normal audio (< ceiling) at exact 1.0 unity loudness.
float ComputeStaticBedLimiterCeiling(uint32_t bedChannels) noexcept;

} // namespace fo4_spatial
