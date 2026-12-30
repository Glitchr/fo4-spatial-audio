#pragma once

#include <windows.h>
#include <mmreg.h>
#include <unknwn.h>

#include <cstddef>
#include <cstdint>

namespace fo4_spatial {

// ============================================================================
// Exact June 2010 DirectX SDK XAudio2.7 & XAPO GUIDs
// ============================================================================

// CLSID_XAudio2 (2.7): {5a508685-a254-4fba-9b82-9a24b00306af}
inline constexpr GUID kClsidXAudio2_27 = {
    0x5a508685u, 0xa254u, 0x4fbau, {0x9bu, 0x82u, 0x9au, 0x24u, 0xb0u, 0x03u, 0x06u, 0xafu}};

// CLSID_XAudio2_Debug (2.7): {db05ea35-0329-4d4b-a53a-6dead03d3852}
inline constexpr GUID kClsidXAudio2Debug_27 = {
    0xdb05ea35u, 0x0329u, 0x4d4bu, {0xa5u, 0x3au, 0x6du, 0xeau, 0xd0u, 0x3du, 0x38u, 0x52u}};

// IID_IXAudio2 (2.7): {8bcf1f58-9fe7-4583-8ac6-e2adc465c8bb}
inline constexpr GUID kIidIXAudio2_27 = {
    0x8bcf1f58u, 0x9fe7u, 0x4583u, {0x8au, 0xc6u, 0xe2u, 0xadu, 0xc4u, 0x65u, 0xc8u, 0xbbu}};

// IID_IXAPO (XAudio2.7): {A90BC001-E897-E897-55E4-9E4700000000}
inline constexpr GUID kIidIXAPO_27 = {
    0xa90bc001u, 0xe897u, 0xe897u, {0x55u, 0xe4u, 0x9eu, 0x47u, 0x00u, 0x00u, 0x00u, 0x00u}};

// IID_IXAPOParameters (XAudio2.7): {A90BC001-E897-E897-55E4-9E4700000001}
inline constexpr GUID kIidIXAPOParameters_27 = {
    0xa90bc001u, 0xe897u, 0xe897u, {0x55u, 0xe4u, 0x9eu, 0x47u, 0x00u, 0x00u, 0x00u, 0x01u}};

// IID_IXAPO (Windows 8+ / XAudio2.8 / 2.9): {A410B984-9839-4819-A0BE-2856AE6B3ADB}
inline constexpr GUID kIidIXAPO_28 = {
    0xa410b984u, 0x9839u, 0x4819u, {0xa0u, 0xbeu, 0x28u, 0x56u, 0xaeu, 0x6bu, 0x3au, 0xdbu}};

// IID_IXAPOParameters (Windows 8+ / XAudio2.8 / 2.9): {26D95C66-80F2-499A-AD54-5AE7F01C6D98}
inline constexpr GUID kIidIXAPOParameters_28 = {
    0x26d95c66u, 0x80f2u, 0x499au, {0xadu, 0x54u, 0x5au, 0xe7u, 0xf0u, 0x1cu, 0x6du, 0x98u}};

// CLSID_AudioVolumeMeter (XAudio2.7): {CAC1105F-619B-4D04-831A-44E1CBF12D57}
inline constexpr GUID kClsidAudioVolumeMeter27Guid = {
    0xcac1105fu, 0x619bu, 0x4d04u, {0x83u, 0x1au, 0x44u, 0xe1u, 0xcbu, 0xf1u, 0x2du, 0x57u}};

// CLSID_AudioReverb (XAudio2.7): {6F6EA3A9-2CF5-41CF-91C1-2170B1540063}
inline constexpr GUID kClsidAudioReverb27Guid = {
    0x6f6ea3a9u, 0x2cf5u, 0x41cfu, {0x91u, 0xc1u, 0x21u, 0x70u, 0xb1u, 0x54u, 0x00u, 0x63u}};

// KSDATAFORMAT_SUBTYPE_IEEE_FLOAT: {00000003-0000-0010-8000-00aa00389b71}
inline constexpr GUID kSubFormatIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};

// ============================================================================
// Constants & Flags (XAudio2.7 & XAPO)
// ============================================================================

