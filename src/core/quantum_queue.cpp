#include "core/quantum_queue.h"

#include <algorithm>
#include <cstring>

namespace fo4_spatial {

void QuantumPacket::ResetForQuantum(uint32_t frames, uint32_t bedCh) noexcept {
    frameCount = std::min(frames, kMaxQuantumFrames);
    bedChannels = std::min(bedCh, kMaxBedChannels);
    voiceCount = 0u;
    for (uint32_t ch = 0; ch < bedChannels; ++ch) {
        std::memset(bed[ch], 0, static_cast<size_t>(frameCount) * sizeof(float));
    }
}

QuantumRingBuffer::QuantumRingBuffer()
    : slots_(std::make_unique<QuantumPacket[]>(kQuantumRingCapacity)) {}

QuantumPacket* QuantumRingBuffer::AcquireWriteSlot() noexcept {
    const uint64_t w = writeSeq_.load(std::memory_order_relaxed);
    const uint64_t r = readSeq_.load(std::memory_order_acquire);
    if ((w - r) >= kQuantumRingCapacity) {
        droppedCount_.fetch_add(1u, std::memory_order_relaxed);
        return nullptr;
    }
    return &slots_[w % kQuantumRingCapacity];
}

void QuantumRingBuffer::CommitWrite() noexcept {
    const uint64_t w = writeSeq_.load(std::memory_order_relaxed);
    writeSeq_.store(w + 1u, std::memory_order_release);
}

const QuantumPacket* QuantumRingBuffer::PeekRead() const noexcept {
    const uint64_t r = readSeq_.load(std::memory_order_relaxed);
    const uint64_t w = writeSeq_.load(std::memory_order_acquire);
    if (r >= w) {
        return nullptr;
    }
    return &slots_[r % kQuantumRingCapacity];
}

void QuantumRingBuffer::ConsumeRead() noexcept {
    const uint64_t r = readSeq_.load(std::memory_order_relaxed);
    readSeq_.store(r + 1u, std::memory_order_release);
}

uint32_t QuantumRingBuffer::AvailableCount() const noexcept {
    const uint64_t w = writeSeq_.load(std::memory_order_acquire);
    const uint64_t r = readSeq_.load(std::memory_order_acquire);
    return (w >= r) ? static_cast<uint32_t>(w - r) : 0u;
}

uint64_t QuantumRingBuffer::DroppedCount() const noexcept {
    return droppedCount_.load(std::memory_order_relaxed);
}

void QuantumRingBuffer::Reset() noexcept {
    writeSeq_.store(0u, std::memory_order_relaxed);
    readSeq_.store(0u, std::memory_order_relaxed);
    droppedCount_.store(0u, std::memory_order_relaxed);
}

void SpatialSampleFifo::Reset() noexcept {
    headOffset_ = 0u;
    lastBedChannels_ = 2u;
    std::memset(lastBedSamples_, 0, sizeof(lastBedSamples_));
    lastVoiceCount_ = 0u;
    underrunFadePos_ = kUnderrunFadeSamples;
    inUnderrun_ = true;
    slipping_ = false;
    totalSlippedFrames_ = 0u;
    underrunCount_ = 0u;
}

void SpatialSampleFifo::AdvanceUniformSlip(QuantumRingBuffer& ring, uint32_t slipFrames) noexcept {
    while (slipFrames > 0u) {
        const QuantumPacket* pkt = ring.PeekRead();
        if (pkt == nullptr) {
            break;
        }
        const uint32_t rem = (headOffset_ < pkt->frameCount) ? (pkt->frameCount - headOffset_) : 0u;
        if (rem == 0u) {
            ring.ConsumeRead();
            headOffset_ = 0u;
            continue;
        }
        const uint32_t skip = std::min(slipFrames, rem);
        headOffset_ += skip;
        slipFrames -= skip;
        totalSlippedFrames_ += skip;
        if (headOffset_ >= pkt->frameCount) {
            ring.ConsumeRead();
            headOffset_ = 0u;
        }
    }
}

void SpatialSampleFifo::ApplyUnderrunFade(
    uint32_t startOutPos,
    uint32_t endOutPos,
    PulledSpatialBlock& out) noexcept {
    if (out.bedChannels == 0u) {
        out.bedChannels = lastBedChannels_;
    }

    const bool needVoiceFade = (underrunFadePos_ < kUnderrunFadeSamples);
    uint32_t voiceSlotMap[kMaxDynamicSlots] = {};
    uint32_t mappedVoiceCount = 0u;

    if (needVoiceFade) {
        for (uint32_t lv = 0; lv < lastVoiceCount_; ++lv) {
            const uint64_t vid = lastVoices_[lv].voiceId;
            uint32_t dstIdx = kMaxDynamicSlots;
            for (uint32_t ov = 0; ov < out.voiceCount; ++ov) {
                if (out.voices[ov].voiceId == vid) {
                    dstIdx = ov;
                    break;
                }
            }
            if (dstIdx == kMaxDynamicSlots && out.voiceCount < kMaxDynamicSlots) {
                dstIdx = out.voiceCount++;
                out.voices[dstIdx].voiceId = vid;
                out.voices[dstIdx].posRH = lastVoices_[lv].posRH;
                std::memset(out.voices[dstIdx].samples, 0, static_cast<size_t>(out.frameCount) * sizeof(float));
            }
            if (dstIdx < kMaxDynamicSlots) {
                voiceSlotMap[mappedVoiceCount++] = dstIdx;
            }
        }
    }

    for (uint32_t i = startOutPos; i < endOutPos; ++i) {
        float gain = 0.0f;
        if (underrunFadePos_ < kUnderrunFadeSamples) {
            gain = 1.0f - static_cast<float>(underrunFadePos_ + 1u) / static_cast<float>(kUnderrunFadeSamples);
            ++underrunFadePos_;
        }

        for (uint32_t ch = 0; ch < out.bedChannels; ++ch) {
            out.bed[ch][i] = lastBedSamples_[ch] * gain;
        }
        if (needVoiceFade) {
            for (uint32_t m = 0; m < mappedVoiceCount; ++m) {
                const uint32_t dstIdx = voiceSlotMap[m];
                out.voices[dstIdx].samples[i] = lastVoices_[m].sample * gain;
            }
        }
    }

    if (underrunFadePos_ >= kUnderrunFadeSamples) {
        std::memset(lastBedSamples_, 0, sizeof(lastBedSamples_));
        lastVoiceCount_ = 0u;
    }
}

bool SpatialSampleFifo::Pull(
    QuantumRingBuffer& ring,
    uint32_t requestedFrames,
    PulledSpatialBlock& out) noexcept {
    const uint32_t targetFrames = std::min(requestedFrames, kMaxQuantumFrames);
    out.frameCount = targetFrames;
    out.bedChannels = 0u;
    out.voiceCount = 0u;

    if (targetFrames == 0u) {
        return false;
    }

    // Adaptive overrun slip when queue depth exceeds 3 quanta; hysteresis back to 2 quanta.
    const uint32_t avail = ring.AvailableCount();
    if (avail > 3u) {
        slipping_ = true;
    } else if (avail <= 2u) {
        slipping_ = false;
    }

    if (slipping_) {
        uint32_t slipFrames = 8u;
        if (avail >= 5u) {
            slipFrames = 48u;
        } else if (avail == 4u) {
            slipFrames = 24u;
        }
        AdvanceUniformSlip(ring, slipFrames);
    }

    uint32_t outPos = 0u;
    bool consumedReal = false;

    while (outPos < targetFrames) {
        const QuantumPacket* pkt = ring.PeekRead();
        if (pkt == nullptr) {
            break;
        }

        const uint32_t pktFrames = std::min(pkt->frameCount, kMaxQuantumFrames);
        if (headOffset_ >= pktFrames) {
            ring.ConsumeRead();
            headOffset_ = 0u;
            continue;
        }

        const uint32_t take = std::min(targetFrames - outPos, pktFrames - headOffset_);
        const uint32_t pktBedCh = std::min(pkt->bedChannels, kMaxBedChannels);

        if (pktBedCh > out.bedChannels) {
            for (uint32_t ch = out.bedChannels; ch < pktBedCh; ++ch) {
                if (outPos > 0u) {
                    std::memset(out.bed[ch], 0, static_cast<size_t>(outPos) * sizeof(float));
                }
            }
            out.bedChannels = pktBedCh;
        }

        for (uint32_t ch = 0; ch < out.bedChannels; ++ch) {
            if (ch < pktBedCh) {
                std::memcpy(
                    out.bed[ch] + outPos,
                    pkt->bed[ch] + headOffset_,
                    static_cast<size_t>(take) * sizeof(float));
            } else {
                std::memset(out.bed[ch] + outPos, 0, static_cast<size_t>(take) * sizeof(float));
            }
        }

        const uint32_t pktVoices = std::min(pkt->voiceCount, kMaxDynamicSlots);
        for (uint32_t v = 0; v < pktVoices; ++v) {
            const DynamicVoiceFrame& src = pkt->voices[v];
            uint32_t dstIdx = kMaxDynamicSlots;
            for (uint32_t ov = 0; ov < out.voiceCount; ++ov) {
                if (out.voices[ov].voiceId == src.voiceId) {
                    dstIdx = ov;
                    break;
                }
            }
            if (dstIdx == kMaxDynamicSlots) {
                if (out.voiceCount >= kMaxDynamicSlots) {
                    continue;
                }
                dstIdx = out.voiceCount++;
                out.voices[dstIdx].voiceId = src.voiceId;
                out.voices[dstIdx].posRH = src.posRH;
                std::memset(out.voices[dstIdx].samples, 0, static_cast<size_t>(targetFrames) * sizeof(float));
            }

            PulledVoiceBlock& dst = out.voices[dstIdx];
            dst.posRH = src.posRH;
            if (headOffset_ < src.frameCount) {
                const uint32_t copyN = std::min(take, src.frameCount - headOffset_);
                std::memcpy(
                    dst.samples + outPos,
                    src.samples + headOffset_,
                    static_cast<size_t>(copyN) * sizeof(float));
            }
        }

        consumedReal = true;
        inUnderrun_ = false;
        underrunFadePos_ = 0u;
        headOffset_ += take;
        outPos += take;

        if (headOffset_ >= pktFrames) {
            ring.ConsumeRead();
            headOffset_ = 0u;
        }
    }

    if (consumedReal && outPos > 0u) {
        lastBedChannels_ = (out.bedChannels > 0u) ? out.bedChannels : lastBedChannels_;
        for (uint32_t ch = 0; ch < lastBedChannels_; ++ch) {
            lastBedSamples_[ch] = out.bed[ch][outPos - 1u];
        }
        lastVoiceCount_ = out.voiceCount;
        for (uint32_t v = 0; v < out.voiceCount; ++v) {
            lastVoices_[v].voiceId = out.voices[v].voiceId;
            lastVoices_[v].posRH = out.voices[v].posRH;
            lastVoices_[v].sample = out.voices[v].samples[outPos - 1u];
        }
    }

    if (outPos < targetFrames) {
        inUnderrun_ = true;
        ++underrunCount_;
        ApplyUnderrunFade(outPos, targetFrames, out);
    }

    return consumedReal;
}

} // namespace fo4_spatial
