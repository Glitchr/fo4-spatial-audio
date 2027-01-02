#include "test_framework.h"
#include "config/ini_config.h"
#include "config/logger.h"

#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>

using namespace fo4_spatial;
namespace fs = std::filesystem;

namespace {

struct ScopedTempDir {
    fs::path dir;
    explicit ScopedTempDir(const std::wstring& suffix) {
        wchar_t tmp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tmp);
        dir = fs::path(tmp) / (L"fo4_spatial_test_" + suffix + L"_" + std::to_wstring(GetCurrentProcessId()));
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
    }
    ~ScopedTempDir() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

void WriteTextFile(const fs::path& p, const std::string& content) {
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs << content;
    ofs.flush();
}

void BumpFileWriteTime(const fs::path& p, int64_t deltaSeconds) {
    HANDLE h = CreateFileW(
        p.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        FILETIME ft{};
        GetFileTime(h, nullptr, nullptr, &ft);
        ULARGE_INTEGER uli{};
        uli.LowPart = ft.dwLowDateTime;
        uli.HighPart = ft.dwHighDateTime;
        uli.QuadPart += static_cast<uint64_t>(deltaSeconds * 10000000LL);
        ft.dwLowDateTime = uli.LowPart;
        ft.dwHighDateTime = uli.HighPart;
        SetFileTime(h, nullptr, nullptr, &ft);
        CloseHandle(h);
    }
}

} // namespace

