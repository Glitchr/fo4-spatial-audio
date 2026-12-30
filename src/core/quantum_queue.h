#pragma once

#include "core/types.h"

#include <atomic>
#include <cstdint>
#include <memory>

namespace fo4_spatial {

constexpr uint32_t kQuantumRingCapacity = 6;
constexpr uint32_t kUnderrunFadeSamples = 144; // 3.0 ms at 48000 Hz

struct DynamicVoiceFrame {
    uint64_t voiceId = 0;
    Vec3 posRH = {};
    uint32_t frameCount = 0;
    float samples[kMaxQuantumFrames] = {};
};

// Heap-allocated packet representing one XAudio2 processing quantum.
// Never stack-allocate (~560 KB).
struct QuantumPacket {
    uint32_t frameCount = 0;
    uint32_t bedChannels = 0;
    float bed[kMaxBedChannels][kMaxQuantumFrames] = {};
    uint32_t voiceCount = 0;
    DynamicVoiceFrame voices[kMaxDynamicSlots] = {};

    void ResetForQuantum(uint32_t frames, uint32_t bedCh) noexcept;
};

// Lock-free SPSC ring buffer of QuantumPackets (heap-allocated once at construction).
class QuantumRingBuffer {
public:
    QuantumRingBuffer();
    ~QuantumRingBuffer() = default;

    QuantumRingBuffer(const QuantumRingBuffer&) = delete;
    QuantumRingBuffer& operator=(const QuantumRingBuffer&) = delete;

    // Producer (XAudio2 audio thread): acquires next free slot or nullptr if full.
    QuantumPacket* AcquireWriteSlot() noexcept;
    void CommitWrite() noexcept;

    // Consumer (Spatial Audio render thread): peeks head slot or nullptr if empty.
    const QuantumPacket* PeekRead() const noexcept;
    void ConsumeRead() noexcept;

    uint32_t AvailableCount() const noexcept;
    uint64_t DroppedCount() const noexcept;

    // Call only when both producer and consumer are stopped/quiescent.
    void Reset() noexcept;

private:
    std::unique_ptr<QuantumPacket[]> slots_;
    std::atomic<uint64_t> writeSeq_{0};
    uint8_t padWrite_[56]{};
    std::atomic<uint64_t> readSeq_{0};
    uint8_t padRead_[56]{};
    std::atomic<uint64_t> droppedCount_{0};
};

struct PulledVoiceBlock {
    uint64_t voiceId = 0;
    Vec3 posRH = {};
    float samples[kMaxQuantumFrames] = {};
};

// Heap-allocated output block for arbitrary frameCount pulls.
struct PulledSpatialBlock {
    uint32_t frameCount = 0;
    uint32_t bedChannels = 0;
    float bed[kMaxBedChannels][kMaxQuantumFrames] = {};
    uint32_t voiceCount = 0;
    PulledVoiceBlock voices[kMaxDynamicSlots] = {};
};

// Render-thread sample-level FIFO with arbitrary frameCount re-chunking,
// mid-pull voice start/end zero-padding, 3ms underrun fade, and uniform adaptive slip.
class SpatialSampleFifo {
public:
    SpatialSampleFifo() = default;

    void Reset() noexcept;

    // Pulls `requestedFrames` (clamped to kMaxQuantumFrames) from `ring` into `out`.
    // Returns true if real audio frames were consumed, false if fully in underrun.
    bool Pull(QuantumRingBuffer& ring, uint32_t requestedFrames, PulledSpatialBlock& out) noexcept;

    uint64_t TotalSlippedFrames() const noexcept { return totalSlippedFrames_; }
    uint64_t UnderrunCount() const noexcept { return underrunCount_; }
    bool IsInUnderrun() const noexcept { return inUnderrun_; }

private:
    struct LastVoiceTail {
        uint64_t voiceId = 0;
        Vec3 posRH = {};
        float sample = 0.0f;
    };

    void ApplyUnderrunFade(uint32_t startOutPos, uint32_t endOutPos, PulledSpatialBlock& out) noexcept;
    void AdvanceUniformSlip(QuantumRingBuffer& ring, uint32_t slipFrames) noexcept;

    uint32_t headOffset_ = 0;
    uint32_t lastBedChannels_ = 2;
    float lastBedSamples_[kMaxBedChannels] = {};
    uint32_t lastVoiceCount_ = 0;
    LastVoiceTail lastVoices_[kMaxDynamicSlots] = {};
    uint32_t underrunFadePos_ = kUnderrunFadeSamples;
    bool inUnderrun_ = true;
    bool slipping_ = false;
    uint64_t totalSlippedFrames_ = 0;
    uint64_t underrunCount_ = 0;
};

} // namespace fo4_spatial
