#include "proxy/x3daudio17_abi.h"
#include "proxy/xaudio27_abi.h"

#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace fo4_spatial;

// Statically imported from our build\x3daudio1_7.dll (forces Windows loader to load our proxy
// before main() so DllMain patches hw_harness.exe's IAT for CoCreateInstance).
extern "C" {
__declspec(dllimport) void __cdecl X3DAudioInitialize(
    uint32_t SpeakerChannelMask,
    float SpeedOfSound,
    X3DAUDIO_HANDLE_17 Instance);

__declspec(dllimport) void __cdecl X3DAudioCalculate(
    const X3DAUDIO_HANDLE_17 Instance,
    const X3DAUDIO_LISTENER_17* pListener,
    const X3DAUDIO_EMITTER_17* pEmitter,
    uint32_t Flags,
    X3DAUDIO_DSP_SETTINGS_17* pDSPSettings);
}

namespace {

constexpr double kPi = 3.14159265358979323846;

std::filesystem::path GetExeDir() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path();
}

bool FileContains(const std::filesystem::path& p, const std::string& needle) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return content.find(needle) != std::string::npos;
}

void WriteIni(const std::filesystem::path& p, const std::string& text) {
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs << text;
    ofs.flush();
}

struct ScopedIniCleanup {
    std::filesystem::path path;
    ~ScopedIniCleanup() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

} // namespace

