---
covers:
  - "src/proxy/**"
  - "tests/test_xaudio27_abi.cpp"
  - "tests/hw_harness.cpp"
---
# X3DAudio Proxy, XAudio2.7 ABI Wrappers, and Custom XAPOs

Drop-in `x3daudio1_7.dll` proxy exporting `X3DAudioInitialize` (`void`) and `X3DAudioCalculate`, patching the host executable's `CoCreateInstance` IAT slot on `DLL_PROCESS_ATTACH`, and wrapping `XAudio2_7.dll` with exact June 2010 DXSDK COM layouts.

## Key Files

| File | Responsibility |
| --- | --- |
| [src/proxy/x3daudio17_abi.h](../../src/proxy/x3daudio17_abi.h) | Packed `#pragma pack(push, 1)` X3DAudio 1.7 structs, speaker masks, `AudioObjectType` constants, and `void` `X3DAudioInitialize` prototype |
| [src/proxy/xaudio27_abi.h](../../src/proxy/xaudio27_abi.h) | Exact `#pragma pack(push, 1)` XAudio2.7 COM structs & interfaces (`IXAudio2_27` 16 slots, `IXAudio2Voice27` 19 slots without `IUnknown`, 3-field `XAUDIO2_VOICE_DETAILS_27`, 1-param `GetState`, `IID_IXAPO_27`, `CLSID_AudioVolumeMeter27Guid`) |
| [src/proxy/xapo_base.h](../../src/proxy/xapo_base.h), [xapo_base.cpp](../../src/proxy/xapo_base.cpp) | `DualIidXapoBase` (answers `IID_IUnknown`, `IID_IXAPO_27`, and `IID_IXAPO_28`) and `InspectEffectMetadata` (queries `IID_IXAPO_27` first, frees via `CoTaskMemFree`) |
| [src/proxy/quantum_staging.h](../../src/proxy/quantum_staging.h) | Lock-free audio-thread quantum staging handle shared by `WrappedIXAudio2::EngineQuantumCallback`, `SpatialTapXAPO`, and `MasteringBedXAPO` |
| [src/proxy/spatial_tap_xapo.h](../../src/proxy/spatial_tap_xapo.h), [spatial_tap_xapo.cpp](../../src/proxy/spatial_tap_xapo.cpp) | In-place `SourceVoice` tap: honors `XAPO_BUFFER_SILENT_27`, reads `Seqlock<VoiceSnapshot>`, applies per-channel `FilterSvf` + `StatefulResampler` + clamped `[0, 16]` gain ramp, supports mono/downmix/split-stereo, leaves `pBuffer` bit-identical for reverb sends |
| [src/proxy/mastering_bed_xapo.h](../../src/proxy/mastering_bed_xapo.h), [mastering_bed_xapo.cpp](../../src/proxy/mastering_bed_xapo.cpp) | In-place `MasteringVoice` tap: chunks quanta `> kMaxQuantumFrames` (e.g., 192/384 kHz USB DACs) cleanly through `StatefulResampler`, captures 2.0/5.1/7.1 static bed into `QuantumPacket`, and zeroes `pBuffer` + sets `XAPO_BUFFER_SILENT_27` only when Unified Mode bed muting is active |
| [src/proxy/wrapped_voices.h](../../src/proxy/wrapped_voices.h), [wrapped_voices.cpp](../../src/proxy/wrapped_voices.cpp) | `WrappedMasteringVoice`, `WrappedSubmixVoice`, `WrappedSourceVoice` with pointer unwrapping, `nullptr` single-send resolution, `GetOutputMatrix` cache, appended `SetEffectChain`, and 3-step deadlock-free `DestroyVoice` |
| [src/proxy/wrapped_xaudio2.h](../../src/proxy/wrapped_xaudio2.h), [wrapped_xaudio2.cpp](../../src/proxy/wrapped_xaudio2.cpp) | `WrappedIXAudio2` delegator, `EngineQuantumCallback`, voice registry, `SetSpatialActive` / `SetDynamicBudget` control-plane matrix restore/re-zero, and `ISpatialLifecycleSink` coordination for Addictol `Swap` |
| [src/proxy/iat_hook.h](../../src/proxy/iat_hook.h), [iat_hook.cpp](../../src/proxy/iat_hook.cpp) | Pure in-memory PE IAT patcher for `CoCreateInstance` (`ole32.dll` and `api-ms-win-core-com-l1-1-0.dll`) |
| [src/proxy/x3daudio_proxy.cpp](../../src/proxy/x3daudio_proxy.cpp), [x3daudio1_7.def](../../src/proxy/x3daudio1_7.def), [version.rc](../../src/proxy/version.rc) | Loader-lock-safe `DllMain`, lazy `System32\X3DAudio1_7.dll` init, `HookedCoCreateInstance`, exact 2-export `.def`, and `VS_VERSION_INFO` metadata (`1.0.1.0`) |

## Locking & Teardown Invariants

- Control-plane lock order is strictly `WrappedIXAudio2::voiceRegistryMutex_` -> `SubmixGraph::mutex_`, never reversed.
- `WrappedVoice::DestroyVoice()` ALWAYS runs in 3 steps: (1) detach from `voiceRegistry_` and `SubmixGraph` under `voiceRegistryMutex_` and release the mutex; (2) call `realVoice_->DestroyVoice()` with no mutex held to drain XAudio2's realtime thread; (3) release XAPO and free wrapper state.
- `WrappedIXAudio2::CreateMasteringVoice` resolves non-zero `OutputChannels` via `GetDeviceDetails(DeviceIndex)` (with a post-create `GetVoiceDetails` fallback) before appending `MasteringBedXAPO`, and falls back to `DefaultMaskForChannels(finalCh)` whenever `std::popcount(devMask) != finalCh`.
- `WrappedSourceVoice::SetEffectChain` and `WrappedMasteringVoice::SetEffectChain` skip redundant `0 -> 0` game-effect `SetEffectChain(nullptr)` calls as a no-op; on genuine `SourceVoice` effect-chain transitions (`0 -> N`, `N -> M`, `N -> 0`), `WrappedSourceVoice` re-applies its cached sends and output matrices (preserving LFE-safe zeroing on promoted voices) to work around `XAudio2_7.dll` resetting a `SourceVoice`'s send mixer whenever `SetEffectChain` installs a non-empty chain.
- Both `SpatialTapXAPO::Process` and `MasteringBedXAPO::Process` copy `inParam.pBuffer` to `outParam.pBuffer` when distinct pointers are supplied in passthrough/bypass mode.
- `WrappedIXAudio2::EngineQuantumCallback::OnCriticalError` and `SpatialEngine::Supersede()` mark `engineInvalidated_ = true`; once invalidated, voice creation (`CreateSourceVoice` / `CreateSubmixVoice` / `CreateMasteringVoice`) and `StartEngine` return `XAUDIO2_E_DEVICE_INVALIDATED` (`0x88960004`), while voice mutators (`Stop`, `FlushSourceBuffers`, `SetOutputMatrix`, `SetVolume`, etc.) and `CommitChanges` return `S_OK` without entering `XAudio2_7.dll`'s broken stopped-engine synchronous commit drain (`XAudio2_7.dll+0034C29` NULL-deref on orphaned `type=3` commit-marker ops during Addictol `bAudioSwitch`). `SpatialEngine` also pauses capture without restoring matrices during endpoint invalidation teardown.
