# Design Spec: X3DAudio-to-Windows Spatial Audio Bridge (`x3daudio1_7.dll`)

**Date:** 2026-12-29
**Status:** Approved (2026-12-29, including INI hot-reload + optional MCM addon)
**Target Project Path:** `D:\Documents\dev\projects\fo4-spatial-audio`
**Primary Target:** Fallout 4 (Old-Gen `1.10.163`, Next-Gen `1.10.984`, Anniversary Edition `1.11.x` across Steam, GOG, Epic, and PC Game Pass)
**Secondary Targets:** Skyrim Special Edition / Anniversary Edition and other 64-bit Windows games using `X3DAudio1_7.dll` + `XAudio2_7` COM (`CLSID_XAudio2`)

---

## 1. Intent and Why

Fallout 4 (all PC releases: OG, NG, and AE) mixes 3D audio through legacy `XAudio2_7` and `X3DAudio1_7`. On Windows 11 with **DTS Headphone:X** enabled, live probing confirmed that `C:\Windows\System32\XAudio2_7.dll` only exposes a **2-channel stereo (`0x00000003`)** mastering voice (unlike XAudio2.9's virtual 7.1 endpoint), so Fallout 4 collapses every 3D sound into flat 2.0 stereo with zero surround separation and zero vertical elevation metadata. Even on physical 5.1/7.1 setups, `X3DAudio1_7` never submits object-based 3D coordinates to Microsoft's Spatial Sound pipeline (`ISpatialAudioClient`), so DTS Headphone:X, Dolby Atmos for Headphones, and Windows Sonic cannot render true above/below height or per-object HRTF localization.

This project builds a drop-in, F4SE-free 64-bit `x3daudio1_7.dll` proxy that intercepts 3D emitter positions from `X3DAudioCalculate` and audio streams from `IXAudio2` (2.7 ABI), routing 3D voices as true dynamic spatial objects (`AudioObjectType_Dynamic`) and the remaining 2D/UI/music/reverb mix as a synchronized static bed into one unified `ISpatialAudioObjectRenderStream`.

---

## 2. Goals, Non-Goals, and Anti-Goals

### Goals
- **True object-based 3D audio with vertical height:** Feed listener-relative `(x, y, z)` positions to Windows Spatial Sound (`ISpatialAudioObjectRenderStream`) so **DTS Headphone:X**, **Dolby Atmos for Headphones**, and **Windows Sonic** localize sounds in full 360-degree + above/below space.
- **Zero F4SE / SKSE requirement:** Work as a pure drop-in root DLL (`x3daudio1_7.dll`) with zero game-binary address offsets so it survives Bethesda patches (OG, NG, AE) and works on PC Game Pass, GOG, Epic, and Skyrim SE/AE.
- **Preserve the game's existing sound design:** Keep Fallout 4's distance attenuation curves, weapon audio mods (e.g., JSRS), Doppler shift, occlusion/obstruction low-pass filtering, category volume sliders (Master, Effects, Voice, Footsteps, Radio, Music), pause/menu ducking, LFE bass (when present on 5.1/7.1 mixes), and environmental reverb (including LOST Audio Tweaks) intact without double-attenuation.
- **Sample-coherent dry + reverb + 2D sync:** Capture 3D dynamic voices and the static bed (2D UI, music, reverb tails, overflow voices) from the same XAudio2 processing quantum and submit them together into one `ISpatialAudioObjectRenderStream` so dry signals and reverb tails never drift out of phase.
- **Safe coexistence with Addictol 1.9.0+ (`bAudioSwitch = true` and `bCOMInit = true`):** Handle `MasteringVoice` destruction/recreation and `SetEffectChain` monitor re-attachment (`MoveMonitors`) cleanly when Addictol swaps endpoints, and never call `CoInitializeEx` on game threads.
- **Fail-safe passthrough:** Whenever Windows Spatial Sound is disabled (`GetMaxDynamicObjectCount() == 0`), the user switches to a non-spatial output (with Addictol swapping `MasteringVoice` or toggling Spatial Sound off on the current device), or any Spatial Audio error occurs, transparently pass audio through vanilla XAudio2 with zero silence and zero crashes.

### Non-Goals
- **Xbox / PlayStation consoles:** Consoles block unsigned native DLL loading; this is PC Windows 10/11 (x64) only.
- **32-bit (x86) legacy games:** Initial scope is 64-bit (`x64`) games (`Fallout4.exe`, `SkyrimSE.exe`).
- **Replacing XAudio2 decoding, reverb DSP, or XAudio2.7's device-binding model:** Microsoft's `XAudio2_7.dll` continues to handle WAV/ADPCM/XWMA decoding, SRC, Doppler, voice filters, and reverb submixes. Full XAudio2.7 engine recreation on physical USB unplug without Addictol is out of scope for v1 (Addictol `bAudioSwitch = true` already solves physical unplug and full device switching for Fallout 4; without Addictol, native `XAudio2_7.dll` itself halts on physical unplug of its startup endpoint).
- **Built-in software HRTF (`ForHrtf` / OpenAL Soft):** The goal is feeding the OS spatializer (DTS Headphone:X / Atmos / Windows Sonic), not shipping a separate HRTF engine. Live probing confirmed `ISpatialAudioObjectRenderStreamForHrtf` returns `SPTLAUDCLNT_E_STREAM_NOT_AVAILABLE` (`0x88890107`) under DTS Headphone:X.
- **In-game GUI overlay inside `x3daudio1_7.dll`:** The core DLL never hooks DXGI/D3D11 or renders ImGui (zero risk to Community Shaders / ReShade HDR swapchains, zero F4SE dependency). In-game UI configuration is instead provided via an optional 2-file **Mod Configuration Menu (MCM)** JSON+INI addon that writes to a plain INI file hot-reloaded by the DLL (also surfaced automatically in Dear Modding UI via DMUI's MCM bridge). A native `DMUI_GetAPI` live-telemetry panel is deferred to v2.

### Anti-Goals (Failure Conditions Even If Technically Working)
- **Double audio or double attenuation:** A 3D sound playing simultaneously in both the dynamic spatial object and the static bed, or having volume attenuation applied twice.
- **Broken volume sliders or stuck pause audio:** Turning down Effects/Voice/Master sliders or opening the pause menu must attenuate/mute 3D spatial objects identically to vanilla.
- **Audio thread stalls, races, or glitches:** Blocking locks, heap allocations, pointer-graph walks, file I/O, or COM calls on XAudio2's realtime audio thread (`IXAPO::Process` / `OnProcessingPass*`) are strictly forbidden.
- **Breaking Addictol or modded load orders:** Must never crash on startup, exit, load screen, `MoveMonitors`, or audio endpoint switch when running alongside Addictol 1.9.0+ (`bAudioSwitch = true`, `bCOMInit = true`), F4SE, Community Shaders, or ReShade.

---

## 3. Verified Platform & Hardware Constraints

All facts below were verified against Windows 11 SDK `10.0.26100.0` headers (`SpatialAudioClient.h`, `SpatialAudioHrtf.h`, `x3daudio.h`, `xaudio2.h`, `xapo.h`), binary inspection of `D:\Games\Fallout 4\Fallout4.exe`, `Addictol.dll`, `C:\Windows\System32\XAudio2_7.dll`, and `C:\Windows\System32\X3DAudio1_7.dll`, plus live hardware probes (`spatial_probe.cpp`, `xa27_probe.cpp`) on Windows 11 24H2 with **DTS Headphone:X** enabled on `Sennheiser HD560S (Realtek(R) Audio)`:

1. **`Fallout4.exe` imports & COM registry:**
   - Statically imports only `X3DAudioInitialize` and `X3DAudioCalculate` from `X3DAudio1_7.dll`, and `CoCreateInstance` from `ole32.dll`.
   - Instantiates `IXAudio2` via `CoCreateInstance(CLSID_XAudio2 = {5a508685-a254-4fba-9b82-9a24b00306af}, IID_IXAudio2 = {8bcf1f58-9fe7-4583-8ac6-e2adc465c8bb})`.
   - Registry confirms `HKCR\CLSID\{5a508685-a254-4fba-9b82-9a24b00306af}\InprocServer32 = C:\Windows\system32\XAudio2_7.dll`.
2. **DTS Headphone:X + `XAudio2_7.dll` live probe results:**
   - `GetMaxDynamicObjectCount()` = **128** on DTS Headphone:X (`0` on non-spatial endpoints, even though `IsSpatialAudioStreamAvailable` still returns `S_OK` on non-spatial endpoints; activation MUST gate on `maxDynamic > 0`).
   - `GetNativeStaticObjectTypeMask()` = `0x000FFFFE` (full `8.1.4.4` plus `StereoLeft` bit 18 and `StereoRight` bit 19).
   - Both **`AudioObjectType_StereoLeft | AudioObjectType_StereoRight` + 128 dynamic objects** and **7.1 static bed (`0x000001FE`) + 128 dynamic objects** activate cleanly (`S_OK`) with `availDyn = 128` (static bed does not consume dynamic slots).
   - Strictly 1 supported object format: **`48000 Hz`, mono (`1 ch`), `32-bit IEEE_FLOAT`**, `MaxFrameCount = 480` (`10.00 ms`).
   - **`XAudio2_7.dll` vs `XAudio2_9.dll` mastering format:** Live probing proved `XAudio2_7.dll` opens `MasteringVoice` as **`2 ch`, `48000 Hz`, `dwChannelMask = 0x00000003` (`SPEAKER_STEREO`)** even with DTS Headphone:X active (whereas `XAudio2_9.dll` opens `8 ch`, `0x0000063F`). Therefore, the static bed mask MUST derive dynamically from the active `MasteringVoice`'s actual channel count and channel mask (`2.0`, `5.1`, or `7.1`).
   - Concurrent `XAudio2_7` (`CreateMasteringVoice` with an attached custom `IXAPO`) + active `ISpatialAudioObjectRenderStream` succeeds (`S_OK`) on the same endpoint (`lockCalls = 1`, `processCalls = 10`, `ch = 2`, `48000 Hz`, `lastValidFrames = 480`).
3. **Exact XAudio2.7 & X3DAudio1_7 ABI contract (`#pragma pack(push, 1)`):**
   - `X3DAudio1_7.dll!X3DAudioInitialize` has a **`void`** return type (unlike Windows 8+ SDK's `HRESULT`). Forwarding to `System32\X3DAudio1_7.dll` MUST declare `void` and never inspect `RAX`; our proxy exports `void X3DAudioInitialize(...)`.
   - `IXAudio2` (2.7, 16 vtable slots): `QueryInterface`, `AddRef`, `Release`, `GetDeviceCount`, `GetDeviceDetails`, `Initialize`, `RegisterForCallbacks`, `UnregisterForCallbacks`, `CreateSourceVoice`, `CreateSubmixVoice`, `CreateMasteringVoice(ppMasteringVoice, InputChannels, InputSampleRate, Flags, DeviceIndex, pEffectChain)` (6 params, no `StreamCategory`), `StartEngine`, `StopEngine`, `CommitChanges`, `GetPerformanceData`, `SetDebugConfiguration`.
   - `IXAudio2Voice` (2.7, 19 vtable slots, does **not** inherit from `IUnknown`): `GetVoiceDetails` fills a **3-field** `XAUDIO2_VOICE_DETAILS` (`CreationFlags`, `InputChannels`, `InputSampleRate`; no `ActiveFlags`). `SetOutputVoices` takes `XAUDIO2_VOICE_SENDS { UINT32 SendCount; XAUDIO2_SEND_DESCRIPTOR* pSends; }`.
   - `IXAudio2SourceVoice::GetState` (2.7) takes **1 parameter** (`XAUDIO2_VOICE_STATE* pVoiceState`; no `Flags` parameter).
   - `IXAudio2MasteringVoice` (2.7) has **no** `GetChannelMask` method; the mastering channel mask comes from `IXAudio2::GetDeviceDetails(DeviceIndex, &details).OutputFormat.dwChannelMask`.
   - **`IID_IXAPO` version split (live-verified):** `XAudio2_7.dll` calls `pEffect->QueryInterface` with **`IID_IXAPO_27 = {A90BC001-E897-E897-55E4-9E4700000000}`** (and `IID_IXAPOParameters_27 = {A90BC001-E897-E897-55E4-9E4700000001}`), whereas XAudio2.8/2.9 uses `{A410B984-9839-4819-A0BE-2856AE6B3ADB}` (`{26D95C66-80F2-499A-AD54-5AE7F01C6D98}`). Returning `E_NOINTERFACE` for `IID_IXAPO_27` causes an immediate null-dereference crash inside `XAudio2_7.dll`. Every custom XAPO in this project MUST respond to **both** the 2.7 and 2.8/2.9 IIDs in `QueryInterface`.
4. **Addictol 1.9.0 (`bAudioSwitch = true`, `bCOMInit = true`) verified architecture:**
   - Binary inspection of `Addictol.dll` (`AdModuleAudioSwitch.cpp`) confirmed Addictol 1.9.0 **stays on native `XAudio2_7.dll`** and does **not** hook `CoCreateInstance` or translate to XAudio2.9.
   - On Windows default device change or `OnCriticalError`, Addictol's `NotificationClient` triggers `Begin -> Drain -> Swap(BSAudioManager*, BSXAudio2Audio*) -> MoveMonitors(BSXAudio2Graph*)`, destroying and recreating `IXAudio2MasteringVoice`, re-attaching audio monitor (`AudioVolumeMeter`) XAPOs via `SetEffectChain`, and calling `X3DAudioInitialize` with the new channel mask.
   - `bCOMInit = true` blocks improper `CoInitializeEx` calls on game threads; our proxy MUST initialize COM (`COINIT_MULTITHREADED`) strictly on its dedicated Spatial Audio render thread.
5. **XAudio2 processing order (Microsoft Learn):**
   - SourceVoice: `Decode -> SRC (Doppler / dest sample rate) -> Built-in Voice Filter (SetFilterParameters) -> Effect Chain (XAPOs) -> Overall SetVolume -> SetChannelVolumes -> Per-Send Output Matrix & Per-Send Output Filter (SetOutputMatrix / SetOutputFilterParameters)`.
   - SubmixVoice & MasteringVoice: `Overall SetVolume` runs **before** the Effect Chain (so `MasteringBedXAPO` naturally receives master-volume-scaled bed audio).
6. **X3DAudio1_7 panning & Spatial Audio rules:**
   - Live probing against `C:\Windows\System32\X3DAudio1_7.dll` proved `X3DAudio1_7` uses **L1 (amplitude-sum) panning**, not L2 constant-power panning (non-LFE coefficients sum to exact scalar volume curve * cone attenuation across 2.0, 5.1, 7.1, overhead, `InnerRadius`, `ZEROCENTER`, and stereo emitters).
   - `X3DAudio` is left-handed (`+X` right, `+Y` up, `+Z` forward); `ISpatialAudioObject::SetPosition(x, y, z)` is right-handed meters (`+X` right, `+Y` up, `-Z` forward) with **no** automatic distance rolloff, occlusion, Doppler, or reverb.
   - `ISpatialAudioObject::SetVolume(volume)` only accepts `[0.0f, 1.0f]` (`E_INVALIDARG` if `> 1.0f`).

---

## 4. Approaches Considered and Decision

| Approach | Summary | Why Chosen or Rejected |
| :--- | :--- | :--- |
| **A: Split-Stream `x3daudio1_7.dll` Proxy** | Route 3D voices to `ISpatialAudioObjectRenderStream` (dynamic only); leave 2D/UI/music/reverb playing directly out of XAudio2. | **Rejected as final architecture (used as Milestone 1 stepping stone).** Two independent WASAPI clocks cause 10-30 ms latency offset or drift between dry 3D sounds and LOST Audio Tweaks reverb tails. |
| **B: Unified-Stream `x3daudio1_7.dll` Proxy (Selected)** | Route 3D voices via per-voice XAPO taps AND capture the remaining 2D/UI/reverb/overflow mix via a `MasteringVoice` XAPO tap, committing both from the same XAudio2 quantum into **one** `ISpatialAudioObjectRenderStream` (static bed + dynamic objects) while muting XAudio2's final hardware output. | **Selected.** Zero F4SE, multi-game, sample-coherent dry + reverb sync, 128 dynamic objects + matching static bed verified live on `XAudio2_7.dll` + DTS Headphone:X, compatible with Addictol `bAudioSwitch`, and clean passthrough fallback. |
| **C: Full XAudio2.7 Replacement (FAudio Fork)** | Replace `XAudio2_7.dll` entirely via `CoCreateInstance` hook and drive FAudio directly from the Spatial Audio callback. | **Rejected.** Huge maintenance surface (XWMA decoding via FFmpeg/MediaFoundation, Microsoft reverb parity, Bethesda audio quirks) and conflicts with Addictol's `bAudioSwitch`. |
| **D: F4SE Native Engine Plugin** | Hook Creation Engine's `BSXAudio2Audio` / `BSXAudio2GameSound` directly via CommonLibF4. | **Rejected.** Violates the no-F4SE requirement, breaks on every Bethesda patch across OG/NG/AE, cannot run on Game Pass or Skyrim SE, and still requires the same Spatial Audio output bridge underneath. |

---

## 5. System Architecture (Approach B)

### 5.1 High-Level Data Flow & COM Delegation Contract

```
Game (Fallout4.exe / SkyrimSE.exe)
  |
  +---> x3daudio1_7.dll (our proxy)
  |       |-- DLL_PROCESS_ATTACH: patches host .exe IAT entry for CoCreateInstance
  |       |   (ole32.dll / api-ms-win-core-com-l1-1-0.dll) — zero LoadLibrary/COM/locks
  |       |-- X3DAudioInitialize() -> void; lazy-loads System32\X3DAudio1_7.dll, forwards,
  |       |                           records SpeakerChannelMask & SpeedOfSound
  |       |-- X3DAudioCalculate()  -> forwards to System32\X3DAudio1_7.dll (valid finite matrices)
  |       |                           + records RH (x,y,z), L1 gain, channel counts & matrix snapshot
  |       |                           in per-thread correlation ring
  |       +-- Hooked CoCreateInstance()
  |             |-- Intercepts CLSID_XAudio2 + IID_IXAudio2 (2.7)
  |             |-- Calls original CoCreateInstance -> gets real IXAudio2* (2.7)
  |             +-- Returns WrappedIXAudio2 (2.7 COM delegator)
  |
  +---> WrappedIXAudio2 (2.7 ABI)
          |-- Registers IXAudio2EngineCallback (OnProcessingPassStart / OnProcessingPassEnd)
          |-- CreateMasteringVoice -> tracks deviceIndex/channelMask/rate, appends MasteringBedXAPO
          |                           at index gameEffectCount, starts/rebinds SpatialEngine
          |-- CreateSubmixVoice    -> tracks submix volume, channel volumes, send list, and
          |                           audibility of attached XAPOs (ignoring VolumeMeter monitors)
          +-- CreateSourceVoice    -> appends SpatialTapXAPO at index gameEffectCount (retries
                                      without XAPO on failure -> bed-only), tracks voice volume,
                                      channel volumes, send list, per-send output matrix & filter

XAudio2 Realtime Audio Thread (every 10 ms quantum — LOCK-FREE, ALLOC-FREE, NO GRAPH WALKS):
  1. OnProcessingPassStart(): resets staging QuantumPacket slot.
  2. SourceVoice SpatialTapXAPO::Process():
       - Reads flat POD snapshot (seqlock/atomic double-buffer published by control thread).
       - If XAPO_BUFFER_SILENT: skips or emits silent marker (never reads uninitialized pBuffer).
       - If promoted: copies mono float32 (or downmixed/split stereo per StereoEmitterMode),
         applies per-send SVF/1-pole filter if active, statefully resamples to 48 kHz if
         inputRate != 48000, applies smoothed linear effectiveGain directly in float32 PCM,
         writes into QuantumPacket slot tagged with generational voiceId.
       - Leaves XAudio2's buffer untouched so downstream reverb sends receive exact dry audio.
  3. SubmixVoices execute (reverb + 2D categories + overflow/effect-bearing 3D voices).
  4. MasteringVoice MasteringBedXAPO::Process():
       - If XAPO_BUFFER_SILENT: writes zeroed bed frames into QuantumPacket.
       - Else: copies final bed channels (2.0 / 5.1 / 7.1, statefully resampled to 48 kHz if
         needed) into QuantumPacket.
       - If Unified Spatial Mode is active & healthy: zeroes output buffer and sets
         pOut[0].BufferFlags = XAPO_BUFFER_SILENT so XAudio2 emits silence to hardware while
         keeping its clock running.
       - If Bypass / Passthrough / Split Mode: leaves output buffer untouched.
  5. OnProcessingPassEnd():
       - Atomically publishes completed QuantumPacket into lock-free SPSC ring buffer.

Dedicated Spatial Audio Render Thread (COINIT_MULTITHREADED, MMCSS "Pro Audio"):
  1. WaitForSingleObject(hSpatialEvent) + checks stop / rebuild / endpoint-change events.
  2. Pulls exact `frameCount` frames (from BeginUpdatingAudioObjects) via sample-level FIFO
     backed by QuantumPacket ring buffer (with gentle adaptive slip if depth drifts outside [1, 3]).
  3. Writes static bed channels (activated once per stream lifetime; never SetEndOfStream while live).
  4. Writes up to min(activeVoices, availDyn) dynamic ISpatialAudioObjects keyed by generational
     voiceId (calling SetPosition(x,y,z) and SetVolume(1.0f); gain is already ramped in PCM).
     - Checks obj->IsActive(&active) on every pass; calls SetEndOfStream(0) + Release() when a
       voiceId disappears from the quantum or becomes inactive.
  5. EndUpdatingAudioObjects().
```

#### Mandatory COM Delegation Rules
- **Pointer unwrapping:** Every inbound `IXAudio2Voice*` inside `pSendList->pSends[i].pOutputVoice` (`CreateSourceVoice`, `CreateSubmixVoice`, `SetOutputVoices`) and `pDestinationVoice` (`SetOutputMatrix`, `GetOutputMatrix`, `SetOutputFilterParameters`, `GetOutputFilterParameters`) MUST be unwrapped from `Wrapped*Voice*` to its underlying real `IXAudio2Voice*` before forwarding to `XAudio2_7.dll`.
- **`NULL` single-send resolution:** Per XAudio2 semantics (`xaudio2.h`), passing `pDestinationVoice == nullptr` to `SetOutputMatrix`, `GetOutputMatrix`, `SetOutputFilterParameters`, or `GetOutputFilterParameters` targets the voice's sole output voice (or `MasteringVoice` when `pSendList == nullptr`). Our wrapper resolves `nullptr` to the tracked destination voice before lookup/routing.
- **`GetOutputMatrix` consistency:** While a voice is promoted (so its real XAudio2 non-LFE dry matrix rows are zeroed), `WrappedSourceVoice::GetOutputMatrix` returns the **cached vanilla matrix** so game code inspecting current send levels never sees artificial zeros.
- **Effect-chain & index preservation:**
  - `SpatialTapXAPO` (on `SourceVoice`) and `MasteringBedXAPO` (on `MasteringVoice`) are **always appended** at index `gameEffectCount`, preserving game indices `0..gameEffectCount-1` for `EnableEffect`, `DisableEffect`, `GetEffectState`, `SetEffectParameters`, and `GetEffectParameters`.
  - `WrappedVoice::SetEffectChain(pChain)` builds a new chain containing all `pChain` descriptors (0 if `pChain == nullptr`) plus our XAPO appended at the end with `OutputChannels` matching the prior stage's output channels. When `CreateMasteringVoice` is called with `InputChannels == 0` (`XAUDIO2_DEFAULT_CHANNELS`) and no prior `pEffectChain`, resolve `OutputChannels` from `real->GetDeviceDetails(DeviceIndex, &details).OutputFormat.Format.nChannels` (or call `real->CreateMasteringVoice` first and immediately attach `MasteringBedXAPO` via `SetEffectChain` using `realMaster->GetVoiceDetails(&vd).InputChannels`) so `OutputChannels` is never `0` (`XAUDIO2_E_INVALID_CALL`). This guarantees Fallout 4 and Addictol's `MoveMonitors` can attach/replace `AudioVolumeMeter` XAPOs without evicting `MasteringBedXAPO` or `SpatialTapXAPO`.
  - If `real->CreateSourceVoice` fails with our appended `SpatialTapXAPO`, retry once with the unmodified `pEffectChain` and mark that voice permanently bed-only.
- **Voice destruction ordering:** `WrappedVoice::DestroyVoice()` MUST invoke `realVoice->DestroyVoice()` **first** (XAudio2 guarantees `DestroyVoice` blocks until any in-flight `IXAPO::Process` pass on that voice finishes) before unregistering from the control graph and freeing wrapper state.

### 5.2 Key Subsystem Decisions

#### A. Correlating `X3DAudioCalculate` to `IXAudio2SourceVoice` (Scale-Safe, No `NaN`)
We never write `NaN` into `pMatrixCoefficients`. Instead:
1. `X3DAudioCalculate` forwards to `System32\X3DAudio1_7.dll`, leaving `pDSPSettings` 100% valid and finite.
2. It appends a `CalcRecord` (`pMatrixPtr`, `SrcCh`, `DstCh`, `lfeIdx`, `relPosRH`, `calcMatrix[]`, `calcL1`, `timestamp`) into a small per-thread ring buffer (e.g., 32 entries).
3. In `WrappedSourceVoice::SetOutputMatrix(pDestVoice, SrcCh, DstCh, pLevelMatrix, OpSet)`:
   - Resolve `pDestVoice` (`nullptr` -> sole send / `MasteringVoice`).
   - **Reverb/FX send exclusion:** If `pDestVoice` is a tracked `WrappedSubmixVoice` carrying an active reverb effect (always excluded), or a non-reverb audible DSP effect when `BypassEffectSubmixes == false` (see 5.2.C), never treat this send as a 3D dry send; forward unmodified.
   - **Primary match (same-thread pointer + positive proportionality):** Search the current thread's ring buffer (newest first) for matching `(pLevelMatrix == rec.pMatrixPtr, SrcCh == rec.SrcCh, DstCh == rec.DstCh)`. Verify **positive proportionality** across non-LFE entries (`actual[i] ≈ k * rec.calcMatrix[i]` within tolerance `1e-4` for some `k >= 0`, or both all-zero). On match, **consume** the ring entry (so sequential reuse of a single stack buffer across voices maps 1:1) and bind `(voice, pDestVoice)` as this voice's confirmed 3D dry send.
   - **Secondary match (buffer-copied floats):** If no pointer match exists and `actual` is non-zero and non-canonical (not an equal-level/identity 2D matrix such as `[0.5, 0.5]`, `[1, 1]`, or `[1, 0, 0, 1]`), search the current thread's recent unconsumed records by normalized non-LFE direction profile (`actual / L1(actual)` vs `rec.calcMatrix / rec.calcL1` within `1e-3`). Never match all-zero or canonical 2D matrices via a global content-only table.
   - **Sticky `(voice, dryDestVoice)` tracking:** Once `(voice, pDestVoice)` is confirmed 3D, subsequent `SetOutputMatrix` updates to that same `(voice, pDestVoice)` (including when the game scales the matrix to all zeros for occlusion/out-of-range) remain bound to that voice's 3D state until `SetOutputVoices` removes `pDestVoice` or the voice is destroyed.
   - **LFE-preserving dry matrix zeroing:** Always cache the exact incoming `pLevelMatrix`. When the voice is actively promoted to a dynamic spatial object, forward a modified matrix to `XAudio2_7` where **only non-LFE destination rows are zeroed**, leaving the `SPEAKER_LOW_FREQUENCY` row (when present on 5.1/7.1 mixes, e.g., `X3DAUDIO_CALCULATE_REDIRECT_TO_LFE`) untouched so `.1` bass flows into the static bed's LFE channel. On 2.0 stereo (`lfeIdx == -1`), all dry send entries are zeroed.

#### B. Coordinate Transform, Normalization, and `InnerRadius`
- From `X3DAUDIO_LISTENER` and `X3DAUDIO_EMITTER`:
  - Normalize `Front = normalize(OrientFront)` (fallback `(0, 0, 1)` if degenerate).
  - Compute `Right = cross(OrientTop, Front)`. If `||Right|| < 1e-5`, pick fallback perpendicular vector from `(0, 1, 0)` or `(1, 0, 0)`; normalize `Right`.
  - Compute orthonormal `Up = cross(Front, Right)`.
  - Offset `d = Emitter.Position - Listener.Position`.
  - Project into listener-local right-handed Spatial Audio meters:
    - `x = dot(d, Right) * unitScale` (`+X` right)
    - `y = dot(d, Up) * unitScale` (`+Y` up)
    - `z = -dot(d, Front) * unitScale` (`-Z` forward, `+Z` behind)
- **Units to meters (`DistanceScale`):**
  - Default (`DistanceScale = 0.0` in INI): auto-derive `unitScale = clamp(343.5f / SpeedOfSound, 0.001f, 10.0f)` from `X3DAudioInitialize`'s `SpeedOfSound` parameter (falling back to `1.0f` if `SpeedOfSound <= 0.0f`).
  - Explicit non-zero `DistanceScale` overrides auto-scale.
- **Zero-distance & `InnerRadius` guard:**
  - If `||posRH|| < 0.10f` meters (including `(0,0,0)` or emitters inside `InnerRadius`), clamp position onto a `0.10 m` sphere along the last valid direction (or `(0, 0, -0.10f)` if no prior direction) so `SetPosition` never receives `NaN` or violently flips left/right on tiny head twitches while keeping zero double-routing complexity.

#### C. Exact L1 Dry Gain, Submix Graph, Effect Classification, and Filters
1. **L1 dry scalar gain (live-verified against `X3DAudio1_7.dll`):**
   - Compute `lfeIdx` from the active mastering `SpeakerChannelMask`: if `(mask & SPEAKER_LOW_FREQUENCY) != 0` and `DstCh == popcount(mask)`, `lfeIdx = popcount(mask & (SPEAKER_LOW_FREQUENCY - 1))`; otherwise `lfeIdx = -1`.
   - For source channel `s`:
     `dryScalarGain(s) = sum_{d = 0..DstCh-1, d != lfeIdx} actualMatrix[SrcCh * d + s]`
   - For stereo downmix (`SrcCh == 2`, `StereoEmitterMode = downmix`):
     `dryScalarGain = (dryScalarGain(0) + dryScalarGain(1)) * 0.5f`
   - Because L1 is linear-homogeneous, any post-`X3DAudioCalculate` scalar multiplication applied by the game before `SetOutputMatrix` is captured identically with zero error.
2. **Control-thread submix graph evaluation (lock-free audio thread):**
   - Control thread tracks every `WrappedSubmixVoice` (`volume`, `channelVolumes`, `sendList`, `hasAudibleEffect`) and `WrappedMasteringVoice` (`volume`, `channelVolumes`) under a control-thread graph mutex.
   - Whenever any voice/submix calls `SetVolume`, `SetChannelVolumes`, `SetOutputVoices`, `SetEffectChain`, `EnableEffect`, `DisableEffect`, or `CommitChanges(OpSet)`, the control thread recomputes each affected `WrappedSourceVoice`'s scalar `downstreamSubmixGain` (product of linear gains along the dry path from `dryDestVoice` up to `MasteringVoice`) and boolean `hasAudibleEffectInDryPath`, then publishes a flat POD snapshot (`effectiveGain`, `posRH`, `promoted`, `outputFilterParams`, `voiceId`) via a per-voice seqlock/atomic double-buffer.
   - `SpatialTapXAPO::Process()` reads only that flat POD snapshot: zero mutexes, zero pointer traversal, zero heap allocations.
3. **Metering vs reverb vs audible DSP submix effect classification:**
   - When an effect is attached to a `SubmixVoice` (`CreateSubmixVoice` or `SetEffectChain`), inspect `pEffect` on the control thread by calling `QueryInterface` for **`IID_IXAPO_27` (`{A90BC001-E897-E897-55E4-9E4700000000}`) first** (falling back to Windows 8+ `IID_IXAPO` `{A410B984-9839-4819-A0BE-2856AE6B3ADB}`), then calling `IXAPO::GetRegistrationProperties` (`clsid`, `FriendlyName`) and releasing the returned `XAPO_REGISTRATION_PROPERTIES*` with `XAPOFree` (`CoTaskMemFree`). (Live probing confirmed XAudio2.7's native `AudioVolumeMeter` returns `E_NOINTERFACE` for Windows 8+ `IID_IXAPO` and `S_OK` only for `IID_IXAPO_27`.)
   - **Pass-through metering XAPOs** (XAudio2.7 `CLSID_AudioVolumeMeter = {CAC1105F-619B-4D04-831A-44E1CBF12D57}`, XAudio2.9 `{4FC3B166-972A-40CF-BC37-7DB03DB2FBA3}`, or `FriendlyName` containing `VolumeMeter`) are classified as **non-blocking** so Fallout 4's audio monitors do not prevent 3D promotion.
   - **Reverb XAPOs** (`FriendlyName` containing `Reverb` or known XAudio2/XAPOFX reverb CLSIDs) set `isReverbSubmix = true` and are **always** left untouched in XAudio2 so reverb tails mix cleanly into the static bed.
   - Submixes with other active **audible DSP effects** (EQ, compressor, Pip-Boy/helmet filters, or unrecognized non-meter effects) set `hasAudibleEffect = true`: if a 3D voice's dry path traverses an active audible-FX submix, keep that voice in the static bed unless INI `BypassEffectSubmixes = true`.
4. **Gain application & `SetVolume` `[0, 1]` rule:**
   - Because `ISpatialAudioObject::SetVolume` rejects values `> 1.0f` (`E_INVALIDARG`), `SpatialTapXAPO` applies the clamped linear `effectiveGain` (capped at `16.0f` against `Inf`/`NaN`) directly to the copied float32 PCM samples with a short per-sample linear ramp across quantum boundaries (eliminating zipper noise and click artifacts), and the render thread always passes `ISpatialAudioObject::SetVolume(1.0f)`.
5. **Deferred `OperationSet` & per-send output filter:**
   - Non-immediate calls (`OperationSet != XAUDIO2_COMMIT_NOW`) stage updates keyed by `OperationSet` and commit atomically on `WrappedIXAudio2::CommitChanges(OperationSet)`.
   - If the dry send uses `XAUDIO2_SEND_USEFILTER` and receives `SetOutputFilterParameters`, `SpatialTapXAPO` mirrors XAudio2's documented 2-pole SVF (`LowPassFilter`, `BandPassFilter`, `HighPassFilter`, `NotchFilter` — the 4 types in XAudio2.7; 1-pole types `4..5` also supported defensively) on the copied spatial PCM buffer only, leaving XAudio2's buffer untouched for reverb sends.
6. **Multi-channel 3D sources:**
   - `1 ch` (mono): 1 dynamic spatial object.
   - `2 ch` (stereo 3D emitter): controlled by INI `StereoEmitterMode` (`downmix` default = 1 dynamic object at emitter center; `split` = 2 dynamic objects using `ChannelRadius` + `pChannelAzimuths`; `bed` = keep in static bed).
   - `> 2 ch`: keep in static bed.

#### D. Dynamic Object Budget, Priority, and Static Bed Mapping
- Query `maxDynamic = client->GetMaxDynamicObjectCount()` on the active endpoint. Spatial mode activates **only** when `maxDynamic > 0`.
- Static bed mask derives dynamically from `MasteringVoice`'s actual channel count and `dwChannelMask`:
  - **`2 ch` (native `XAudio2_7.dll` under DTS Headphone:X):** Controlled by INI `StereoBedMode`:
    - `stereo` (default, my call): `AudioObjectType_StereoLeft | AudioObjectType_StereoRight` (head-locked stereo for crisp, uncolored 2D UI, Pip-Boy, and music alongside full 3D dynamic objects — verified live on DTS Headphone:X).
    - `speakers`: `AudioObjectType_FrontLeft | AudioObjectType_FrontRight` (virtualized front speakers for the 2D/reverb bed).
  - **`6 ch` (`5.1`):** `FL | FR | FC | LFE | (BL|BR or SL|SR per mask)`.
  - **`8 ch` (`7.1`):** `FL | FR | FC | LFE | BL | BR | SL | SR`.
- **Overflow priority:** If active 3D voices exceed `min(availDyn, MaxDynamicObjects)`, rank by perceptual `effectiveGain` with hysteresis so voices do not thrash; demoted overflow voices restore their cached real `SetOutputMatrix` on XAudio2 and play seamlessly through the static bed.

#### E. Clock Sync, Stateful Resampling, Arbitrary `frameCount`, and Hot-Swap
- **Normal fast path (`48000 Hz`, 480 frames = 10 ms on both sides):** Zero resampling; 1:1 quantum transfer.
- **Stateful resampling (`inputRate != 48000`):** Each `SpatialTapXAPO` and `MasteringBedXAPO` channel maintains persistent fractional phase + overlap samples across quanta so non-48 kHz streams (e.g., 44.1 kHz or 22.05 kHz alternating 220/221 frames) convert to `48000 Hz` without 100 Hz boundary clicks.
- **Sample-level FIFO + adaptive slip:** The lock-free SPSC quantum ring buffer (capacity 6 quanta, target fill 2 quanta = 20 ms) feeds a sample-level FIFO on the Spatial Audio render thread so **any** `frameCount` returned by `BeginUpdatingAudioObjects` is served cleanly. If FIFO fill drifts outside `[1, 3]` quanta, apply gentle 1-sample slip or ~0.1% fractional rate nudge uniformly across the bed and all dynamic voices simultaneously (zero dry-vs-reverb separation). On underrun, apply a 3 ms fade to silence.
- **Object lifecycle (`ISpatialAudioObject`):**
  - Static bed objects are activated once per stream lifetime and never given `SetEndOfStream` while streaming.
  - Dynamic objects are mapped by generational `voiceId` (`uint64_t` incremented per voice creation/promotion). On each pass: check `obj->IsActive(&active)`; if `FALSE`, release and drop; if a `voiceId` is absent from the current quantum, call `SetEndOfStream(0)` and `Release()`. Never call `SetPosition`/`SetVolume` on static objects or after `SetEndOfStream`.
- **Endpoint hot-swap & Addictol coordination:**
  - **With Addictol `bAudioSwitch = true`:** When the default output device changes (including switching to non-spatial speakers or unplugging USB headphones), Addictol destroys and recreates `MasteringVoice`. `WrappedMasteringVoice::DestroyVoice()` cleanly pauses spatial capture and signals the render thread to stop/release the old stream; the subsequent `CreateMasteringVoice()` + `MasteringBedXAPO::LockForProcess()` re-queries `GetMaxDynamicObjectCount()` on the new default endpoint and either activates a fresh `ISpatialAudioObjectRenderStream` (`maxDynamic > 0`) or stays in clean XAudio2 passthrough (`maxDynamic == 0`).
  - **Without Addictol (native `XAudio2_7.dll`):** Our `IMMNotificationClient::OnDefaultDeviceChanged` + `SPTLAUDCLNT_E_RESOURCES_INVALIDATED` handler rebuilds `ISpatialAudioObjectRenderStream` whenever Spatial Sound is toggled on/off on the current endpoint or switched between spatial endpoints (if `maxDynamic == 0`, flips `spatialActive = false`, restores all cached matrices, and un-mutes `MasteringBedXAPO`). As noted in Section 2 Non-Goals, physical unplug of the startup USB device on raw `XAudio2_7.dll` without Addictol halts `XAudio2_7` itself and is out of scope for v1.

#### F. Early Hooking, Threading, and Clean Shutdown
- **`DLL_PROCESS_ATTACH`:** Strictly performs in-memory PE IAT patching of `CoCreateInstance` (`ole32.dll` and `api-ms-win-core-com-l1-1-0.dll`) on the host executable (`GetModuleHandleW(nullptr)`). Zero `LoadLibrary`, zero COM calls, zero thread creation, zero heap allocations under the OS loader lock.
- **Lazy initialization:** First call to intercepted `CoCreateInstance(CLSID_XAudio2)` or `X3DAudioInitialize` loads `C:\Windows\System32\X3DAudio1_7.dll`, reads `x3daudio1_7_spatial.ini`, and opens the session log via `std::call_once`. If `X3DAudioInitialize` runs and `WrappedIXAudio2` was never instantiated (e.g., an external mod bypassed the host IAT hook), log an explicit error explaining why Spatial Audio is inactive and pass `X3DAudio` calls straight through safely.
- **COM threading:** Call `CoInitializeEx(nullptr, COINIT_MULTITHREADED)` strictly on our dedicated Spatial Audio render thread, never on any game thread (100% safe with Addictol `bCOMInit = true`).
- **Clean shutdown:** Tear down the Spatial Audio render thread and stream synchronously when `WrappedMasteringVoice::DestroyVoice()` runs or `WrappedIXAudio2::Release()` hits refcount `0`. In `DllMain(DLL_PROCESS_DETACH, lpvReserved)`: if `lpvReserved != nullptr` (process terminating), do **not** join threads or invoke COM `Stop()`/`Release()` under the loader lock.

---

## 6. User-Facing Conventions (Proposed Defaults)

Following widely used Bethesda root-DLL conventions (`x3daudio1_7_hrtf`, `HighFPSPhysicsFix`, `alsoft.ini`, `ReShade`, `ENB`):

1. **Install layout (game root next to `Fallout4.exe` / `SkyrimSE.exe`, or MO2 Root Builder `root/`):**
   - `x3daudio1_7.dll` — single required binary (works out of the box with no INI file, zero F4SE dependency).
   - `x3daudio1_7_spatial.ini` — optional standalone plain INI config next to the DLL.
   - `x3daudio1_7_spatial.log` — overwritten each launch; falls back to `%LOCALAPPDATA%\x3daudio1_7_spatial\x3daudio1_7_spatial.log` if the game folder is read-only (e.g., `Program Files` / PC Game Pass).
   - **Optional Fallout 4 MCM UI addon (zero `.esp`, zero Papyrus, zero F4SE in core DLL):**
     - `Data/MCM/Config/SpatialAudioBridge/config.json` (`"pluginRequirements": []`, using `ModSettingBool` / `ModSettingInt` / `ModSettingFloat` / `ModSettingString`)
     - `Data/MCM/Config/SpatialAudioBridge/settings.ini` (defaults)
     - MCM saves user changes to `Data/MCM/Settings/SpatialAudioBridge.ini`.
   - **Config precedence & live INI hot-reload:** On startup and every ~500 ms on the background Spatial Audio thread (lightweight `GetFileAttributesExW` mtime check, never on the XAudio2 audio thread), the DLL loads defaults -> overlays `x3daudio1_7_spatial.ini` (if present) -> overlays `Data/MCM/Settings/SpatialAudioBridge.ini` (if present, taking priority when edited via MCM). Changing live-safe settings (`Enabled`, `Mode`, `StereoBedMode`, `MaxDynamicObjects`, `DistanceScale`, `StereoEmitterMode`, `BypassEffectSubmixes`, `Level`) applies immediately without restarting the game (`Mode` or `StereoBedMode` changes trigger a clean stream rebuild on the render thread).
2. **INI settings (`x3daudio1_7_spatial.ini`, my proposed defaults):**
   ```ini
   [General]
   Enabled = true
   ; unified = 3D dynamic objects + static bed in one Spatial Audio stream (recommended)
   ; split   = 3D dynamic objects in Spatial Audio, 2D/reverb left on XAudio2 (diagnostic fallback)
   Mode = unified
   ; 2.0 bed routing when MasteringVoice is stereo (XAudio2_7 default):
   ; stereo   = AudioObjectType_StereoLeft | StereoRight (head-locked crisp 2D UI/music/reverb)
   ; speakers = AudioObjectType_FrontLeft | FrontRight (virtualized front speakers)
   StereoBedMode = stereo
   MaxDynamicObjects = 128
   ; 0.0 = auto-derive meters from X3DAudioInitialize SpeedOfSound (343.5 / SpeedOfSound)
   DistanceScale = 0.0
   ; 2-channel 3D emitter handling: downmix | split | bed
   StereoEmitterMode = downmix
   ; Keep 3D voices routed through audible DSP submixes (EQ/helmet/radio) in bed unless true
   BypassEffectSubmixes = false
   ; Live A/B toggle hotkey (Win32 VK hex or 0 to disable). Default: Shift+F11
   ToggleHotkey = 0x7A
   ToggleHotkeyShift = true

   [Logging]
   ; off | error | warn | info | debug
   Level = info
   ```
3. **Live A/B Toggle (`Shift+F11`, configurable):**
   - Non-conflicting with Fallout 4 (`F5`/`F9`), ReShade (`Home`), Community Shaders (`End`), and Steam (`Shift+Tab`/`F12`).
   - Polled edge-triggered via `GetAsyncKeyState` on the Spatial Audio render thread (zero WndProc/DirectInput hooks). Atomically switches between Spatial Audio and vanilla XAudio2 passthrough (restoring cached dry matrices and un-muting `MasteringBedXAPO`) and logs the transition.

---

## 7. Build, Dependencies, and Phasing (Left to Builder)

- **Toolchain:** MSVC (`cl.exe` from VS Community 2026 / MSVC 14.52) + Windows 11 SDK `10.0.26100.0` + CMake, C++20, static CRT (`/MT` recommended to avoid VC++ redist dependency).
- **Dependencies:** Standard Win32/COM/WASAPI/SpatialAudio SDK headers only for the DLL; lightweight unit test framework (e.g., Catch2 or self-contained harness) for offline tests.
- **Phased Implementation:**
  - **Phase 1 (Core Math, DSP, Graph, Lock-Free Primitives + Unit Tests):** Coordinate transform, L1 dry gain extraction verified against live `System32\X3DAudio1_7.dll`, correlation matcher, XAudio2 2-pole SVF + 1-pole filter replica, stateful resampler, lock-free SPSC quantum ring buffer + sample FIFO, control-thread submix graph solver, INI parser.
  - **Phase 2 (End-to-End Proxy DLL — Split Mode Milestone):** `x3daudio1_7.dll` exports (`void X3DAudioInitialize`, `X3DAudioCalculate`) + host IAT `CoCreateInstance` hook + `WrappedIXAudio2` (full 2.7 ABI, pointer unwrapping, effect-chain appending) + `SpatialTapXAPO` (`IID_IXAPO_27` + `IID_IXAPO`) + `ISpatialAudioObjectRenderStream` dynamic objects.
  - **Phase 3 (Unified Spatial Stream — Full Approach B):** `MasteringBedXAPO` + `IXAudio2EngineCallback` quantum commit + dynamic bed mask (`2.0 stereo/speakers`, `5.1`, `7.1`) + adaptive slip + `IMMNotificationClient` & Addictol `MasteringVoice` swap coordination + `Shift+F11` live A/B toggle + background INI hot-reload & optional 2-file MCM addon (`Data/MCM/Config/SpatialAudioBridge/{config.json, settings.ini}`).

---

## 8. Verification & Test Strategy

1. **Automated Unit Tests (offline C++ suite):**
   - Coordinate transform: cardinal directions, arbitrary rotated listener bases, degenerate/collinear `OrientFront`/`OrientTop`, `(0,0,0)` and `InnerRadius` clamping.
   - Live `System32\X3DAudio1_7.dll` L1 parity tests: call real `X3DAudioInitialize` + `X3DAudioCalculate` across `2.0`, `5.1`, and `7.1` layouts (including overhead, `InnerRadius`, `ZEROCENTER`, `REDIRECT_TO_LFE`, and stereo emitters), verifying L1 dry gain extraction matches exact volume curve * cone attenuation within `< 0.01 dB`.
   - Correlation tests: same-thread unmodified matrix, post-calculate scaled matrix, reused single stack buffer across multiple voices, buffer-copied matrix, canonical 2D matrices (`[0.5, 0.5]`, `[0, 0]`) NOT falsely promoted, and reverb-submix sends excluded.
   - Control-thread submix graph tests: multi-hop volume sliders, `AudioVolumeMeter` non-blocking classification vs audible FX submix blocking, `OperationSet` deferred commits, `SetEffectChain` / `SetEffectChain(NULL)` index preservation, `DestroyVoice` safety.
   - Filter & resampler tests: XAudio2 SVF frequency response, stateful 44.1 kHz / 22.05 kHz -> 48 kHz cross-quantum continuity (zero boundary discontinuities), arbitrary `frameCount` FIFO re-chunking.
   - Lock-free SPSC ring buffer stress test: concurrent producer/consumer, underrun fade, overrun slip without locks or allocations.
2. **Hardware Integration Harness (standalone C++ executable on live `XAudio2_7.dll` + DTS Headphone:X):**
   - Feeds synthetic 48 kHz mono/stereo voices through real `CoCreateInstance(CLSID_XAudio2)` + our `x3daudio1_7.dll` orbiting horizontally and vertically (`+Y` overhead / `-Y` below), testing `SpatialTapXAPO` + `MasteringBedXAPO`, `SetEffectChain` re-attachment, `MasteringVoice` destroy/recreate swap, `Shift+F11` live A/B toggle, and `GetOutputMatrix` consistency.
3. **In-Game Fallout 4 Verification (user's live MO2 setup with Addictol 1.9.0 `bAudioSwitch = true`, `bCOMInit = true`, JSRS, LOST Audio Tweaks):**
   - Verify `x3daudio1_7_spatial.log` confirms `Spatial Unified Mode` active with `128` dynamic objects and `2.0` (`StereoLeft | StereoRight`) static bed matching `XAudio2_7`'s mastering voice alongside Addictol.
   - Verify vertical height localization (turret/vertibird/NPC on stairs or overpass), 360-degree rotation, occlusion LPF behind walls, LOST Audio Tweaks reverb sync (zero pre-echo/comb filtering), in-game Master/Effects/Voice/Radio sliders, pause menu muting, `Shift+F11` A/B toggle, and switching output device mid-game (headphones -> monitor speakers -> headphones) via Addictol `bAudioSwitch`.
