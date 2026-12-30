#pragma once

#include "core/quantum_queue.h"

#include <atomic>
#include <cstdint>

namespace fo4_spatial {

// Shared lock-free realtime staging bridge owned by WrappedIXAudio2.
// BeginQuantum / ActivePacket / CommitQuantum are called strictly on XAudio2's
// single realtime audio thread (OnProcessingPassStart -> IXAPO::Process -> OnProcessingPassEnd).
class QuantumStagingContext {
public:
    explicit QuantumStagingContext(QuantumRingBuffer* ring = nullptr) noexcept
        : ring_(ring) {}

    void SetRingBuffer(QuantumRingBuffer* ring) noexcept { ring_ = ring; }
    QuantumRingBuffer* RingBuffer() const noexcept { return ring_; }

    void SetSpatialCaptureEnabled(bool enabled) noexcept {
        spatialCaptureEnabled_.store(enabled, std::memory_order_release);
    }
    bool IsSpatialCaptureEnabled() const noexcept {
        return spatialCaptureEnabled_.load(std::memory_order_acquire);
    }

    void SetUnifiedMuteActive(bool active) noexcept {
        unifiedMuteActive_.store(active, std::memory_order_release);
    }
    bool IsUnifiedMuteActive() const noexcept {
        return unifiedMuteActive_.load(std::memory_order_acquire);
    }

    // Audio thread only: acquires a fresh packet from the SPSC ring for the current quantum.
    void BeginQuantum(uint32_t defaultFrames, uint32_t defaultBedChannels) noexcept {
        activePacket_ = nullptr;
        if (ring_ == nullptr || !IsSpatialCaptureEnabled()) {
            return;
        }
        QuantumPacket* pkt = ring_->AcquireWriteSlot();
        if (pkt != nullptr) {
            pkt->ResetForQuantum(defaultFrames, defaultBedChannels);
            activePacket_ = pkt;
        }
    }

    // Audio thread only (or unit test injection): sets/gets current staging packet.
    void SetActivePacketForTest(QuantumPacket* pkt) noexcept { activePacket_ = pkt; }
    QuantumPacket* ActivePacket() const noexcept { return activePacket_; }

    // Audio thread only: publishes the staged packet into the SPSC ring.
    void CommitQuantum() noexcept {
        if (activePacket_ != nullptr && ring_ != nullptr) {
            ring_->CommitWrite();
            activePacket_ = nullptr;
        }
    }

private:
    QuantumRingBuffer* ring_ = nullptr;
    QuantumPacket* activePacket_ = nullptr;
    std::atomic<bool> spatialCaptureEnabled_{false};
    std::atomic<bool> unifiedMuteActive_{false};
};

} // namespace fo4_spatial
