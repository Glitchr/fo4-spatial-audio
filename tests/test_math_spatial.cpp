#include "test_framework.h"
#include "core/bed_limiter.h"
#include "core/math_spatial.h"
#include "proxy/x3daudio17_abi.h"

#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace fo4_spatial;

namespace {

double GainErrorDb(float actual, float expected) {
    if (expected <= 1e-6f && actual <= 1e-6f) {
        return 0.0;
    }
    double ratio = static_cast<double>(actual) / static_cast<double>(expected);
    if (ratio <= 0.0) {
        return 999.0;
    }
    return std::fabs(20.0 * std::log10(ratio));
}

} // namespace

TEST_CASE(MathSpatial_CardinalLhToRh) {
    Vec3 lPos{0.0f, 0.0f, 0.0f};
    Vec3 lFront{0.0f, 0.0f, 1.0f};
    Vec3 lTop{0.0f, 1.0f, 0.0f};
    Vec3 lastDir{0.0f, 0.0f, -1.0f};

    Vec3 right = TransformToSpatialRH(lPos, lFront, lTop, Vec3{2.0f, 0.0f, 0.0f}, 1.0f, lastDir);
    REQUIRE_NEAR(right.x, 2.0f, 1e-5f);
    REQUIRE_NEAR(right.y, 0.0f, 1e-5f);
    REQUIRE_NEAR(right.z, 0.0f, 1e-5f);

    Vec3 above = TransformToSpatialRH(lPos, lFront, lTop, Vec3{0.0f, 3.0f, 0.0f}, 1.0f, lastDir);
    REQUIRE_NEAR(above.x, 0.0f, 1e-5f);
    REQUIRE_NEAR(above.y, 3.0f, 1e-5f);
    REQUIRE_NEAR(above.z, 0.0f, 1e-5f);

    Vec3 front = TransformToSpatialRH(lPos, lFront, lTop, Vec3{0.0f, 0.0f, 4.0f}, 1.0f, lastDir);
    REQUIRE_NEAR(front.x, 0.0f, 1e-5f);
    REQUIRE_NEAR(front.y, 0.0f, 1e-5f);
    REQUIRE_NEAR(front.z, -4.0f, 1e-5f);

    Vec3 behind = TransformToSpatialRH(lPos, lFront, lTop, Vec3{0.0f, 0.0f, -4.0f}, 1.0f, lastDir);
    REQUIRE_NEAR(behind.x, 0.0f, 1e-5f);
    REQUIRE_NEAR(behind.y, 0.0f, 1e-5f);
    REQUIRE_NEAR(behind.z, 4.0f, 1e-5f);
}

