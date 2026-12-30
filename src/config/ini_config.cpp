#include "config/ini_config.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fo4_spatial {

namespace {

std::string Trim(std::string s) {
    auto isWs = [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (!s.empty() && isWs(static_cast<unsigned char>(s.front()))) {
        s.erase(s.begin());
    }
    while (!s.empty() && isWs(static_cast<unsigned char>(s.back()))) {
        s.pop_back();
    }
    return s;
}

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

bool TryParseBool(const std::string& val, bool& out) noexcept {
    const std::string low = ToLowerAscii(val);
    if (low == "true" || low == "1" || low == "yes" || low == "on") {
        out = true;
        return true;
    }
    if (low == "false" || low == "0" || low == "no" || low == "off") {
        out = false;
        return true;
    }
    return false;
}

bool TryParseIntStrict(const std::string& val, int64_t& out, int base = 10) noexcept {
    if (val.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const long long parsed = std::strtoll(val.c_str(), &end, base);
    if (errno != 0 || end == val.c_str() || *end != '\0') {
        return false;
    }
    out = static_cast<int64_t>(parsed);
    return true;
}

bool TryParseUIntAutoBase(const std::string& val, uint32_t& out) noexcept {
    if (val.empty() || val[0] == '-') {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed = std::strtoull(val.c_str(), &end, 0);
    if (errno != 0 || end == val.c_str() || *end != '\0' || parsed > 0xFFFFFFFFull) {
        return false;
    }
    out = static_cast<uint32_t>(parsed);
    return true;
}

bool TryParseFloatStrict(const std::string& val, float& out) noexcept {
    if (val.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const float parsed = std::strtof(val.c_str(), &end);
    if (errno != 0 || end == val.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    out = parsed;
    return true;
}

bool TryParseBridgeMode(const std::string& val, BridgeMode& out) noexcept {
    const std::string low = ToLowerAscii(val);
    if (low == "unified" || low == "0") {
        out = BridgeMode::Unified;
        return true;
    }
    if (low == "split" || low == "1") {
        out = BridgeMode::Split;
        return true;
    }
    return false;
}

bool TryParseStereoBedMode(const std::string& val, StereoBedMode& out) noexcept {
    const std::string low = ToLowerAscii(val);
    if (low == "stereo" || low == "0") {
        out = StereoBedMode::Stereo;
        return true;
    }
    if (low == "speakers" || low == "1") {
        out = StereoBedMode::Speakers;
        return true;
    }
    return false;
}

bool TryParseStereoEmitterMode(const std::string& val, StereoEmitterMode& out) noexcept {
    const std::string low = ToLowerAscii(val);
    if (low == "downmix" || low == "0") {
        out = StereoEmitterMode::Downmix;
        return true;
    }
    if (low == "split" || low == "1") {
        out = StereoEmitterMode::Split;
        return true;
    }
    if (low == "bed" || low == "2") {
        out = StereoEmitterMode::Bed;
        return true;
    }
    return false;
}

bool TryParseLogLevel(const std::string& val, LogLevel& out) noexcept {
    const std::string low = ToLowerAscii(val);
    if (low == "off" || low == "0") {
        out = LogLevel::Off;
        return true;
    }
    if (low == "error" || low == "1") {
        out = LogLevel::Error;
        return true;
    }
    if (low == "warn" || low == "warning" || low == "2") {
        out = LogLevel::Warn;
        return true;
    }
    if (low == "info" || low == "3") {
        out = LogLevel::Info;
        return true;
    }
    if (low == "debug" || low == "4") {
        out = LogLevel::Debug;
        return true;
    }
    return false;
}

void ApplyKeyValue(
    const std::string& section,
    const std::string& key,
    const std::string& val,
    BridgeConfig& cfg) noexcept {
    if (section == "general") {
        if (key == "enabled" || key == "benabled") {
            bool b = false;
            if (TryParseBool(val, b)) cfg.enabled = b;
        } else if (key == "mode" || key == "imode") {
            BridgeMode m{};
            if (TryParseBridgeMode(val, m)) cfg.mode = m;
        } else if (key == "stereobedmode" || key == "istereobedmode") {
            StereoBedMode s{};
            if (TryParseStereoBedMode(val, s)) cfg.stereoBedMode = s;
        } else if (key == "maxdynamicobjects" || key == "imaxdynamicobjects") {
            int64_t n = 0;
            if (TryParseIntStrict(val, n) && n >= 1 && n <= static_cast<int64_t>(kMaxDynamicSlots)) {
                cfg.maxDynamicObjects = static_cast<uint32_t>(n);
            }
        } else if (key == "distancescale" || key == "fdistancescale") {
            float f = 0.0f;
            if (TryParseFloatStrict(val, f) && f >= 0.0f && f <= 10.0f) {
                cfg.distanceScale = f;
            }
        } else if (key == "stereoemittermode" || key == "istereoemittermode") {
            StereoEmitterMode m{};
            if (TryParseStereoEmitterMode(val, m)) cfg.stereoEmitterMode = m;
        } else if (key == "bypasseffectsubmixes" || key == "bbypasseffectsubmixes") {
            bool b = false;
            if (TryParseBool(val, b)) cfg.bypassEffectSubmixes = b;
        } else if (key == "togglehotkey") {
            uint32_t vk = 0;
            if (TryParseUIntAutoBase(val, vk) && vk <= 0xFFu) {
                cfg.toggleHotkey = vk;
            }
        } else if (key == "togglehotkeyshift") {
            bool b = false;
            if (TryParseBool(val, b)) cfg.toggleHotkeyShift = b;
        }
    } else if (section == "logging") {
        if (key == "level" || key == "iloglevel") {
            LogLevel lv{};
            if (TryParseLogLevel(val, lv)) cfg.logLevel = lv;
        }
    }
}

} // namespace

bool OverlayIniFile(const std::wstring& iniPath, BridgeConfig& inOutConfig) noexcept {
    if (iniPath.empty()) {
        return false;
    }
    try {
        std::ifstream ifs(std::filesystem::path(iniPath), std::ios::binary);
        if (!ifs.is_open()) {
            return false;
        }

        std::string section;
        std::string line;
        bool firstLine = true;
        while (std::getline(ifs, line)) {
            if (firstLine) {
                firstLine = false;
                if (line.size() >= 3 &&
                    static_cast<unsigned char>(line[0]) == 0xEF &&
                    static_cast<unsigned char>(line[1]) == 0xBB &&
                    static_cast<unsigned char>(line[2]) == 0xBF) {
                    line.erase(0, 3);
                }
            }

            const size_t commentPos = line.find_first_of(";#");
            if (commentPos != std::string::npos) {
                line.erase(commentPos);
            }
            line = Trim(std::move(line));
            if (line.empty()) {
                continue;
            }

            if (line.front() == '[' && line.back() == ']' && line.size() >= 2) {
                section = ToLowerAscii(Trim(line.substr(1, line.size() - 2)));
                continue;
            }

            const size_t eqPos = line.find('=');
            if (eqPos == std::string::npos) {
                continue;
            }
            const std::string key = ToLowerAscii(Trim(line.substr(0, eqPos)));
            const std::string val = Trim(line.substr(eqPos + 1));
            if (!key.empty()) {
                ApplyKeyValue(section, key, val, inOutConfig);
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

BridgeConfig LoadBridgeConfig(
    const std::wstring& rootIniPath,
    const std::wstring& mcmIniPath) noexcept {
    BridgeConfig cfg{};
    OverlayIniFile(rootIniPath, cfg);
    if (!mcmIniPath.empty()) {
        OverlayIniFile(mcmIniPath, cfg);
    }
    return cfg;
}

std::wstring ResolveLogPath(
    const std::wstring& primaryPath,
    const std::wstring& fallbackDir) noexcept {
    if (!primaryPath.empty()) {
        HANDLE h = CreateFileW(
            primaryPath.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ,
            nullptr,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            return primaryPath;
        }
    }

    try {
        std::filesystem::path dir;
        if (!fallbackDir.empty()) {
            dir = std::filesystem::path(fallbackDir);
        } else {
            wchar_t localAppData[MAX_PATH] = {};
            const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
            if (len > 0 && len < MAX_PATH) {
                dir = std::filesystem::path(localAppData) / L"x3daudio1_7_spatial";
            } else {
                wchar_t tempPath[MAX_PATH] = {};
                GetTempPathW(MAX_PATH, tempPath);
                dir = std::filesystem::path(tempPath) / L"x3daudio1_7_spatial";
            }
        }
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return (dir / L"x3daudio1_7_spatial.log").wstring();
    } catch (...) {
        return primaryPath;
    }
}

ConfigWatcher::FileStamp ConfigWatcher::QueryStamp(const std::wstring& path) noexcept {
    FileStamp stamp{};
    if (path.empty()) {
        return stamp;
    }
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        stamp.exists = true;
        stamp.writeTime = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
            static_cast<uint64_t>(data.ftLastWriteTime.dwLowDateTime);
        stamp.fileSize = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) |
            static_cast<uint64_t>(data.nFileSizeLow);
    }
    return stamp;
}

void ConfigWatcher::Initialize(
    const std::wstring& rootIniPath,
    const std::wstring& mcmIniPath) noexcept {
    rootIniPath_ = rootIniPath;
    mcmIniPath_ = mcmIniPath;
    rootStamp_ = QueryStamp(rootIniPath_);
    mcmStamp_ = QueryStamp(mcmIniPath_);
    currentConfig_ = LoadBridgeConfig(rootIniPath_, mcmIniPath_);
}

bool ConfigWatcher::PollIfChanged(
    BridgeConfig& outConfig,
    bool& outRequiresStreamRebuild) noexcept {
    outRequiresStreamRebuild = false;

    const FileStamp newRoot = QueryStamp(rootIniPath_);
    const FileStamp newMcm = QueryStamp(mcmIniPath_);
    if (newRoot == rootStamp_ && newMcm == mcmStamp_) {
        return false;
    }

    rootStamp_ = newRoot;
    mcmStamp_ = newMcm;

    const BridgeConfig reloaded = LoadBridgeConfig(rootIniPath_, mcmIniPath_);
    outRequiresStreamRebuild =
        (reloaded.mode != currentConfig_.mode) ||
        (reloaded.stereoBedMode != currentConfig_.stereoBedMode);
    currentConfig_ = reloaded;
    outConfig = reloaded;
    return true;
}

} // namespace fo4_spatial
