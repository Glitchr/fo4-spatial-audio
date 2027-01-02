#include "test_framework.h"
#include "proxy/x3daudio17_abi.h"
#include "proxy/xaudio27_abi.h"
#include "proxy/xapo_base.h"
#include "proxy/spatial_tap_xapo.h"
#include "proxy/mastering_bed_xapo.h"
#include "proxy/wrapped_xaudio2.h"
#include "proxy/iat_hook.h"
#include "spatial/device_monitor.h"
#include "spatial/spatial_engine.h"
#include "core/correlation.h"

#include <objbase.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

using namespace fo4_spatial;

namespace {

inline constexpr GUID kTestProbeXapoClsid = {
    0x7e42a101u, 0x1122u, 0x4334u, {0x88u, 0x99u, 0xaau, 0xbbu, 0xccu, 0xddu, 0xeeu, 0x01u}};

class TestProbeXapo final : public DualIidXapoBase {
public:
    TestProbeXapo() : DualIidXapoBase(kTestProbeXapoClsid, L"TestProbeXapo") {}

    void STDMETHODCALLTYPE Process(
        UINT32 inputCount,
        const XAPO_PROCESS_BUFFER_PARAMETERS_27* pIn,
        UINT32 outputCount,
        XAPO_PROCESS_BUFFER_PARAMETERS_27* pOut,
        BOOL) override {
        processCalls.fetch_add(1u, std::memory_order_relaxed);
        if (inputCount > 0 && outputCount > 0 && pIn != nullptr && pOut != nullptr) {
            pOut[0].BufferFlags = pIn[0].BufferFlags;
            pOut[0].ValidFrameCount = pIn[0].ValidFrameCount;
        }
    }

    std::atomic<uint32_t> lockCalls{0};
    std::atomic<uint32_t> processCalls{0};
    std::atomic<uint32_t> lastChannels{0};

protected:
    void OnLocked(uint32_t channels, uint32_t, uint32_t) noexcept override {
        lockCalls.fetch_add(1u, std::memory_order_relaxed);
        lastChannels.store(channels, std::memory_order_relaxed);
    }
};

struct ScopedComInit {
    HRESULT hr = E_FAIL;
    ScopedComInit() { hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); }
    ~ScopedComInit() {
        if (SUCCEEDED(hr)) {
            CoUninitialize();
        }
    }
};

} // namespace

TEST_CASE(XAudio27Abi_CompileTimePackingAndSizes) {
    REQUIRE_EQ(sizeof(XAUDIO2_VOICE_DETAILS_27), static_cast<size_t>(12));
    REQUIRE_EQ(sizeof(XAUDIO2_EFFECT_CHAIN_27), static_cast<size_t>(12));
    REQUIRE_EQ(offsetof(XAUDIO2_EFFECT_CHAIN_27, pEffectDescriptors), static_cast<size_t>(4));
    REQUIRE_EQ(sizeof(XAUDIO2_EFFECT_DESCRIPTOR_27), static_cast<size_t>(16));
    REQUIRE_EQ(sizeof(XAUDIO2_VOICE_SENDS_27), static_cast<size_t>(12));
    REQUIRE_EQ(sizeof(XAUDIO2_SEND_DESCRIPTOR_27), static_cast<size_t>(12));
    REQUIRE_EQ(sizeof(XAUDIO2_VOICE_STATE_27), static_cast<size_t>(20));
    REQUIRE_EQ(sizeof(XAUDIO2_BUFFER_27), static_cast<size_t>(44));
    REQUIRE_EQ(sizeof(XAUDIO2_DEVICE_DETAILS_27), static_cast<size_t>(1068));

    REQUIRE_EQ(sizeof(X3DAUDIO_VECTOR_17), static_cast<size_t>(12));
    REQUIRE_EQ(sizeof(X3DAUDIO_HANDLE_17), static_cast<size_t>(20));
    REQUIRE_EQ(sizeof(X3DAUDIO_CONE_17), static_cast<size_t>(32));
    REQUIRE_EQ(sizeof(X3DAUDIO_DISTANCE_CURVE_POINT_17), static_cast<size_t>(8));
}

TEST_CASE(XAudio27Abi_DualIidXapoQueryInterfaceAndLiveXAudio27Mastering) {
    ScopedComInit com;

    auto* xapo = new TestProbeXapo();

    // Must answer IID_IUnknown, IID_IXAPO_27, and Windows 8+ IID_IXAPO_28
    void* pUnk = nullptr;
    void* p27 = nullptr;
    void* p28 = nullptr;
    REQUIRE(SUCCEEDED(xapo->QueryInterface(IID_IUnknown, &pUnk)) && pUnk != nullptr);
    REQUIRE(SUCCEEDED(xapo->QueryInterface(kIidIXAPO_27, &p27)) && p27 != nullptr);
    REQUIRE(SUCCEEDED(xapo->QueryInterface(kIidIXAPO_28, &p28)) && p28 != nullptr);
    static_cast<IUnknown*>(pUnk)->Release();
    static_cast<IUnknown*>(p27)->Release();
    static_cast<IUnknown*>(p28)->Release();

    // Live XAudio2_7.dll test: create engine, attach TestProbeXapo to MasteringVoice, verify Lock + Process run
    IXAudio2_27* xa2 = nullptr;
    HRESULT hr = CoCreateInstance(
        kClsidXAudio2_27, nullptr, CLSCTX_INPROC_SERVER, kIidIXAudio2_27,
        reinterpret_cast<void**>(&xa2));
    REQUIRE(SUCCEEDED(hr) && xa2 != nullptr);

    hr = xa2->Initialize(0, kXAudio2AnyProcessor);
    REQUIRE(SUCCEEDED(hr));

    XAUDIO2_DEVICE_DETAILS_27 devDetails{};
    hr = xa2->GetDeviceDetails(0, &devDetails);
    REQUIRE(SUCCEEDED(hr));
    const UINT32 outCh = (devDetails.OutputFormat.Format.nChannels > 0)
        ? devDetails.OutputFormat.Format.nChannels
        : 2u;

    XAUDIO2_EFFECT_DESCRIPTOR_27 desc{};
    desc.pEffect = static_cast<IUnknown*>(xapo);
    desc.InitialState = TRUE;
    desc.OutputChannels = outCh;

    XAUDIO2_EFFECT_CHAIN_27 chain{};
    chain.EffectCount = 1;
    chain.pEffectDescriptors = &desc;

    IXAudio2MasteringVoice27* master = nullptr;
    hr = xa2->CreateMasteringVoice(&master, 0, 0, 0, 0, &chain);
    REQUIRE(SUCCEEDED(hr) && master != nullptr);

    // Wait up to 300ms for realtime audio thread to invoke Process()
    for (int i = 0; i < 30 && xapo->processCalls.load(std::memory_order_relaxed) == 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    REQUIRE(xapo->lockCalls.load() >= 1u);
    REQUIRE(xapo->processCalls.load() >= 1u);
    REQUIRE_EQ(xapo->lastChannels.load(), outCh);

    master->DestroyVoice();
    xa2->Release();
    xapo->Release();
}

TEST_CASE(XAudio27Abi_InspectLiveAudioVolumeMeter27) {
    ScopedComInit com;

    IUnknown* meter = nullptr;
    HRESULT hr = CoCreateInstance(
        kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&meter));
    REQUIRE(SUCCEEDED(hr) && meter != nullptr);

    EffectClassification cls = InspectEffectMetadata(meter);
    meter->Release();

    REQUIRE(cls.isMeter == true);
    REQUIRE(cls.isReverb == false);
    REQUIRE(cls.hasAudibleEffect == false);

    // Also inspect live XAudio2_7 AudioReverb CLSID
    IUnknown* reverb = nullptr;
    hr = CoCreateInstance(
        kClsidAudioReverb27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&reverb));
    REQUIRE(SUCCEEDED(hr) && reverb != nullptr);
    EffectClassification revCls = InspectEffectMetadata(reverb);
    reverb->Release();
    REQUIRE(revCls.isMeter == false);
    REQUIRE(revCls.isReverb == true);
    REQUIRE(revCls.hasAudibleEffect == true);
}