TEST_CASE(MathSpatial_RotatedAndDegenerateListenerBasis) {
    // 90 deg yaw right (facing +X) + 45 deg pitch up -> Front = (cos45, sin45, 0), Top = (-sin45, cos45, 0)
    const float c45 = std::sqrt(0.5f);
    Vec3 lPos{10.0f, 2.0f, -5.0f};
    Vec3 lFront{c45, c45, 0.0f};
    Vec3 lTop{-c45, c45, 0.0f};
    Vec3 lastDir{0.0f, 0.0f, -1.0f};

    // Emitter 5m straight ahead along lFront
    Vec3 aheadPos{lPos.x + 5.0f * c45, lPos.y + 5.0f * c45, lPos.z};
    Vec3 rhAhead = TransformToSpatialRH(lPos, lFront, lTop, aheadPos, 1.0f, lastDir);
    REQUIRE_NEAR(rhAhead.x, 0.0f, 1e-4f);
    REQUIRE_NEAR(rhAhead.y, 0.0f, 1e-4f);
    REQUIRE_NEAR(rhAhead.z, -5.0f, 1e-4f);

    // Emitter 3m to listener's right (cross(Top, Front) = (0, 0, -1))
    Vec3 rightPos{lPos.x, lPos.y, lPos.z - 3.0f};
    Vec3 rhRight = TransformToSpatialRH(lPos, lFront, lTop, rightPos, 1.0f, lastDir);
    REQUIRE_NEAR(rhRight.x, 3.0f, 1e-4f);
    REQUIRE_NEAR(rhRight.y, 0.0f, 1e-4f);
    REQUIRE_NEAR(rhRight.z, 0.0f, 1e-4f);

    // Degenerate / collinear Front and Top -> finite normalized basis, zero NaN
    Vec3 rhCollinear = TransformToSpatialRH(
        Vec3{0.0f, 0.0f, 0.0f},
        Vec3{0.0f, 1.0f, 0.0f},
        Vec3{0.0f, 1.0f, 0.0f},
        Vec3{2.0f, 3.0f, 4.0f},
        1.0f,
        lastDir);
    REQUIRE(std::isfinite(rhCollinear.x));
    REQUIRE(std::isfinite(rhCollinear.y));
    REQUIRE(std::isfinite(rhCollinear.z));
    float dist = std::sqrt(rhCollinear.x * rhCollinear.x + rhCollinear.y * rhCollinear.y + rhCollinear.z * rhCollinear.z);
    REQUIRE_NEAR(dist, std::sqrt(4.0f + 9.0f + 16.0f), 1e-4f);

    // Zero Front vector fallback
    Vec3 rhZeroFront = TransformToSpatialRH(
        Vec3{0.0f, 0.0f, 0.0f},
        Vec3{0.0f, 0.0f, 0.0f},
        Vec3{0.0f, 1.0f, 0.0f},
        Vec3{1.0f, 0.0f, 2.0f},
        1.0f,
        lastDir);
    REQUIRE(std::isfinite(rhZeroFront.x));
    REQUIRE(std::isfinite(rhZeroFront.y));
    REQUIRE(std::isfinite(rhZeroFront.z));
}

TEST_CASE(MathSpatial_SplitStereoChannelAzimuths) {
    Vec3 lPos{0.0f, 0.0f, 0.0f};
    Vec3 lFront{0.0f, 0.0f, 1.0f};
    Vec3 lTop{0.0f, 1.0f, 0.0f};

    Vec3 ePos{0.0f, 0.0f, 5.0f};
    Vec3 eFront{0.0f, 0.0f, 1.0f};
    Vec3 eTop{0.0f, 1.0f, 0.0f};

    float azimuths[2] = {1.5f * kX3DAudioPi, 0.5f * kX3DAudioPi}; // Left (3pi/2), Right (pi/2)
    Vec3 outPos[2] = {};
    Vec3 lastDirs[2] = {{0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f}};
    bool isLfe[2] = {true, true};

    ComputeEmitterChannelPositionsRH(
        lPos, lFront, lTop,
        ePos, eFront, eTop,
        2, 2.0f, azimuths, 1.0f,
        outPos, lastDirs, isLfe);

    // Left channel at x = -2, z = -5
    REQUIRE_NEAR(outPos[0].x, -2.0f, 1e-4f);
    REQUIRE_NEAR(outPos[0].y, 0.0f, 1e-4f);
    REQUIRE_NEAR(outPos[0].z, -5.0f, 1e-4f);
    REQUIRE(!isLfe[0]);

    // Right channel at x = +2, z = -5
    REQUIRE_NEAR(outPos[1].x, 2.0f, 1e-4f);
    REQUIRE_NEAR(outPos[1].y, 0.0f, 1e-4f);
    REQUIRE_NEAR(outPos[1].z, -5.0f, 1e-4f);
    REQUIRE(!isLfe[1]);

    // LFE sentinel X3DAUDIO_2PI places channel at emitter center and flags LFE
    float lfeAzimuths[2] = {0.5f * kX3DAudioPi, kX3DAudio2Pi};
    ComputeEmitterChannelPositionsRH(
        lPos, lFront, lTop,
        ePos, eFront, eTop,
        2, 2.0f, lfeAzimuths, 1.0f,
        outPos, lastDirs, isLfe);

    REQUIRE(!isLfe[0]);
    REQUIRE(isLfe[1]);
    REQUIRE_NEAR(outPos[1].x, 0.0f, 1e-4f);
    REQUIRE_NEAR(outPos[1].y, 0.0f, 1e-4f);
    REQUIRE_NEAR(outPos[1].z, -5.0f, 1e-4f);
}

