#pragma once

#include "core/types.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace fo4_spatial {

// Lock-free single-writer / multi-reader seqlock for flat POD snapshots.
// Uses atomic 32-bit word storage for strict C++20 data-race freedom.
template <typename T>
class Seqlock {
    static_assert(std::is_trivially_copyable_v<T>, "Seqlock<T> requires trivially copyable T");

public:
    Seqlock() noexcept {
        Store(T{});
    }

    explicit Seqlock(const T& initial) noexcept {
        Store(initial);
    }

    void Store(const T& value) noexcept {
        uint32_t tmp[kWordCount] = {};
        std::memcpy(tmp, &value, sizeof(T));

        const uint64_t seq = seq_.load(std::memory_order_relaxed);
        seq_.store(seq + 1u, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);

        for (size_t i = 0; i < kWordCount; ++i) {
            words_[i].store(tmp[i], std::memory_order_relaxed);
        }

        seq_.store(seq + 2u, std::memory_order_release);
    }

    T Load() const noexcept {
        uint32_t tmp[kWordCount] = {};
        for (;;) {
            const uint64_t s1 = seq_.load(std::memory_order_acquire);
            if ((s1 & 1u) != 0u) {
                continue;
            }
            for (size_t i = 0; i < kWordCount; ++i) {
                tmp[i] = words_[i].load(std::memory_order_relaxed);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint64_t s2 = seq_.load(std::memory_order_relaxed);
            if (s1 == s2) {
                T out{};
                std::memcpy(&out, tmp, sizeof(T));
                return out;
            }
        }
    }

private:
    static constexpr size_t kWordCount = (sizeof(T) + sizeof(uint32_t) - 1) / sizeof(uint32_t);
    std::atomic<uint64_t> seq_{0};
    std::atomic<uint32_t> words_[kWordCount]{};
};

} // namespace fo4_spatial