inline constexpr UINT32 kXAudio2DefaultChannels = 0u;
inline constexpr UINT32 kXAudio2DefaultSampleRate = 0u;
inline constexpr UINT32 kXAudio2DefaultDeviceIndex = 0u;
inline constexpr UINT32 kXAudio2AnyProcessor = 0xFFFFFFFFu;
inline constexpr UINT32 kXAudio2DefaultProcessor = 0x00000001u;
inline constexpr UINT32 kXAudio2SendUseFilter = 0x0080u;
inline constexpr UINT32 kXAudio2CommitNow27 = 0u;
inline constexpr UINT32 kXAudio2CommitAll27 = 0u;
inline constexpr float kXAudio2DefaultFreqRatio = 2.0f;

inline constexpr UINT32 kXapoFlagChannelsMustMatch = 0x00000001u;
inline constexpr UINT32 kXapoFlagFramerateMustMatch = 0x00000002u;
inline constexpr UINT32 kXapoFlagBitsPerSampleMustMatch = 0x00000004u;
inline constexpr UINT32 kXapoFlagBufferCountMustMatch = 0x00000008u;
inline constexpr UINT32 kXapoFlagInplaceSupported = 0x00000010u;
inline constexpr UINT32 kXapoFlagInplaceRequired = 0x00000020u;
inline constexpr UINT32 kXapoAllInplaceFlags =
    kXapoFlagChannelsMustMatch |
    kXapoFlagFramerateMustMatch |
    kXapoFlagBitsPerSampleMustMatch |
    kXapoFlagBufferCountMustMatch |
    kXapoFlagInplaceSupported |
    kXapoFlagInplaceRequired;

inline constexpr HRESULT kXapoEFormatUnsupported = static_cast<HRESULT>(0x88970001u);

// ============================================================================
// Packed XAPO & XAudio2.7 Structures (#pragma pack(push, 1))
// ============================================================================

#pragma pack(push, 1)

struct XAPO_REGISTRATION_PROPERTIES_27 {
    CLSID clsid;
    WCHAR FriendlyName[256];
    WCHAR CopyrightInfo[256];
    UINT32 MajorVersion;
    UINT32 MinorVersion;
    UINT32 Flags;
    UINT32 MinInputBufferCount;
    UINT32 MaxInputBufferCount;
    UINT32 MinOutputBufferCount;
    UINT32 MaxOutputBufferCount;
};

struct XAPO_LOCKFORPROCESS_PARAMETERS_27 {
    const WAVEFORMATEX* pFormat;
    UINT32 MaxFrameCount;
};

enum XAPO_BUFFER_FLAGS_27 : UINT32 {
    XAPO_BUFFER_SILENT_27 = 0,
    XAPO_BUFFER_VALID_27 = 1,
};

struct XAPO_PROCESS_BUFFER_PARAMETERS_27 {
    void* pBuffer;
    XAPO_BUFFER_FLAGS_27 BufferFlags;
    UINT32 ValidFrameCount;
};

enum XAUDIO2_DEVICE_ROLE_27 : UINT32 {
    NotDefaultDevice = 0x0,
    DefaultConsoleDevice = 0x1,
    DefaultMultimediaDevice = 0x2,
    DefaultCommunicationsDevice = 0x4,
    DefaultGameDevice = 0x8,
    GlobalDefaultDevice = 0xF,
    InvalidDeviceRole = ~GlobalDefaultDevice,
};

struct XAUDIO2_DEVICE_DETAILS_27 {
    WCHAR DeviceID[256];
    WCHAR DisplayName[256];
    XAUDIO2_DEVICE_ROLE_27 Role;
    WAVEFORMATEXTENSIBLE OutputFormat;
};

struct XAUDIO2_VOICE_DETAILS_27 {
    UINT32 CreationFlags;
    UINT32 InputChannels;
    UINT32 InputSampleRate;
};

struct IXAudio2Voice27;
struct IXAudio2SourceVoice27;
struct IXAudio2SubmixVoice27;
struct IXAudio2MasteringVoice27;
struct IXAudio2EngineCallback27;
struct IXAudio2VoiceCallback27;

struct XAUDIO2_SEND_DESCRIPTOR_27 {
    UINT32 Flags;
    IXAudio2Voice27* pOutputVoice;
};