TEST_CASE(MathSpatial_ComputeUnitScale) {
    REQUIRE_NEAR(ComputeUnitScale(343.5f, 0.0f), 1.0f, 1e-5f);
    REQUIRE_NEAR(ComputeUnitScale(24045.0f, 0.0f), 343.5f / 24045.0f, 1e-6f);
    REQUIRE_NEAR(ComputeUnitScale(0.0f, 0.0f), 1.0f, 1e-5f);
    REQUIRE_NEAR(ComputeUnitScale(-100.0f, 0.0f), 1.0f, 1e-5f);

    // Explicit non-zero override wins
    REQUIRE_NEAR(ComputeUnitScale(24045.0f, 0.5f), 0.5f, 1e-5f);

    // Clamping to [0.001, 10.0]
    REQUIRE_NEAR(ComputeUnitScale(1e9f, 0.0f), 0.001f, 1e-6f);
    REQUIRE_NEAR(ComputeUnitScale(1.0f, 0.0f), 10.0f, 1e-5f);
    REQUIRE_NEAR(ComputeUnitScale(343.5f, 50.0f), 10.0f, 1e-5f);
    REQUIRE_NEAR(ComputeUnitScale(343.5f, 0.0001f), 0.001f, 1e-6f);
}

TEST_CASE(MathSpatial_ZeroDistanceAndInnerRadiusClamp) {
    Vec3 lPos{0.0f, 0.0f, 0.0f};
    Vec3 lFront{0.0f, 0.0f, 1.0f};
    Vec3 lTop{0.0f, 1.0f, 0.0f};

    // Establish a valid direction first (+X)
    Vec3 lastDir{0.0f, 0.0f, -1.0f};
    Vec3 farRight = TransformToSpatialRH(lPos, lFront, lTop, Vec3{5.0f, 0.0f, 0.0f}, 1.0f, lastDir);
    REQUIRE_NEAR(farRight.x, 5.0f, 1e-5f);

    // Coincident emitter (0,0,0) clamps to 0.10m along lastValidDir (+X)
    Vec3 zeroDist = TransformToSpatialRH(lPos, lFront, lTop, Vec3{0.0f, 0.0f, 0.0f}, 1.0f, lastDir);
    REQUIRE_NEAR(zeroDist.x, 0.10f, 1e-5f);
    REQUIRE_NEAR(zeroDist.y, 0.0f, 1e-5f);
    REQUIRE_NEAR(zeroDist.z, 0.0f, 1e-5f);

    // Tiny distance (r = 0.02m) clamps onto 0.10m sphere along lastValidDir
    Vec3 tinyDist = TransformToSpatialRH(lPos, lFront, lTop, Vec3{0.0f, 0.02f, 0.0f}, 1.0f, lastDir);
    REQUIRE_NEAR(tinyDist.x, 0.10f, 1e-5f);
    REQUIRE_NEAR(tinyDist.y, 0.0f, 1e-5f);
    REQUIRE_NEAR(tinyDist.z, 0.0f, 1e-5f);

    // Fresh zero lastValidDir falls back to (0, 0, -0.10)
    Vec3 uninitDir{0.0f, 0.0f, 0.0f};
    Vec3 fallback = TransformToSpatialRH(lPos, lFront, lTop, Vec3{0.0f, 0.0f, 0.0f}, 1.0f, uninitDir);
    REQUIRE_NEAR(fallback.x, 0.0f, 1e-5f);
    REQUIRE_NEAR(fallback.y, 0.0f, 1e-5f);
    REQUIRE_NEAR(fallback.z, -0.10f, 1e-5f);
}