int main(int argc, char** argv) {
    bool interactive = false;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strcmp(argv[i], "--interactive") == 0) {
            interactive = true;
        }
    }

    const std::filesystem::path exeDir = GetExeDir();
    const std::filesystem::path iniPath = exeDir / L"x3daudio1_7_spatial.ini";
    const std::filesystem::path logPath = exeDir / L"x3daudio1_7_spatial.log";

    // Clean any leftover INI before startup so we start with spec defaults
    {
        std::error_code ec;
        std::filesystem::remove(iniPath, ec);
    }
    ScopedIniCleanup iniCleanup{iniPath};

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(comHr)) {
        std::cerr << "[FAIL] CoInitializeEx failed: 0x" << std::hex << comHr << "\n";
        return 1;
    }

    // 1. CoCreateInstance(CLSID_XAudio2_27) -> intercepted by x3daudio1_7.dll IAT hook!
    IXAudio2_27* xa2 = nullptr;
    HRESULT hr = CoCreateInstance(
        kClsidXAudio2_27, nullptr, CLSCTX_INPROC_SERVER, kIidIXAudio2_27,
        reinterpret_cast<void**>(&xa2));
    if (FAILED(hr) || xa2 == nullptr) {
        std::cerr << "[FAIL] CoCreateInstance(CLSID_XAudio2_27) failed: 0x" << std::hex << hr << "\n";
        CoUninitialize();
        return 1;
    }

    hr = xa2->Initialize(0, kXAudio2AnyProcessor);
    if (FAILED(hr)) {
        std::cerr << "[FAIL] IXAudio2::Initialize failed: 0x" << std::hex << hr << "\n";
        xa2->Release();
        CoUninitialize();
        return 1;
    }

    XAUDIO2_DEVICE_DETAILS_27 devDetails{};
    hr = xa2->GetDeviceDetails(0, &devDetails);
    if (FAILED(hr)) {
        std::cerr << "[FAIL] GetDeviceDetails failed: 0x" << std::hex << hr << "\n";
        xa2->Release();
        CoUninitialize();
        return 1;
    }

    IXAudio2MasteringVoice27* master = nullptr;
    hr = xa2->CreateMasteringVoice(&master, 0, 0, 0, 0, nullptr);
    if (FAILED(hr) || master == nullptr) {
        std::cerr << "[FAIL] CreateMasteringVoice failed: 0x" << std::hex << hr << "\n";
        xa2->Release();
        CoUninitialize();
        return 1;
    }

    XAUDIO2_VOICE_DETAILS_27 masterDetails{};
    master->GetVoiceDetails(&masterDetails);
    const uint32_t dstCh = masterDetails.InputChannels;
    const uint32_t sampleRate = masterDetails.InputSampleRate;
    const uint32_t speakerMask = (devDetails.OutputFormat.dwChannelMask != 0u)
        ? devDetails.OutputFormat.dwChannelMask
        : kSpeakerStereo;

    std::cout << "[INFO] MasteringVoice: " << dstCh << " ch, " << sampleRate
              << " Hz, mask=0x" << std::hex << speakerMask << std::dec << "\n";

    // 2. Direct X3DAudioInitialize call (keeps x3daudio1_7.dll import live!)
    X3DAUDIO_HANDLE_17 x3dHandle{};
    X3DAudioInitialize(speakerMask, kX3DAudioSpeedOfSound, x3dHandle);

    // 3. Attach CLSID_AudioVolumeMeter_27 to MasteringVoice via SetEffectChain
    IUnknown* masterMeter = nullptr;
    if (SUCCEEDED(CoCreateInstance(
            kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
            reinterpret_cast<void**>(&masterMeter))) && masterMeter != nullptr) {
        XAUDIO2_EFFECT_DESCRIPTOR_27 desc{masterMeter, TRUE, dstCh};
        XAUDIO2_EFFECT_CHAIN_27 chain{1, &desc};
        hr = master->SetEffectChain(&chain);
        masterMeter->Release();
        if (FAILED(hr)) {
            std::cerr << "[FAIL] MasteringVoice::SetEffectChain(VolumeMeter) failed\n";
            master->DestroyVoice();
            xa2->Release();
            CoUninitialize();
            return 1;
        }
    }

    // 4. Create dry category submix (with AudioVolumeMeter) + reverb submix (with AudioReverb)
    XAUDIO2_SEND_DESCRIPTOR_27 toMaster{0, master};
    XAUDIO2_VOICE_SENDS_27 toMasterList{1, &toMaster};

    IXAudio2SubmixVoice27* drySubmix = nullptr;
    IUnknown* dryMeter = nullptr;
    CoCreateInstance(
        kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
        reinterpret_cast<void**>(&dryMeter));
    XAUDIO2_EFFECT_DESCRIPTOR_27 dryMeterDesc{dryMeter, TRUE, dstCh};
    XAUDIO2_EFFECT_CHAIN_27 dryMeterChain{dryMeter ? 1u : 0u, dryMeter ? &dryMeterDesc : nullptr};
    hr = xa2->CreateSubmixVoice(
        &drySubmix, dstCh, sampleRate, 0, 0, &toMasterList,
        dryMeter ? &dryMeterChain : nullptr);
    if (dryMeter) dryMeter->Release();
    if (FAILED(hr) || drySubmix == nullptr) {
        std::cerr << "[FAIL] CreateSubmixVoice(dry) failed\n";
        master->DestroyVoice();
        xa2->Release();
        CoUninitialize();
        return 1;
    }

    // XAudio2.7 AudioReverb requires IXAPO::Initialize(nullptr, 0) before CreateSubmixVoice
    IXAudio2SubmixVoice27* reverbSubmix = nullptr;
    IUnknown* reverbFx = nullptr;
    if (SUCCEEDED(CoCreateInstance(
            kClsidAudioReverb27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
            reinterpret_cast<void**>(&reverbFx))) && reverbFx != nullptr) {
        IXAPO27* revXapo = nullptr;
        if (SUCCEEDED(reverbFx->QueryInterface(kIidIXAPO_27, reinterpret_cast<void**>(&revXapo))) &&
            revXapo != nullptr) {
            revXapo->Initialize(nullptr, 0);
            revXapo->Release();
        }
    }
    XAUDIO2_EFFECT_DESCRIPTOR_27 revDesc{reverbFx, TRUE, dstCh};
    XAUDIO2_EFFECT_CHAIN_27 revChain{reverbFx ? 1u : 0u, reverbFx ? &revDesc : nullptr};
    hr = xa2->CreateSubmixVoice(
        &reverbSubmix, /*InputChannels=*/1u, sampleRate, 0, 1, &toMasterList,
        reverbFx ? &revChain : nullptr);
    if (reverbFx) reverbFx->Release();
    if (FAILED(hr) || reverbSubmix == nullptr) {
        std::cerr << "[FAIL] CreateSubmixVoice(reverb) failed: 0x" << std::hex << hr << "\n";
        drySubmix->DestroyVoice();
        master->DestroyVoice();
        xa2->Release();
        CoUninitialize();
        return 1;
    }

    // 5. Create looping mono 48 kHz 3D sine/pulse SourceVoice sending to drySubmix + reverbSubmix
    WAVEFORMATEX srcFmt{};
    srcFmt.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    srcFmt.nChannels = 1;
    srcFmt.nSamplesPerSec = 48000;
    srcFmt.wBitsPerSample = 32;
    srcFmt.nBlockAlign = 4;
    srcFmt.nAvgBytesPerSec = 48000 * 4;

    XAUDIO2_SEND_DESCRIPTOR_27 srcSends[2] = {
        {kXAudio2SendUseFilter, drySubmix},
        {0u, reverbSubmix},
    };
    XAUDIO2_VOICE_SENDS_27 srcSendList{2, srcSends};

    IXAudio2SourceVoice27* src = nullptr;
    hr = xa2->CreateSourceVoice(&src, &srcFmt, 0, 2.0f, nullptr, &srcSendList, nullptr);
    if (FAILED(hr) || src == nullptr) {
        std::cerr << "[FAIL] CreateSourceVoice failed\n";
        reverbSubmix->DestroyVoice();
        drySubmix->DestroyVoice();
        master->DestroyVoice();
        xa2->Release();
        CoUninitialize();
        return 1;
    }

    // 1-second looping pulsed 330 Hz + 660 Hz harmonic tone (easy to localize in 3D!)
    std::vector<float> pcm(48000);
    for (uint32_t i = 0; i < 48000; ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        const double env = 0.5 + 0.5 * std::sin(2.0 * kPi * 4.0 * t); // 4 Hz pulse
        const double wave = 0.6 * std::sin(2.0 * kPi * 330.0 * t) +
            0.3 * std::sin(2.0 * kPi * 660.0 * t) +
            0.1 * std::sin(2.0 * kPi * 1320.0 * t);
        pcm[i] = static_cast<float>(0.18 * env * wave);
    }

    XAUDIO2_BUFFER_27 xbuf{};
    xbuf.AudioBytes = static_cast<UINT32>(pcm.size() * sizeof(float));
    xbuf.pAudioData = reinterpret_cast<const BYTE*>(pcm.data());
    xbuf.LoopCount = 255; // XAUDIO2_LOOP_INFINITE
    hr = src->SubmitSourceBuffer(&xbuf, nullptr);
    if (FAILED(hr)) {
        std::cerr << "[FAIL] SubmitSourceBuffer failed\n";
        return 1;
    }
    src->Start(0, 0);

    // Wait briefly for SpatialEngine thread to activate stream
    std::this_thread::sleep_for(std::chrono::milliseconds(250));

    // 6. Orbit emitter 360 deg + overhead (+Y) + below (-Y)
    X3DAUDIO_LISTENER_17 listener{};
    listener.OrientFront = {0.0f, 0.0f, 1.0f};
    listener.OrientTop = {0.0f, 1.0f, 0.0f};
    listener.Position = {0.0f, 0.0f, 0.0f};

    X3DAUDIO_DISTANCE_CURVE_POINT_17 volPts[2] = {{0.0f, 1.0f}, {1.0f, 0.0f}};
    X3DAUDIO_DISTANCE_CURVE_17 volCurve = {volPts, 2};

    X3DAUDIO_EMITTER_17 emitter{};
    emitter.OrientFront = {0.0f, 0.0f, 1.0f};
    emitter.OrientTop = {0.0f, 1.0f, 0.0f};
    emitter.ChannelCount = 1;
    emitter.pVolumeCurve = &volCurve;
    emitter.CurveDistanceScaler = 20.0f;
    emitter.DopplerScaler = 1.0f;

    std::vector<float> dryMat(dstCh, 0.0f);
    float revMat[1] = {0.12f};
    X3DAUDIO_DSP_SETTINGS_17 dsp{};
    dsp.pMatrixCoefficients = dryMat.data();
    dsp.SrcChannelCount = 1;
    dsp.DstChannelCount = dstCh;

    auto stepOrbit = [&](int steps, int stepMs, bool checkMatrixCache) -> bool {
        for (int s = 0; s < steps; ++s) {
            const double u = static_cast<double>(s) / static_cast<double>(steps);
            const double az = u * 2.0 * kPi;
            const double el = std::sin(u * 2.0 * kPi) * 3.0; // sweeps +3m overhead and -3m below
            emitter.Position = {
                static_cast<float>(3.0 * std::sin(az)),
                static_cast<float>(el),
                static_cast<float>(3.0 * std::cos(az)),
            };

            X3DAudioCalculate(
                x3dHandle, &listener, &emitter,
                kX3DAudioCalculateMatrix | kX3DAudioCalculateReverb, &dsp);
            src->SetOutputMatrix(drySubmix, 1, dstCh, dryMat.data(), 0);
            src->SetOutputMatrix(reverbSubmix, 1, 1, revMat, 0);

            if (checkMatrixCache && s == steps / 2) {
                std::vector<float> readBack(dstCh, 0.0f);
                src->GetOutputMatrix(drySubmix, 1, dstCh, readBack.data());
                float sum = 0.0f;
                for (float v : readBack) sum += v;
                if (sum <= 0.01f) {
                    std::cerr << "[FAIL] GetOutputMatrix returned zero while promoted! sum=" << sum << "\n";
                    return false;
                }
                std::cout << "[PASS] GetOutputMatrix cached vanilla matrix preserved (L1 sum=" << sum << ")\n";
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(stepMs));
        }
        return true;
    };

    if (interactive) {
        std::cout << "[INTERACTIVE] Orbiting 3D sound horizontally + overhead/below for 15 seconds.\n"
                  << "              Press Shift+F11 anytime to A/B compare Spatial Audio vs Vanilla XAudio2.\n";
        stepOrbit(300, 50, true);
    } else {
        if (!stepOrbit(30, 20, true)) {
            return 1;
        }

        // 7. Test INI hot-reload (StereoBedMode = speakers)
        std::cout << "[INFO] Testing live INI hot-reload (StereoBedMode = speakers)...\n";
        WriteIni(iniPath,
            "[General]\n"
            "Enabled = true\n"
            "Mode = unified\n"
            "StereoBedMode = speakers\n"
            "MaxDynamicObjects = 128\n"
            "[Logging]\n"
            "Level = info\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(750));

        // 8. Simulate Addictol Swap mid-playback (detach sends -> Destroy Master -> Recreate Master -> MoveMonitors)
        std::cout << "[INFO] Simulating Addictol MasteringVoice Swap mid-playback...\n";
        XAUDIO2_VOICE_SENDS_27 emptySends{0, nullptr};
        drySubmix->SetOutputVoices(&emptySends);
        reverbSubmix->SetOutputVoices(&emptySends);
        master->DestroyVoice();
        master = nullptr;

        hr = xa2->CreateMasteringVoice(&master, 0, 0, 0, 0, nullptr);
        if (FAILED(hr) || master == nullptr) {
            std::cerr << "[FAIL] Recreate MasteringVoice during Addictol Swap failed\n";
            return 1;
        }

        IUnknown* masterMeter2 = nullptr;
        if (SUCCEEDED(CoCreateInstance(
                kClsidAudioVolumeMeter27Guid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown,
                reinterpret_cast<void**>(&masterMeter2))) && masterMeter2 != nullptr) {
            XAUDIO2_EFFECT_DESCRIPTOR_27 desc2{masterMeter2, TRUE, dstCh};
            XAUDIO2_EFFECT_CHAIN_27 chain2{1, &desc2};
            master->SetEffectChain(&chain2);
            masterMeter2->Release();
        }

        XAUDIO2_SEND_DESCRIPTOR_27 toMaster2{0, master};
        XAUDIO2_VOICE_SENDS_27 toMasterList2{1, &toMaster2};
        drySubmix->SetOutputVoices(&toMasterList2);
        reverbSubmix->SetOutputVoices(&toMasterList2);

        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        stepOrbit(15, 20, false);
        std::cout << "[PASS] Addictol Swap completed with zero crash\n";
    }

    // 9. Clean teardown
    src->Stop(0, 0);
    src->DestroyVoice();
    reverbSubmix->DestroyVoice();
    drySubmix->DestroyVoice();
    master->DestroyVoice();
    xa2->Release();
    CoUninitialize();

    if (!interactive) {
        if (!FileContains(logPath, "Intercepted CoCreateInstance(CLSID_XAudio2_27)")) {
            std::cerr << "[FAIL] Log missing CoCreateInstance interception entry\n";
            return 1;
        }
        if (!FileContains(logPath, "Spatial Unified Mode active")) {
            std::cerr << "[FAIL] Log missing Spatial Unified Mode active entry\n";
            return 1;
        }
        if (!FileContains(logPath, "Hot-reloaded INI config") ||
            !FileContains(logPath, "stereoBed=speakers")) {
            std::cerr << "[FAIL] Log missing INI hot-reload entry for stereoBed=speakers\n";
            return 1;
        }
        std::cout << "[PASS] Session log verified: IAT intercept, Spatial Unified Mode, and INI hot-reload confirmed\n";
    }

    std::cout << "[PASS] hw_harness finished cleanly (exit 0)\n";
    return 0;
}
