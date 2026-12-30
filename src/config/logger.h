#pragma once

#include "core/types.h"

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>

namespace fo4_spatial {

// Lock-safe session logger (control/render threads only — never call on XAudio2 audio thread).
class SessionLogger {
public:
    SessionLogger() = default;
    ~SessionLogger();

    SessionLogger(const SessionLogger&) = delete;
    SessionLogger& operator=(const SessionLogger&) = delete;

    bool Open(const std::wstring& primaryPath, LogLevel level, const std::wstring& fallbackDir = L"") noexcept;
    void Close() noexcept;

    void SetLevel(LogLevel level) noexcept;
    LogLevel Level() const noexcept;
    const std::wstring& ActivePath() const noexcept { return activePath_; }

    void Log(LogLevel level, const char* fmt, ...) noexcept;

private:
    std::mutex mutex_;
    std::atomic<LogLevel> level_{LogLevel::Info};
    FILE* file_ = nullptr;
    std::wstring activePath_;
};

SessionLogger& GlobalLogger() noexcept;

} // namespace fo4_spatial
