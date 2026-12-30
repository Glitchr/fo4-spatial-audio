#pragma once

#include <cstdint>
#include <type_traits>

namespace fo4_spatial {

constexpr uint32_t kSpatialSampleRate = 48000;
constexpr uint32_t kMaxBedChannels = 8;
constexpr uint32_t kMaxQuantumFrames = 1024;
constexpr uint32_t kMaxDynamicSlots = 128;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

enum class BridgeMode : uint8_t {
    Unified = 0,
    Split = 1,
};

enum class StereoBedMode : uint8_t {
    Stereo = 0,
    Speakers = 1,
};

enum class StereoEmitterMode : uint8_t {
    Downmix = 0,
    Split = 1,
    Bed = 2,
};

enum class LogLevel : uint8_t {
    Off = 0,
    Error = 1,
    Warn = 2,
    Info = 3,
    Debug = 4,
};

struct FilterParams {
    uint32_t type = 0;
    float frequency = 1.0f;
    float oneOverQ = 1.0f;
    bool enabled = false;
};

struct VoiceSnapshot {
    uint64_t voiceId = 0;
    bool promoted = false;
    StereoEmitterMode stereoMode = StereoEmitterMode::Downmix;
    uint32_t channelCount = 1;
    Vec3 channelPosRH[2] = {};
    float channelGain[2] = {0.0f, 0.0f};
    FilterParams outputFilter = {};
};

static_assert(std::is_trivially_copyable_v<Vec3>, "Vec3 must be trivially copyable");
static_assert(std::is_trivially_copyable_v<FilterParams>, "FilterParams must be trivially copyable");
static_assert(std::is_trivially_copyable_v<VoiceSnapshot>, "VoiceSnapshot must be trivially copyable");

struct BridgeConfig {
    bool enabled = true;
    BridgeMode mode = BridgeMode::Unified;
    StereoBedMode stereoBedMode = StereoBedMode::Stereo;
    uint32_t maxDynamicObjects = 128;
    float distanceScale = 0.0f;
    StereoEmitterMode stereoEmitterMode = StereoEmitterMode::Downmix;
    bool bypassEffectSubmixes = false;
    uint32_t toggleHotkey = 0x7A;
    bool toggleHotkeyShift = true;
    LogLevel logLevel = LogLevel::Info;
};

} // namespace fo4_spatial
