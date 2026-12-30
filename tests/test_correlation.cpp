#include "test_framework.h"
#include "core/correlation.h"

using namespace fo4_spatial;

TEST_CASE(Correlation_SameThreadUnmodifiedMatchesAndConsumes) {
    ClearThreadCalcRing();

    float buf[2] = {0.25f, 0.75f};
    Vec3 pos[2] = {{3.0f, 1.0f, -2.0f}, {3.0f, 1.0f, -2.0f}};
    RecordX3DAudioCalc(buf, 1, 2, -1, pos, false);

    Sticky3DBinding sticky{};
    CorrelationResult res = MatchOutputMatrix(
        /*destKey=*/100, /*destIsReverb=*/false, /*destHasAudibleFx=*/false, /*bypass=*/false,
        buf, 1, 2, -1, sticky);

    REQUIRE(res.matched);
    REQUIRE(res.freshMatch);
    REQUIRE(sticky.bound);
    REQUIRE_EQ(sticky.dryDestKey, 100ull);
    REQUIRE_NEAR(res.channelPosRH[0].x, 3.0f, 1e-5f);
    REQUIRE_NEAR(res.channelPosRH[0].y, 1.0f, 1e-5f);
    REQUIRE_NEAR(res.channelPosRH[0].z, -2.0f, 1e-5f);
    REQUIRE_NEAR(res.dryGain[0], 1.0f, 1e-5f);

    // Entry was consumed: a brand-new voice seeing the same pointer must not match
    Sticky3DBinding sticky2{};
    CorrelationResult res2 = MatchOutputMatrix(
        200, false, false, false, buf, 1, 2, -1, sticky2);
    REQUIRE(!res2.matched);
    REQUIRE(!sticky2.bound);
}

TEST_CASE(Correlation_PostCalculateScalingMatchesProportionally) {
    ClearThreadCalcRing();

    float buf[6] = {0.10f, 0.40f, 0.20f, 0.50f /*LFE*/, 0.05f, 0.25f};
    Vec3 pos[2] = {{4.0f, 0.5f, -1.0f}, {4.0f, 0.5f, -1.0f}};
    RecordX3DAudioCalc(buf, 1, 6, /*lfeIdx=*/3, pos, false);

    // Game scales all non-LFE matrix entries by 0.35f in-place before SetOutputMatrix
    for (int i = 0; i < 6; ++i) {
        if (i != 3) {
            buf[i] *= 0.35f;
        }
    }

    Sticky3DBinding sticky{};
    CorrelationResult res = MatchOutputMatrix(10, false, false, false, buf, 1, 6, 3, sticky);
    REQUIRE(res.matched);
    REQUIRE(res.freshMatch);
    REQUIRE_NEAR(res.channelPosRH[0].x, 4.0f, 1e-5f);
    REQUIRE_NEAR(res.dryGain[0], 0.35f, 1e-5f);
}

TEST_CASE(Correlation_ReusedStackBufferDoesNotLeakAcrossVoices) {
    ClearThreadCalcRing();

    float stackBuf[2] = {0.2f, 0.8f};
    Vec3 posA[2] = {{5.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f}};
    RecordX3DAudioCalc(stackBuf, 1, 2, -1, posA, false);

    Sticky3DBinding voiceA{};
    CorrelationResult resA = MatchOutputMatrix(1, false, false, false, stackBuf, 1, 2, -1, voiceA);
    REQUIRE(resA.matched);
    REQUIRE_NEAR(resA.channelPosRH[0].x, 5.0f, 1e-5f);

    // Voice B calls SetOutputMatrix using the same stackBuf without a new X3DAudioCalculate
    Sticky3DBinding voiceB{};
    CorrelationResult resB = MatchOutputMatrix(1, false, false, false, stackBuf, 1, 2, -1, voiceB);
    REQUIRE(!resB.matched);
    REQUIRE(!voiceB.bound);
}

TEST_CASE(Correlation_CopiedBufferNonCanonicalMatchesByDirectionProfile) {
    ClearThreadCalcRing();

    float calcBuf[2] = {0.15f, 0.60f};
    Vec3 pos[2] = {{2.5f, 1.5f, -3.0f}, {2.5f, 1.5f, -3.0f}};
    RecordX3DAudioCalc(calcBuf, 1, 2, -1, pos, false);

    // Game copies & scales floats into a different buffer
    float copiedBuf[2] = {0.15f * 0.5f, 0.60f * 0.5f};

    Sticky3DBinding sticky{};
    CorrelationResult res = MatchOutputMatrix(42, false, false, false, copiedBuf, 1, 2, -1, sticky);
    REQUIRE(res.matched);
    REQUIRE(res.freshMatch);
    REQUIRE_NEAR(res.channelPosRH[0].x, 2.5f, 1e-5f);
    REQUIRE_NEAR(res.channelPosRH[0].y, 1.5f, 1e-5f);
    REQUIRE_NEAR(res.dryGain[0], 0.375f, 1e-5f);
}

