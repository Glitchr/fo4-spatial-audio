#include "test_framework.h"
#include "core/quantum_queue.h"
#include "core/voice_snapshot.h"

#include <atomic>
#include <cmath>
#include <memory>
#include <thread>

using namespace fo4_spatial;

TEST_CASE(Seqlock_ConcurrentWriterReaderZeroTornReads) {
    Seqlock<VoiceSnapshot> lock;
    std::atomic<bool> done{false};
    std::atomic<bool> sawTorn{false};
    std::atomic<uint64_t> reads{0};

    constexpr uint64_t kIterations = 100000;

    std::thread reader([&]() {
        while (!done.load(std::memory_order_acquire)) {
            VoiceSnapshot s = lock.Load();
            if (s.voiceId > 0) {
                float expected = static_cast<float>(s.voiceId & 0xFFFFu);
                if (s.channelPosRH[0].x != expected ||
                    s.channelPosRH[0].y != expected * 2.0f ||
                    s.channelPosRH[0].z != -expected ||
                    s.channelGain[0] != expected * 0.5f) {
                    sawTorn.store(true, std::memory_order_release);
                    return;
                }
                reads.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });

    for (uint64_t i = 1; i <= kIterations; ++i) {
        VoiceSnapshot s{};
        float v = static_cast<float>(i & 0xFFFFu);
        s.voiceId = i;
        s.promoted = true;
        s.channelPosRH[0] = {v, v * 2.0f, -v};
        s.channelGain[0] = v * 0.5f;
        lock.Store(s);
    }
    done.store(true, std::memory_order_release);
    reader.join();

    REQUIRE(!sawTorn.load());
    VoiceSnapshot finalSnap = lock.Load();
    REQUIRE_EQ(finalSnap.voiceId, kIterations);
    REQUIRE(finalSnap.promoted);
}

TEST_CASE(QuantumRingBuffer_ConcurrentSpscExactOrder) {
    QuantumRingBuffer ring;
    constexpr uint32_t kTotalPackets = 200;
    std::atomic<bool> producerFailed{false};
    std::atomic<bool> consumerFailed{false};
    std::atomic<uint32_t> consumedCount{0};

    std::thread producer([&]() {
        for (uint32_t seq = 0; seq < kTotalPackets; ++seq) {
            QuantumPacket* pkt = nullptr;
            int tries = 0;
            while ((pkt = ring.AcquireWriteSlot()) == nullptr && ++tries < 50000) {
                std::this_thread::yield();
            }
            if (pkt == nullptr) {
                producerFailed.store(true, std::memory_order_release);
                return;
            }
            pkt->ResetForQuantum(480, 2);
            for (uint32_t i = 0; i < 480; ++i) {
                pkt->bed[0][i] = static_cast<float>(seq * 480 + i);
                pkt->bed[1][i] = -static_cast<float>(seq * 480 + i);
            }
            pkt->voiceCount = 1;
            pkt->voices[0].voiceId = seq + 1;
            pkt->voices[0].frameCount = 480;
            pkt->voices[0].samples[0] = static_cast<float>(seq);
            ring.CommitWrite();
        }
    });

    std::thread consumer([&]() {
        for (uint32_t seq = 0; seq < kTotalPackets; ++seq) {
            const QuantumPacket* pkt = nullptr;
            int tries = 0;
            while ((pkt = ring.PeekRead()) == nullptr && ++tries < 50000) {
                if (producerFailed.load(std::memory_order_acquire)) {
                    return;
                }
                std::this_thread::yield();
            }
            if (pkt == nullptr) {
                consumerFailed.store(true, std::memory_order_release);
                return;
            }
            if (pkt->frameCount != 480 || pkt->bedChannels != 2 || pkt->voiceCount != 1 ||
                pkt->voices[0].voiceId != seq + 1 ||
                pkt->bed[0][0] != static_cast<float>(seq * 480) ||
                pkt->bed[0][479] != static_cast<float>(seq * 480 + 479)) {
                consumerFailed.store(true, std::memory_order_release);
            }
            ring.ConsumeRead();
            consumedCount.fetch_add(1, std::memory_order_relaxed);
        }
    });

    producer.join();
    consumer.join();

    REQUIRE(!producerFailed.load());
    REQUIRE(!consumerFailed.load());
    REQUIRE_EQ(consumedCount.load(), kTotalPackets);
    REQUIRE_EQ(ring.AvailableCount(), 0u);
}

TEST_CASE(SpatialSampleFifo_ArbitraryFrameCountAndMidPullVoiceTransitions) {
    QuantumRingBuffer ring;
    SpatialSampleFifo fifo;
    auto block = std::make_unique<PulledSpatialBlock>();

    // Packet 1 (480 frames): Voice A (id=101) active, Voice B absent
    QuantumPacket* p1 = ring.AcquireWriteSlot();
    REQUIRE(p1 != nullptr);
    p1->ResetForQuantum(480, 2);
    for (uint32_t i = 0; i < 480; ++i) {
        p1->bed[0][i] = static_cast<float>(i + 1);
        p1->bed[1][i] = static_cast<float>(i + 1) * 0.5f;
    }
    p1->voiceCount = 1;
    p1->voices[0].voiceId = 101;
    p1->voices[0].posRH = {1.0f, 0.0f, -2.0f};
    p1->voices[0].frameCount = 480;
    for (uint32_t i = 0; i < 480; ++i) {
        p1->voices[0].samples[i] = 0.25f + static_cast<float>(i) * 0.001f;
    }
    ring.CommitWrite();

    // Packet 2 (480 frames): Voice A ended, Voice B (id=202) started
    QuantumPacket* p2 = ring.AcquireWriteSlot();
    REQUIRE(p2 != nullptr);
    p2->ResetForQuantum(480, 2);
    for (uint32_t i = 0; i < 480; ++i) {
        p2->bed[0][i] = static_cast<float>(480 + i + 1);
        p2->bed[1][i] = static_cast<float>(480 + i + 1) * 0.5f;
    }
    p2->voiceCount = 1;
    p2->voices[0].voiceId = 202;
    p2->voices[0].posRH = {-3.0f, 1.5f, -1.0f};
    p2->voices[0].frameCount = 480;
    for (uint32_t i = 0; i < 480; ++i) {
        p2->voices[0].samples[i] = -0.5f - static_cast<float>(i) * 0.001f;
    }
    ring.CommitWrite();

    // Pull a single 512-frame block spanning packet 1 (480) + packet 2 (32)
    bool ok = fifo.Pull(ring, 512, *block);
    REQUIRE(ok);
    REQUIRE_EQ(block->frameCount, 512u);
    REQUIRE_EQ(block->bedChannels, 2u);
    REQUIRE_EQ(block->voiceCount, 2u);

    // Bed must be completely continuous across all 512 frames
    for (uint32_t i = 0; i < 512; ++i) {
        REQUIRE_NEAR(block->bed[0][i], static_cast<float>(i + 1), 1e-5f);
        REQUIRE_NEAR(block->bed[1][i], static_cast<float>(i + 1) * 0.5f, 1e-5f);
    }

    const PulledVoiceBlock* vA = nullptr;
    const PulledVoiceBlock* vB = nullptr;
    for (uint32_t v = 0; v < block->voiceCount; ++v) {
        if (block->voices[v].voiceId == 101) vA = &block->voices[v];
        if (block->voices[v].voiceId == 202) vB = &block->voices[v];
    }
    REQUIRE(vA != nullptr);
    REQUIRE(vB != nullptr);

    // Voice A: exact 480 samples then 32 zero-padded suffix frames
    for (uint32_t i = 0; i < 480; ++i) {
        REQUIRE_NEAR(vA->samples[i], 0.25f + static_cast<float>(i) * 0.001f, 1e-5f);
    }
    for (uint32_t i = 480; i < 512; ++i) {
        REQUIRE_NEAR(vA->samples[i], 0.0f, 1e-6f);
    }

    // Voice B: 480 zero-padded prefix frames then exact 32 samples
    for (uint32_t i = 0; i < 480; ++i) {
        REQUIRE_NEAR(vB->samples[i], 0.0f, 1e-6f);
    }
    for (uint32_t i = 0; i < 32; ++i) {
        REQUIRE_NEAR(vB->samples[480 + i], -0.5f - static_cast<float>(i) * 0.001f, 1e-5f);
    }

    // Re-chunk remaining 448 frames with 320 + 128 -> verify 320 and 256 frame sizes work too
    REQUIRE(fifo.Pull(ring, 320, *block));
    REQUIRE_EQ(block->frameCount, 320u);
    REQUIRE_NEAR(block->bed[0][0], 513.0f, 1e-5f);
    REQUIRE_EQ(block->voiceCount, 1u);
    REQUIRE_EQ(block->voices[0].voiceId, 202ull);
    REQUIRE_NEAR(block->voices[0].samples[0], -0.5f - 32.0f * 0.001f, 1e-5f);
}

TEST_CASE(SpatialSampleFifo_UnderrunEmits3MsFadeToSilence) {
    QuantumRingBuffer ring;
    SpatialSampleFifo fifo;
    auto block = std::make_unique<PulledSpatialBlock>();

    // Push 1 packet with constant 0.8f on bed ch0 and 0.6f on voice 7
    QuantumPacket* p1 = ring.AcquireWriteSlot();
    REQUIRE(p1 != nullptr);
    p1->ResetForQuantum(480, 2);
    for (uint32_t i = 0; i < 480; ++i) {
        p1->bed[0][i] = 0.8f;
        p1->bed[1][i] = 0.4f;
    }
    p1->voiceCount = 1;
    p1->voices[0].voiceId = 7;
    p1->voices[0].frameCount = 480;
    for (uint32_t i = 0; i < 480; ++i) {
        p1->voices[0].samples[i] = 0.6f;
    }
    ring.CommitWrite();

    REQUIRE(fifo.Pull(ring, 480, *block));
    REQUIRE(!fifo.IsInUnderrun());

    // Producer pauses -> next 480-frame pull enters underrun with 144-sample (3 ms) fade
    bool hadAudio = fifo.Pull(ring, 480, *block);
    REQUIRE(!hadAudio);
    REQUIRE(fifo.IsInUnderrun());
    REQUIRE_EQ(fifo.UnderrunCount(), 1ull);
    REQUIRE_EQ(block->frameCount, 480u);

    // Sample 0 should be close to 0.8f, midpoint (~72) near 0.4f, sample >= 144 exact 0.0f
    REQUIRE(block->bed[0][0] > 0.75f && block->bed[0][0] <= 0.8f);
    REQUIRE_NEAR(block->bed[0][kUnderrunFadeSamples / 2], 0.4f, 0.02f);
    REQUIRE_NEAR(block->bed[0][kUnderrunFadeSamples], 0.0f, 1e-6f);
    REQUIRE_NEAR(block->bed[0][479], 0.0f, 1e-6f);

    // Voice 7 also fades smoothly to 0
    REQUIRE_EQ(block->voiceCount, 1u);
    REQUIRE(block->voices[0].samples[0] > 0.55f && block->voices[0].samples[0] <= 0.6f);
    REQUIRE_NEAR(block->voices[0].samples[kUnderrunFadeSamples], 0.0f, 1e-6f);

    // Subsequent underrun pull is pure silence
    fifo.Pull(ring, 480, *block);
    REQUIRE_NEAR(block->bed[0][0], 0.0f, 1e-6f);
    REQUIRE_EQ(block->voiceCount, 0u);
}

TEST_CASE(SpatialSampleFifo_OverrunAdaptiveSlipKeepsDryAndBedLocked) {
    QuantumRingBuffer ring;
    SpatialSampleFifo fifo;
    auto block = std::make_unique<PulledSpatialBlock>();

    uint64_t producedSample = 0;
    auto pushPacket = [&]() {
        QuantumPacket* pkt = ring.AcquireWriteSlot();
        REQUIRE(pkt != nullptr);
        pkt->ResetForQuantum(480, 2);
        pkt->voiceCount = 1;
        pkt->voices[0].voiceId = 55;
        pkt->voices[0].frameCount = 480;
        for (uint32_t i = 0; i < 480; ++i) {
            float tag = static_cast<float>(producedSample++);
            pkt->bed[0][i] = tag;
            pkt->voices[0].samples[i] = tag;
        }
        ring.CommitWrite();
    };

    // Pre-fill 5 quanta (exceeds 3-quantum threshold)
    for (int i = 0; i < 5; ++i) {
        pushPacket();
    }
    REQUIRE_EQ(ring.AvailableCount(), 5u);

    // Run 60 steady-state push/pull cycles -> adaptive slip must stabilize depth near 2 quanta
    // while keeping bed[0][i] == voice[0].samples[i] (0 samples dry-vs-bed offset!)
    for (int iter = 0; iter < 60; ++iter) {
        REQUIRE(fifo.Pull(ring, 480, *block));
        REQUIRE_EQ(block->voiceCount, 1u);
        for (uint32_t i = 0; i < block->frameCount; ++i) {
            REQUIRE_NEAR(block->bed[0][i], block->voices[0].samples[i], 0.0f);
        }
        pushPacket();
    }

    REQUIRE(fifo.TotalSlippedFrames() > 0u);
    REQUIRE(ring.AvailableCount() <= 3u);
    REQUIRE(ring.AvailableCount() >= 1u);
}