TEST_CASE(IniConfig_MissingFilesReturnExactDefaults) {
    ScopedTempDir tmp(L"missing");
    BridgeConfig cfg = LoadBridgeConfig(
        (tmp.dir / L"does_not_exist.ini").wstring(),
        (tmp.dir / L"also_missing.ini").wstring());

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

TEST_CASE(IniConfig_MalformedAndOutOfRangeValuesFallbackSafely) {
    ScopedTempDir tmp(L"malformed");
    fs::path ini = tmp.dir / L"bad.ini";
    WriteTextFile(ini,
        "; comment line\n"
        "[General]\n"
        "Enabled = maybe\n"
        "Mode = hyper3d\n"
        "StereoBedMode = quad\n"
        "MaxDynamicObjects = -42\n"
        "DistanceScale = not_a_float\n"
        "StereoEmitterMode = 99\n"
        "BypassEffectSubmixes = potato\n"
        "ToggleHotkey = 0xZZZZ\n"
        "ToggleHotkeyShift = huh\n"
        "[Logging]\n"
        "Level = verbose_max\n");

    BridgeConfig cfg{};
    REQUIRE(OverlayIniFile(ini.wstring(), cfg));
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

TEST_CASE(IniConfig_PrecedenceRootThenMcmTypedKeys) {
    ScopedTempDir tmp(L"precedence");
    fs::path rootIni = tmp.dir / L"x3daudio1_7_spatial.ini";
    fs::path mcmIni = tmp.dir / L"SpatialAudioBridge.ini";

    WriteTextFile(rootIni,
        "[General]\n"
        "Enabled = true\n"
        "Mode = split\n"
        "StereoBedMode = speakers\n"
        "MaxDynamicObjects = 64\n"
        "DistanceScale = 0.25\n"
        "StereoEmitterMode = split\n"
        "BypassEffectSubmixes = true\n"
        "ToggleHotkey = 0x79\n"
        "ToggleHotkeyShift = false\n"
        "[Logging]\n"
        "Level = warn\n");

    // Verify root INI alone
    BridgeConfig rootOnly = LoadBridgeConfig(rootIni.wstring());
    REQUIRE(rootOnly.enabled == true);
    REQUIRE(rootOnly.mode == BridgeMode::Split);
    REQUIRE(rootOnly.stereoBedMode == StereoBedMode::Speakers);
    REQUIRE_EQ(rootOnly.maxDynamicObjects, 64u);
    REQUIRE_NEAR(rootOnly.distanceScale, 0.25f, 1e-5f);
    REQUIRE(rootOnly.stereoEmitterMode == StereoEmitterMode::Split);
    REQUIRE(rootOnly.bypassEffectSubmixes == true);
    REQUIRE_EQ(rootOnly.toggleHotkey, 0x79u);
    REQUIRE(rootOnly.toggleHotkeyShift == false);
    REQUIRE(rootOnly.logLevel == LogLevel::Warn);

    // Now write MCM typed INI overriding subset of keys (MCM wins over root; hotkey preserved from root)
    WriteTextFile(mcmIni,
        "[General]\n"
        "bEnabled = 0\n"
        "iMode = 0\n"
        "iStereoBedMode = 0\n"
        "iMaxDynamicObjects = 96\n"
        "fDistanceScale = 0.75\n"
        "iStereoEmitterMode = 2\n"
        "bBypassEffectSubmixes = 0\n"
        "[Logging]\n"
        "iLogLevel = 4\n");

    BridgeConfig merged = LoadBridgeConfig(rootIni.wstring(), mcmIni.wstring());
    REQUIRE(merged.enabled == false);
    REQUIRE(merged.mode == BridgeMode::Unified);
    REQUIRE(merged.stereoBedMode == StereoBedMode::Stereo);
    REQUIRE_EQ(merged.maxDynamicObjects, 96u);
    REQUIRE_NEAR(merged.distanceScale, 0.75f, 1e-5f);
    REQUIRE(merged.stereoEmitterMode == StereoEmitterMode::Bed);
    REQUIRE(merged.bypassEffectSubmixes == false);
    REQUIRE_EQ(merged.toggleHotkey, 0x79u);      // preserved from root INI
    REQUIRE(merged.toggleHotkeyShift == false);  // preserved from root INI
    REQUIRE(merged.logLevel == LogLevel::Debug);
}

TEST_CASE(IniConfig_ConfigWatcherDetectsChangesAndStreamRebuild) {
    ScopedTempDir tmp(L"watcher");
    fs::path rootIni = tmp.dir / L"x3daudio1_7_spatial.ini";
    fs::path mcmIni = tmp.dir / L"SpatialAudioBridge.ini";

    WriteTextFile(rootIni,
        "[General]\n"
        "Mode = unified\n"
        "StereoBedMode = stereo\n"
        "MaxDynamicObjects = 128\n");

    ConfigWatcher watcher;
    watcher.Initialize(rootIni.wstring(), mcmIni.wstring());

    BridgeConfig updated{};
    bool needsRebuild = true;

    // No change -> returns false
    REQUIRE(!watcher.PollIfChanged(updated, needsRebuild));
    REQUIRE(!needsRebuild);

    // Update non-stream-rebuilding setting in root INI
    WriteTextFile(rootIni,
        "[General]\n"
        "Mode = unified\n"
        "StereoBedMode = stereo\n"
        "MaxDynamicObjects = 80\n");
    BumpFileWriteTime(rootIni, 2);

    REQUIRE(watcher.PollIfChanged(updated, needsRebuild));
    REQUIRE(!needsRebuild);
    REQUIRE_EQ(updated.maxDynamicObjects, 80u);

    // Now create MCM INI changing StereoBedMode -> requires stream rebuild!
    WriteTextFile(mcmIni,
        "[General]\n"
        "iStereoBedMode = 1\n");

    REQUIRE(watcher.PollIfChanged(updated, needsRebuild));
    REQUIRE(needsRebuild);
    REQUIRE(updated.stereoBedMode == StereoBedMode::Speakers);

    // Subsequent poll with no changes returns false again
    REQUIRE(!watcher.PollIfChanged(updated, needsRebuild));
}

TEST_CASE(IniConfig_ResolveLogPathAndSessionLoggerFallback) {
    ScopedTempDir tmp(L"logger");
    fs::path writableLog = tmp.dir / L"x3daudio1_7_spatial.log";
    fs::path fallbackDir = tmp.dir / L"fallback_dir";

    // Writable primary path succeeds directly
    std::wstring resolved = ResolveLogPath(writableLog.wstring(), fallbackDir.wstring());
    REQUIRE(resolved == writableLog.wstring());

    // Unwritable primary path (e.g., inside a non-existent directory) falls back to fallbackDir
    fs::path badPrimary = tmp.dir / L"no_such_dir" / L"nested" / L"x3daudio1_7_spatial.log";
    std::wstring fallbackResolved = ResolveLogPath(badPrimary.wstring(), fallbackDir.wstring());
    REQUIRE(fallbackResolved == (fallbackDir / L"x3daudio1_7_spatial.log").wstring());

    // SessionLogger writes filtered messages and flushes cleanly
    SessionLogger logger;
    REQUIRE(logger.Open(badPrimary.wstring(), LogLevel::Info, fallbackDir.wstring()));
    REQUIRE(logger.ActivePath() == fallbackResolved);
    logger.Log(LogLevel::Debug, "debug-should-not-appear");
    logger.Log(LogLevel::Info, "hello spatial %d", 128);
    logger.Close();

    std::ifstream ifs(fallbackResolved);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    REQUIRE(content.find("debug-should-not-appear") == std::string::npos);
    REQUIRE(content.find("hello spatial 128") != std::string::npos);
}

TEST_CASE(IniConfig_SessionLoggerEnforcesHardSizeCap) {
    ScopedTempDir tmp(L"logger_cap");
    fs::path logPath = tmp.dir / L"x3daudio1_7_spatial.log";

    SessionLogger logger;
    REQUIRE_EQ(logger.MaxBytes(), static_cast<size_t>(1024u * 1024u));
    logger.SetMaxBytes(256u);
    REQUIRE(logger.Open(logPath.wstring(), LogLevel::Info));

    for (int i = 0; i < 50; ++i) {
        logger.Log(LogLevel::Warn, "driver-error-loop-message-%02d-padding-padding-padding", i);
    }
    logger.Close();

    std::ifstream ifs(logPath, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    REQUIRE(content.find("driver-error-loop-message-00") != std::string::npos);
    REQUIRE(content.find("driver-error-loop-message-49") == std::string::npos);
    REQUIRE(content.find("Log size limit") != std::string::npos);
    REQUIRE(content.size() < 512u);
}

TEST_CASE(IniConfig_CommittedMcmDefaultSettingsIniMatchesExactDefaults) {
    fs::path mcmDefaults = fs::path(FO4_SOURCE_DIR) /
        "packaging" / "mcm" / "MCM" / "Config" / "SpatialAudioBridge" / "settings.ini";
    REQUIRE(fs::exists(mcmDefaults));

    // Overlay onto non-default sentinel config to prove every single MCM key actually parsed
    BridgeConfig cfg{};
    cfg.enabled = false;
    cfg.mode = BridgeMode::Split;
    cfg.stereoBedMode = StereoBedMode::Speakers;
    cfg.maxDynamicObjects = 16;
    cfg.distanceScale = 1.5f;
    cfg.stereoEmitterMode = StereoEmitterMode::Bed;
    cfg.bypassEffectSubmixes = true;
    cfg.logLevel = LogLevel::Off;

    REQUIRE(OverlayIniFile(mcmDefaults.wstring(), cfg));

    BridgeConfig expected{};
    REQUIRE(cfg.enabled == expected.enabled);
    REQUIRE(cfg.mode == expected.mode);
    REQUIRE(cfg.stereoBedMode == expected.stereoBedMode);
    REQUIRE_EQ(cfg.maxDynamicObjects, expected.maxDynamicObjects);
    REQUIRE_NEAR(cfg.distanceScale, expected.distanceScale, 1e-6f);
    REQUIRE(cfg.stereoEmitterMode == expected.stereoEmitterMode);
    REQUIRE(cfg.bypassEffectSubmixes == expected.bypassEffectSubmixes);
    REQUIRE(cfg.logLevel == expected.logLevel);
}

TEST_CASE(IniConfig_CommittedRootTemplateIniMatchesExactDefaults) {
    fs::path rootTemplate = fs::path(FO4_SOURCE_DIR) / "packaging" / "x3daudio1_7_spatial.ini";
    REQUIRE(fs::exists(rootTemplate));

    // Overlay onto non-default sentinel config to prove every documented root key parses cleanly
    BridgeConfig cfg{};
    cfg.enabled = false;
    cfg.mode = BridgeMode::Split;
    cfg.stereoBedMode = StereoBedMode::Speakers;
    cfg.maxDynamicObjects = 16;
    cfg.distanceScale = 1.5f;
    cfg.stereoEmitterMode = StereoEmitterMode::Bed;
    cfg.bypassEffectSubmixes = true;
    cfg.toggleHotkey = 0x70;
    cfg.toggleHotkeyShift = false;
    cfg.logLevel = LogLevel::Off;

    REQUIRE(OverlayIniFile(rootTemplate.wstring(), cfg));

    BridgeConfig expected{};
    REQUIRE(cfg.enabled == expected.enabled);
    REQUIRE(cfg.mode == expected.mode);
    REQUIRE(cfg.stereoBedMode == expected.stereoBedMode);
    REQUIRE_EQ(cfg.maxDynamicObjects, expected.maxDynamicObjects);
    REQUIRE_NEAR(cfg.distanceScale, expected.distanceScale, 1e-6f);
    REQUIRE(cfg.stereoEmitterMode == expected.stereoEmitterMode);
    REQUIRE(cfg.bypassEffectSubmixes == expected.bypassEffectSubmixes);
    REQUIRE_EQ(cfg.toggleHotkey, expected.toggleHotkey);
    REQUIRE(cfg.toggleHotkeyShift == expected.toggleHotkeyShift);
    REQUIRE(cfg.logLevel == expected.logLevel);
}

TEST_CASE(IniConfig_CommittedMcmConfigJsonHasPlainEnglishRecommendedGuidance) {
    fs::path mcmJson = fs::path(FO4_SOURCE_DIR) /
        "packaging" / "mcm" / "MCM" / "Config" / "SpatialAudioBridge" / "config.json";
    REQUIRE(fs::exists(mcmJson));

    std::ifstream ifs(mcmJson);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

    // Must remain zero-ESP and include all 8 MCM controls
    REQUIRE(content.find("\"pluginRequirements\": []") != std::string::npos);
    const char* requiredIds[] = {
        "bEnabled:General",
        "iMode:General",
        "iStereoBedMode:General",
        "iMaxDynamicObjects:General",
        "fDistanceScale:General",
        "iStereoEmitterMode:General",
        "bBypassEffectSubmixes:General",
        "iLogLevel:Logging",
    };
    for (const char* id : requiredIds) {
        REQUIRE(content.find(id) != std::string::npos);
    }

    // Plain-English user tooltips: no raw API jargon, explicit Recommended guidance
    REQUIRE(content.find("X3DAudioInitialize") == std::string::npos);
    REQUIRE(content.find("channel azimuths") == std::string::npos);
    REQUIRE(content.find("Single 3D Point (Recommended)") != std::string::npos);
    REQUIRE(content.find("Direct Stereo (Recommended)") != std::string::npos);
}

TEST_CASE(Packaging_AllInOneFomodXmlCoversMo2RootBuilderVortexAndMcm) {
    const fs::path infoXml = fs::path(FO4_SOURCE_DIR) / "packaging" / "fomod" / "info.xml";
    const fs::path moduleXml = fs::path(FO4_SOURCE_DIR) / "packaging" / "fomod" / "ModuleConfig.xml";
    REQUIRE(fs::exists(infoXml));
    REQUIRE(fs::exists(moduleXml));

    std::ifstream ifs(moduleXml);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

    // Must cover MO2 Root Builder (Root/ destination), Vortex Engine Injector (root + Data/MCM), and MCM option
    REQUIRE(content.find("destination=\"Root\"") != std::string::npos);
    REQUIRE(content.find("destination=\"Data\\MCM\"") != std::string::npos);
    REQUIRE(content.find("destination=\"MCM\"") != std::string::npos);
    REQUIRE(content.find("Engine Injector") != std::string::npos);
    REQUIRE(content.find("Root Builder") != std::string::npos);
}