TEST_CASE(MathSpatial_SpeakerMaskToSpatialBedOrder) {
    uint32_t out[kMaxBedChannels] = {};

    // 2.0 stereo mode
    uint32_t n = SpeakerMaskToSpatialBedOrder(kSpeakerStereo, 2, StereoBedMode::Stereo, out);
    REQUIRE_EQ(n, 2u);
    REQUIRE_EQ(out[0], kAudioObjectTypeStereoLeft);
    REQUIRE_EQ(out[1], kAudioObjectTypeStereoRight);

    // 2.0 speakers mode
    n = SpeakerMaskToSpatialBedOrder(kSpeakerStereo, 2, StereoBedMode::Speakers, out);
    REQUIRE_EQ(n, 2u);
    REQUIRE_EQ(out[0], kAudioObjectTypeFrontLeft);
    REQUIRE_EQ(out[1], kAudioObjectTypeFrontRight);

    // 5.1 (0x003F)
    n = SpeakerMaskToSpatialBedOrder(kSpeaker5Point1, 6, StereoBedMode::Stereo, out);
    REQUIRE_EQ(n, 6u);
    REQUIRE_EQ(out[0], kAudioObjectTypeFrontLeft);
    REQUIRE_EQ(out[1], kAudioObjectTypeFrontRight);
    REQUIRE_EQ(out[2], kAudioObjectTypeFrontCenter);
    REQUIRE_EQ(out[3], kAudioObjectTypeLowFrequency);
    REQUIRE_EQ(out[4], kAudioObjectTypeBackLeft);
    REQUIRE_EQ(out[5], kAudioObjectTypeBackRight);

    // 5.1 surround (0x060F)
    n = SpeakerMaskToSpatialBedOrder(kSpeaker5Point1Surround, 6, StereoBedMode::Stereo, out);
    REQUIRE_EQ(n, 6u);
    REQUIRE_EQ(out[4], kAudioObjectTypeSideLeft);
    REQUIRE_EQ(out[5], kAudioObjectTypeSideRight);

    // 7.1 surround (0x063F): ch 4/5 MUST be BackLeft/BackRight, ch 6/7 MUST be SideLeft/SideRight
    n = SpeakerMaskToSpatialBedOrder(kSpeaker7Point1Surround, 8, StereoBedMode::Stereo, out);
    REQUIRE_EQ(n, 8u);
    REQUIRE_EQ(out[0], kAudioObjectTypeFrontLeft);
    REQUIRE_EQ(out[1], kAudioObjectTypeFrontRight);
    REQUIRE_EQ(out[2], kAudioObjectTypeFrontCenter);
    REQUIRE_EQ(out[3], kAudioObjectTypeLowFrequency);
    REQUIRE_EQ(out[4], kAudioObjectTypeBackLeft);
    REQUIRE_EQ(out[5], kAudioObjectTypeBackRight);
    REQUIRE_EQ(out[6], kAudioObjectTypeSideLeft);
    REQUIRE_EQ(out[7], kAudioObjectTypeSideRight);
}

TEST_CASE(MathSpatial_ComputeStaticBedLimiterCeiling) {
    // 2ch stereo bed allows up to 0.90; multi-channel surround beds scale ceiling by
    // sqrt(2 / bedChannels) so binauralized peaks stay safely below DTS:X / Atmos 0.985 brickwall
    // while leaving normal audio (< ceiling) at exact 1.0 unity loudness.
    REQUIRE_NEAR(ComputeStaticBedLimiterCeiling(0), 0.90f, 1e-5f);
    REQUIRE_NEAR(ComputeStaticBedLimiterCeiling(1), 0.90f, 1e-5f);
    REQUIRE_NEAR(ComputeStaticBedLimiterCeiling(2), 0.90f, 1e-5f);
    REQUIRE_NEAR(ComputeStaticBedLimiterCeiling(6), 1.10f * std::sqrt(2.0f / 6.0f), 1e-5f);
    REQUIRE_NEAR(ComputeStaticBedLimiterCeiling(8), 0.55f, 1e-5f);
    REQUIRE(ComputeStaticBedLimiterCeiling(2) > ComputeStaticBedLimiterCeiling(6));
    REQUIRE(ComputeStaticBedLimiterCeiling(6) > ComputeStaticBedLimiterCeiling(8));
}