namespace {

WAVEFORMATEX MakeFloatFmt(uint16_t channels, uint32_t sampleRate) {
    WAVEFORMATEX w{};
    w.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    w.nChannels = channels;
    w.nSamplesPerSec = sampleRate;
    w.wBitsPerSample = 32;
    w.nBlockAlign = static_cast<WORD>(channels * 4);
    w.nAvgBytesPerSec = sampleRate * w.nBlockAlign;
    w.cbSize = 0;
    return w;
}

} // namespace

TEST_CASE(SpatialTapXapo_SilentBufferDoesNotDereferenceAndEmitsNoSlot) {
    QuantumStagingContext staging;
    auto pkt = std::make_unique<QuantumPacket>();
    pkt->ResetForQuantum(480, 2);
    staging.SetSpatialCaptureEnabled(true);
    staging.SetActivePacketForTest(pkt.get());

    VoiceSnapshot snap{};
    snap.voiceId = 42;
    snap.promoted = true;
    snap.channelCount = 1;
    snap.channelGain[0] = 1.0f;
    Seqlock<VoiceSnapshot> lock(snap);

    auto* tap = new SpatialTapXAPO(&staging, &lock);
    WAVEFORMATEX fmt = MakeFloatFmt(1, 48000);
    XAPO_LOCKFORPROCESS_PARAMETERS_27 lp{&fmt, 480};
    REQUIRE(SUCCEEDED(tap->LockForProcess(1, &lp, 1, &lp)));

    // Intentionally pass nullptr pBuffer with XAPO_BUFFER_SILENT_27
    XAPO_PROCESS_BUFFER_PARAMETERS_27 inParam{nullptr, XAPO_BUFFER_SILENT_27, 480};
    XAPO_PROCESS_BUFFER_PARAMETERS_27 outParam{nullptr, XAPO_BUFFER_VALID_27, 0};
    tap->Process(1, &inParam, 1, &outParam, TRUE);

    REQUIRE_EQ(pkt->voiceCount, 0u);
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_SILENT_27);
    REQUIRE_EQ(outParam.ValidFrameCount, 480u);

    tap->UnlockForProcess();
    tap->Release();
}

TEST_CASE(SpatialTapXapo_MonoGainRampClampAndBitIdenticalOriginalBuffer) {
    QuantumStagingContext staging;
    auto pkt = std::make_unique<QuantumPacket>();
    pkt->ResetForQuantum(480, 2);
    staging.SetSpatialCaptureEnabled(true);
    staging.SetActivePacketForTest(pkt.get());

    VoiceSnapshot snap{};
    snap.voiceId = 77;
    snap.promoted = true;
    snap.channelCount = 1;
    snap.channelPosRH[0] = {2.0f, 3.0f, -4.0f};
    snap.channelGain[0] = 2.5f; // > 1.0f allowed (applied in PCM, clamped to [0, 16])
    Seqlock<VoiceSnapshot> lock(snap);

    auto* tap = new SpatialTapXAPO(&staging, &lock);
    WAVEFORMATEX fmt = MakeFloatFmt(1, 48000);
    XAPO_LOCKFORPROCESS_PARAMETERS_27 lp{&fmt, 480};
    REQUIRE(SUCCEEDED(tap->LockForProcess(1, &lp, 1, &lp)));

    std::vector<float> buf(480, 0.2f);
    std::vector<float> originalCopy = buf;

    XAPO_PROCESS_BUFFER_PARAMETERS_27 inParam{buf.data(), XAPO_BUFFER_VALID_27, 480};
    XAPO_PROCESS_BUFFER_PARAMETERS_27 outParam{buf.data(), XAPO_BUFFER_SILENT_27, 0};
    tap->Process(1, &inParam, 1, &outParam, TRUE);

    // XAudio2 buffer MUST remain bit-identical for reverb sends!
    REQUIRE(std::memcmp(buf.data(), originalCopy.data(), buf.size() * sizeof(float)) == 0);
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_VALID_27);
    REQUIRE_EQ(pkt->voiceCount, 1u);
    REQUIRE_EQ(pkt->voices[0].voiceId, 77ull);
    REQUIRE_EQ(pkt->voices[0].frameCount, 480u);
    REQUIRE_NEAR(pkt->voices[0].posRH.y, 3.0f, 1e-5f);
    REQUIRE_NEAR(pkt->voices[0].samples[0], 0.5f, 1e-5f); // 0.2 * 2.5 = 0.5

    // Next pass with gain = 25.0f clamps to 16.0f, ramping smoothly from 2.5f -> 16.0f
    pkt->ResetForQuantum(480, 2);
    snap.channelGain[0] = 25.0f;
    lock.Store(snap);
    tap->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(pkt->voiceCount, 1u);
    REQUIRE(pkt->voices[0].samples[0] >= 0.5f && pkt->voices[0].samples[0] < 0.7f);
    REQUIRE_NEAR(pkt->voices[0].samples[479], 0.2f * 16.0f, 0.05f);

    // NaN / Inf gain clamps cleanly to 0.0f
    pkt->ResetForQuantum(480, 2);
    snap.channelGain[0] = std::numeric_limits<float>::quiet_NaN();
    lock.Store(snap);
    tap->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(pkt->voiceCount, 1u);
    REQUIRE(std::isfinite(pkt->voices[0].samples[479]));
    REQUIRE_NEAR(pkt->voices[0].samples[479], 0.0f, 0.05f);

    tap->UnlockForProcess();
    tap->Release();
}

