---
covers:
  - "src/core/**"
  - "src/proxy/x3daudio17_abi.h"
  - "tests/test_types_smoke.cpp"
  - "tests/test_math_spatial.cpp"
  - "tests/test_correlation.cpp"
  - "tests/test_filter_resampler.cpp"
  - "tests/test_quantum_queue.cpp"
  - "tests/test_submix_graph.cpp"
---
# Audio DSP, Spatial Math, Lock-Free Queue, and Submix Graph

Pure C++20 offline-tested core (`spatial_core`) powering coordinate transforms, L1 dry gain extraction, `X3DAudioCalculate` correlation, DSP filtering/resampling, lock-free quantum transport, and control-thread submix graph evaluation.

## Key Files

| File | Responsibility |
| --- | --- |
| [src/core/types.h](../../src/core/types.h) | Shared PODs (`Vec3`, `FilterParams`, `VoiceSnapshot`, `BridgeConfig`), enums, and audio constants (`48000 Hz`, max 8 bed channels, 1024 quantum frames, 128 dynamic slots) |
| [src/proxy/x3daudio17_abi.h](../../src/proxy/x3daudio17_abi.h) | Exact `#pragma pack(push, 1)` X3DAudio 1.7 structs, speaker mask / `AudioObjectType` constants, and `void` `X3DAudioInitialize` prototype |
| [src/core/bed_limiter.h](../../src/core/bed_limiter.h), [bed_limiter.cpp](../../src/core/bed_limiter.cpp) | Allocation-free channel-linked 1 ms (48-sample) look-ahead peak limiter with 2 ms peak hold and 45 ms smooth release (`StaticBedLimiter`), unity pass-through below ceiling |
| [src/core/math_spatial.h](../../src/core/math_spatial.h), [math_spatial.cpp](../../src/core/math_spatial.cpp) | LH-to-RH listener projection, `ComputeEmitterChannelPositionsRH` (split-stereo azimuths + LFE sentinel), `ComputeUnitScale`, `0.10 m` `InnerRadius` clamp, L1 dry gain (`ExtractDryGainL1`), `BuildLfePreservingZeroMatrix`, `SpeakerMaskToSpatialBedOrder`, and `ComputeStaticBedLimiterCeiling` |
| [src/core/correlation.h](../../src/core/correlation.h), [correlation.cpp](../../src/core/correlation.cpp) | Thread-local 32-slot `CalcRecord` ring (`srcCh <= 2`, `dstCh <= 8`), primary pointer + positive proportionality matcher, non-canonical copied-buffer direction matcher, reverb/FX send exclusion, and sticky `(voice, dryDest)` binding |
| [src/core/filter_svf.h](../../src/core/filter_svf.h), [filter_svf.cpp](../../src/core/filter_svf.cpp) | 2x oversampled Chamberlin 2-pole SVF (`0..3`) with stability clamping + defensive 1-pole (`4..5`), exact unity bypass (never bypassing HPF at `frequency == 1.0f`) |
| [src/core/resampler.h](../../src/core/resampler.h), [resampler.cpp](../../src/core/resampler.cpp) | Per-channel stateful cubic-Hermite resampler using exact `std::gcd` rational phase stepping (zero long-session drift, 48 kHz `memcpy` fast path) |
| [src/core/voice_snapshot.h](../../src/core/voice_snapshot.h) | C++20 race-free `Seqlock<VoiceSnapshot>` backed by atomic 32-bit words for lock-free audio-thread reads |
| [src/core/quantum_queue.h](../../src/core/quantum_queue.h), [quantum_queue.cpp](../../src/core/quantum_queue.cpp) | Heap-allocated 6-slot lock-free SPSC `QuantumRingBuffer` and render-thread `SpatialSampleFifo` (arbitrary `frameCount`, mid-pull voice start/end zero-padding, 144-sample 3 ms underrun fade, uniform adaptive overrun slip) |
| [src/core/submix_graph.h](../../src/core/submix_graph.h), [submix_graph.cpp](../../src/core/submix_graph.cpp) | Control-thread send graph (`SubmixGraph`), `ClassifyEffect` (`AudioVolumeMeter` vs `Reverb` vs audible FX), per-send-edge output filters (preventing reverb-send filters from clobbering dry distance filters), all 6 deferred `OperationSet` ops + `XAUDIO2_COMMIT_ALL (0)`, overflow budget priority with `+15%` hysteresis and split-stereo `slotCost = 2`, cycle protection |

## Invariants & Gotchas

- `SpeakerMaskToSpatialBedOrder` walks ascending WAVEFORMATEXTENSIBLE `SPEAKER_*` bit order so `7.1_SURROUND (0x063F)` maps channels 4/5 to `BackLeft`/`BackRight` and channels 6/7 to `SideLeft`/`SideRight` (matching XAudio2 channel interleaving rather than `AudioObjectType` bit order).
- `QuantumPacket` (~560 KB) and `PulledSpatialBlock` (~560 KB) MUST always be heap-allocated once at init, never placed on the stack.
- `SubmixGraph` runs strictly on the control thread under `mutex_` and publishes flat `VoiceSnapshot` copies to each source voice's `Seqlock<VoiceSnapshot>`; the realtime audio thread never touches `SubmixGraph`.
