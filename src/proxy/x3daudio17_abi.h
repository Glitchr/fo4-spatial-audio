#pragma once

#include <cstdint>

namespace fo4_spatial {

// Speaker geometry flags (WAVEFORMATEXTENSIBLE.dwChannelMask / X3DAudio 1.7)
constexpr uint32_t kSpeakerFrontLeft = 0x00000001u;
constexpr uint32_t kSpeakerFrontRight = 0x00000002u;
constexpr uint32_t kSpeakerFrontCenter = 0x00000004u;
constexpr uint32_t kSpeakerLowFrequency = 0x00000008u;
constexpr uint32_t kSpeakerBackLeft = 0x00000010u;
constexpr uint32_t kSpeakerBackRight = 0x00000020u;
constexpr uint32_t kSpeakerFrontLeftOfCenter = 0x00000040u;
constexpr uint32_t kSpeakerFrontRightOfCenter = 0x00000080u;
constexpr uint32_t kSpeakerBackCenter = 0x00000100u;
constexpr uint32_t kSpeakerSideLeft = 0x00000200u;
constexpr uint32_t kSpeakerSideRight = 0x00000400u;

constexpr uint32_t kSpeakerMono = kSpeakerFrontCenter;
constexpr uint32_t kSpeakerStereo = kSpeakerFrontLeft | kSpeakerFrontRight;
constexpr uint32_t kSpeaker5Point1 =
    kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerFrontCenter |
    kSpeakerLowFrequency | kSpeakerBackLeft | kSpeakerBackRight;
constexpr uint32_t kSpeaker5Point1Surround =
    kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerFrontCenter |
    kSpeakerLowFrequency | kSpeakerSideLeft | kSpeakerSideRight;
constexpr uint32_t kSpeaker7Point1Surround =
    kSpeakerFrontLeft | kSpeakerFrontRight | kSpeakerFrontCenter |
    kSpeakerLowFrequency | kSpeakerBackLeft | kSpeakerBackRight |
    kSpeakerSideLeft | kSpeakerSideRight;

// Windows Spatial Audio AudioObjectType constants (matching SpatialAudioClient.h)
constexpr uint32_t kAudioObjectTypeNone = 0u;
constexpr uint32_t kAudioObjectTypeDynamic = (1u << 0);
constexpr uint32_t kAudioObjectTypeFrontLeft = (1u << 1);
constexpr uint32_t kAudioObjectTypeFrontRight = (1u << 2);
constexpr uint32_t kAudioObjectTypeFrontCenter = (1u << 3);
constexpr uint32_t kAudioObjectTypeLowFrequency = (1u << 4);
constexpr uint32_t kAudioObjectTypeSideLeft = (1u << 5);
constexpr uint32_t kAudioObjectTypeSideRight = (1u << 6);
constexpr uint32_t kAudioObjectTypeBackLeft = (1u << 7);
constexpr uint32_t kAudioObjectTypeBackRight = (1u << 8);
constexpr uint32_t kAudioObjectTypeBackCenter = (1u << 17);
constexpr uint32_t kAudioObjectTypeStereoLeft = (1u << 18);
constexpr uint32_t kAudioObjectTypeStereoRight = (1u << 19);

// X3DAudio 1.7 constants
constexpr uint32_t kX3DAudioHandleBytesize = 20u;
constexpr float kX3DAudioPi = 3.141592654f;
constexpr float kX3DAudio2Pi = 6.283185307f;
constexpr float kX3DAudioSpeedOfSound = 343.5f;

constexpr uint32_t kX3DAudioCalculateMatrix = 0x00000001u;
constexpr uint32_t kX3DAudioCalculateDelay = 0x00000002u;
constexpr uint32_t kX3DAudioCalculateLpfDirect = 0x00000004u;
constexpr uint32_t kX3DAudioCalculateLpfReverb = 0x00000008u;
constexpr uint32_t kX3DAudioCalculateReverb = 0x00000010u;
constexpr uint32_t kX3DAudioCalculateDoppler = 0x00000020u;
constexpr uint32_t kX3DAudioCalculateEmitterAngle = 0x00000040u;
constexpr uint32_t kX3DAudioCalculateZeroCenter = 0x00010000u;
constexpr uint32_t kX3DAudioCalculateRedirectToLfe = 0x00020000u;

#pragma pack(push, 1)

struct X3DAUDIO_VECTOR_17 {
    float x;
    float y;
    float z;
};

using X3DAUDIO_HANDLE_17 = uint8_t[kX3DAudioHandleBytesize];

struct X3DAUDIO_DISTANCE_CURVE_POINT_17 {
    float Distance;
    float DSPSetting;
};

struct X3DAUDIO_DISTANCE_CURVE_17 {
    X3DAUDIO_DISTANCE_CURVE_POINT_17* pPoints;
    uint32_t PointCount;
};

struct X3DAUDIO_CONE_17 {
    float InnerAngle;
    float OuterAngle;
    float InnerVolume;
    float OuterVolume;
    float InnerLPF;
    float OuterLPF;
    float InnerReverb;
    float OuterReverb;
};

struct X3DAUDIO_LISTENER_17 {
    X3DAUDIO_VECTOR_17 OrientFront;
    X3DAUDIO_VECTOR_17 OrientTop;
    X3DAUDIO_VECTOR_17 Position;
    X3DAUDIO_VECTOR_17 Velocity;
    X3DAUDIO_CONE_17* pCone;
};

struct X3DAUDIO_EMITTER_17 {
    X3DAUDIO_CONE_17* pCone;
    X3DAUDIO_VECTOR_17 OrientFront;
    X3DAUDIO_VECTOR_17 OrientTop;
    X3DAUDIO_VECTOR_17 Position;
    X3DAUDIO_VECTOR_17 Velocity;
    float InnerRadius;
    float InnerRadiusAngle;
    uint32_t ChannelCount;
    float ChannelRadius;
    float* pChannelAzimuths;
    X3DAUDIO_DISTANCE_CURVE_17* pVolumeCurve;
    X3DAUDIO_DISTANCE_CURVE_17* pLFECurve;
    X3DAUDIO_DISTANCE_CURVE_17* pLPFDirectCurve;
    X3DAUDIO_DISTANCE_CURVE_17* pLPFReverbCurve;
    X3DAUDIO_DISTANCE_CURVE_17* pReverbCurve;
    float CurveDistanceScaler;
    float DopplerScaler;
};

struct X3DAUDIO_DSP_SETTINGS_17 {
    float* pMatrixCoefficients;
    float* pDelayTimes;
    uint32_t SrcChannelCount;
    uint32_t DstChannelCount;
    float LPFDirectCoefficient;
    float LPFReverbCoefficient;
    float ReverbLevel;
    float DopplerFactor;
    float EmitterToListenerAngle;
    float EmitterToListenerDistance;
    float EmitterVelocityComponent;
    float ListenerVelocityComponent;
};

#pragma pack(pop)

// Exact X3DAudio1_7.dll function pointer types (note: X3DAudioInitialize returns void!)
using FnX3DAudioInitialize17 = void(__cdecl*)(
    uint32_t SpeakerChannelMask,
    float SpeedOfSound,
    X3DAUDIO_HANDLE_17 Instance);

using FnX3DAudioCalculate17 = void(__cdecl*)(
    const X3DAUDIO_HANDLE_17 Instance,
    const X3DAUDIO_LISTENER_17* pListener,
    const X3DAUDIO_EMITTER_17* pEmitter,
    uint32_t Flags,
    X3DAUDIO_DSP_SETTINGS_17* pDSPSettings);

static_assert(sizeof(X3DAUDIO_VECTOR_17) == 12, "X3DAUDIO_VECTOR_17 size mismatch");
static_assert(sizeof(X3DAUDIO_HANDLE_17) == 20, "X3DAUDIO_HANDLE_17 size mismatch");
static_assert(sizeof(X3DAUDIO_CONE_17) == 32, "X3DAUDIO_CONE_17 size mismatch");
static_assert(sizeof(X3DAUDIO_DISTANCE_CURVE_POINT_17) == 8, "X3DAUDIO_DISTANCE_CURVE_POINT_17 size mismatch");

} // namespace fo4_spatial