TEST_CASE(SpatialTapXapo_StereoModesDownmixSplitBedAndSlotCap) {
    QuantumStagingContext staging;
    auto pkt = std::make_unique<QuantumPacket>();
    staging.SetSpatialCaptureEnabled(true);
    staging.SetActivePacketForTest(pkt.get());

    VoiceSnapshot snap{};
    snap.voiceId = 10;
    snap.promoted = true;
    snap.channelCount = 2;
    snap.channelPosRH[0] = {-1.0f, 0.0f, -3.0f};
    snap.channelPosRH[1] = {1.0f, 0.0f, -3.0f};
    snap.channelGain[0] = 1.0f;
    snap.channelGain[1] = 1.0f;
    snap.stereoMode = StereoEmitterMode::Downmix;
    Seqlock<VoiceSnapshot> lock(snap);

    auto* tap = new SpatialTapXAPO(&staging, &lock);
    WAVEFORMATEX fmt = MakeFloatFmt(2, 48000);
    XAPO_LOCKFORPROCESS_PARAMETERS_27 lp{&fmt, 480};
    REQUIRE(SUCCEEDED(tap->LockForProcess(1, &lp, 1, &lp)));

    // Interleaved stereo: L = 0.8, R = 0.2
    std::vector<float> buf(480 * 2);
    for (uint32_t i = 0; i < 480; ++i) {
        buf[i * 2] = 0.8f;
        buf[i * 2 + 1] = 0.2f;
    }
    XAPO_PROCESS_BUFFER_PARAMETERS_27 inParam{buf.data(), XAPO_BUFFER_VALID_27, 480};
    XAPO_PROCESS_BUFFER_PARAMETERS_27 outParam{buf.data(), XAPO_BUFFER_VALID_27, 480};

    // 1. Downmix -> 1 slot with (L + R) * 0.5 = 0.5
    pkt->ResetForQuantum(480, 2);
    tap->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(pkt->voiceCount, 1u);
    REQUIRE_EQ(pkt->voices[0].voiceId, 10ull);
    REQUIRE_NEAR(pkt->voices[0].samples[10], 0.5f, 1e-5f);

    // 2. Split -> 2 slots tagged (voiceId << 1) | 0 and (voiceId << 1) | 1 at channelPosRH[0]/[1]
    pkt->ResetForQuantum(480, 2);
    snap.stereoMode = StereoEmitterMode::Split;
    lock.Store(snap);
    tap->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(pkt->voiceCount, 2u);
    REQUIRE_EQ(pkt->voices[0].voiceId, (10ull << 1) | 0ull);
    REQUIRE_EQ(pkt->voices[1].voiceId, (10ull << 1) | 1ull);
    REQUIRE_NEAR(pkt->voices[0].posRH.x, -1.0f, 1e-5f);
    REQUIRE_NEAR(pkt->voices[1].posRH.x, 1.0f, 1e-5f);
    REQUIRE_NEAR(pkt->voices[0].samples[10], 0.8f, 1e-5f);
    REQUIRE_NEAR(pkt->voices[1].samples[10], 0.2f, 1e-5f);

    // 3. Bed mode -> 0 slots
    pkt->ResetForQuantum(480, 2);
    snap.stereoMode = StereoEmitterMode::Bed;
    lock.Store(snap);
    tap->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(pkt->voiceCount, 0u);

    // 4. Slot cap guard: packet already at kMaxDynamicSlots must not overflow
    pkt->ResetForQuantum(480, 2);
    pkt->voiceCount = kMaxDynamicSlots;
    snap.stereoMode = StereoEmitterMode::Downmix;
    lock.Store(snap);
    tap->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(pkt->voiceCount, kMaxDynamicSlots);

    tap->UnlockForProcess();
    tap->Release();
}

TEST_CASE(MasteringBedXapo_UnifiedMuteBypassAndSilentInput) {
    QuantumStagingContext staging;
    auto pkt = std::make_unique<QuantumPacket>();
    staging.SetSpatialCaptureEnabled(true);
    staging.SetActivePacketForTest(pkt.get());

    auto* bedXapo = new MasteringBedXAPO(&staging);
    WAVEFORMATEX fmt = MakeFloatFmt(2, 48000);
    XAPO_LOCKFORPROCESS_PARAMETERS_27 lp{&fmt, 480};
    REQUIRE(SUCCEEDED(bedXapo->LockForProcess(1, &lp, 1, &lp)));
    REQUIRE_EQ(bedXapo->ObservedChannels(), 2u);
    REQUIRE_EQ(bedXapo->ObservedSampleRate(), 48000u);

    std::vector<float> buf(480 * 2);
    for (uint32_t i = 0; i < 480; ++i) {
        buf[i * 2] = 0.3f;
        buf[i * 2 + 1] = -0.6f;
    }

    // 1. Unified mode active: captures bed, zeroes pBuffer, sets XAPO_BUFFER_SILENT_27
    staging.SetUnifiedMuteActive(true);
    pkt->ResetForQuantum(480, 2);
    XAPO_PROCESS_BUFFER_PARAMETERS_27 inParam{buf.data(), XAPO_BUFFER_VALID_27, 480};
    XAPO_PROCESS_BUFFER_PARAMETERS_27 outParam{buf.data(), XAPO_BUFFER_VALID_27, 0};
    bedXapo->Process(1, &inParam, 1, &outParam, TRUE);

    REQUIRE_EQ(pkt->bedChannels, 2u);
    REQUIRE_EQ(pkt->frameCount, 480u);
    REQUIRE_NEAR(pkt->bed[0][0], 0.3f, 1e-5f);
    REQUIRE_NEAR(pkt->bed[1][0], -0.6f, 1e-5f);
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_SILENT_27);
    REQUIRE_NEAR(buf[0], 0.0f, 1e-6f);
    REQUIRE_NEAR(buf[1], 0.0f, 1e-6f);

    // 2. Bypass / Split mode: leaves pBuffer and BufferFlags untouched
    staging.SetUnifiedMuteActive(false);
    for (uint32_t i = 0; i < 480; ++i) {
        buf[i * 2] = 0.7f;
        buf[i * 2 + 1] = -0.4f;
    }
    inParam = {buf.data(), XAPO_BUFFER_VALID_27, 480};
    outParam = {buf.data(), XAPO_BUFFER_SILENT_27, 0};
    bedXapo->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_VALID_27);
    REQUIRE_NEAR(buf[0], 0.7f, 1e-5f);
    REQUIRE_NEAR(buf[1], -0.4f, 1e-5f);

    // 3. Silent input in Unified mode: does not read nullptr pBuffer, zeroes captured bed
    staging.SetUnifiedMuteActive(true);
    pkt->ResetForQuantum(480, 2);
    pkt->bed[0][0] = 99.0f;
    inParam = {nullptr, XAPO_BUFFER_SILENT_27, 480};
    outParam = {nullptr, XAPO_BUFFER_VALID_27, 0};
    bedXapo->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_SILENT_27);
    REQUIRE_NEAR(pkt->bed[0][0], 0.0f, 1e-6f);

    // 4. Out-of-place Bypass mode: MUST copy inBuf -> outBuf if XAudio2 provides distinct pointers
    staging.SetUnifiedMuteActive(false);
    std::vector<float> inBuf(480 * 2, 0.42f);
    std::vector<float> outBuf(480 * 2, 0.0f);
    inParam = {inBuf.data(), XAPO_BUFFER_VALID_27, 480};
    outParam = {outBuf.data(), XAPO_BUFFER_SILENT_27, 0};
    bedXapo->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_VALID_27);
    REQUIRE_NEAR(outBuf[0], 0.42f, 1e-6f);
    REQUIRE_NEAR(outBuf[959], 0.42f, 1e-6f);

    bedXapo->UnlockForProcess();
    bedXapo->Release();

    // 5. Out-of-place SpatialTapXAPO passthrough: MUST copy inBuf -> outBuf when distinct
    VoiceSnapshot unpromoted{};
    unpromoted.voiceId = 5;
    unpromoted.promoted = false;
    Seqlock<VoiceSnapshot> lock5(unpromoted);
    auto* tap = new SpatialTapXAPO(&staging, &lock5);
    WAVEFORMATEX monoFmt = MakeFloatFmt(1, 48000);
    XAPO_LOCKFORPROCESS_PARAMETERS_27 monoLp{&monoFmt, 480};
    REQUIRE(SUCCEEDED(tap->LockForProcess(1, &monoLp, 1, &monoLp)));

    std::vector<float> monoIn(480, 0.33f);
    std::vector<float> monoOut(480, 0.0f);
    inParam = {monoIn.data(), XAPO_BUFFER_VALID_27, 480};
    outParam = {monoOut.data(), XAPO_BUFFER_SILENT_27, 0};
    tap->Process(1, &inParam, 1, &outParam, TRUE);
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_VALID_27);
    REQUIRE_NEAR(monoOut[0], 0.33f, 1e-6f);
    REQUIRE_NEAR(monoOut[479], 0.33f, 1e-6f);

    tap->UnlockForProcess();
    tap->Release();
}