struct XAUDIO2_VOICE_SENDS_27 {
    UINT32 SendCount;
    XAUDIO2_SEND_DESCRIPTOR_27* pSends;
};

struct XAUDIO2_EFFECT_DESCRIPTOR_27 {
    IUnknown* pEffect;
    BOOL InitialState;
    UINT32 OutputChannels;
};

struct XAUDIO2_EFFECT_CHAIN_27 {
    UINT32 EffectCount;
    XAUDIO2_EFFECT_DESCRIPTOR_27* pEffectDescriptors;
};

enum XAUDIO2_FILTER_TYPE_27 : UINT32 {
    LowPassFilter27 = 0,
    BandPassFilter27 = 1,
    HighPassFilter27 = 2,
    NotchFilter27 = 3,
    LowPassOnePoleFilter27 = 4,
    HighPassOnePoleFilter27 = 5,
};

struct XAUDIO2_FILTER_PARAMETERS_27 {
    XAUDIO2_FILTER_TYPE_27 Type;
    float Frequency;
    float OneOverQ;
};

struct XAUDIO2_BUFFER_27 {
    UINT32 Flags;
    UINT32 AudioBytes;
    const BYTE* pAudioData;
    UINT32 PlayBegin;
    UINT32 PlayLength;
    UINT32 LoopBegin;
    UINT32 LoopLength;
    UINT32 LoopCount;
    void* pContext;
};

struct XAUDIO2_BUFFER_WMA_27 {
    const UINT32* pDecodedPacketCumulativeBytes;
    UINT32 PacketCount;
};

struct XAUDIO2_VOICE_STATE_27 {
    void* pCurrentBufferContext;
    UINT32 BuffersQueued;
    UINT64 SamplesPlayed;
};

struct XAUDIO2_PERFORMANCE_DATA_27 {
    UINT64 AudioCyclesSinceLastQuery;
    UINT64 TotalCyclesSinceLastQuery;
    UINT32 MinimumCyclesPerQuantum;
    UINT32 MaximumCyclesPerQuantum;
    UINT32 MemoryUsageInBytes;
    UINT32 CurrentLatencyInSamples;
    UINT32 GlitchesSinceEngineStarted;
    UINT32 ActiveSourceVoiceCount;
    UINT32 TotalSourceVoiceCount;
    UINT32 ActiveSubmixVoiceCount;
    UINT32 ActiveResamplerCount;
    UINT32 ActiveMatrixMixCount;
    UINT32 ActiveXmaSourceVoices;
    UINT32 ActiveXmaStreams;
};

struct XAUDIO2_DEBUG_CONFIGURATION_27 {
    UINT32 TraceMask;
    UINT32 BreakMask;
    BOOL LogThreadID;
    BOOL LogFileline;
    BOOL LogFunctionName;
    BOOL LogTiming;
};

#pragma pack(pop)

// Compile-time ABI layout verification
static_assert(sizeof(XAUDIO2_VOICE_DETAILS_27) == 12, "XAUDIO2_VOICE_DETAILS_27 size mismatch");
static_assert(sizeof(XAUDIO2_EFFECT_CHAIN_27) == 12, "XAUDIO2_EFFECT_CHAIN_27 size mismatch");
static_assert(offsetof(XAUDIO2_EFFECT_CHAIN_27, pEffectDescriptors) == 4, "XAUDIO2_EFFECT_CHAIN_27 offset mismatch");
static_assert(sizeof(XAUDIO2_EFFECT_DESCRIPTOR_27) == 16, "XAUDIO2_EFFECT_DESCRIPTOR_27 size mismatch");
static_assert(sizeof(XAUDIO2_VOICE_SENDS_27) == 12, "XAUDIO2_VOICE_SENDS_27 size mismatch");
static_assert(sizeof(XAUDIO2_SEND_DESCRIPTOR_27) == 12, "XAUDIO2_SEND_DESCRIPTOR_27 size mismatch");
static_assert(sizeof(XAUDIO2_VOICE_STATE_27) == 20, "XAUDIO2_VOICE_STATE_27 size mismatch");
static_assert(sizeof(XAUDIO2_BUFFER_27) == 44, "XAUDIO2_BUFFER_27 size mismatch");
static_assert(sizeof(XAUDIO2_DEVICE_DETAILS_27) == 1068, "XAUDIO2_DEVICE_DETAILS_27 size mismatch");

