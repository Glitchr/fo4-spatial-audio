#pragma once

#include "core/types.h"

#include <cstdint>

namespace fo4_spatial {

constexpr uint32_t kCalcRingCapacity = 32;
constexpr uint32_t kMaxCorrelatedSrcCh = 2;
constexpr uint32_t kMaxCorrelatedDstCh = 8;
constexpr uint32_t kMaxCorrelatedMatrixElems = kMaxCorrelatedSrcCh * kMaxCorrelatedDstCh;

struct CalcRecord {
    const float* matrixPtr = nullptr;
    uint32_t srcCh = 0;
    uint32_t dstCh = 0;
    int32_t lfeIdx = -1;
    Vec3 channelPosRH[2] = {};
    bool hasSplitPositions = false;
    float calcMatrix[kMaxCorrelatedMatrixElems] = {};
    float calcL1 = 0.0f;
    bool consumed = true;
};

struct Sticky3DBinding {
    bool bound = false;
    uint64_t dryDestKey = 0;
    Vec3 channelPosRH[2] = {};
    bool hasSplitPositions = false;

    void Clear() noexcept {
        bound = false;
        dryDestKey = 0;
        channelPosRH[0] = {};
        channelPosRH[1] = {};
        hasSplitPositions = false;
    }
};

struct CorrelationResult {
    bool matched = false;
    bool freshMatch = false;
    Vec3 channelPosRH[2] = {};
    bool hasSplitPositions = false;
    float dryGain[2] = {0.0f, 0.0f};
};

// Records a completed X3DAudioCalculate result in the current thread's ring buffer.
// Safely ignores inputs with srcCh == 0 || srcCh > 2 || dstCh == 0 || dstCh > 8.
void RecordX3DAudioCalc(
    const float* matrixPtr,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    const Vec3 channelPosRH[2],
    bool hasSplitPositions) noexcept;

// Clears the current thread's correlation ring buffer (useful for tests/reset).
void ClearThreadCalcRing() noexcept;

// Returns true if the matrix is a canonical 2D/all-zero/equal-pan/identity matrix
// that must never match via buffer-copy content fallback.
bool IsCanonical2DMatrix(
    const float* matrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx) noexcept;

// Attempts to match an inbound SetOutputMatrix call against the current thread's
// X3DAudioCalculate ring buffer or an existing sticky (voice, dryDestKey) binding.
CorrelationResult MatchOutputMatrix(
    uint64_t destKey,
    bool destIsReverb,
    bool destHasAudibleFx,
    bool bypassEffectSubmixes,
    const float* actualMatrix,
    uint32_t srcCh,
    uint32_t dstCh,
    int32_t lfeIdx,
    Sticky3DBinding& inOutSticky) noexcept;

} // namespace fo4_spatial
