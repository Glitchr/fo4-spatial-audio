#include "proxy/spatial_tap_xapo.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace fo4_spatial {

SpatialTapXAPO::SpatialTapXAPO(
    QuantumStagingContext* staging,
    const Seqlock<VoiceSnapshot>* snapshotLock) noexcept
    : DualIidXapoBase(kClsidSpatialTapXapo, L"FO4SpatialTapXAPO"),
      staging_(staging),
      snapshotLock_(snapshotLock) {}

void SpatialTapXAPO::Reset() {
    filters_[0].Reset();
    filters_[1].Reset();
    resamplers_[0].Reset();
    resamplers_[1].Reset();
    prevGain_[0] = 0.0f;
    prevGain_[1] = 0.0f;
    hasPrevGain_ = false;
}

void SpatialTapXAPO::OnLocked(uint32_t, uint32_t sampleRate, uint32_t) noexcept {
    resamplers_[0].Configure(sampleRate, kSpatialSampleRate);
    resamplers_[1].Configure(sampleRate, kSpatialSampleRate);
    Reset();
}

float SpatialTapXAPO::ClampSafeGain(float g) noexcept {
    if (!std::isfinite(g) || g <= 0.0f) {
        return 0.0f;
    }
    if (g > 16.0f) {
        return 16.0f;
    }
    return g;
}

void STDMETHODCALLTYPE SpatialTapXAPO::Process(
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

    // Always preserve XAudio2's buffer bit-identical for downstream reverb sends and 2D passthrough.
    // Handle out-of-place buffers safely if XAudio2_7 supplies distinct input/output pointers.
    outParam.BufferFlags = inParam.BufferFlags;
    outParam.ValidFrameCount = inParam.ValidFrameCount;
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

    if (!IsEnabled ||
        inParam.BufferFlags == XAPO_BUFFER_SILENT_27 ||
        inParam.pBuffer == nullptr ||
        inParam.ValidFrameCount == 0u ||
        staging_ == nullptr ||
        snapshotLock_ == nullptr) {
        return;
    }

    const uint32_t channels = LockedChannels();
    if (channels == 0u || channels > 2u) {
        return;
    }

    const VoiceSnapshot snap = snapshotLock_->Load();
    if (!snap.promoted || snap.voiceId == 0u) {
        prevGain_[0] = 0.0f;
        prevGain_[1] = 0.0f;
        hasPrevGain_ = false;
        return;
    }

    if (channels == 2u && snap.stereoMode == StereoEmitterMode::Bed) {
        return;
    }

    QuantumPacket* pkt = staging_->ActivePacket();
    if (pkt == nullptr) {
        return;
    }

    const uint32_t inFrames = std::min(inParam.ValidFrameCount, kMaxQuantumFrames);
    const auto* interleaved = static_cast<const float*>(inParam.pBuffer);

    uint32_t outFrames = 0u;
    for (uint32_t c = 0; c < channels; ++c) {
        for (uint32_t i = 0; i < inFrames; ++i) {
            scratchIn_[c][i] = interleaved[i * channels + c];
        }
        filters_[c].ProcessInPlace(scratchIn_[c], inFrames, snap.outputFilter);
        const uint32_t produced = resamplers_[c].Process(
            scratchIn_[c], inFrames, scratchOut_[c], kMaxQuantumFrames);
        if (c == 0u || produced < outFrames) {
            outFrames = produced;
        }
    }

    if (outFrames == 0u) {
        return;
    }
    outFrames = std::min(outFrames, kMaxQuantumFrames);

    const float targetG0 = ClampSafeGain(snap.channelGain[0]);
    const float targetG1 = ClampSafeGain((channels > 1u) ? snap.channelGain[1] : snap.channelGain[0]);
    const float startG0 = hasPrevGain_ ? prevGain_[0] : targetG0;
    const float startG1 = hasPrevGain_ ? prevGain_[1] : targetG1;
    const float invDen = (outFrames > 1u) ? (1.0f / static_cast<float>(outFrames - 1u)) : 0.0f;

    if (channels == 1u) {
        if (pkt->voiceCount < kMaxDynamicSlots) {
            DynamicVoiceFrame& slot = pkt->voices[pkt->voiceCount++];
            slot.voiceId = snap.voiceId;
            slot.posRH = snap.channelPosRH[0];
            slot.frameCount = outFrames;
            for (uint32_t i = 0; i < outFrames; ++i) {
                const float g = startG0 + (targetG0 - startG0) * (static_cast<float>(i) * invDen);
                slot.samples[i] = scratchOut_[0][i] * g;
            }
        }
    } else if (snap.stereoMode == StereoEmitterMode::Downmix) {
        if (pkt->voiceCount < kMaxDynamicSlots) {
            DynamicVoiceFrame& slot = pkt->voices[pkt->voiceCount++];
            slot.voiceId = snap.voiceId;
            slot.posRH = snap.channelPosRH[0];
            slot.frameCount = outFrames;
            for (uint32_t i = 0; i < outFrames; ++i) {
                const float t = static_cast<float>(i) * invDen;
                const float g0 = startG0 + (targetG0 - startG0) * t;
                const float g1 = startG1 + (targetG1 - startG1) * t;
                slot.samples[i] = 0.5f * (scratchOut_[0][i] * g0 + scratchOut_[1][i] * g1);
            }
        }
    } else if (snap.stereoMode == StereoEmitterMode::Split) {
        for (uint32_t c = 0; c < 2u; ++c) {
            if (pkt->voiceCount >= kMaxDynamicSlots) {
                break;
            }
            DynamicVoiceFrame& slot = pkt->voices[pkt->voiceCount++];
            slot.voiceId = (snap.voiceId << 1u) | static_cast<uint64_t>(c);
            slot.posRH = snap.channelPosRH[c];
            slot.frameCount = outFrames;
            const float sG = (c == 0u) ? startG0 : startG1;
            const float tG = (c == 0u) ? targetG0 : targetG1;
            for (uint32_t i = 0; i < outFrames; ++i) {
                const float g = sG + (tG - sG) * (static_cast<float>(i) * invDen);
                slot.samples[i] = scratchOut_[c][i] * g;
            }
        }
    }

    if (pkt->frameCount < outFrames) {
        pkt->frameCount = outFrames;
    }

    prevGain_[0] = targetG0;
    prevGain_[1] = targetG1;
    hasPrevGain_ = true;
}

} // namespace fo4_spatial