// ============================================================================
// Exact COM Interfaces (XAPO & XAudio2.7)
// ============================================================================

struct IXAPO27 : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetRegistrationProperties(
        XAPO_REGISTRATION_PROPERTIES_27** ppRegistrationProperties) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsInputFormatSupported(
        const WAVEFORMATEX* pOutputFormat,
        const WAVEFORMATEX* pRequestedInputFormat,
        WAVEFORMATEX** ppSupportedInputFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(
        const WAVEFORMATEX* pInputFormat,
        const WAVEFORMATEX* pRequestedOutputFormat,
        WAVEFORMATEX** ppSupportedOutputFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(
        const void* pData,
        UINT32 DataByteSize) = 0;
    virtual void STDMETHODCALLTYPE Reset() = 0;
    virtual HRESULT STDMETHODCALLTYPE LockForProcess(
        UINT32 InputLockedParameterCount,
        const XAPO_LOCKFORPROCESS_PARAMETERS_27* pInputLockedParameters,
        UINT32 OutputLockedParameterCount,
        const XAPO_LOCKFORPROCESS_PARAMETERS_27* pOutputLockedParameters) = 0;
    virtual void STDMETHODCALLTYPE UnlockForProcess() = 0;
    virtual void STDMETHODCALLTYPE Process(
        UINT32 InputProcessParameterCount,
        const XAPO_PROCESS_BUFFER_PARAMETERS_27* pInputProcessParameters,
        UINT32 OutputProcessParameterCount,
        XAPO_PROCESS_BUFFER_PARAMETERS_27* pOutputProcessParameters,
        BOOL IsEnabled) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 OutputFrameCount) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 InputFrameCount) = 0;
};

struct IXAudio2EngineCallback27 {
    virtual void STDMETHODCALLTYPE OnProcessingPassStart() = 0;
    virtual void STDMETHODCALLTYPE OnProcessingPassEnd() = 0;
    virtual void STDMETHODCALLTYPE OnCriticalError(HRESULT Error) = 0;
};

struct IXAudio2VoiceCallback27 {
    virtual void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32 BytesRequired) = 0;
    virtual void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() = 0;
    virtual void STDMETHODCALLTYPE OnStreamEnd() = 0;
    virtual void STDMETHODCALLTYPE OnBufferStart(void* pBufferContext) = 0;
    virtual void STDMETHODCALLTYPE OnBufferEnd(void* pBufferContext) = 0;
    virtual void STDMETHODCALLTYPE OnLoopEnd(void* pBufferContext) = 0;
    virtual void STDMETHODCALLTYPE OnVoiceError(void* pBufferContext, HRESULT Error) = 0;
};

