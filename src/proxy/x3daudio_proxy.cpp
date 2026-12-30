#include "config/ini_config.h"
#include "config/logger.h"
#include "core/correlation.h"
#include "core/math_spatial.h"
#include "core/types.h"
#include "proxy/iat_hook.h"
#include "proxy/wrapped_xaudio2.h"
#include "proxy/x3daudio17_abi.h"
#include "proxy/xaudio27_abi.h"
#include "spatial/spatial_engine.h"

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>

namespace {

using namespace fo4_spatial;

using FnCoCreateInstance = HRESULT(WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);

HMODULE g_selfModule = nullptr;
HMODULE g_realX3DAudio = nullptr;
FnX3DAudioInitialize17 g_realX3DAudioInit = nullptr;
FnX3DAudioCalculate17 g_realX3DAudioCalc = nullptr;
FnCoCreateInstance g_origCoCreateInstance = nullptr;

std::once_flag g_lazyInitFlag;
std::wstring g_rootIniPath;
std::wstring g_mcmIniPath;
BridgeConfig g_initialConfig{};

std::atomic<bool> g_wrappedXAudio2Created{false};
std::atomic<uint32_t> g_speakerChannelMask{kSpeakerStereo};
std::atomic<float> g_speedOfSound{kX3DAudioSpeedOfSound};
std::atomic<float> g_liveDistanceScale{0.0f};
std::atomic<bool> g_warnedNoWrappedXAudio2{false};

std::wstring GetModuleDirectory(HMODULE mod) noexcept {
    wchar_t path[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(mod, path, MAX_PATH);
    if (len == 0u || len >= MAX_PATH) {
        return L"";
    }
    std::filesystem::path p(path);
    return p.parent_path().wstring();
}

void EnsureLazyInit() noexcept {
    std::call_once(g_lazyInitFlag, []() {
        const std::wstring dir = GetModuleDirectory(g_selfModule);
        if (!dir.empty()) {
            const std::filesystem::path baseDir(dir);
            g_rootIniPath = (baseDir / L"x3daudio1_7_spatial.ini").wstring();
            g_mcmIniPath = (baseDir / L"Data" / L"MCM" / L"Settings" / L"SpatialAudioBridge.ini").wstring();
            g_initialConfig = LoadBridgeConfig(g_rootIniPath, g_mcmIniPath);
            g_liveDistanceScale.store(g_initialConfig.distanceScale, std::memory_order_release);

            const std::wstring primaryLog = (baseDir / L"x3daudio1_7_spatial.log").wstring();
            GlobalLogger().Open(primaryLog, g_initialConfig.logLevel);
            GlobalLogger().Log(
                LogLevel::Info,
                "fo4-spatial-audio proxy initialized (enabled=%d, mode=%s, stereoBed=%s, maxDyn=%u)",
                g_initialConfig.enabled ? 1 : 0,
                g_initialConfig.mode == BridgeMode::Unified ? "unified" : "split",
                g_initialConfig.stereoBedMode == StereoBedMode::Stereo ? "stereo" : "speakers",
                g_initialConfig.maxDynamicObjects);
        }

        wchar_t sysDir[MAX_PATH] = {};
        if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0u) {
            const std::wstring realPath = std::wstring(sysDir) + L"\\X3DAudio1_7.dll";
            g_realX3DAudio = LoadLibraryW(realPath.c_str());
            if (g_realX3DAudio != nullptr) {
                g_realX3DAudioInit = reinterpret_cast<FnX3DAudioInitialize17>(
                    GetProcAddress(g_realX3DAudio, "X3DAudioInitialize"));
                g_realX3DAudioCalc = reinterpret_cast<FnX3DAudioCalculate17>(
                    GetProcAddress(g_realX3DAudio, "X3DAudioCalculate"));
            } else {
                GlobalLogger().Log(LogLevel::Error, "Failed to load System32\\X3DAudio1_7.dll");
            }
        }
    });
}

HRESULT WINAPI HookedCoCreateInstance(
    REFCLSID rclsid,
    LPUNKNOWN pUnkOuter,
    DWORD dwClsContext,
    REFIID riid,
    LPVOID* ppv) {
    if (g_origCoCreateInstance == nullptr) {
        return E_FAIL;
    }

    const HRESULT hr = g_origCoCreateInstance(rclsid, pUnkOuter, dwClsContext, riid, ppv);
    if (FAILED(hr) || ppv == nullptr || *ppv == nullptr) {
        return hr;
    }

    const bool isXAudio27Clsid =
        (IsEqualCLSID(rclsid, kClsidXAudio2_27) != FALSE) ||
        (IsEqualCLSID(rclsid, kClsidXAudio2Debug_27) != FALSE);
    if (!isXAudio27Clsid) {
        return hr;
    }

    IXAudio2_27* realXA2 = nullptr;
    if (IsEqualIID(riid, kIidIXAudio2_27)) {
        realXA2 = static_cast<IXAudio2_27*>(*ppv);
    } else if (IsEqualIID(riid, IID_IUnknown)) {
        auto* unk = static_cast<IUnknown*>(*ppv);
        if (SUCCEEDED(unk->QueryInterface(kIidIXAudio2_27, reinterpret_cast<void**>(&realXA2))) &&
            realXA2 != nullptr) {
            unk->Release();
        } else {
            return hr;
        }
    } else {
        return hr;
    }

    EnsureLazyInit();

    auto* wrapped = new WrappedIXAudio2(realXA2, g_initialConfig);
    auto* engine = new SpatialEngine(
        wrapped, g_initialConfig, g_rootIniPath, g_mcmIniPath, /*selfDeleteOnEngineRelease=*/true);
    engine->SetDistanceScaleCallback([](float newScale) {
        g_liveDistanceScale.store(newScale, std::memory_order_release);
    });
    wrapped->SetLifecycleSink(engine);
    engine->Start();

    g_wrappedXAudio2Created.store(true, std::memory_order_release);
    GlobalLogger().Log(LogLevel::Info, "Intercepted CoCreateInstance(CLSID_XAudio2_27); WrappedIXAudio2 attached");

    *ppv = static_cast<IXAudio2_27*>(wrapped);
    return S_OK;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        // Pure in-memory host IAT patching ONLY: zero LoadLibrary, COM, threads, or heap allocs!
        g_selfModule = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);