namespace {

#pragma pack(push, 1)
struct VolumeMeterLevels27 {
    float* pPeakLevels;
    float* pRMSLevels;
    UINT32 ChannelCount;
};
#pragma pack(pop)

WrappedIXAudio2* CreateLiveWrappedXAudio2() {
    IXAudio2_27* real = nullptr;
    HRESULT hr = CoCreateInstance(
        kClsidXAudio2_27, nullptr, CLSCTX_INPROC_SERVER, kIidIXAudio2_27,
        reinterpret_cast<void**>(&real));
    REQUIRE(SUCCEEDED(hr) && real != nullptr);
    auto* wrapped = new WrappedIXAudio2(real);
    hr = wrapped->Initialize(0, kXAudio2AnyProcessor);
    REQUIRE(SUCCEEDED(hr));
    return wrapped;
}

} // namespace

TEST_CASE(WrappedXAudio2_MasteringZeroChannelsAndSetEffectChainPreservesMonitors) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();

    // 1. CreateMasteringVoice with InputChannels=0, InputSampleRate=0, pEffectChain=nullptr
    IXAudio2MasteringVoice27* master = nullptr;
    HRESULT hr = xa2->CreateMasteringVoice(&master, 0, 0, 0, 0, nullptr);
    REQUIRE(SUCCEEDED(hr) && master != nullptr);

    XAUDIO2_VOICE_DETAILS_27 md{};
    master->GetVoiceDetails(&md);
    REQUIRE(md.InputChannels >= 2u);
    REQUIRE(md.InputSampleRate >= 44100u);

    // 2. Attach CLSID_AudioVolumeMeter_27 at index 0 via SetEffectChain on MasteringVoice
    IUnknown* masterMeter = nullptr;
    REQUIRE(SUCCEEDED(CoCreateInstance(
        kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&masterMeter))));
    XAUDIO2_EFFECT_DESCRIPTOR_27 mDesc{masterMeter, TRUE, md.InputChannels};
    XAUDIO2_EFFECT_CHAIN_27 mChain{1, &mDesc};
    REQUIRE(SUCCEEDED(master->SetEffectChain(&mChain)));

    // Index 0 must still be the game's AudioVolumeMeter
    float peaks[8] = {};
    float rms[8] = {};
    VolumeMeterLevels27 levels{peaks, rms, md.InputChannels};
    REQUIRE(SUCCEEDED(master->GetEffectParameters(0, &levels, sizeof(levels))));

    // SetEffectChain(nullptr) must keep MasteringBedXAPO attached (still succeeds)
    REQUIRE(SUCCEEDED(master->SetEffectChain(nullptr)));
    masterMeter->Release();

    // 3. Repeat SetEffectChain with VolumeMeter and nullptr on WrappedSourceVoice
    WAVEFORMATEX srcFmt = MakeFloatFmt(1, 48000);
    IXAudio2SourceVoice27* src = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, nullptr, nullptr)));
    REQUIRE(src != nullptr);

    IUnknown* srcMeter = nullptr;
    REQUIRE(SUCCEEDED(CoCreateInstance(
        kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&srcMeter))));
    XAUDIO2_EFFECT_DESCRIPTOR_27 sDesc{srcMeter, TRUE, 1};
    XAUDIO2_EFFECT_CHAIN_27 sChain{1, &sDesc};
    REQUIRE(SUCCEEDED(src->SetEffectChain(&sChain)));

    float sPeak = 0.0f;
    float sRms = 0.0f;
    VolumeMeterLevels27 sLevels{&sPeak, &sRms, 1};
    REQUIRE(SUCCEEDED(src->GetEffectParameters(0, &sLevels, sizeof(sLevels))));
    REQUIRE(SUCCEEDED(src->SetEffectChain(nullptr)));
    srcMeter->Release();

    src->DestroyVoice();
    master->DestroyVoice();
    xa2->Release();
}

TEST_CASE(WrappedXAudio2_SubmixUnwrappingMatrixCacheControlPlaneAndDeferredCommit) {
    ScopedComInit com;
    ClearThreadCalcRing();

    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();
    xa2->SetSpatialActive(true);
    xa2->SetDynamicBudget(128);

    IXAudio2MasteringVoice27* master = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master, 0, 0, 0, 0, nullptr)));

    XAUDIO2_VOICE_DETAILS_27 md{};
    master->GetVoiceDetails(&md);
    const uint32_t dstCh = md.InputChannels;

    // Create submix sending to wrapped MasteringVoice
    XAUDIO2_SEND_DESCRIPTOR_27 subSend{0, master};
    XAUDIO2_VOICE_SENDS_27 subSendList{1, &subSend};
    IXAudio2SubmixVoice27* submix = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSubmixVoice(&submix, dstCh, md.InputSampleRate, 0, 0, &subSendList, nullptr)));
    REQUIRE(submix != nullptr);

    // Create mono source sending to wrapped SubmixVoice with XAUDIO2_SEND_USEFILTER
    WAVEFORMATEX srcFmt = MakeFloatFmt(1, 48000);
    XAUDIO2_SEND_DESCRIPTOR_27 srcSend{kXAudio2SendUseFilter, submix};
    XAUDIO2_VOICE_SENDS_27 srcSendList{1, &srcSend};
    IXAudio2SourceVoice27* src = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, &srcSendList, nullptr)));
    REQUIRE(src != nullptr);

    // Correlate a 3D dry matrix via SetOutputMatrix(nullptr, ...) (NULL single-send resolution!)
    std::vector<float> mat(dstCh, 0.0f);
    mat[0] = 0.25f;
    mat[1] = 0.75f;
    Vec3 pos[2] = {{3.0f, 1.0f, -2.0f}, {3.0f, 1.0f, -2.0f}};
    RecordX3DAudioCalc(mat.data(), 1, dstCh, -1, pos, false);

    REQUIRE(SUCCEEDED(src->SetOutputMatrix(nullptr, 1, dstCh, mat.data(), 0)));

    // Voice is promoted: GetOutputMatrix MUST return the cached vanilla matrix [0.25, 0.75, ...],
    // while the underlying real voice's non-LFE dry rows were zeroed!
    std::vector<float> readBack(dstCh, -1.0f);
    src->GetOutputMatrix(nullptr, 1, dstCh, readBack.data());
    REQUIRE_NEAR(readBack[0], 0.25f, 1e-5f);
    REQUIRE_NEAR(readBack[1], 0.75f, 1e-5f);

    auto* wrappedSrc = static_cast<WrappedSourceVoice*>(src);
    std::vector<float> realMat(dstCh, -1.0f);
    wrappedSrc->RealVoice()->GetOutputMatrix(nullptr, 1, dstCh, realMat.data());
    REQUIRE_NEAR(realMat[0], 0.0f, 1e-5f);
    REQUIRE_NEAR(realMat[1], 0.0f, 1e-5f);

    // Control-plane SetSpatialActive(false) restores real XAudio2 matrix!
    xa2->SetSpatialActive(false);
    wrappedSrc->RealVoice()->GetOutputMatrix(nullptr, 1, dstCh, realMat.data());
    REQUIRE_NEAR(realMat[0], 0.25f, 1e-5f);
    REQUIRE_NEAR(realMat[1], 0.75f, 1e-5f);

    // Re-enabling SetSpatialActive(true) re-zeroes real XAudio2 matrix!
    xa2->SetSpatialActive(true);
    wrappedSrc->RealVoice()->GetOutputMatrix(nullptr, 1, dstCh, realMat.data());
    REQUIRE_NEAR(realMat[0], 0.0f, 1e-5f);
    REQUIRE_NEAR(realMat[1], 0.0f, 1e-5f);

    // SetOutputFilterParameters + GetOutputFilterParameters + deferred OperationSet CommitChanges(0)
    REQUIRE(SUCCEEDED(src->Start(0, 0)));
    XAUDIO2_FILTER_PARAMETERS_27 flt{LowPassFilter27, 0.35f, 1.0f};
    REQUIRE(SUCCEEDED(src->SetOutputFilterParameters(nullptr, &flt, /*opSet=*/7)));
    REQUIRE(SUCCEEDED(src->SetVolume(0.5f, /*opSet=*/7)));
    REQUIRE(!wrappedSrc->SnapshotLock()->Load().outputFilter.enabled);

    REQUIRE(SUCCEEDED(xa2->CommitChanges(kXAudio2CommitAll27)));
    VoiceSnapshot snap = wrappedSrc->SnapshotLock()->Load();
    REQUIRE(snap.outputFilter.enabled);
    REQUIRE_NEAR(snap.outputFilter.frequency, 0.35f, 1e-5f);
    REQUIRE_NEAR(snap.channelGain[0], 0.5f, 1e-5f);

    // XAudio2_7 applies CommitChanges batches on its realtime audio pass (~10 ms)
    XAUDIO2_FILTER_PARAMETERS_27 fltRead{};
    for (int i = 0; i < 15; ++i) {
        src->GetOutputFilterParameters(nullptr, &fltRead);
        if (std::fabs(fltRead.Frequency - 0.35f) < 1e-4f) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE_NEAR(fltRead.Frequency, 0.35f, 1e-5f);

    // SetOutputVoices(nullptr) retargets MasteringVoice cleanly
    REQUIRE(SUCCEEDED(src->SetOutputVoices(nullptr)));

    src->DestroyVoice();
    submix->DestroyVoice();
    master->DestroyVoice();
    xa2->Release();
}

