#include "proxy/mastering_bed_xapo.h"

#include <algorithm>
#include <cstring>

namespace fo4_spatial {

MasteringBedXAPO::MasteringBedXAPO(QuantumStagingContext* staging) noexcept
    : DualIidXapoBase(kClsidMasteringBedXapo, L"FO4MasteringBedXAPO"),
      staging_(staging) {}

void MasteringBedXAPO::Reset() {
    for (uint32_t ch = 0; ch < kMaxBedChannels; ++ch) {
        resamplers_[ch].Reset();
    }
}

void MasteringBedXAPO::OnLocked(uint32_t channels, uint32_t sampleRate, uint32_t) noexcept {
    observedChannels_.store(channels, std::memory_order_release);
    observedSampleRate_.store(sampleRate, std::memory_order_release);
    for (uint32_t ch = 0; ch < kMaxBedChannels; ++ch) {
        resamplers_[ch].Configure(sampleRate, kSpatialSampleRate);
    }
}

void STDMETHODCALLTYPE MasteringBedXAPO::Process(
    UINT32 InputProcessParameterCount,
    const XAPO_PROCESS_BUFFER_PARAMETERS_27* pInputProcessParameters,
    UINT32 OutputProcessParameterCount,
    XAPO_PROCESS_BUFFER_PARAMETERS_27* pOutputProcessParameters,
    BOOL IsEnabled) {
    if (InputProcessParameterCount == 0u || OutputProcessParameterCount == 0u ||
        pInputProcessParameters == nullptr || pOutputProcessParameters == nullptr) {
        return;
    }

    const XAPO_PROCESS_BUFFER_PARAMETERS_27& inParam = pInputProcessParameters[0];
    XAPO_PROCESS_BUFFER_PARAMETERS_27& outParam = pOutputProcessParameters[0];

    outParam.ValidFrameCount = inParam.ValidFrameCount;

    if (!IsEnabled || staging_ == nullptr || !staging_->IsUnifiedMuteActive()) {
        // Bypass or Split Mode: preserve XAudio2 output (including out-of-place copy if distinct buffers)
        if (inParam.pBuffer != outParam.pBuffer &&
            inParam.BufferFlags == XAPO_BUFFER_VALID_27 &&
            inParam.pBuffer != nullptr &&
            outParam.pBuffer != nullptr &&
            inParam.ValidFrameCount > 0u) {
            std::memcpy(
                outParam.pBuffer,
                inParam.pBuffer,
                static_cast<size_t>(inParam.ValidFrameCount) *
                    static_cast<size_t>(LockedChannels()) * sizeof(float));
        }
        outParam.BufferFlags = inParam.BufferFlags;
        return;
    }

    const uint32_t totalCh = LockedChannels();
    const uint32_t bedCh = std::min(totalCh, kMaxBedChannels);
    const uint32_t totalInFrames = inParam.ValidFrameCount;
    QuantumPacket* pkt = staging_->ActivePacket();

    if (inParam.BufferFlags == XAPO_BUFFER_SILENT_27 ||
        inParam.pBuffer == nullptr ||
        totalInFrames == 0u ||
        bedCh == 0u) {
        if (pkt != nullptr && bedCh > 0u) {
            uint32_t outFrames = pkt->frameCount;
            if (totalInFrames > 0u) {
                const uint32_t sr = LockedSampleRate();
                if (sr > 0u && sr != kSpatialSampleRate) {
                    const uint64_t scaled =
                        (static_cast<uint64_t>(totalInFrames) * kSpatialSampleRate + (sr / 2u)) / sr;
                    outFrames = static_cast<uint32_t>(
                        std::clamp<uint64_t>(scaled, 1ull, static_cast<uint64_t>(kMaxQuantumFrames)));
                } else {
                    outFrames = std::min(totalInFrames, kMaxQuantumFrames);
                }
            }
            pkt->bedChannels = bedCh;
            pkt->frameCount = outFrames;
            for (uint32_t ch = 0; ch < bedCh; ++ch) {
                std::memset(pkt->bed[ch], 0, static_cast<size_t>(outFrames) * sizeof(float));
            }
        }
        outParam.BufferFlags = XAPO_BUFFER_SILENT_27;
        return;
    }

    const auto* interleaved = static_cast<const float*>(inParam.pBuffer);

    if (pkt != nullptr) {
        uint32_t outFrames = 0u;
        for (uint32_t ch = 0; ch < bedCh; ++ch) {
            uint32_t inOffset = 0u;
            uint32_t chOut = 0u;
            while (inOffset < totalInFrames && chOut < kMaxQuantumFrames) {
                const uint32_t chunk = std::min(totalInFrames - inOffset, kMaxQuantumFrames);
                for (uint32_t i = 0; i < chunk; ++i) {
                    scratchIn_[i] = interleaved[(inOffset + i) * totalCh + ch];
                }
                const uint32_t produced = resamplers_[ch].Process(
                    scratchIn_, chunk, pkt->bed[ch] + chOut, kMaxQuantumFrames - chOut);
                chOut += produced;
                inOffset += chunk;
            }
            if (ch == 0u || chOut < outFrames) {
                outFrames = chOut;
            }
        }
        pkt->bedChannels = bedCh;
        pkt->frameCount = std::min(outFrames, kMaxQuantumFrames);
    }

    // Mute XAudio2's hardware output cleanly in Unified Spatial Mode
    if (outParam.pBuffer != nullptr) {
        std::memset(
            outParam.pBuffer,
            0,
            static_cast<size_t>(inParam.ValidFrameCount) * static_cast<size_t>(totalCh) * sizeof(float));
    }
    outParam.BufferFlags = XAPO_BUFFER_SILENT_27;
}

} // namespace fo4_spatial