        HMODULE hostExe = GetModuleHandleW(nullptr);
        void* origOle32 = nullptr;
        void* origApiSet = nullptr;
        PatchModuleIat(
            hostExe, "ole32.dll", "CoCreateInstance",
            reinterpret_cast<void*>(&HookedCoCreateInstance), &origOle32);
        PatchModuleIat(
            hostExe, "api-ms-win-core-com-l1-1-0.dll", "CoCreateInstance",
            reinterpret_cast<void*>(&HookedCoCreateInstance), &origApiSet);
        g_origCoCreateInstance = reinterpret_cast<FnCoCreateInstance>(
            origOle32 != nullptr ? origOle32 : origApiSet);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        // Skip thread joins, COM, and FreeLibrary during process termination (lpvReserved != nullptr)
        if (lpvReserved == nullptr) {
            GlobalLogger().Close();
            if (g_realX3DAudio != nullptr) {
                FreeLibrary(g_realX3DAudio);
                g_realX3DAudio = nullptr;
            }
        }
    }
    return TRUE;
}

extern "C" void __cdecl X3DAudioInitialize(
    uint32_t SpeakerChannelMask,
    float SpeedOfSound,
    X3DAUDIO_HANDLE_17 Instance) {
    EnsureLazyInit();

    g_speakerChannelMask.store(SpeakerChannelMask, std::memory_order_release);
    g_speedOfSound.store(SpeedOfSound, std::memory_order_release);

    if (g_realX3DAudioInit != nullptr) {
        g_realX3DAudioInit(SpeakerChannelMask, SpeedOfSound, Instance);
    }

    if (!g_wrappedXAudio2Created.load(std::memory_order_acquire) &&
        !g_warnedNoWrappedXAudio2.exchange(true, std::memory_order_acq_rel)) {
        GlobalLogger().Log(
            LogLevel::Warn,
            "X3DAudioInitialize called without WrappedIXAudio2 (mask=0x%08X, speedOfSound=%.2f); "
            "host IAT CoCreateInstance hook may have been bypassed — passing X3DAudio straight through",
            SpeakerChannelMask,
            SpeedOfSound);
    } else {
        GlobalLogger().Log(
            LogLevel::Info,
            "X3DAudioInitialize(mask=0x%08X, speedOfSound=%.2f)",
            SpeakerChannelMask,
            SpeedOfSound);
    }
}