TEST_CASE(WrappedXAudio2_AddictolMasteringSwapTeardownAndRecreate) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();
    xa2->SetSpatialActive(true);
    xa2->SetDynamicBudget(128);

    struct TestSink final : public ISpatialLifecycleSink {
        std::atomic<uint32_t> created{0};
        std::atomic<uint32_t> destroyed{0};
        std::atomic<uint32_t> released{0};
        void OnMasteringVoiceCreated(uint32_t, uint32_t, uint32_t) noexcept override { created.fetch_add(1); }
        void OnMasteringVoiceDestroyed() noexcept override { destroyed.fetch_add(1); }
        void OnEngineReleased() noexcept override { released.fetch_add(1); }
    } sink;
    xa2->SetLifecycleSink(&sink);

    IXAudio2MasteringVoice27* master1 = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master1, 0, 0, 0, 0, nullptr)));
    REQUIRE_EQ(sink.created.load(), 1u);

    // Surviving SourceVoice across Addictol MasteringVoice Swap
    WAVEFORMATEX srcFmt = MakeFloatFmt(1, 48000);
    IXAudio2SourceVoice27* src = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, nullptr, nullptr)));
    REQUIRE(SUCCEEDED(src->Start(0, 0)));

    // Simulate Addictol Drain -> Destroy MasteringVoice -> Recreate MasteringVoice -> MoveMonitors
    // (Detach surviving voice sends before destroying master, as Addictol's Swap does)
    XAUDIO2_VOICE_SENDS_27 emptySends{0, nullptr};
    REQUIRE(SUCCEEDED(src->SetOutputVoices(&emptySends)));
    master1->DestroyVoice();
    REQUIRE_EQ(sink.destroyed.load(), 1u);

    IXAudio2MasteringVoice27* master2 = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master2, 0, 0, 0, 0, nullptr)));
    REQUIRE_EQ(sink.created.load(), 2u);

    // Reconnect source and re-attach VolumeMeter via SetEffectChain (Addictol MoveMonitors)
    REQUIRE(SUCCEEDED(src->SetOutputVoices(nullptr)));
    IUnknown* meter = nullptr;
    REQUIRE(SUCCEEDED(CoCreateInstance(
        kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&meter))));
    XAUDIO2_VOICE_DETAILS_27 md2{};
    master2->GetVoiceDetails(&md2);
    XAUDIO2_EFFECT_DESCRIPTOR_27 mDesc{meter, TRUE, md2.InputChannels};
    XAUDIO2_EFFECT_CHAIN_27 mChain{1, &mDesc};
    REQUIRE(SUCCEEDED(master2->SetEffectChain(&mChain)));
    meter->Release();

    // Wait briefly to confirm recreated MasteringBedXAPO runs cleanly
    auto* wrappedM2 = static_cast<WrappedMasteringVoice*>(master2);
    for (int i = 0; i < 20 && wrappedM2->BedXapo()->ObservedChannels() == 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(wrappedM2->BedXapo()->ObservedChannels() >= 2u);

    src->DestroyVoice();
    master2->DestroyVoice();
    xa2->Release();
    REQUIRE_EQ(sink.released.load(), 1u);
}

namespace {

using FnCoCreateInstance = HRESULT(WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
FnCoCreateInstance g_testOrigCoCreate = nullptr;
std::atomic<uint32_t> g_testHookCalls{0};

HRESULT WINAPI TestHookedCoCreateInstance(
    REFCLSID rclsid, LPUNKNOWN pUnkOuter, DWORD dwClsContext, REFIID riid, LPVOID* ppv) {
    g_testHookCalls.fetch_add(1u, std::memory_order_relaxed);
    return g_testOrigCoCreate(rclsid, pUnkOuter, dwClsContext, riid, ppv);
}

} // namespace

TEST_CASE(IatHook_PatchesAndRestoresCoCreateInstanceInHostModule) {
    g_testOrigCoCreate = nullptr;
    g_testHookCalls.store(0u);

    HMODULE self = GetModuleHandleW(nullptr);
    void* orig = nullptr;
    bool patched = PatchModuleIat(
        self, "ole32.dll", "CoCreateInstance",
        reinterpret_cast<void*>(&TestHookedCoCreateInstance), &orig);
    if (!patched) {
        patched = PatchModuleIat(
            self, "api-ms-win-core-com-l1-1-0.dll", "CoCreateInstance",
            reinterpret_cast<void*>(&TestHookedCoCreateInstance), &orig);
    }
    REQUIRE(patched);
    REQUIRE(orig != nullptr);
    g_testOrigCoCreate = reinterpret_cast<FnCoCreateInstance>(orig);

    ScopedComInit com;
    IUnknown* meter = nullptr;
    HRESULT hr = CoCreateInstance(
        kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&meter));
    REQUIRE(SUCCEEDED(hr) && meter != nullptr);
    meter->Release();
    REQUIRE(g_testHookCalls.load() >= 1u);

    // Restore original IAT slot so subsequent tests see unmodified CoCreateInstance
    void* prev = nullptr;
    bool restored = PatchModuleIat(self, "ole32.dll", "CoCreateInstance", orig, &prev);
    if (!restored) {
        restored = PatchModuleIat(self, "api-ms-win-core-com-l1-1-0.dll", "CoCreateInstance", orig, &prev);
    }
    REQUIRE(restored);
}