TEST_CASE(BedLimiter_UnityPassthroughBelowCeiling) {
    StaticBedLimiter limiter;
    limiter.Configure(8u, 0.55f, 48000u);

    constexpr uint32_t kTotal = 960;
    float chBufs[kMaxBedChannels][kTotal] = {};
    float* ptrs[kMaxBedChannels] = {};
    for (uint32_t c = 0; c < 8u; ++c) {
        ptrs[c] = chBufs[c];
        for (uint32_t i = 0; i < kTotal; ++i) {
            // 0.35 peak is well below 0.55 ceiling -> must pass at exact 1.0x gain!
            chBufs[c][i] = 0.35f * std::sinf(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        }
    }

    limiter.ProcessInPlace(ptrs, 8u, kTotal);

    const uint32_t lat = limiter.LatencyFrames();
    REQUIRE(lat > 0u && lat <= 64u);
    for (uint32_t i = lat + 10u; i < kTotal; ++i) {
        const float expected = 0.35f * std::sinf(2.0f * 3.14159265f * 440.0f * static_cast<float>(i - lat) / 48000.0f);
        REQUIRE_NEAR(chBufs[0][i], expected, 1e-5f);
        REQUIRE_NEAR(chBufs[5][i], expected, 1e-5f);
    }
}

TEST_CASE(BedLimiter_ZeroOvershootLinkedChannelsAndSmoothRelease) {
    StaticBedLimiter limiter;
    const float ceiling = 0.55f;
    limiter.Configure(8u, ceiling, 48000u);

    // 14400 frames = 300 ms: quiet (0.20), sharp 1.40 gunshot transient at frame 480..960,
    // then steady 0.20 tail so we can verify smooth release back to unity gain!
    constexpr uint32_t kTotal = 14400;
    std::vector<std::vector<float>> bufs(8, std::vector<float>(kTotal, 0.0f));
    float* ptrs[kMaxBedChannels] = {};
    for (uint32_t c = 0; c < 8u; ++c) {
        ptrs[c] = bufs[c].data();
    }
    for (uint32_t i = 0; i < kTotal; ++i) {
        float base = 0.20f;
        if (i >= 480u && i < 960u) {
            base = 1.40f; // extreme FO4 live gunshot peak
        }
        bufs[0][i] = base;         // FL = 1.0x
        bufs[1][i] = base * 0.5f;  // FR = 0.5x (check linked ratio preservation!)
        bufs[4][i] = -base * 0.5f; // BL = -0.5x
    }

    // Process in realistic 480-frame (10 ms) Spatial Audio quanta
    for (uint32_t offset = 0; offset < kTotal; offset += 480u) {
        float* qPtrs[kMaxBedChannels] = {};
        for (uint32_t c = 0; c < 8u; ++c) {
            qPtrs[c] = bufs[c].data() + offset;
        }
        limiter.ProcessInPlace(qPtrs, 8u, 480u);
    }

    const uint32_t lat = limiter.LatencyFrames();
    float maxObserved = 0.0f;
    for (uint32_t i = 0; i < kTotal; ++i) {
        for (uint32_t c = 0; c < 8u; ++c) {
            REQUIRE(std::isfinite(bufs[c][i]));
            const float a = std::fabs(bufs[c][i]);
            if (a > maxObserved) maxObserved = a;
        }
        // Linked gain preserves exact inter-channel ratio on every active sample
        if (i >= lat && std::fabs(bufs[0][i]) > 1e-4f) {
            REQUIRE_NEAR(bufs[1][i] / bufs[0][i], 0.5f, 1e-4f);
            REQUIRE_NEAR(bufs[4][i] / bufs[0][i], -0.5f, 1e-4f);
        }
    }
    // Zero overshoot above ceiling
    REQUIRE(maxObserved <= ceiling + 1e-4f);
    // Transient still hits full ceiling (loud and punchy, not over-attenuated!)
    REQUIRE(maxObserved >= ceiling - 0.02f);

    // After 250 ms recovery tail, gain returns cleanly to ~1.0x (0.20 input -> >= 0.195 output)
    REQUIRE(bufs[0][kTotal - 1] >= 0.195f);
    REQUIRE(bufs[0][kTotal - 1] <= 0.201f);
}

TEST_CASE(MathSpatial_LiveX3DAudio17L1ParityAndLfePreserve) {
    HMODULE hMod = LoadLibraryW(L"C:\\Windows\\System32\\X3DAudio1_7.dll");
    REQUIRE(hMod != nullptr);

    auto fnInit = reinterpret_cast<FnX3DAudioInitialize17>(GetProcAddress(hMod, "X3DAudioInitialize"));
    auto fnCalc = reinterpret_cast<FnX3DAudioCalculate17>(GetProcAddress(hMod, "X3DAudioCalculate"));
    REQUIRE(fnInit != nullptr);
    REQUIRE(fnCalc != nullptr);

    struct Layout {
        uint32_t mask;
        uint32_t dstCh;
        int32_t expectedLfeIdx;
    };
    const Layout layouts[] = {
        {kSpeakerStereo, 2, -1},
        {kSpeaker5Point1, 6, 3},
        {kSpeaker7Point1Surround, 8, 3},
    };

    X3DAUDIO_DISTANCE_CURVE_POINT_17 volPts[2] = {{0.0f, 1.0f}, {1.0f, 0.0f}};
    X3DAUDIO_DISTANCE_CURVE_17 volCurve = {volPts, 2};
    X3DAUDIO_DISTANCE_CURVE_POINT_17 lfePts[2] = {{0.0f, 0.6f}, {1.0f, 0.0f}};
    X3DAUDIO_DISTANCE_CURVE_17 lfeCurve = {lfePts, 2};

    X3DAUDIO_CONE_17 cone = {};
    cone.InnerAngle = kX3DAudioPi / 2.0f;
    cone.OuterAngle = kX3DAudioPi;
    cone.InnerVolume = 1.0f;
    cone.OuterVolume = 0.4f;

    struct PositionCase {
        Vec3 pos;
        float innerRadius;
        uint32_t extraFlags;
        bool useCone;
        float expectedConeGain;
    };
    // Emitter faces +Z; listener at (0,0,0) faces +Z.
    // For emitter at (0,0,+5) facing +Z, vector from emitter to listener is (0,0,-1) => angle = PI => outer cone (0.4).
    // For emitter at (0,0,-5) facing +Z, vector from emitter to listener is (0,0,+1) => angle = 0 => inner cone (1.0).
    const PositionCase cases[] = {
        {{0.0f, 0.0f, 5.0f}, 0.0f, 0u, false, 1.0f},                                     // Front
        {{5.0f, 0.0f, 0.0f}, 0.0f, 0u, false, 1.0f},                                     // Right
        {{0.0f, 0.0f, -5.0f}, 0.0f, 0u, false, 1.0f},                                    // Back
        {{0.0f, 5.0f, 0.0f}, 0.0f, 0u, false, 1.0f},                                     // Overhead
        {{3.0f, 0.0f, 4.0f}, 10.0f, 0u, false, 1.0f},                                    // Inside InnerRadius=10
        {{0.0f, 0.0f, 5.0f}, 0.0f, kX3DAudioCalculateZeroCenter, false, 1.0f},           // ZEROCENTER
        {{2.0f, 1.0f, 4.0f}, 0.0f, kX3DAudioCalculateRedirectToLfe, false, 1.0f},        // REDIRECT_TO_LFE
        {{0.0f, 0.0f, 5.0f}, 0.0f, 0u, true, 0.4f},                                      // Directional outer cone
        {{0.0f, 0.0f, -5.0f}, 0.0f, 0u, true, 1.0f},                                     // Directional inner cone
    };

    for (const auto& layout : layouts) {
        REQUIRE_EQ(FindLfeChannelIndex(layout.mask, layout.dstCh), layout.expectedLfeIdx);

        X3DAUDIO_HANDLE_17 handle = {};
        fnInit(layout.mask, kX3DAudioSpeedOfSound, handle);

        X3DAUDIO_LISTENER_17 listener = {};
        listener.OrientFront = {0.0f, 0.0f, 1.0f};
        listener.OrientTop = {0.0f, 1.0f, 0.0f};
        listener.Position = {0.0f, 0.0f, 0.0f};

        for (const auto& pc : cases) {
            X3DAUDIO_EMITTER_17 emitter = {};
            emitter.pCone = pc.useCone ? &cone : nullptr;
            emitter.OrientFront = {0.0f, 0.0f, 1.0f};
            emitter.OrientTop = {0.0f, 1.0f, 0.0f};
            emitter.Position = {pc.pos.x, pc.pos.y, pc.pos.z};
            emitter.InnerRadius = pc.innerRadius;
            emitter.InnerRadiusAngle = 0.0f;
            emitter.ChannelCount = 1;
            emitter.pVolumeCurve = &volCurve;
            emitter.pLFECurve = &lfeCurve;
            emitter.CurveDistanceScaler = 20.0f;
            emitter.DopplerScaler = 1.0f;

            float matrix[16] = {};
            X3DAUDIO_DSP_SETTINGS_17 dsp = {};
            dsp.pMatrixCoefficients = matrix;
            dsp.SrcChannelCount = 1;
            dsp.DstChannelCount = layout.dstCh;

            uint32_t flags = kX3DAudioCalculateMatrix | pc.extraFlags;
            if ((flags & kX3DAudioCalculateZeroCenter) && layout.dstCh == 2) {
                flags &= ~kX3DAudioCalculateZeroCenter;
            }
            if ((flags & kX3DAudioCalculateRedirectToLfe) && layout.expectedLfeIdx < 0) {
                flags &= ~kX3DAudioCalculateRedirectToLfe;
            }

            fnCalc(handle, &listener, &emitter, flags, &dsp);

            float dist = std::sqrt(pc.pos.x * pc.pos.x + pc.pos.y * pc.pos.y + pc.pos.z * pc.pos.z);
            float normDist = dist / emitter.CurveDistanceScaler;
            float expectedCurve = 1.0f - normDist;
            float expectedGain = expectedCurve * pc.expectedConeGain;

            float actualGain = ExtractDryGainL1(matrix, 1, layout.dstCh, layout.expectedLfeIdx, 0);
            REQUIRE(GainErrorDb(actualGain, expectedGain) < 0.01);

            // Verify BuildLfePreservingZeroMatrix preserves LFE row exactly and zeroes all other rows
            float zeroed[16] = {};
            BuildLfePreservingZeroMatrix(matrix, zeroed, 1, layout.dstCh, layout.expectedLfeIdx);
            for (uint32_t d = 0; d < layout.dstCh; ++d) {
                if (static_cast<int32_t>(d) == layout.expectedLfeIdx) {
                    REQUIRE_NEAR(zeroed[d], matrix[d], 1e-7f);
                } else {
                    REQUIRE_NEAR(zeroed[d], 0.0f, 1e-7f);
                }
            }
        }

        // Also test 2-ch stereo emitter
        float azimuths[2] = {1.5f * kX3DAudioPi, 0.5f * kX3DAudioPi};
        X3DAUDIO_EMITTER_17 stereoEmitter = {};
        stereoEmitter.OrientFront = {0.0f, 0.0f, 1.0f};
        stereoEmitter.OrientTop = {0.0f, 1.0f, 0.0f};
        stereoEmitter.Position = {3.0f, 2.0f, 4.0f};
        stereoEmitter.ChannelCount = 2;
        stereoEmitter.ChannelRadius = 1.5f;
        stereoEmitter.pChannelAzimuths = azimuths;
        stereoEmitter.pVolumeCurve = &volCurve;
        stereoEmitter.pLFECurve = &lfeCurve;
        stereoEmitter.CurveDistanceScaler = 20.0f;
        stereoEmitter.DopplerScaler = 1.0f;

        float stereoMatrix[16] = {};
        X3DAUDIO_DSP_SETTINGS_17 dspStereo = {};
        dspStereo.pMatrixCoefficients = stereoMatrix;
        dspStereo.SrcChannelCount = 2;
        dspStereo.DstChannelCount = layout.dstCh;

        uint32_t stereoFlags = kX3DAudioCalculateMatrix;
        if (layout.expectedLfeIdx >= 0) {
            stereoFlags |= kX3DAudioCalculateRedirectToLfe;
        }
        fnCalc(handle, &listener, &stereoEmitter, stereoFlags, &dspStereo);

        float dist = std::sqrt(9.0f + 4.0f + 16.0f);
        float expectedCurve = 1.0f - (dist / 20.0f);
        float gainCh0 = ExtractDryGainL1(stereoMatrix, 2, layout.dstCh, layout.expectedLfeIdx, 0);
        float gainCh1 = ExtractDryGainL1(stereoMatrix, 2, layout.dstCh, layout.expectedLfeIdx, 1);
        float gainAvg = ExtractDryGainL1Average(stereoMatrix, 2, layout.dstCh, layout.expectedLfeIdx);

        REQUIRE(GainErrorDb(gainCh0, expectedCurve) < 0.01);
        REQUIRE(GainErrorDb(gainCh1, expectedCurve) < 0.01);
        REQUIRE(GainErrorDb(gainAvg, expectedCurve) < 0.01);

        float zeroedStereo[16] = {};
        BuildLfePreservingZeroMatrix(stereoMatrix, zeroedStereo, 2, layout.dstCh, layout.expectedLfeIdx);
        for (uint32_t d = 0; d < layout.dstCh; ++d) {
            for (uint32_t s = 0; s < 2; ++s) {
                uint32_t idx = d * 2 + s;
                if (static_cast<int32_t>(d) == layout.expectedLfeIdx) {
                    REQUIRE_NEAR(zeroedStereo[idx], stereoMatrix[idx], 1e-7f);
                } else {
                    REQUIRE_NEAR(zeroedStereo[idx], 0.0f, 1e-7f);
                }
            }
        }
    }

    FreeLibrary(hMod);
}

TEST_CASE(MathSpatial_ResolveFallbackStaticBedMask) {
    uint32_t bedTypes[kMaxBedChannels] = {};
    bedTypes[0] = kAudioObjectTypeStereoLeft;
    bedTypes[1] = kAudioObjectTypeStereoRight;

    // 2.0 StereoLeft|StereoRight falls back to FrontLeft|FrontRight
    const uint32_t fallbackCount = ResolveFallbackStaticBedTypes(2u, bedTypes);
    REQUIRE_EQ(fallbackCount, 2u);
    REQUIRE_EQ(bedTypes[0], kAudioObjectTypeFrontLeft);
    REQUIRE_EQ(bedTypes[1], kAudioObjectTypeFrontRight);

    // Already FrontLeft|FrontRight -> no further static fallback (returns 0 -> Split fallback)
    REQUIRE_EQ(ResolveFallbackStaticBedTypes(2u, bedTypes), 0u);

    // 7.1 bed -> returns 0 (never silently drops FrontCenter; signals Split fallback)
    uint32_t surround[kMaxBedChannels] = {};
    const uint32_t n = SpeakerMaskToSpatialBedOrder(
        kSpeaker7Point1Surround, 8, StereoBedMode::Stereo, surround);
    REQUIRE_EQ(n, 8u);
    REQUIRE_EQ(ResolveFallbackStaticBedTypes(n, surround), 0u);
}
