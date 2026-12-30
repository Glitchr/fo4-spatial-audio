# Plan Review: Project-Specific Checks

Mandatory checks on top of the reviewer's default design and plan checklists. Cite file paths and Windows SDK headers (`C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\um\`).

## XAudio2.7 and X3DAudio1_7 ABI
- Verify `#pragma pack(push, 1)` on all XAudio2.7 structs (`XAUDIO2_VOICE_DETAILS` has 3 fields, not 4; `CreateMasteringVoice` has 6 params, no `StreamCategory`; `IXAudio2SourceVoice::GetState` has 1 param, no `Flags`; `IXAudio2Voice` does not inherit from `IUnknown`).
- Verify `X3DAudioInitialize` returns `void`, never `HRESULT`.
- Verify every custom XAPO answers both `IID_IXAPO_27` (`{A90BC001-E897-E897-55E4-9E4700000000}`) and Windows 8+ `IID_IXAPO` (`{A410B984-9839-4819-A0BE-2856AE6B3ADB}`), and that game-provided `pEffect` inspection queries `IID_IXAPO_27` first and frees registration properties with `XAPOFree`.
- Verify inbound `IXAudio2Voice*` pointer unwrapping, `nullptr` single-send resolution, non-zero `OutputChannels` on `MasteringBedXAPO` when `InputChannels == 0`, `SetEffectChain` re-appending at `gameEffectCount`, and `GetOutputMatrix` returning the cached vanilla matrix.

## Audio DSP, Gain, and Spatial Audio Pipeline
- Verify dry scalar gain uses **L1 (non-LFE amplitude sum)**, never L2 RMS, and preserves any LFE destination row in forwarded dry matrices.
- Verify `ISpatialAudioObjectRenderStream` (never `ForHrtf`), gated on `GetMaxDynamicObjectCount() > 0`, with dynamic static bed mask derived from `MasteringVoice`'s actual channels (`2.0` on native `XAudio2_7.dll`, `5.1`, or `7.1`).
- Verify `SetVolume` never receives values outside `[0.0f, 1.0f]` (gain applied smoothly in float32 PCM).
- Verify `XAPO_BUFFER_SILENT` handling (never read uninitialized `pBuffer`), static bed activation without per-pass `SetEndOfStream`, and generational `voiceId` dynamic object retirement (`ISpatialAudioObject::IsActive` check + `SetEndOfStream(0)`).
- Verify stateful resampling across quanta when `inputRate != 48000` and sample-level FIFO re-chunking for arbitrary `frameCount`.

## Concurrency, Loader Lock, and Addictol Coexistence
- Verify zero blocking locks, heap allocations, file I/O, pointer-graph walks, or COM calls on XAudio2's realtime audio thread (`IXAPO::Process`, `OnProcessingPass*`).
- Verify `realVoice->DestroyVoice()` runs before wrapper teardown.
- Verify `DLL_PROCESS_ATTACH` does no `LoadLibrary`/COM/thread creation, `DLL_PROCESS_DETACH` skips thread join and COM teardown when `lpvReserved != nullptr`, and `CoInitializeEx` runs strictly on the Spatial Audio render thread (`bCOMInit = true` safe).
- Verify `MasteringVoice` destruction/recreation and `MoveMonitors` (`SetEffectChain`) under Addictol 1.9.0 `bAudioSwitch = true` never evict `MasteringBedXAPO` or race `ISpatialAudioObjectRenderStream` rebuilds.