extern "C" void __cdecl X3DAudioCalculate(
    const X3DAUDIO_HANDLE_17 Instance,
    const X3DAUDIO_LISTENER_17* pListener,
    const X3DAUDIO_EMITTER_17* pEmitter,
    uint32_t Flags,
    X3DAUDIO_DSP_SETTINGS_17* pDSPSettings) {
    EnsureLazyInit();

    if (g_realX3DAudioCalc != nullptr) {
        g_realX3DAudioCalc(Instance, pListener, pEmitter, Flags, pDSPSettings);
    }

    if (!g_wrappedXAudio2Created.load(std::memory_order_acquire)) {
        return;
    }

    if ((Flags & kX3DAudioCalculateMatrix) == 0u ||
        pListener == nullptr ||
        pEmitter == nullptr ||
        pDSPSettings == nullptr ||
        pDSPSettings->pMatrixCoefficients == nullptr) {
        return;
    }

    if (pDSPSettings->SrcChannelCount == 0u || pDSPSettings->SrcChannelCount > kMaxCorrelatedSrcCh ||
        pDSPSettings->DstChannelCount == 0u || pDSPSettings->DstChannelCount > kMaxCorrelatedDstCh) {
        return;
    }

    const float unitScale = ComputeUnitScale(
        g_speedOfSound.load(std::memory_order_acquire),
        g_liveDistanceScale.load(std::memory_order_acquire));

    const Vec3 lPos{pListener->Position.x, pListener->Position.y, pListener->Position.z};
    const Vec3 lFront{pListener->OrientFront.x, pListener->OrientFront.y, pListener->OrientFront.z};
    const Vec3 lTop{pListener->OrientTop.x, pListener->OrientTop.y, pListener->OrientTop.z};
    const Vec3 ePos{pEmitter->Position.x, pEmitter->Position.y, pEmitter->Position.z};
    const Vec3 eFront{pEmitter->OrientFront.x, pEmitter->OrientFront.y, pEmitter->OrientFront.z};
    const Vec3 eTop{pEmitter->OrientTop.x, pEmitter->OrientTop.y, pEmitter->OrientTop.z};

    Vec3 outPosRH[2] = {};
    Vec3 lastDir[2] = {{0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f}};
    ComputeEmitterChannelPositionsRH(
        lPos, lFront, lTop,
        ePos, eFront, eTop,
        pEmitter->ChannelCount,
        pEmitter->ChannelRadius,
        pEmitter->pChannelAzimuths,
        unitScale,
        outPosRH,
        lastDir);

    const uint32_t mask = g_speakerChannelMask.load(std::memory_order_acquire);
    const int32_t lfeIdx = FindLfeChannelIndex(mask, pDSPSettings->DstChannelCount);
    const bool hasSplit = (pEmitter->ChannelCount == 2u && pEmitter->pChannelAzimuths != nullptr);

    RecordX3DAudioCalc(
        pDSPSettings->pMatrixCoefficients,
        pDSPSettings->SrcChannelCount,
        pDSPSettings->DstChannelCount,
        lfeIdx,
        outPosRH,
        hasSplit);
}
