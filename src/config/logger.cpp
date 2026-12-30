#include "config/logger.h"
#include "config/ini_config.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <share.h>

namespace fo4_spatial {

namespace {

const char* LevelTag(LogLevel lv) noexcept {
    switch (lv) {
        case LogLevel::Error: return "ERROR";
        case LogLevel::Warn:  return "WARN";
        case LogLevel::Info:  return "INFO";
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Off:
        default:              return "OFF";
    }
}

} // namespace

SessionLogger::~SessionLogger() {
    Close();
}

bool SessionLogger::Open(
    const std::wstring& primaryPath,
    LogLevel level,
    const std::wstring& fallbackDir) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (file_ != nullptr) {
        std::fclose(file_);
        file_ = nullptr;
    }
    level_.store(level, std::memory_order_relaxed);
    activePath_ = ResolveLogPath(primaryPath, fallbackDir);
    if (activePath_.empty()) {
        return false;
    }
    FILE* f = _wfsopen(activePath_.c_str(), L"wb", _SH_DENYWR);
    if (f == nullptr) {
        return false;
    }
    file_ = f;
    bytesWritten_ = 0u;
    capReached_ = false;
    return true;
}

void SessionLogger::Close() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (file_ != nullptr) {
        std::fflush(file_);
        std::fclose(file_);
        file_ = nullptr;
    }
    bytesWritten_ = 0u;
    capReached_ = false;
}

void SessionLogger::SetLevel(LogLevel level) noexcept {
    level_.store(level, std::memory_order_relaxed);
}

LogLevel SessionLogger::Level() const noexcept {
    return level_.load(std::memory_order_relaxed);
}

void SessionLogger::SetMaxBytes(size_t maxBytes) noexcept {
    maxBytes_.store(maxBytes, std::memory_order_relaxed);
}

size_t SessionLogger::MaxBytes() const noexcept {
    return maxBytes_.load(std::memory_order_relaxed);
}

void SessionLogger::Log(LogLevel level, const char* fmt, ...) noexcept {
    if (level == LogLevel::Off || fmt == nullptr) {
        return;
    }
    const LogLevel current = level_.load(std::memory_order_relaxed);
    if (current == LogLevel::Off || static_cast<uint8_t>(level) > static_cast<uint8_t>(current)) {
        return;
    }

    char msgBuf[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
    va_end(args);

    SYSTEMTIME st{};
    GetLocalTime(&st);

    std::lock_guard<std::mutex> lock(mutex_);
    if (file_ == nullptr || capReached_) {
        return;
    }
    const size_t limit = maxBytes_.load(std::memory_order_relaxed);
    if (limit > 0u && bytesWritten_ >= limit) {
        std::fprintf(
            file_,
            "[%02u:%02u:%02u.%03u] [WARN] Log size limit (%zu bytes) reached; further messages suppressed for this session.\n",
            static_cast<unsigned>(st.wHour),
            static_cast<unsigned>(st.wMinute),
            static_cast<unsigned>(st.wSecond),
            static_cast<unsigned>(st.wMilliseconds),
            limit);
        std::fflush(file_);
        capReached_ = true;
        return;
    }
    const int written = std::fprintf(
        file_,
        "[%02u:%02u:%02u.%03u] [%s] %s\n",
        static_cast<unsigned>(st.wHour),
        static_cast<unsigned>(st.wMinute),
        static_cast<unsigned>(st.wSecond),
        static_cast<unsigned>(st.wMilliseconds),
        LevelTag(level),
        msgBuf);
    if (written > 0) {
        bytesWritten_ += static_cast<size_t>(written);
    }
    std::fflush(file_);
}

SessionLogger& GlobalLogger() noexcept {
    static SessionLogger instance;
    return instance;
}

} // namespace fo4_spatial