TEST_CASE(DeviceMonitor_SignalsRebuildOnDefaultRenderChangeOnly) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    REQUIRE(ev != nullptr);

    auto* mon = new DeviceMonitor(ev);
    void* pMon = nullptr;
    REQUIRE(SUCCEEDED(mon->QueryInterface(__uuidof(IMMNotificationClient), &pMon)) && pMon != nullptr);
    static_cast<IUnknown*>(pMon)->Release();

    // Capture device change should NOT signal render rebuild
    mon->OnDefaultDeviceChanged(eCapture, eConsole, L"mic");
    REQUIRE_EQ(WaitForSingleObject(ev, 0), static_cast<DWORD>(WAIT_TIMEOUT));

    // Render console change MUST signal rebuild
    mon->OnDefaultDeviceChanged(eRender, eConsole, L"headphones");
    REQUIRE_EQ(WaitForSingleObject(ev, 0), static_cast<DWORD>(WAIT_OBJECT_0));

    mon->Release();
    CloseHandle(ev);
}

TEST_CASE(SpatialEngine_LiveEndToEndRenderStreamAndAddictolSwap) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();

    BridgeConfig cfg{};
    cfg.mode = BridgeMode::Unified;
    cfg.stereoBedMode = StereoBedMode::Stereo;
    cfg.maxDynamicObjects = 128;

    SpatialEngine engine(xa2, cfg);
    xa2->SetLifecycleSink(&engine);
    engine.Start();

    IXAudio2MasteringVoice27* master = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master, 0, 0, 0, 0, nullptr)));

    // Wait up to 800 ms for SpatialEngine to probe DTS Headphone:X and run render passes
    SpatialEngineStats stats{};
    for (int i = 0; i < 80; ++i) {
        stats = engine.GetStats();
        if (stats.streamActive && stats.renderPasses >= 3u) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // On this verified DTS Headphone:X test machine, Spatial Audio activates with 128 dyn + 2.0 bed
    REQUIRE(stats.streamActive);
    REQUIRE(stats.maxDynamicObjects > 0u);
    REQUIRE_EQ(stats.staticBedChannels, 2u);
    REQUIRE(stats.renderPasses >= 3u);
    REQUIRE(stats.staticBufOk >= 6u);
    REQUIRE_EQ(stats.staticBufFail, 0ull);
    REQUIRE(xa2->IsSpatialActive());

    // Destroy & recreate MasteringVoice (Addictol Swap) -> engine pauses and cleanly restarts stream
    master->DestroyVoice();
    REQUIRE(!xa2->IsSpatialActive());

    IXAudio2MasteringVoice27* master2 = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master2, 0, 0, 0, 0, nullptr)));

    const uint64_t passesBefore = engine.GetStats().renderPasses;
    for (int i = 0; i < 80; ++i) {
        stats = engine.GetStats();
        if (stats.streamActive && stats.renderPasses >= passesBefore + 3u) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(stats.streamActive);
    REQUIRE(stats.renderPasses >= passesBefore + 3u);

    master2->DestroyVoice();
    xa2->SetLifecycleSink(nullptr);
    engine.Stop();
    xa2->Release();
}

TEST_CASE(WrappedXAudio2_UnpromotedStereoSourceReaches8ChMasteringBed) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();

    BridgeConfig cfg{};
    cfg.mode = BridgeMode::Unified;
    cfg.stereoBedMode = StereoBedMode::Stereo;
    cfg.maxDynamicObjects = 128;

    SpatialEngine engine(xa2, cfg);
    xa2->SetLifecycleSink(&engine);
    engine.Start();

    // Mirror Fallout 4's exact MasteringVoice + AudioReverb Submix + 2-send stereo SourceVoice graph
    IXAudio2MasteringVoice27* master = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master, 8, 48000, 0, 0, nullptr)));

    IUnknown* reverb = nullptr;
    REQUIRE(SUCCEEDED(CoCreateInstance(
        kClsidAudioReverb27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&reverb))));
    IXAPO27* revXapo = nullptr;
    if (SUCCEEDED(reverb->QueryInterface(kIidIXAPO_27, reinterpret_cast<void**>(&revXapo))) && revXapo != nullptr) {
        revXapo->Initialize(nullptr, 0);
        revXapo->Release();
    }
    XAUDIO2_EFFECT_DESCRIPTOR_27 revDesc{reverb, TRUE, 2u};
    XAUDIO2_EFFECT_CHAIN_27 revChain{1u, &revDesc};

    IXAudio2SubmixVoice27* submix = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSubmixVoice(&submix, 2, 48000, 0, 0xFFFFFFFFu, nullptr, &revChain)));
    reverb->Release();

    // Wait for SpatialEngine to activate
    for (int i = 0; i < 60 && !engine.GetStats().streamActive; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(engine.GetStats().streamActive);

    XAUDIO2_SEND_DESCRIPTOR_27 sendDescs[2] = {
        {kXAudio2SendUseFilter, master},
        {kXAudio2SendUseFilter, submix},
    };
    XAUDIO2_VOICE_SENDS_27 sendList{2u, sendDescs};

    WAVEFORMATEX srcFmt = MakeFloatFmt(2, 48000);
    IXAudio2SourceVoice27* src = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, &sendList, nullptr)));

    float subMat[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    REQUIRE(SUCCEEDED(src->SetOutputMatrix(submix, 2, 2, subMat, 0)));
    // Row-major by destination channel (dstCh=8 rows x srcCh=2 cols): FL=L, FR=R, BL=L, BR=R
    float dryMat[16] = {
        1.0f, 0.0f,
        0.0f, 1.0f,
        0.0f, 0.0f,
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        0.0f, 0.0f,
        0.0f, 0.0f,
    };
    REQUIRE(SUCCEEDED(src->SetOutputMatrix(master, 2, 8, dryMat, 0)));
    REQUIRE(SUCCEEDED(src->SetVolume(0.9279f, 0)));
    // Fallout 4 calls SetEffectChain(nullptr) on every SourceVoice AFTER SetOutputMatrix!
    REQUIRE(SUCCEEDED(src->SetEffectChain(nullptr)));
    // Also exercise 0 -> 1 -> 0 -> 0 game effect transitions (AudioVolumeMeter added, cleared, cleared again)
    IUnknown* meter = nullptr;
    REQUIRE(SUCCEEDED(CoCreateInstance(
        kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&meter))));
    XAUDIO2_EFFECT_DESCRIPTOR_27 mDesc{meter, TRUE, 2u};
    XAUDIO2_EFFECT_CHAIN_27 mChain{1u, &mDesc};
    REQUIRE(SUCCEEDED(src->SetEffectChain(&mChain)));
    meter->Release();
    REQUIRE(SUCCEEDED(src->SetEffectChain(nullptr)));
    REQUIRE(SUCCEEDED(src->SetEffectChain(nullptr)));
    REQUIRE(SUCCEEDED(src->SetVolume(0.5578f, 0)));

    // Submit 200 ms of 440 Hz stereo sine wave at 0.5 amplitude
    constexpr uint32_t kFrames = 9600;
    std::vector<float> pcm(kFrames * 2);
    for (uint32_t i = 0; i < kFrames; ++i) {
        const float s = 0.5f * std::sinf(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        pcm[i * 2] = s;
        pcm[i * 2 + 1] = s;
    }
    XAUDIO2_BUFFER_27 buf{};
    buf.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(float));
    buf.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
    REQUIRE(SUCCEEDED(src->SubmitSourceBuffer(&buf)));
    REQUIRE(SUCCEEDED(src->Start(0, 0)));

    SpatialEngineStats endStats{};
    for (int i = 0; i < 40; ++i) {
        endStats = engine.GetStats();
        if (endStats.maxBedPeakMilli >= 75u && endStats.staticBufOk >= 16u) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    src->DestroyVoice();
    submix->DestroyVoice();
    master->DestroyVoice();
    xa2->SetLifecycleSink(nullptr);
    engine.Stop();
    xa2->Release();

    // Unscaled peak is 0.5 * 0.5578 = 0.2789 (279 milli), which is below the 8-ch
    // limiter ceiling (0.55 / 550 milli) -> must pass at full 1.0x unity loudness (~279 milli)!
    REQUIRE_EQ(endStats.staticBedChannels, 8u);
    REQUIRE(endStats.maxBedPeakMilli >= 220u);
    REQUIRE(endStats.maxBedPeakMilli <= 320u);
    REQUIRE(endStats.staticBufOk >= 16u);
    REQUIRE_EQ(endStats.staticBufFail, 0ull);
}

