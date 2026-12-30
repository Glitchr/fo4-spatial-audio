# Workflow, ABI, and Testing Rules

Detailed explanations behind the one-line laws in [AGENTS.md](../../AGENTS.md).

## ABI and COM Rules

### XAudio2.7 ABI and Packing
Fallout 4 (OG, NG, AE) and Skyrim SE/AE strictly call the June 2010 DXSDK **XAudio2.7 ABI** (`#pragma pack(push, 1)`).
- `IXAudio2` has 16 vtable slots (`CreateMasteringVoice` takes 6 parameters ending in `DeviceIndex, pEffectChain` with no `StreamCategory`).
- `IXAudio2Voice` has 19 vtable slots and does **not** inherit from `IUnknown`. `GetVoiceDetails` fills a 3-field `XAUDIO2_VOICE_DETAILS` (no `ActiveFlags`).
- `IXAudio2SourceVoice::GetState` takes 1 argument (`XAUDIO2_VOICE_STATE*`, no `Flags`).
- `X3DAudio1_7.dll!X3DAudioInitialize` returns **`void`**, never `HRESULT`; never inspect `RAX` on forward.

### Dual `IID_IXAPO` Support
Live testing against `C:\Windows\System32\XAudio2_7.dll` proved XAudio2.7 queries `IID_IXAPO_27 = {A90BC001-E897-E897-55E4-9E4700000000}` (and `IID_IXAPOParameters_27 = {A90BC001-E897-E897-55E4-9E4700000001}`), crashing with a null dereference if an XAPO only answers Windows 8+ `IID_IXAPO = {A410B984-9839-4819-A0BE-2856AE6B3ADB}`.
- Every custom XAPO MUST answer both 2.7 and 2.8/2.9 IIDs in `QueryInterface`.
- When inspecting game-provided `pEffect` pointers (e.g., `CLSID_AudioVolumeMeter`), query `IID_IXAPO_27` first, fall back to `IID_IXAPO`, and free `XAPO_REGISTRATION_PROPERTIES*` with `XAPOFree` (`CoTaskMemFree`).

### COM Pointer Unwrapping and Effect Chains
- Unwrap every inbound `IXAudio2Voice*` inside `pSendList` and per-send methods before forwarding to `XAudio2_7.dll`.
- Resolve `pDestinationVoice == nullptr` to the voice's sole output voice (or `MasteringVoice` when `pSendList == nullptr`).
- Always append our XAPOs at index `gameEffectCount` and re-append on every `SetEffectChain` (including `nullptr`) so game monitor indices (`0..gameEffectCount-1`) stay intact and Addictol's `MoveMonitors` never evicts `MasteringBedXAPO`.
- Never pass `OutputChannels == 0` in `XAUDIO2_EFFECT_DESCRIPTOR`; resolve non-zero channels from `GetDeviceDetails` or post-create `GetVoiceDetails`.

## Realtime Audio Thread Safety

- Never acquire blocking mutexes, allocate heap memory, perform file I/O, walk mutable submix pointer graphs, or call `ISpatialAudioClient` COM APIs on XAudio2's realtime audio thread (`IXAPO::Process` or `OnProcessingPass*`).
- Evaluate downstream submix gain and effect classification strictly on the control thread and publish flat POD snapshots via seqlock or atomic double-buffer.
- Always check `BufferFlags == XAPO_BUFFER_SILENT` before reading `pBuffer` (memory may be uninitialized).
- In `WrappedVoice::DestroyVoice()`, invoke `realVoice->DestroyVoice()` **first** so XAudio2 drains any active processing pass before freeing wrapper state.

## Spatial Audio and Math Rules

- Target `ISpatialAudioObjectRenderStream`, never `ISpatialAudioObjectRenderStreamForHrtf` (rejected under DTS Headphone:X).
- Gate Spatial Audio activation on `GetMaxDynamicObjectCount() > 0` (`IsSpatialAudioStreamAvailable` returns `S_OK` even on non-spatial endpoints with `0` dynamic objects).
- Compute dry scalar gain using **L1 (non-LFE amplitude sum)**, never L2 RMS (`X3DAudio1_7.dll` uses L1 panning).
- Never write `NaN` into `pMatrixCoefficients`; correlate `X3DAudioCalculate` to `SetOutputMatrix` via per-thread proportionality matching + sticky `(voice, dryDestVoice)` identity, and preserve any `SPEAKER_LOW_FREQUENCY` row when zeroing dry matrices.
- Apply smoothed linear gain directly in float32 PCM and pass `SetVolume(1.0f)` to `ISpatialAudioObject` (Spatial Audio rejects `volume > 1.0f`).
- Activate static bed objects once per stream lifetime (never call `SetEndOfStream` on static objects during playback) and track dynamic objects by generational `voiceId` (`ISpatialAudioObject::IsActive` check + `SetEndOfStream(0)` on retirement).

## Loader Lock, COM Threading, and Shutdown

- Perform only pure in-memory host IAT patching in `DLL_PROCESS_ATTACH` (zero `LoadLibrary`, COM, threads, or heap allocations).
- Call `CoInitializeEx(nullptr, COINIT_MULTITHREADED)` strictly on the dedicated Spatial Audio render thread, never on game threads (preserves compatibility with Addictol `bCOMInit = true`).
- Skip thread joins and COM calls in `DLL_PROCESS_DETACH` whenever `lpvReserved != nullptr`.

## Testing and Git

- Follow TDD: write the failing test before implementation code for every feature and bugfix.
- Run the offline unit test suite and clean MSVC x64 build (zero warnings at `/W4` or configured warning level) before claiming done.
- Write Conventional Commits in English with no `Co-Authored-By` line. Never push to any remote or run destructive git/file operations without explicit owner permission.
- Update [STATUS.md](../STATUS.md) and affected spokes in `docs/architecture/` in the same branch whenever subsystem behavior or milestone status changes.
