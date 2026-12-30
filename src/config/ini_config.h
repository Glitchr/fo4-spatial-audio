#pragma once

#include "core/types.h"

#include <cstdint>
#include <string>

namespace fo4_spatial {

// Overlays keys from a single INI file (supports both root clean keys and MCM typed keys).
// Returns true if the file was opened and parsed. Malformed/out-of-range values are ignored per key.
bool OverlayIniFile(const std::wstring& iniPath, BridgeConfig& inOutConfig) noexcept;

// Loads defaults -> overlays rootIniPath -> overlays mcmIniPath (MCM wins when present).
BridgeConfig LoadBridgeConfig(
    const std::wstring& rootIniPath,
    const std::wstring& mcmIniPath = L"") noexcept;

// Resolves a writable log file path: tries `primaryPath` first, falls back to
// `fallbackDir\x3daudio1_7_spatial.log` (or `%LOCALAPPDATA%\x3daudio1_7_spatial\x3daudio1_7_spatial.log`).
std::wstring ResolveLogPath(
    const std::wstring& primaryPath,
    const std::wstring& fallbackDir = L"") noexcept;

// Lightweight mtime-based hot-reload watcher (uses GetFileAttributesExW; safe on background thread).
class ConfigWatcher {
public:
    ConfigWatcher() = default;

    void Initialize(const std::wstring& rootIniPath, const std::wstring& mcmIniPath = L"") noexcept;

    const BridgeConfig& Current() const noexcept { return currentConfig_; }

    // Polls file metadata; returns true iff either INI changed on disk.
    // Sets `outRequiresStreamRebuild` when Mode or StereoBedMode changed.
    bool PollIfChanged(BridgeConfig& outConfig, bool& outRequiresStreamRebuild) noexcept;

private:
    struct FileStamp {
        bool exists = false;
        uint64_t writeTime = 0;
        uint64_t fileSize = 0;

        bool operator==(const FileStamp& o) const noexcept {
            return exists == o.exists && writeTime == o.writeTime && fileSize == o.fileSize;
        }
        bool operator!=(const FileStamp& o) const noexcept { return !(*this == o); }
    };

    static FileStamp QueryStamp(const std::wstring& path) noexcept;

    std::wstring rootIniPath_;
    std::wstring mcmIniPath_;
    FileStamp rootStamp_{};
    FileStamp mcmStamp_{};
    BridgeConfig currentConfig_{};
};

} // namespace fo4_spatial