TEST_CASE(SpatialEngine_8ChBedLimiterCapsLoudTransientAtCeiling) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();

    BridgeConfig cfg{};
    cfg.mode = BridgeMode::Unified;
    cfg.stereoBedMode = StereoBedMode::Stereo;
    cfg.maxDynamicObjects = 128;

    SpatialEngine engine(xa2, cfg);
    xa2->SetLifecycleSink(&engine);
    engine.Start();

    IXAudio2MasteringVoice27* master = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master, 8, 48000, 0, 0, nullptr)));

    for (int i = 0; i < 60 && !engine.GetStats().streamActive; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(engine.GetStats().streamActive);

    WAVEFORMATEX srcFmt = MakeFloatFmt(2, 48000);
    IXAudio2SourceVoice27* src = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, nullptr, nullptr)));

    float dryMat[16] = {
        1.0f, 0.0f,  0.0f, 1.0f,
        0.0f, 0.0f,  0.0f, 0.0f,
        0.5f, 0.0f,  0.0f, 0.5f,
        0.5f, 0.0f,  0.0f, 0.5f,
    };
    REQUIRE(SUCCEEDED(src->SetOutputMatrix(master, 2, 8, dryMat, 0)));

    // Submit 200 ms of 1.40 peak loud burst (matching live FO4 gunshot peak)
    constexpr uint32_t kFrames = 9600;
    std::vector<float> pcm(kFrames * 2);
    for (uint32_t i = 0; i < kFrames; ++i) {
        const float s = 1.40f * std::sinf(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        pcm[i * 2] = s;
        pcm[i * 2 + 1] = s;
    }
    XAUDIO2_BUFFER_27 buf{};
    buf.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(float));
    buf.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
    REQUIRE(SUCCEEDED(src->SubmitSourceBuffer(&buf)));
    REQUIRE(SUCCEEDED(src->Start(0, 0)));

    SpatialEngineStats endStats{};
    for (int i = 0; i < 40; ++i) {
        endStats = engine.GetStats();
        if (endStats.maxBedPeakMilli >= 450u && endStats.staticBufOk >= 16u) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    src->DestroyVoice();
    master->DestroyVoice();
    xa2->SetLifecycleSink(nullptr);
    engine.Stop();
    xa2->Release();

    // 1.40 transient must be cleanly capped at 8-ch ceiling (~550 milli), never passing 1400 milli
    REQUIRE_EQ(endStats.staticBedChannels, 8u);
    REQUIRE(endStats.maxBedPeakMilli >= 480u);
    REQUIRE(endStats.maxBedPeakMilli <= 580u);
}

TEST_CASE(SpatialEngine_2ChStereoBedStaysUnityGain) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();

    BridgeConfig cfg{};
    cfg.mode = BridgeMode::Unified;
    cfg.stereoBedMode = StereoBedMode::Stereo;
    cfg.maxDynamicObjects = 128;

    SpatialEngine engine(xa2, cfg);
    xa2->SetLifecycleSink(&engine);
    engine.Start();

    IXAudio2MasteringVoice27* master = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master, 2, 48000, 0, 0, nullptr)));

    for (int i = 0; i < 60 && !engine.GetStats().streamActive; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(engine.GetStats().streamActive);

    WAVEFORMATEX srcFmt = MakeFloatFmt(2, 48000);
    IXAudio2SourceVoice27* src = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, nullptr, nullptr)));

    constexpr uint32_t kFrames = 9600;
    std::vector<float> pcm(kFrames * 2);
    for (uint32_t i = 0; i < kFrames; ++i) {
        const float s = 0.5f * std::sinf(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        pcm[i * 2] = s;
        pcm[i * 2 + 1] = s;
    }
    XAUDIO2_BUFFER_27 buf{};
    buf.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(float));
    buf.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
    REQUIRE(SUCCEEDED(src->SubmitSourceBuffer(&buf)));
    REQUIRE(SUCCEEDED(src->Start(0, 0)));

    SpatialEngineStats endStats{};
    for (int i = 0; i < 40; ++i) {
        endStats = engine.GetStats();
        if (endStats.maxBedPeakMilli >= 400u && endStats.staticBufOk >= 8u) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    src->DestroyVoice();
    master->DestroyVoice();
    xa2->SetLifecycleSink(nullptr);
    engine.Stop();
    xa2->Release();

    // 2-ch stereo bed must NOT be attenuated (unity scale 1.0 -> ~500 milli peak)
    REQUIRE_EQ(endStats.staticBedChannels, 2u);
    REQUIRE(endStats.maxBedPeakMilli >= 450u);
    REQUIRE(endStats.maxBedPeakMilli <= 550u);
}

TEST_CASE(MasteringBedXapo_ChunksHighSampleRateQuantaAbove1024Frames) {
    QuantumStagingContext staging;
    auto pkt = std::make_unique<QuantumPacket>();
    pkt->ResetForQuantum(480, 2);
    staging.SetSpatialCaptureEnabled(true);
    staging.SetUnifiedMuteActive(true);
    staging.SetActivePacketForTest(pkt.get());

    auto* bed = new MasteringBedXAPO(&staging);
    // 192 kHz stereo DAC -> 10 ms XAudio2 quantum is 1920 input frames (> kMaxQuantumFrames=1024)
    WAVEFORMATEX fmt = MakeFloatFmt(2, 192000);
    XAPO_LOCKFORPROCESS_PARAMETERS_27 lp{&fmt, 1920};
    REQUIRE(SUCCEEDED(bed->LockForProcess(1, &lp, 1, &lp)));

    std::vector<float> buf(1920 * 2, 0.5f);
    XAPO_PROCESS_BUFFER_PARAMETERS_27 inParam{buf.data(), XAPO_BUFFER_VALID_27, 1920};
    XAPO_PROCESS_BUFFER_PARAMETERS_27 outParam{buf.data(), XAPO_BUFFER_VALID_27, 0};
    bed->Process(1, &inParam, 1, &outParam, TRUE);

    // 1920 frames at 192 kHz resampled 4:1 to 48 kHz must yield all ~480 frames (not truncated to 256!)
    REQUIRE_EQ(pkt->bedChannels, 2u);
    REQUIRE(pkt->frameCount >= 478u && pkt->frameCount <= 482u);
    REQUIRE_NEAR(pkt->bed[0][pkt->frameCount - 1u], 0.5f, 0.02f);
    REQUIRE_NEAR(pkt->bed[1][pkt->frameCount - 1u], 0.5f, 0.02f);
    // Output must still be muted in Unified mode
    REQUIRE_EQ(outParam.BufferFlags, XAPO_BUFFER_SILENT_27);

    bed->UnlockForProcess();
    bed->Release();
}

