#include "core/correlation.h"
#include "core/math_spatial.h"

#include <algorithm>
#include <cmath>

namespace fo4_spatial {

namespace {

struct CalcRingBuffer {
    CalcRecord entries[kCalcRingCapacity] = {};
    uint32_t nextWrite = 0;
};

thread_local CalcRingBuffer g_calcRing{};

bool ComputeNonLfeTotalL1(
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    float& outTotalL1) noexcept {
    float sum = 0.0f;
    for (uint32_t d = 0; d < dstCh; ++d) {
        if (static_cast<int32_t>(d) == lfeIdx) {
            continue;
        }
        for (uint32_t s = 0; s < srcCh; ++s) {
            const float v = matrix[d * srcCh + s];
            if (!std::isfinite(v) || v < -1e-6f) {
                return false;
            }
            if (v > 0.0f) {
                sum += v;
            }
        }
    }
    outTotalL1 = sum;
    return std::isfinite(sum);
}

bool IsPositivelyProportional(
    const float* actual,
    float actualL1,
    const CalcRecord& rec,
    int32_t lfeIdx) noexcept {
    if (actualL1 <= 1e-6f && rec.calcL1 <= 1e-6f) {
        return true;
    }
    if (rec.calcL1 <= 1e-6f) {
        return false;
    }
    const float k = actualL1 / rec.calcL1;
    if (!std::isfinite(k) || k < 0.0f) {
        return false;
    }
    const float tol = 1e-4f * std::max(1.0f, k);
    for (uint32_t d = 0; d < rec.dstCh; ++d) {
        if (static_cast<int32_t>(d) == lfeIdx || static_cast<int32_t>(d) == rec.lfeIdx) {
            continue;
        }
        for (uint32_t s = 0; s < rec.srcCh; ++s) {
            const uint32_t idx = d * rec.srcCh + s;
            const float diff = std::fabs(actual[idx] - k * rec.calcMatrix[idx]);
            if (diff > tol) {
                return false;
            }
        }
    }
    return true;
}

bool MatchesNormalizedDirectionProfile(
    const float* actual,
    float actualL1,
    const CalcRecord& rec,
    int32_t lfeIdx) noexcept {
    if (actualL1 <= 1e-6f || rec.calcL1 <= 1e-6f) {
        return false;
    }
    for (uint32_t d = 0; d < rec.dstCh; ++d) {
        if (static_cast<int32_t>(d) == lfeIdx || static_cast<int32_t>(d) == rec.lfeIdx) {
            continue;
        }
        for (uint32_t s = 0; s < rec.srcCh; ++s) {
            const uint32_t idx = d * rec.srcCh + s;
            const float normActual = actual[idx] / actualL1;
            const float normCalc = rec.calcMatrix[idx] / rec.calcL1;
            if (std::fabs(normActual - normCalc) > 1e-3f) {
                return false;
            }
        }
    }
    return true;
}

void FillDryGains(
    const float* actualMatrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    float outDryGain[2]) noexcept {
    outDryGain[0] = ExtractDryGainL1(actualMatrix, srcCh, dstCh, lfeIdx, 0);
    outDryGain[1] = (srcCh > 1u)
        ? ExtractDryGainL1(actualMatrix, srcCh, dstCh, lfeIdx, 1)
        : outDryGain[0];
}

} // namespace

void RecordX3DAudioCalc(
    const float* matrixPtr,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    const Vec3 channelPosRH[2],
    bool hasSplitPositions) noexcept {
    if (matrixPtr == nullptr ||
        srcCh == 0u || srcCh > kMaxCorrelatedSrcCh ||
        dstCh == 0u || dstCh > kMaxCorrelatedDstCh) {
        return;
    }

    float calcL1 = 0.0f;
    if (!ComputeNonLfeTotalL1(matrixPtr, srcCh, dstCh, lfeIdx, calcL1)) {
        return;
    }

    CalcRecord& rec = g_calcRing.entries[g_calcRing.nextWrite];
    rec.matrixPtr = matrixPtr;
    rec.srcCh = srcCh;
    rec.dstCh = dstCh;
    rec.lfeIdx = lfeIdx;
    rec.channelPosRH[0] = (channelPosRH != nullptr) ? channelPosRH[0] : Vec3{};
    rec.channelPosRH[1] = (channelPosRH != nullptr) ? channelPosRH[1] : rec.channelPosRH[0];
    rec.hasSplitPositions = hasSplitPositions;

    const uint32_t elemCount = srcCh * dstCh;
    for (uint32_t i = 0; i < elemCount; ++i) {
        rec.calcMatrix[i] = matrixPtr[i];
    }
    for (uint32_t i = elemCount; i < kMaxCorrelatedMatrixElems; ++i) {
        rec.calcMatrix[i] = 0.0f;
    }
    rec.calcL1 = calcL1;
    rec.consumed = false;

    g_calcRing.nextWrite = (g_calcRing.nextWrite + 1u) % kCalcRingCapacity;
}

void ClearThreadCalcRing() noexcept {
    for (auto& rec : g_calcRing.entries) {
        rec = CalcRecord{};
    }
    g_calcRing.nextWrite = 0u;
}

bool IsCanonical2DMatrix(
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx) noexcept {
    if (matrix == nullptr ||
        srcCh == 0u || srcCh > kMaxCorrelatedSrcCh ||
        dstCh == 0u || dstCh > kMaxCorrelatedDstCh) {
        return true;
    }

    float totalL1 = 0.0f;
    if (!ComputeNonLfeTotalL1(matrix, srcCh, dstCh, lfeIdx, totalL1) || totalL1 <= 1e-6f) {
        return true;
    }

    // 1. All non-LFE entries equal (e.g. [0.5, 0.5], [1, 1], uniform spread)
    bool allEqual = true;
    bool haveFirst = false;
    float firstVal = 0.0f;
    for (uint32_t d = 0; d < dstCh; ++d) {
        if (static_cast<int32_t>(d) == lfeIdx) {
            continue;
        }
        for (uint32_t s = 0; s < srcCh; ++s) {
            const float v = matrix[d * srcCh + s];
            if (!haveFirst) {
                firstVal = v;
                haveFirst = true;
            } else if (std::fabs(v - firstVal) > 1e-4f) {
                allEqual = false;
            }
        }
    }
    if (allEqual) {
        return true;
    }

    // 2. Mono equal FL/FR pan with all other non-LFE rows zero (e.g. [0.5, 0.5, 0, ...])
    if (srcCh == 1u && dstCh >= 2u && lfeIdx != 0 && lfeIdx != 1) {
        if (std::fabs(matrix[0] - matrix[1]) <= 1e-4f) {
            bool othersZero = true;
            for (uint32_t d = 2u; d < dstCh; ++d) {
                if (static_cast<int32_t>(d) == lfeIdx) {
                    continue;
                }
                if (std::fabs(matrix[d]) > 1e-5f) {
                    othersZero = false;
                    break;
                }
            }
            if (othersZero) {
                return true;
            }
        }
    }

    // 3. Stereo diagonal identity on FL/FR (e.g. [g, 0, 0, g, 0, ...])
    if (srcCh == 2u && dstCh >= 2u && lfeIdx != 0 && lfeIdx != 1) {
        const float ll = matrix[0];
        const float rl = matrix[1];
        const float lr = matrix[2];
        const float rr = matrix[3];
        if (std::fabs(ll - rr) <= 1e-4f && std::fabs(rl) <= 1e-5f && std::fabs(lr) <= 1e-5f) {
            bool othersZero = true;
            for (uint32_t d = 2u; d < dstCh; ++d) {
                if (static_cast<int32_t>(d) == lfeIdx) {
                    continue;
                }
                if (std::fabs(matrix[d * 2u]) > 1e-5f || std::fabs(matrix[d * 2u + 1u]) > 1e-5f) {
                    othersZero = false;
                    break;
                }
            }
            if (othersZero) {
                return true;
            }
        }
    }

    return false;
}

CorrelationResult MatchOutputMatrix(
    uint64_t destKey,
    bool destIsReverb,
    bool destHasAudibleFx,
    bool bypassEffectSubmixes,
    const float* actualMatrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    Sticky3DBinding& inOutSticky) noexcept {
    CorrelationResult out{};

    if (destIsReverb || (destHasAudibleFx && !bypassEffectSubmixes)) {
        return out;
    }
    if (actualMatrix == nullptr ||
        srcCh == 0u || srcCh > kMaxCorrelatedSrcCh ||
        dstCh == 0u || dstCh > kMaxCorrelatedDstCh) {
        return out;
    }

    float actualL1 = 0.0f;
    if (!ComputeNonLfeTotalL1(actualMatrix, srcCh, dstCh, lfeIdx, actualL1)) {
        return out;
    }

    CalcRecord* matchedRec = nullptr;

    // Primary match: same-thread pointer + positive proportionality (newest first)
    for (uint32_t step = 0; step < kCalcRingCapacity; ++step) {
        const uint32_t idx = (g_calcRing.nextWrite + kCalcRingCapacity - 1u - step) % kCalcRingCapacity;
        CalcRecord& rec = g_calcRing.entries[idx];
        if (rec.consumed || rec.matrixPtr != actualMatrix || rec.srcCh != srcCh || rec.dstCh != dstCh) {
            continue;
        }
        if (IsPositivelyProportional(actualMatrix, actualL1, rec, lfeIdx)) {
            matchedRec = &rec;
            break;
        }
    }

    // Secondary match: copied buffer with non-canonical non-zero direction profile (newest first)
    if (matchedRec == nullptr && actualL1 > 1e-6f && !IsCanonical2DMatrix(actualMatrix, srcCh, dstCh, lfeIdx)) {
        for (uint32_t step = 0; step < kCalcRingCapacity; ++step) {
            const uint32_t idx = (g_calcRing.nextWrite + kCalcRingCapacity - 1u - step) % kCalcRingCapacity;
            CalcRecord& rec = g_calcRing.entries[idx];
            if (rec.consumed || rec.srcCh != srcCh || rec.dstCh != dstCh) {
                continue;
            }
            if (MatchesNormalizedDirectionProfile(actualMatrix, actualL1, rec, lfeIdx)) {
                matchedRec = &rec;
                break;
            }
        }
    }

    if (matchedRec != nullptr) {
        matchedRec->consumed = true;
        inOutSticky.bound = true;
        inOutSticky.dryDestKey = destKey;
        inOutSticky.channelPosRH[0] = matchedRec->channelPosRH[0];
        inOutSticky.channelPosRH[1] = matchedRec->channelPosRH[1];
        inOutSticky.hasSplitPositions = matchedRec->hasSplitPositions;

        out.matched = true;
        out.freshMatch = true;
        out.channelPosRH[0] = matchedRec->channelPosRH[0];
        out.channelPosRH[1] = matchedRec->channelPosRH[1];
        out.hasSplitPositions = matchedRec->hasSplitPositions;
        FillDryGains(actualMatrix, srcCh, dstCh, lfeIdx, out.dryGain);
        return out;
    }

    // Sticky fallback for already-bound (voice, dryDestKey)
    if (inOutSticky.bound && inOutSticky.dryDestKey == destKey) {
        out.matched = true;
        out.freshMatch = false;
        out.channelPosRH[0] = inOutSticky.channelPosRH[0];
        out.channelPosRH[1] = inOutSticky.channelPosRH[1];
        out.hasSplitPositions = inOutSticky.hasSplitPositions;
        FillDryGains(actualMatrix, srcCh, dstCh, lfeIdx, out.dryGain);
        return out;
    }

    return out;
}

} // namespace fo4_spatial