// 19 vtable slots; does NOT inherit from IUnknown
struct IXAudio2Voice27 {
    virtual void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS_27* pVoiceDetails) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO2_VOICE_SENDS_27* pSendList) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO2_EFFECT_CHAIN_27* pEffectChain) = 0;
    virtual HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEffectParameters(
        UINT32 EffectIndex, const void* pParameters, UINT32 ParametersByteSize,
        UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetEffectParameters(
        UINT32 EffectIndex, void* pParameters, UINT32 ParametersByteSize) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFilterParameters(
        const XAUDIO2_FILTER_PARAMETERS_27* pParameters, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetFilterParameters(XAUDIO2_FILTER_PARAMETERS_27* pParameters) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice,
        const XAUDIO2_FILTER_PARAMETERS_27* pParameters,
        UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetOutputFilterParameters(
        IXAudio2Voice27* pDestinationVoice,
        XAUDIO2_FILTER_PARAMETERS_27* pParameters) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetVolume(float* pVolume) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetChannelVolumes(
        UINT32 Channels, const float* pVolumes, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice,
        UINT32 SourceChannels,
        UINT32 DestinationChannels,
        const float* pLevelMatrix,
        UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetOutputMatrix(
        IXAudio2Voice27* pDestinationVoice,
        UINT32 SourceChannels,
        UINT32 DestinationChannels,
        float* pLevelMatrix) = 0;
    virtual void STDMETHODCALLTYPE DestroyVoice() = 0;
};

// 2.7 IXAudio2SourceVoice: GetState takes 1 argument (no Flags)
struct IXAudio2SourceVoice27 : public IXAudio2Voice27 {
    virtual HRESULT STDMETHODCALLTYPE Start(UINT32 Flags = 0, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual HRESULT STDMETHODCALLTYPE Stop(UINT32 Flags = 0, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(
        const XAUDIO2_BUFFER_27* pBuffer, const XAUDIO2_BUFFER_WMA_27* pBufferWMA = nullptr) = 0;
    virtual HRESULT STDMETHODCALLTYPE FlushSourceBuffers() = 0;
    virtual HRESULT STDMETHODCALLTYPE Discontinuity() = 0;
    virtual HRESULT STDMETHODCALLTYPE ExitLoop(UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetState(XAUDIO2_VOICE_STATE_27* pVoiceState) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFrequencyRatio(
        float Ratio, UINT32 OperationSet = kXAudio2CommitNow27) = 0;
    virtual void STDMETHODCALLTYPE GetFrequencyRatio(float* pRatio) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetSourceSampleRate(UINT32 NewSourceSampleRate) = 0;
};

struct IXAudio2SubmixVoice27 : public IXAudio2Voice27 {
};

// 2.7 IXAudio2MasteringVoice has no GetChannelMask method
struct IXAudio2MasteringVoice27 : public IXAudio2Voice27 {
};

// Exact 16-slot XAudio2.7 IXAudio2 interface
struct IXAudio2_27 : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetDeviceCount(UINT32* pCount) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceDetails(
        UINT32 Index, XAUDIO2_DEVICE_DETAILS_27* pDeviceDetails) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(
        UINT32 Flags = 0, UINT32 XAudio2Processor = kXAudio2AnyProcessor) = 0;
    virtual HRESULT STDMETHODCALLTYPE RegisterForCallbacks(IXAudio2EngineCallback27* pCallback) = 0;
    virtual void STDMETHODCALLTYPE UnregisterForCallbacks(IXAudio2EngineCallback27* pCallback) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateSourceVoice(
        IXAudio2SourceVoice27** ppSourceVoice,
        const WAVEFORMATEX* pSourceFormat,
        UINT32 Flags = 0,
        float MaxFrequencyRatio = kXAudio2DefaultFreqRatio,
        IXAudio2VoiceCallback27* pCallback = nullptr,
        const XAUDIO2_VOICE_SENDS_27* pSendList = nullptr,
        const XAUDIO2_EFFECT_CHAIN_27* pEffectChain = nullptr) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateSubmixVoice(
        IXAudio2SubmixVoice27** ppSubmixVoice,
        UINT32 InputChannels,
        UINT32 InputSampleRate,
        UINT32 Flags = 0,
        UINT32 ProcessingStage = 0,
        const XAUDIO2_VOICE_SENDS_27* pSendList = nullptr,
        const XAUDIO2_EFFECT_CHAIN_27* pEffectChain = nullptr) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateMasteringVoice(
        IXAudio2MasteringVoice27** ppMasteringVoice,
        UINT32 InputChannels = kXAudio2DefaultChannels,
        UINT32 InputSampleRate = kXAudio2DefaultSampleRate,
        UINT32 Flags = 0,
        UINT32 DeviceIndex = kXAudio2DefaultDeviceIndex,
        const XAUDIO2_EFFECT_CHAIN_27* pEffectChain = nullptr) = 0;
    virtual HRESULT STDMETHODCALLTYPE StartEngine() = 0;
    virtual void STDMETHODCALLTYPE StopEngine() = 0;
    virtual HRESULT STDMETHODCALLTYPE CommitChanges(UINT32 OperationSet) = 0;
    virtual void STDMETHODCALLTYPE GetPerformanceData(XAUDIO2_PERFORMANCE_DATA_27* pPerfData) = 0;
    virtual void STDMETHODCALLTYPE SetDebugConfiguration(
        const XAUDIO2_DEBUG_CONFIGURATION_27* pDebugConfiguration,
        void* pReserved = nullptr) = 0;
};

} // namespace fo4_spatial