TEST_CASE(WrappedXAudio2_SplitBedFallbackUnmutesMasteringWhileKeepingSpatialActive) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();

    IXAudio2MasteringVoice27* master = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master, 2, 48000, 0, 0, nullptr)));

    xa2->SetSpatialActive(true, /*allowUnifiedBedMute=*/false);
    REQUIRE(xa2->IsSpatialActive());
    REQUIRE(xa2->Staging()->IsSpatialCaptureEnabled());
    REQUIRE(!xa2->Staging()->IsUnifiedMuteActive());

    xa2->SetSpatialActive(true, /*allowUnifiedBedMute=*/true);
    REQUIRE(xa2->Staging()->IsUnifiedMuteActive());

    xa2->SetSpatialActive(false);
    REQUIRE(!xa2->IsSpatialActive());
    REQUIRE(!xa2->Staging()->IsUnifiedMuteActive());

    master->DestroyVoice();
    xa2->Release();
}

TEST_CASE(SpatialEngine_NewEngineSupersedesPreviousLeakedEngineWithoutStorm) {
    ScopedComInit com;
    WrappedIXAudio2* xa2_1 = CreateLiveWrappedXAudio2();
    WrappedIXAudio2* xa2_2 = CreateLiveWrappedXAudio2();

    BridgeConfig cfg{};
    cfg.mode = BridgeMode::Unified;
    cfg.stereoBedMode = StereoBedMode::Stereo;
    cfg.maxDynamicObjects = 128;

    SpatialEngine engine1(xa2_1, cfg);
    xa2_1->SetLifecycleSink(&engine1);
    engine1.Start();

    IXAudio2MasteringVoice27* master1 = nullptr;
    REQUIRE(SUCCEEDED(xa2_1->CreateMasteringVoice(&master1, 2, 48000, 0, 0, nullptr)));

    for (int i = 0; i < 80; ++i) {
        auto s = engine1.GetStats();
        if (s.streamActive && s.renderPasses >= 2u) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(engine1.GetStats().streamActive);
    REQUIRE(!engine1.IsSuperseded());

    // Simulate Addictol bAudioSwitch creating a 2nd IXAudio2 + SpatialEngine
    // WITHOUT releasing engine1 or destroying master1 first!
    SpatialEngine engine2(xa2_2, cfg);
    xa2_2->SetLifecycleSink(&engine2);
    engine2.Start();

    IXAudio2MasteringVoice27* master2 = nullptr;
    REQUIRE(SUCCEEDED(xa2_2->CreateMasteringVoice(&master2, 2, 48000, 0, 0, nullptr)));

    for (int i = 0; i < 120; ++i) {
        auto s2 = engine2.GetStats();
        if (s2.streamActive && s2.renderPasses >= 3u) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Hold for 250 ms to verify zero budget ping-pong / rebuild storm
    std::this_thread::sleep_for(std::chrono::milliseconds(250));

    const SpatialEngineStats s1 = engine1.GetStats();
    const SpatialEngineStats s2 = engine2.GetStats();

    REQUIRE(engine1.IsSuperseded());
    REQUIRE(xa2_1->IsEngineInvalidated());
    REQUIRE(!s1.streamActive);
    REQUIRE(!xa2_1->IsSpatialActive());
    REQUIRE(s1.streamActivations <= 2u);

    REQUIRE(!engine2.IsSuperseded());
    REQUIRE(!xa2_2->IsEngineInvalidated());
    REQUIRE(s2.streamActive);
    REQUIRE(s2.renderPasses >= 3u);
    REQUIRE(s2.streamActivations <= 2u);

    master2->DestroyVoice();
    xa2_2->SetLifecycleSink(nullptr);
    engine2.Stop();
    xa2_2->Release();

    master1->DestroyVoice();
    xa2_1->SetLifecycleSink(nullptr);
    engine1.Stop();
    xa2_1->Release();
}

TEST_CASE(WrappedXAudio2_InvalidatedEngineGuardsVoiceMutatorsAndCommitChanges) {
    ScopedComInit com;
    WrappedIXAudio2* xa2 = CreateLiveWrappedXAudio2();

    IXAudio2MasteringVoice27* master = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateMasteringVoice(&master, 2, 48000, 0, 0, nullptr)));

    WAVEFORMATEX srcFmt = MakeFloatFmt(1, 48000);
    IXAudio2SourceVoice27* src = nullptr;
    REQUIRE(SUCCEEDED(xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, nullptr, nullptr)));

    REQUIRE(!xa2->IsEngineInvalidated());

    // Simulate XAudio2_7 OnCriticalError(XAUDIO2_E_DEVICE_INVALIDATED)
    xa2->OnEngineCriticalError(static_cast<HRESULT>(0x88960004));
    REQUIRE(xa2->IsEngineInvalidated());
    REQUIRE(!xa2->Staging()->IsSpatialCaptureEnabled());
    REQUIRE(!xa2->Staging()->IsUnifiedMuteActive());

    // Addictol StopAllSounds -> BSXAudio2GameSound::StopImpl calls Stop(0, 0) + FlushSourceBuffers()
    // on dead engine voices; must return S_OK safely without hitting XAudio2_7.dll+0034C29
    REQUIRE_EQ(src->Stop(0, 0), S_OK);
    REQUIRE_EQ(src->FlushSourceBuffers(), S_OK);
    REQUIRE_EQ(src->Start(0, 0), S_OK);
    REQUIRE_EQ(src->SetVolume(0.5f, 0), S_OK);
    float mat[2] = {0.5f, 0.5f};
    REQUIRE_EQ(src->SetOutputMatrix(master, 1, 2, mat, 0), S_OK);
    REQUIRE_EQ(xa2->CommitChanges(0), S_OK);

    // PauseSpatialCaptureWithoutMatrixRestore must clear staging flags cleanly
    xa2->PauseSpatialCaptureWithoutMatrixRestore();
    REQUIRE(!xa2->Staging()->IsSpatialCaptureEnabled());
    REQUIRE(!xa2->Staging()->IsUnifiedMuteActive());

    // Creating new voices or starting engine after OnCriticalError must fail cleanly
    // with XAUDIO2_E_DEVICE_INVALIDATED instead of entering XAudio2_7.dll+0034C29
    constexpr HRESULT kDeviceInvalidated = static_cast<HRESULT>(0x88960004);
    IXAudio2SourceVoice27* src2 = reinterpret_cast<IXAudio2SourceVoice27*>(1);
    REQUIRE_EQ(xa2->CreateSourceVoice(&src2, &srcFmt, 0, 2.0f, nullptr, nullptr, nullptr), kDeviceInvalidated);
    REQUIRE(src2 == nullptr);
    IXAudio2SubmixVoice27* sub2 = reinterpret_cast<IXAudio2SubmixVoice27*>(1);
    REQUIRE_EQ(xa2->CreateSubmixVoice(&sub2, 2, 48000, 0, 0, nullptr, nullptr), kDeviceInvalidated);
    REQUIRE(sub2 == nullptr);
    IXAudio2MasteringVoice27* master2 = reinterpret_cast<IXAudio2MasteringVoice27*>(1);
    REQUIRE_EQ(xa2->CreateMasteringVoice(&master2, 2, 48000, 0, 0, nullptr), kDeviceInvalidated);
    REQUIRE(master2 == nullptr);
    REQUIRE_EQ(xa2->StartEngine(), kDeviceInvalidated);

    src->DestroyVoice();
    master->DestroyVoice();
    xa2->Release();
}
