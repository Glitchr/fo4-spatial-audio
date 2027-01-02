#include "core/math_spatial.h"
#include "proxy/x3daudio17_abi.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace fo4_spatial {

namespace {

inline bool IsFiniteVec3(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline float Dot(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 Cross(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline bool TryNormalize(Vec3& v) noexcept {
    if (!IsFiniteVec3(v)) {
        return false;
    }
    const float lenSq = Dot(v, v);
    if (!std::isfinite(lenSq) || lenSq < 1e-10f) {
        return false;
    }
    const float invLen = 1.0f / std::sqrt(lenSq);
    v.x *= invLen;
    v.y *= invLen;
    v.z *= invLen;
    return true;
}

void BuildOrthonormalBasisLH(
    const Vec3& orientFront,
    const Vec3& orientTop,
    Vec3& outRight,
    Vec3& outUp,
    Vec3& outFront) noexcept {
    outFront = orientFront;
    if (!TryNormalize(outFront)) {
        outFront = Vec3{0.0f, 0.0f, 1.0f};
    }

    Vec3 top = orientTop;
    if (!IsFiniteVec3(top)) {
        top = Vec3{0.0f, 1.0f, 0.0f};
    }

    outRight = Cross(top, outFront);
    if (!TryNormalize(outRight)) {
        const Vec3 altTop = (std::fabs(outFront.y) < 0.9f)
            ? Vec3{0.0f, 1.0f, 0.0f}
            : Vec3{1.0f, 0.0f, 0.0f};
        outRight = Cross(altTop, outFront);
        TryNormalize(outRight);
    }

    outUp = Cross(outFront, outRight);
    TryNormalize(outUp);
}

} // namespace

int32_t FindLfeChannelIndex(uint32_t speakerChannelMask, uint32_t dstChannels) noexcept {
    if ((speakerChannelMask & kSpeakerLowFrequency) == 0u) {
        return -1;
    }
    const uint32_t maskChannelCount = static_cast<uint32_t>(std::popcount(speakerChannelMask));
    if (maskChannelCount != dstChannels) {
        return -1;
    }
    return static_cast<int32_t>(std::popcount(speakerChannelMask & (kSpeakerLowFrequency - 1u)));
}

float ComputeUnitScale(float speedOfSound, float configDistanceScale) noexcept {
    float scale = 1.0f;
    if (std::isfinite(configDistanceScale) && configDistanceScale > 0.0f) {
        scale = configDistanceScale;
    } else if (std::isfinite(speedOfSound) && speedOfSound > 0.0f) {
        scale = kX3DAudioSpeedOfSound / speedOfSound;
    }
    return std::clamp(scale, 0.001f, 10.0f);
}

Vec3 TransformToSpatialRH(
    const Vec3& listenerPos,
    const Vec3& listenerFront,
    const Vec3& listenerTop,
    const Vec3& emitterPos,
    float unitScale,
    Vec3& inOutLastValidDir) noexcept {
    Vec3 right{};
    Vec3 up{};
    Vec3 front{};
    BuildOrthonormalBasisLH(listenerFront, listenerTop, right, up, front);

    const float safeScale = (std::isfinite(unitScale) && unitScale > 0.0f) ? unitScale : 1.0f;
    Vec3 posRH{};
    bool validOffset = IsFiniteVec3(listenerPos) && IsFiniteVec3(emitterPos);
    if (validOffset) {
        const Vec3 delta{
            emitterPos.x - listenerPos.x,
            emitterPos.y - listenerPos.y,
            emitterPos.z - listenerPos.z,
        };
        posRH = Vec3{
            Dot(delta, right) * safeScale,
            Dot(delta, up) * safeScale,
            -Dot(delta, front) * safeScale,
        };
        validOffset = IsFiniteVec3(posRH);
    }

    if (validOffset) {
        const float distSq = Dot(posRH, posRH);
        if (std::isfinite(distSq) && distSq >= (kMinSpatialRadiusMeters * kMinSpatialRadiusMeters)) {
            const float invDist = 1.0f / std::sqrt(distSq);
            inOutLastValidDir = Vec3{posRH.x * invDist, posRH.y * invDist, posRH.z * invDist};
            return posRH;
        }
    }

    if (!TryNormalize(inOutLastValidDir)) {
        inOutLastValidDir = Vec3{0.0f, 0.0f, -1.0f};
    }
    return Vec3{
        inOutLastValidDir.x * kMinSpatialRadiusMeters,
        inOutLastValidDir.y * kMinSpatialRadiusMeters,
        inOutLastValidDir.z * kMinSpatialRadiusMeters,
    };
}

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
    bool outIsLfe[2]) noexcept {
    if (outIsLfe != nullptr) {
        outIsLfe[0] = false;
        outIsLfe[1] = false;
    }

    Vec3 eRight{};
    Vec3 eUp{};
    Vec3 eFront{};
    BuildOrthonormalBasisLH(emitterFront, emitterTop, eRight, eUp, eFront);

    const uint32_t clampedCount = (channelCount == 0u) ? 1u : std::min(channelCount, 2u);
    const bool hasRadius = std::isfinite(channelRadius) && channelRadius > 0.0f;

    for (uint32_t ch = 0; ch < clampedCount; ++ch) {
        Vec3 worldPos = emitterPos;
        if (channelCount > 1u && channelAzimuths != nullptr) {
            const float az = channelAzimuths[ch];
            if (!std::isfinite(az) || az >= (kX3DAudio2Pi - 1e-4f)) {
                if (outIsLfe != nullptr) {
                    outIsLfe[ch] = true;
                }
            } else if (hasRadius) {
                const float c = std::cos(az);
                const float s = std::sin(az);
                worldPos.x += (eFront.x * c + eRight.x * s) * channelRadius;
                worldPos.y += (eFront.y * c + eRight.y * s) * channelRadius;
                worldPos.z += (eFront.z * c + eRight.z * s) * channelRadius;
            }
        }
        outPosRH[ch] = TransformToSpatialRH(
            listenerPos, listenerFront, listenerTop,
            worldPos, unitScale, inOutLastValidDir[ch]);
    }

    if (clampedCount == 1u) {
        outPosRH[1] = outPosRH[0];
    }
}

float ExtractDryGainL1(
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    uint32_t srcChannelIndex) noexcept {
    if (matrix == nullptr || srcCh == 0u || dstCh == 0u || srcChannelIndex >= srcCh) {
        return 0.0f;
    }
    float sum = 0.0f;
    for (uint32_t d = 0; d < dstCh; ++d) {
        if (static_cast<int32_t>(d) == lfeIdx) {
            continue;
        }
        const float coeff = matrix[d * srcCh + srcChannelIndex];
        if (std::isfinite(coeff)) {
            sum += coeff;
        }
    }
    return (std::isfinite(sum) && sum > 0.0f) ? sum : 0.0f;
}

float ExtractDryGainL1Average(
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx) noexcept {
    if (matrix == nullptr || srcCh == 0u || dstCh == 0u) {
        return 0.0f;
    }
    float total = 0.0f;
    for (uint32_t s = 0; s < srcCh; ++s) {
        total += ExtractDryGainL1(matrix, srcCh, dstCh, lfeIdx, s);
    }
    return total / static_cast<float>(srcCh);
}

void BuildLfePreservingZeroMatrix(
    const float* srcMatrix,
    float* dstMatrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx) noexcept {
    if (srcMatrix == nullptr || dstMatrix == nullptr || srcCh == 0u || dstCh == 0u) {
        return;
    }
    for (uint32_t d = 0; d < dstCh; ++d) {
        const bool keepRow = (static_cast<int32_t>(d) == lfeIdx);
        for (uint32_t s = 0; s < srcCh; ++s) {
            const uint32_t idx = d * srcCh + s;
            dstMatrix[idx] = keepRow ? srcMatrix[idx] : 0.0f;
        }
    }
}

uint32_t SpeakerMaskToSpatialBedOrder(
    uint32_t speakerMask,
    uint32_t bedChannels,
    StereoBedMode stereoBedMode,
    uint32_t outAudioObjectTypes[kMaxBedChannels]) noexcept {
    if (bedChannels == 0u || outAudioObjectTypes == nullptr) {
        return 0u;
    }
    const uint32_t targetCh = std::min(bedChannels, kMaxBedChannels);

    if (targetCh == 2u && (speakerMask == kSpeakerStereo || speakerMask == 0u)) {
        if (stereoBedMode == StereoBedMode::Stereo) {
            outAudioObjectTypes[0] = kAudioObjectTypeStereoLeft;
            outAudioObjectTypes[1] = kAudioObjectTypeStereoRight;
        } else {
            outAudioObjectTypes[0] = kAudioObjectTypeFrontLeft;
            outAudioObjectTypes[1] = kAudioObjectTypeFrontRight;
        }
        return 2u;
    }

    struct MaskMap {
        uint32_t speakerBit;
        uint32_t audioObjType;
    };
    // Strictly ascending WAVEFORMATEXTENSIBLE SPEAKER_* bit order!
    constexpr MaskMap kMap[] = {
        {kSpeakerFrontLeft, kAudioObjectTypeFrontLeft},
        {kSpeakerFrontRight, kAudioObjectTypeFrontRight},
        {kSpeakerFrontCenter, kAudioObjectTypeFrontCenter},
        {kSpeakerLowFrequency, kAudioObjectTypeLowFrequency},
        {kSpeakerBackLeft, kAudioObjectTypeBackLeft},
        {kSpeakerBackRight, kAudioObjectTypeBackRight},
        {kSpeakerBackCenter, kAudioObjectTypeBackCenter},
        {kSpeakerSideLeft, kAudioObjectTypeSideLeft},
        {kSpeakerSideRight, kAudioObjectTypeSideRight},
    };

    uint32_t effectiveMask = speakerMask;
    if (effectiveMask == 0u) {
        if (targetCh == 1u) {
            effectiveMask = kSpeakerMono;
        } else if (targetCh == 6u) {
            effectiveMask = kSpeaker5Point1;
        } else if (targetCh == 8u) {
            effectiveMask = kSpeaker7Point1Surround;
        } else {
            effectiveMask = kSpeakerStereo;
        }
    }

    uint32_t count = 0u;
    for (const auto& entry : kMap) {
        if ((effectiveMask & entry.speakerBit) != 0u && count < targetCh) {
            outAudioObjectTypes[count++] = entry.audioObjType;
        }
    }
    return count;
}

uint32_t ResolveFallbackStaticBedTypes(
    uint32_t bedChannels,
    uint32_t inOutAudioObjectTypes[kMaxBedChannels]) noexcept {
    if (inOutAudioObjectTypes == nullptr) {
        return 0u;
    }
    if (bedChannels == 2u &&
        inOutAudioObjectTypes[0] == kAudioObjectTypeStereoLeft &&
        inOutAudioObjectTypes[1] == kAudioObjectTypeStereoRight) {
        inOutAudioObjectTypes[0] = kAudioObjectTypeFrontLeft;
        inOutAudioObjectTypes[1] = kAudioObjectTypeFrontRight;
        return 2u;
    }
    return 0u;
}

float ComputeStaticBedLimiterCeiling(uint32_t bedChannels) noexcept {
    if (bedChannels <= 2u) {
        return 0.90f;
    }
    const float scaled = 1.10f * std::sqrt(2.0f / static_cast<float>(bedChannels));
    return std::clamp(scaled, 0.50f, 0.90f);
}

} // namespace fo4_spatial
