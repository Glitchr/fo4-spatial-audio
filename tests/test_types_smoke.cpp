#include "test_framework.h"
#include "core/types.h"

using namespace fo4_spatial;

TEST_CASE(BridgeConfigDefaultsMatchSpec) {
    BridgeConfig cfg{};
    REQUIRE(cfg.enabled == true);
    REQUIRE(cfg.mode == BridgeMode::Unified);
    REQUIRE(cfg.stereoBedMode == StereoBedMode::Stereo);
    REQUIRE_EQ(cfg.maxDynamicObjects, 128u);
    REQUIRE_NEAR(cfg.distanceScale, 0.0f, 1e-6f);
    REQUIRE(cfg.stereoEmitterMode == StereoEmitterMode::Downmix);
    REQUIRE(cfg.bypassEffectSubmixes == false);
    REQUIRE_EQ(cfg.toggleHotkey, 0x7Au);
    REQUIRE(cfg.toggleHotkeyShift == true);
    REQUIRE(cfg.logLevel == LogLevel::Info);
}

TEST_CASE(VoiceSnapshotDefaultsAreClean) {
    VoiceSnapshot snap{};
    REQUIRE_EQ(snap.voiceId, 0ull);
    REQUIRE(snap.promoted == false);
    REQUIRE(snap.stereoMode == StereoEmitterMode::Downmix);
    REQUIRE_EQ(snap.channelCount, 1u);
    REQUIRE_NEAR(snap.channelGain[0], 0.0f, 1e-6f);
    REQUIRE_NEAR(snap.channelGain[1], 0.0f, 1e-6f);
    REQUIRE(snap.outputFilter.enabled == false);
}