TEST_CASE(Correlation_Canonical2DMatricesNeverFalseMatchDifferentPointer) {
    ClearThreadCalcRing();

    // Prior 3D calc happened to be dead-center [0.5, 0.5]
    float calcBuf[2] = {0.5f, 0.5f};
    Vec3 pos[2] = {{0.0f, 0.0f, -5.0f}, {0.0f, 0.0f, -5.0f}};
    RecordX3DAudioCalc(calcBuf, 1, 2, -1, pos, false);

    float canonHalf[2] = {0.5f, 0.5f};
    float canonOne[2] = {1.0f, 1.0f};
    float canonZero[2] = {0.0f, 0.0f};
    REQUIRE(IsCanonical2DMatrix(canonHalf, 1, 2, -1));
    REQUIRE(IsCanonical2DMatrix(canonOne, 1, 2, -1));
    REQUIRE(IsCanonical2DMatrix(canonZero, 1, 2, -1));

    Sticky3DBinding sticky{};
    REQUIRE(!MatchOutputMatrix(1, false, false, false, canonHalf, 1, 2, -1, sticky).matched);
    REQUIRE(!MatchOutputMatrix(1, false, false, false, canonOne, 1, 2, -1, sticky).matched);
    REQUIRE(!MatchOutputMatrix(1, false, false, false, canonZero, 1, 2, -1, sticky).matched);

    // Stereo 2x2 identity [1, 0, 0, 1]
    float calcStereo[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    RecordX3DAudioCalc(calcStereo, 2, 2, -1, pos, true);
    float canonIdentity[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    REQUIRE(IsCanonical2DMatrix(canonIdentity, 2, 2, -1));
    REQUIRE(!MatchOutputMatrix(1, false, false, false, canonIdentity, 2, 2, -1, sticky).matched);
}

TEST_CASE(Correlation_ReverbAndAudibleFxExclusion) {
    ClearThreadCalcRing();

    float buf[2] = {0.2f, 0.8f};
    Vec3 pos[2] = {{1.0f, 2.0f, -3.0f}, {1.0f, 2.0f, -3.0f}};
    RecordX3DAudioCalc(buf, 1, 2, -1, pos, false);

    // Reverb send is NEVER matched, even with bypassEffectSubmixes = true
    Sticky3DBinding sticky{};
    CorrelationResult revRes = MatchOutputMatrix(
        10, /*destIsReverb=*/true, /*destHasAudibleFx=*/false, /*bypass=*/true,
        buf, 1, 2, -1, sticky);
    REQUIRE(!revRes.matched);

    // Non-reverb audible FX send is NOT matched when bypassEffectSubmixes == false
    CorrelationResult fxBlocked = MatchOutputMatrix(
        20, /*destIsReverb=*/false, /*destHasAudibleFx=*/true, /*bypass=*/false,
        buf, 1, 2, -1, sticky);
    REQUIRE(!fxBlocked.matched);

    // Record was not consumed by rejected sends; audible FX send matches ONLY when bypass == true
    CorrelationResult fxAllowed = MatchOutputMatrix(
        20, /*destIsReverb=*/false, /*destHasAudibleFx=*/true, /*bypass=*/true,
        buf, 1, 2, -1, sticky);
    REQUIRE(fxAllowed.matched);
    REQUIRE(sticky.bound);
    REQUIRE_EQ(sticky.dryDestKey, 20ull);
}

TEST_CASE(Correlation_StickyBindingSurvivesZeroScaleUntilCleared) {
    ClearThreadCalcRing();

    float buf[2] = {0.1f, 0.9f};
    Vec3 pos[2] = {{6.0f, 1.0f, -2.0f}, {6.0f, 1.0f, -2.0f}};
    RecordX3DAudioCalc(buf, 1, 2, -1, pos, false);

    Sticky3DBinding sticky{};
    CorrelationResult first = MatchOutputMatrix(55, false, false, false, buf, 1, 2, -1, sticky);
    REQUIRE(first.matched);
    REQUIRE(sticky.bound);

    // Later update scales actual matrix to all zeros without a new calc record
    float zeroBuf[2] = {0.0f, 0.0f};
    CorrelationResult muted = MatchOutputMatrix(55, false, false, false, zeroBuf, 1, 2, -1, sticky);
    REQUIRE(muted.matched);
    REQUIRE(!muted.freshMatch);
    REQUIRE_NEAR(muted.dryGain[0], 0.0f, 1e-6f);
    REQUIRE_NEAR(muted.channelPosRH[0].x, 6.0f, 1e-5f);

    // Different destination key does not use sticky binding
    CorrelationResult otherDest = MatchOutputMatrix(99, false, false, false, zeroBuf, 1, 2, -1, sticky);
    REQUIRE(!otherDest.matched);

    // Clearing sticky binding (SetOutputVoices / DestroyVoice) stops zero-matrix match
    sticky.Clear();
    CorrelationResult afterClear = MatchOutputMatrix(55, false, false, false, zeroBuf, 1, 2, -1, sticky);
    REQUIRE(!afterClear.matched);
}

TEST_CASE(Correlation_BoundsSafetyRejectsOversizedMatrices) {
    ClearThreadCalcRing();

    float bigMatrix[36] = {};
    for (int i = 0; i < 36; ++i) {
        bigMatrix[i] = 0.1f;
    }
    Vec3 pos[2] = {{1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}};

    // 6-ch source on 5.1 (36 floats) must be safely ignored without overflowing calcMatrix[16]
    RecordX3DAudioCalc(bigMatrix, 6, 6, 3, pos, false);
    RecordX3DAudioCalc(bigMatrix, 1, 10, -1, pos, false);
    RecordX3DAudioCalc(bigMatrix, 0, 2, -1, pos, false);
    RecordX3DAudioCalc(nullptr, 1, 2, -1, pos, false);

    Sticky3DBinding sticky{};
    REQUIRE(!MatchOutputMatrix(1, false, false, false, bigMatrix, 6, 6, 3, sticky).matched);
    REQUIRE(!MatchOutputMatrix(1, false, false, false, bigMatrix, 1, 10, -1, sticky).matched);

    // Ring remains clean and usable for valid 1x2 calc
    float validBuf[2] = {0.3f, 0.7f};
    RecordX3DAudioCalc(validBuf, 1, 2, -1, pos, false);
    REQUIRE(MatchOutputMatrix(1, false, false, false, validBuf, 1, 2, -1, sticky).matched);
}
