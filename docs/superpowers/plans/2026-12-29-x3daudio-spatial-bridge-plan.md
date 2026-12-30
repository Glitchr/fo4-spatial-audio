# Implementation Plan: X3DAudio-to-Windows Spatial Audio Bridge (`x3daudio1_7.dll`)

**Date:** 2026-12-29
**Status:** Cleared by plan review (awaiting user approval)
**Spec:** [2026-12-29-x3daudio-spatial-bridge-design.md](../specs/2026-12-29-x3daudio-spatial-bridge-design.md)
**Repo Root:** `D:\Documents\dev\projects\fo4-spatial-audio`
**Toolchain (verified):** Visual Studio Community 2026 (`MSVC 14.52.37025`), `cmake 4.3.1-msvc1`, `ninja`, Windows 11 SDK `10.0.26100.0`, C++20, static CRT (`/MT` / `MultiThreaded`), `/W4 /WX` (zero warnings), zero external third-party dependencies (self-contained C++20 test harness + `ctest`).

---

## Architecture & Module Map (Cross-Task Interface Contract)

All library code lives in `namespace fo4_spatial`. Every `.cpp` and `.h` file is modular (< ~250 lines where practical, zero duplicated helpers). Proxy, test, and harness TUs MUST **never** `#include <xaudio2.h>` or `<x3daudio.h>` from Windows 8+ SDK; all 2.7/1.7 declarations come exclusively from `src/proxy/xaudio27_abi.h` and `src/proxy/x3daudio17_abi.h`.

```text
CMakeLists.txt                       # Targets: spatial_core (static lib), x3daudio1_7 (DLL),
                                     #          unit_tests (exe via ctest), hw_harness (exe)
                                     # Win32 link libs: ole32, avrt, uuid, user32
src/
├── core/                            # Pure C++20 (no COM/WASAPI/SpatialAudio runtime required)
│   ├── types.h                      # Shared PODs: Vec3, FilterParams, VoiceSnapshot, BridgeConfig,
│   │                                #              StereoBedMode, StereoEmitterMode, BridgeMode, LogLevel
│   ├── math_spatial.h / .cpp        # LH->RH transform, ComputeEmitterChannelPositionsRH (split stereo),
│   │                                # AutoDistanceScale, InnerRadius 0.10m clamp, L1 non-LFE dry gain,
│   │                                # FindLfeChannelIndex, BuildLfePreservingZeroMatrix,
│   │                                # SpeakerMaskToSpatialBedOrder (SPEAKER_* -> AudioObjectType order)
│   ├── correlation.h / .cpp         # Per-thread CalcRecord ring (guarded srcCh<=2, dstCh<=8),
│   │                                # pointer+proportionality matcher, non-canonical fallback,
│   │                                # reverb/FX exclusion, sticky voice binding
│   ├── filter_svf.h / .cpp          # Stable Chamberlin 2-pole SVF (0..3) + defensive 1-pole (4..5)
│   ├── resampler.h / .cpp           # Per-channel stateful cubic-Hermite resampler (phase + overlap)
│   ├── quantum_queue.h / .cpp       # Lock-free SPSC QuantumPacket ring (cap 6, heap-allocated once)
│   │                                # + SpatialSampleFifo (per-voiceId span tracking, arbitrary frameCount,
│   │                                #   adaptive slip, 3ms underrun fade)
│   ├── voice_snapshot.h             # Lock-free Seqlock<VoiceSnapshot> for audio-thread POD reads
│   └── submix_graph.h / .cpp        # Control-thread send graph (source+submix+mastering volume/channelVol
│                                    # + edge matrix gain), AudioVolumeMeter vs Reverb vs AudibleFX classifier,
│                                    # all 6 OperationSet deferred ops + XAUDIO2_COMMIT_ALL (0),
│                                    # overflow budget priority + hysteresis
├── config/
│   ├── ini_config.h / .cpp          # Plain INI parser (root string/bool keys + MCM typed b/i/f keys),
│   │                                # precedence (defaults -> root INI -> MCM INI), mtime ConfigWatcher,
│   │                                # read-only log path fallback
│   └── logger.h / .cpp              # Lock-safe session logger (off/error/warn/info/debug)
├── proxy/
│   ├── x3daudio17_abi.h             # Exact #pragma pack(push,1) X3DAudio 1.7 structs, flags, and
│   │                                # void X3DAudioInitialize / void X3DAudioCalculate prototypes
│   ├── xaudio27_abi.h               # Exact #pragma pack(push,1) XAudio2.7 COM interfaces & GUIDs
│   │                                # (IXAudio2 16 slots, IXAudio2Voice 19 slots no IUnknown,
│   │                                # 3-field XAUDIO2_VOICE_DETAILS_27, 6-param CreateMasteringVoice,
│   │                                # 1-param GetState, IID_IXAPO_27, CLSID_AudioVolumeMeter_27)
│   ├── xapo_base.h / .cpp           # Dual-IID IXAPO base (IID_IXAPO_27 + Windows 8+ IID_IXAPO) +
│   │                                # InspectEffectMetadata (queries IID_IXAPO_27 first, frees via XAPOFree)
│   ├── spatial_tap_xapo.h / .cpp    # SourceVoice in-place tap (XAPO_BUFFER_SILENT, per-ch SVF + resampler,
│   │                                # mono/downmix/split-stereo, [0,16] finite gain clamp + ramp,
│   │                                # slot/frame bounds checks, leaves XAudio2 buffer intact for reverb)
│   ├── mastering_bed_xapo.h / .cpp  # MasteringVoice in-place capture (2.0/5.1/7.1 bed capture,
│   │                                # zeros output + XAPO_BUFFER_SILENT in Unified Mode)
│   ├── wrapped_voices.h / .cpp      # WrappedMasteringVoice, WrappedSubmixVoice, WrappedSourceVoice
│   │                                # (pointer unwrap, NULL single-send, GetOutputMatrix cache,
│   │                                # SetEffectChain append at gameEffectCount on BOTH Master & Source,
│   │                                # SetOutputFilterParameters/GetOutputFilterParameters, DestroyVoice order)
│   ├── wrapped_xaudio2.h / .cpp     # WrappedIXAudio2 (2.7 COM delegator, control-plane voice registry,
│   │                                # SetSpatialActive(bool), SetDynamicBudget(uint32_t), CommitChanges,
│   │                                # EngineCallback quantum commit, Addictol MasteringVoice Swap sync)
│   ├── iat_hook.h / .cpp            # Pure in-memory PE IAT patch for CoCreateInstance
│   │                                # (ole32.dll & api-ms-win-core-com-l1-1-0.dll)
│   ├── x3daudio_proxy.cpp           # DllMain (pure IAT patch on attach, lpvReserved detach guard),
│   │                                # void X3DAudioInitialize, X3DAudioCalculate, lazy init
│   └── x3daudio1_7.def              # Exact 2 exports: X3DAudioInitialize, X3DAudioCalculate
└── spatial/
    ├── spatial_engine.h / .cpp      # Dedicated COINIT_MULTITHREADED MMCSS "Pro Audio" render thread,
    │                                # ISpatialAudioClient / ISpatialAudioObjectRenderStream,
    │                                # ISpatialAudioObjectRenderStreamNotify (OnAvailableDynamicObjectCountChange),
    │                                # GetMaxDynamicObjectCount > 0 gate, SPEAKER_*->AudioObjectType static bed,
    │                                # generational voiceId lifecycle (IsActive + SetEndOfStream(0)),
    │                                # Shift+F11 edge-triggered toggle, 500ms INI hot-reload poll
    └── device_monitor.h / .cpp      # IMMNotificationClient::OnDefaultDeviceChanged + rebuild signal
tests/
├── test_framework.h                 # Zero-dep assertion & test-registry header
├── test_main.cpp                    # Test runner returning non-zero on failure
├── test_math_spatial.cpp            # Coord transform, split-stereo azimuths, InnerRadius,
│                                    # SpeakerMaskToSpatialBedOrder, live System32\X3DAudio1_7 L1 parity
├── test_correlation.cpp             # Pointer+proportionality, reuse, copied buf, bounds, canonical/reverb reject
├── test_filter_resampler.cpp        # SVF/1-pole response, HP@1.0, high-Q stability, stateful resampler
├── test_quantum_queue.cpp           # Seqlock + SPSC stress, mid-pull voice start/end FIFO, slip, fade
├── test_submix_graph.cpp            # Source/Submix/Master volume+channelVol+edgeMatrix, VolumeMeter vs Reverb
│                                    # vs FX, all 6 deferred ops + XAUDIO2_COMMIT_ALL, overflow hysteresis
├── test_ini_config.cpp              # Defaults, root->MCM precedence, MCM settings.ini parse, mtime hot-reload
├── test_xaudio27_abi.cpp            # Static pack(1) asserts (2.7 + X3DAudio1.7) + live XAudio2_7 wrappers,
│                                    # SetEffectChain (Master+Source), CLSID_AudioVolumeMeter, Swap teardown
└── hw_harness.cpp                   # Standalone live DTS Headphone:X + XAudio2_7 harness (static x3daudio1_7 link)
packaging/
└── mcm/
    └── MCM/
        └── Config/
            └── SpatialAudioBridge/
                ├── config.json      # Zero-ESP Fallout 4 MCM UI ("pluginRequirements": [], ModSettingBool/Int/Float)
                └── settings.ini     # Matching MCM default values ([General] + [Logging])
```

### Build & Test Command Baseline

```powershell
cmd /c 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake -S "D:\Documents\dev\projects\fo4-spatial-audio" -B "D:\Documents\dev\projects\fo4-spatial-audio\build" -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build "D:\Documents\dev\projects\fo4-spatial-audio\build" && ctest --test-dir "D:\Documents\dev\projects\fo4-spatial-audio\build" --output-on-failure'
```

---

## Phase 1: Core Math, DSP, Graph, Lock-Free Queue & Config (Offline TDD)

Every task follows strict TDD: write failing tests first, confirm they fail for the stated reason, implement the minimum clean code to pass, and re-run `ctest`.

### Task 1.1: CMake Scaffold, Test Harness, and Shared POD Types (`CMakeLists.txt`, `src/core/types.h`)
- **Produces:** `CMakeLists.txt`, `src/core/types.h`, `tests/test_framework.h`, `tests/test_main.cpp`.
- **CMake targets & link libraries:**
  - Global settings: `CMAKE_CXX_STANDARD 20`, `CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded"`, `/W4 /WX /permissive- /EHsc`, `NOMINMAX`, `WIN32_LEAN_AND_MEAN`.
  - `spatial_core` (`STATIC`): `src/core/*.cpp`, `src/config/*.cpp`, `src/spatial/*.cpp`; links `ole32`, `avrt`, `uuid`, `user32`.
  - `x3daudio1_7` (`SHARED`, `PREFIX ""`, `OUTPUT_NAME "x3daudio1_7"`): `src/proxy/*.cpp` + `src/proxy/x3daudio1_7.def`; links `spatial_core`, `ole32`, `avrt`, `uuid`, `user32`.
  - `unit_tests` (`EXECUTABLE`, registered with `add_test`): `tests/test_*.cpp` + `src/proxy/xapo_base.cpp`, `src/proxy/spatial_tap_xapo.cpp`, `src/proxy/mastering_bed_xapo.cpp`, `src/proxy/wrapped_voices.cpp`, `src/proxy/wrapped_xaudio2.cpp`; links `spatial_core`, `ole32`, `avrt`, `uuid`, `user32`.
  - `hw_harness` (`EXECUTABLE`): `tests/hw_harness.cpp`; links `x3daudio1_7`, `ole32`.
- **Key contracts in `src/core/types.h`:**
  - `struct Vec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };`
  - `enum class BridgeMode : uint8_t { Unified = 0, Split = 1 };`
  - `enum class StereoBedMode : uint8_t { Stereo = 0, Speakers = 1 };`
  - `enum class StereoEmitterMode : uint8_t { Downmix = 0, Split = 1, Bed = 2 };`
  - `enum class LogLevel : uint8_t { Off = 0, Error = 1, Warn = 2, Info = 3, Debug = 4 };`
  - `struct FilterParams { uint32_t type = 0; float frequency = 1.0f; float oneOverQ = 1.0f; bool enabled = false; };`
  - `struct VoiceSnapshot` (trivially copyable POD for seqlock): `uint64_t voiceId = 0; bool promoted = false; StereoEmitterMode stereoMode = StereoEmitterMode::Downmix; uint32_t channelCount = 1; Vec3 channelPosRH[2] = {}; float channelGain[2] = {0.0f, 0.0f}; FilterParams outputFilter = {};`
  - `struct BridgeConfig` with exact spec defaults: `enabled = true`, `mode = BridgeMode::Unified`, `stereoBedMode = StereoBedMode::Stereo`, `maxDynamicObjects = 128`, `distanceScale = 0.0f`, `stereoEmitterMode = StereoEmitterMode::Downmix`, `bypassEffectSubmixes = false`, `toggleHotkey = 0x7A`, `toggleHotkeyShift = true`, `logLevel = LogLevel::Info`.
  - `constexpr uint32_t kSpatialSampleRate = 48000; constexpr uint32_t kMaxBedChannels = 8; constexpr uint32_t kMaxQuantumFrames = 1024; constexpr uint32_t kMaxDynamicSlots = 128;`
- **Verification:** `cmake --build build && ctest --test-dir build --output-on-failure` compiles with 0 warnings and passes smoke test.

### Task 1.2: Coordinate Transform, Split-Stereo Azimuths, L1 Dry Gain & Bed Channel Mapping (`src/core/math_spatial.h/.cpp`, `src/proxy/x3daudio17_abi.h`)
- **Produces:** `src/proxy/x3daudio17_abi.h` (created early so `test_math_spatial.cpp` never includes Windows 8+ `<x3daudio.h>`!) and `src/core/math_spatial.h/.cpp`.
- **TDD first (`tests/test_math_spatial.cpp`):**
  1. Cardinal LH->RH tests: listener `(0,0,0)` facing `+Z`, up `+Y`: emitter `(+2,0,0) -> (+2,0,0)`, `(0,+3,0) -> (0,+3,0)`, `(0,0,+4) -> (0,0,-4)`, `(0,0,-4) -> (0,0,+4)`.
  2. Rotated listener basis (90 deg yaw + 45 deg pitch) and degenerate/collinear `OrientFront`/`OrientTop` -> finite normalized output, zero `NaN`.
  3. `ComputeEmitterChannelPositionsRH`: 2-ch emitter with `ChannelRadius = 2.0f`, `pChannelAzimuths = {3*PI/2, PI/2}` (left/right) produces distinct left/right RH positions offset along emitter's horizontal basis; azimuth `X3DAUDIO_2PI` (LFE sentinel) places channel at emitter center (and flags LFE).
  4. `ComputeUnitScale(speedOfSound, overrideScale)`: `343.5f -> 1.0f`, `24045.0f -> 0.0142857f`, `0.0f -> 1.0f`, explicit non-zero override wins, clamped to `[0.001f, 10.0f]`.
  5. Zero-distance & `InnerRadius` clamp: `(0,0,0)` or `r = 0.02 m` clamps to `0.10 m` radius along `lastValidDir` (or `(0,0,-0.10f)`).
  6. `SpeakerMaskToSpatialBedOrder`: verifies exact mapping from XAudio2/WAVEFORMATEXTENSIBLE `SPEAKER_*` channel bit order to `AudioObjectType` values for `2.0 (stereo vs speakers)`, `5.1 (0x003F)`, `5.1_SURROUND (0x060F)`, and **`7.1_SURROUND (0x063F)`** — specifically asserting channel 4/5 map to `AudioObjectType_BackLeft/BackRight` (bits 7/8) and channel 6/7 map to `AudioObjectType_SideLeft/SideRight` (bits 5/6) (NOT swapped!).
  7. **Live `C:\Windows\System32\X3DAudio1_7.dll` L1 parity test:** dynamically loads `System32\X3DAudio1_7.dll`, invokes `void X3DAudioInitialize` + `X3DAudioCalculate` across `2.0 (0x0003)`, `5.1 (0x003F)`, and `7.1 (0x063F)` for Front, Right, Back, Overhead `(0,5,0)`, `InnerRadius = 10`, `X3DAUDIO_CALCULATE_ZEROCENTER`, `X3DAUDIO_CALCULATE_REDIRECT_TO_LFE`, directional cone, and 2-ch stereo emitters. Asserts `ExtractDryGainL1(...)` matches exact `curveGain * coneGain` within `< 0.01 dB`, and asserts `BuildLfePreservingZeroMatrix(...)` zeroes all non-LFE rows while preserving exact LFE row values.
- **Implementation (`src/core/math_spatial.h/.cpp`):**
  - `int32_t FindLfeChannelIndex(uint32_t speakerChannelMask, uint32_t dstChannels) noexcept;`
  - `float ComputeUnitScale(float speedOfSound, float configDistanceScale) noexcept;`
  - `Vec3 TransformToSpatialRH(const Vec3& listenerPos, const Vec3& listenerFront, const Vec3& listenerTop, const Vec3& emitterPos, float unitScale, Vec3& inOutLastValidDir) noexcept;`
  - `void ComputeEmitterChannelPositionsRH(const Vec3& listenerPos, const Vec3& listenerFront, const Vec3& listenerTop, const Vec3& emitterPos, const Vec3& emitterFront, const Vec3& emitterTop, uint32_t channelCount, float channelRadius, const float* channelAzimuths, float unitScale, Vec3 outPosRH[2], Vec3 inOutLastValidDir[2]) noexcept;`
  - `float ExtractDryGainL1(const float* matrix, uint32_t srcCh, uint32_t dstCh, int32_t lfeIdx, uint32_t srcChannelIndex) noexcept;`
  - `float ExtractDryGainL1Average(const float* matrix, uint32_t srcCh, uint32_t dstCh, int32_t lfeIdx) noexcept;`
  - `void BuildLfePreservingZeroMatrix(const float* srcMatrix, float* dstMatrix, uint32_t srcCh, uint32_t dstCh, int32_t lfeIdx) noexcept;`
  - `uint32_t SpeakerMaskToSpatialBedOrder(uint32_t speakerMask, uint32_t bedChannels, StereoBedMode stereoBedMode, uint32_t outAudioObjectTypes[kMaxBedChannels]) noexcept;`
- **Verification:** Tests fail before implementation, pass after with `< 0.01 dB` live `X3DAudio1_7.dll` parity.

### Task 1.3: Scale-Safe `X3DAudioCalculate -> SetOutputMatrix` Correlation (`src/core/correlation.h/.cpp`)
- **TDD first (`tests/test_correlation.cpp`):**
  1. Same-thread unmodified matrix matches by `(pMatrixPtr, SrcCh, DstCh)` and consumes entry.
  2. Post-calculate matrix scaling (`0.35f * calcMatrix`): positive proportionality check (`actual[i] ≈ k * calc[i]`, tol `1e-4`, `k >= 0`) matches.
  3. Reused single stack buffer across Voice A then Voice B: consuming Voice A's record prevents Voice B from inheriting Voice A's position.
  4. Copied buffer (different pointer, non-canonical non-zero matrix): normalized non-LFE direction profile (`actual / L1` vs `calc / L1`, tol `1e-3`) matches.
  5. Canonical 2D matrices (`[0.5, 0.5]`, `[1.0, 1.0]`, `[0.0, 0.0]`, `[1, 0, 0, 1]`) on a different pointer MUST NOT falsely match a prior 3D calculation.
  6. Reverb sends (`destIsReverb == true`) and non-reverb audible-FX sends (when `bypassEffectSubmixes == false`) are NEVER matched; non-reverb audible-FX sends match ONLY when `bypassEffectSubmixes == true`.
  7. Sticky `(voiceKey, dryDestKey)` binding: once confirmed 3D, a later update scaling `actual` to all zeros stays bound (gain `0.0f`) until cleared on `SetOutputVoices`/`DestroyVoice`.
  8. Bounds safety: calling `RecordX3DAudioCalc` with `srcCh > 2` or `dstCh > 8` (e.g., 6-ch on 5.1 = 36 floats) safely ignores/returns without overflowing `calcMatrix[16]`.
- **Implementation (`src/core/correlation.h/.cpp`):**
  - Thread-local `CalcRingBuffer` (32 slots, zero heap allocs).
  - `struct CalcRecord { const float* matrixPtr; uint32_t srcCh, dstCh; int32_t lfeIdx; Vec3 channelPosRH[2]; bool hasSplitPositions; float calcMatrix[16]; float calcL1; bool consumed; };` (strict guard: `if (srcCh == 0 || srcCh > 2 || dstCh == 0 || dstCh > 8) return;`).
- **Verification:** All 8 tests pass.

### Task 1.4: Stable XAudio2 Filter Replica (`src/core/filter_svf.h/.cpp`) & Stateful Resampler (`src/core/resampler.h/.cpp`)
- **TDD first (`tests/test_filter_resampler.cpp`):**
  1. `FilterSvf`:
     - `LowPassFilter (0)` at `fc = 1 kHz, Q = 1.0` passes 100 Hz (< 0.5 dB) and attenuates 12 kHz (> 15 dB).
     - `HighPassFilter (2)` at **`frequency = 1.0f`** (`fc = fs/6 = 8 kHz`) is NOT bypassed to unity: attenuates 1 kHz (> 15 dB) and passes 16 kHz!
     - `BandPassFilter (1)` and `NotchFilter (3)` behave accurately.
     - Defensive 1-pole `LowPassOnePoleFilter (4)` (`y += coeff * (x - y)`) and `HighPassOnePoleFilter (5)` (`y += coeff * (x - y); out = in - y`) attenuate accurately; `type == 4, frequency == 1.0f` is unity, while `type == 5, frequency == 1.0f` is NOT unity.
     - High-Q stability test: `LowPassFilter` with `frequency = 0.95f, oneOverQ = 0.1f` over 4,800 samples remains finite (`std::isfinite`) and bounded (`|out| < 20.0f`, zero `Inf`/`NaN` divergence).
  2. `StatefulResampler`: continuous 440 Hz sine at `44100 Hz` (441 frames/quantum) and `22050 Hz` (alternating 220/221 frames/quantum) -> `48000 Hz` across 20 quanta produces exact expected frame count and zero 100 Hz boundary clicks (`max |diff| < 0.02`); `48000 -> 48000` uses exact memcpy fast path.
- **Implementation:**
  - `FilterSvf`: unity bypass strictly iff `!enabled || (type == 0 && frequency >= 1.0f && oneOverQ == 1.0f) || (type == 4 && frequency >= 1.0f)`; 2x oversampled Chamberlin SVF (clamping `F_os = min(0.5f * F, sqrt(2.0f * oneOverQ) * 0.95f)` with denormal flush and finite reset guard) so high-Q / high-frequency filters never blow up; 1-pole LPF (`y`) and HPF (`in - y`).
  - `StatefulResampler`: persistent `double phase_` and 4-sample overlap ring (`s[-1], s[0], s[1], s[2]`) for cubic Hermite interpolation across quanta.
- **Verification:** All filter, stability, and cross-quantum continuity tests pass.

### Task 1.5: Lock-Free SPSC Quantum Ring, Sample FIFO, Adaptive Slip, and Voice Seqlock (`src/core/quantum_queue.h/.cpp`, `src/core/voice_snapshot.h`)
- **TDD first (`tests/test_quantum_queue.cpp`):**
  1. `Seqlock<VoiceSnapshot>` concurrent writer/reader stress test (2 threads, 100k updates): zero torn reads.
  2. `QuantumRingBuffer` (heap-allocated once at construction, fixed capacity 6 packets, zero audio-thread allocs): concurrent producer/consumer stress test passes 100% frames in exact order.
  3. `SpatialSampleFifo` arbitrary `frameCount` re-chunking (`480`, `512`, `320`, `256`) + **mid-pull voice start/end test**: push two 480-frame packets where Voice A plays in packet 1 only and Voice B starts in packet 2; pull a single `512`-frame block -> Voice A has its 480 exact samples followed by 32 zero-padded suffix frames, Voice B has 480 zero-padded prefix frames followed by its 32 exact samples, and bed is continuous across all 512 frames!
  4. Underrun fade: when producer pauses, FIFO emits a 3 ms (144-sample) smooth linear fade to `0.0f`.
  5. Overrun / clock-drift adaptive slip: when fill exceeds 3 quanta, uniform slip across bed and all dynamic voices keeps dry and bed locked within **0 samples** while stabilizing depth near 2 quanta.
- **Implementation:**
  - `QuantumPacket` (heap-allocated once inside `std::unique_ptr<QuantumPacket[]>` at init, never stack-allocated): `uint32_t frameCount; uint32_t bedChannels; float bed[kMaxBedChannels][kMaxQuantumFrames]; uint32_t voiceCount; DynamicVoiceFrame voices[kMaxDynamicSlots];`.
  - `SpatialSampleFifo` owned strictly by the Spatial Audio render thread; tracks active per-`voiceId` sample spans across packet boundaries with prefix/suffix zero-padding when stitching packets into arbitrary `frameCount`.
- **Verification:** Stress, mid-pull transition, slip, fade, and arbitrary `frameCount` tests pass.

### Task 1.6: Control-Thread Submix Graph, Full Gain Chain, Deferred `OperationSet`, and Overflow Budget (`src/core/submix_graph.h/.cpp`)
- **TDD first (`tests/test_submix_graph.cpp`):**
  1. Full gain chain: `Source(vol=0.5, chVol={0.8, 0.8}, dryScalar=0.5) -> CategorySubmix(vol=0.6, edgeMatrix=0.5) -> MasterSubmix(vol=0.8) -> MasteringVoice(vol=0.9)` computes exact `effectiveGain = (0.5 * 0.8) * 0.5 * (0.6 * 0.5 * 0.8 * 0.9)`. Changing any node's `SetVolume`, `SetChannelVolumes`, or `SubmixVoice::SetOutputMatrix` immediately updates all upstream `SourceVoice` snapshots.
  2. Effect classification:
     - `AudioVolumeMeter` (2.7 `{CAC1105F-619B-4D04-831A-44E1CBF12D57}`, 2.9 `{4FC3B166-972A-40CF-BC37-7DB03DB2FBA3}`, or `FriendlyName` containing `VolumeMeter`): `isMeter = true, hasAudibleEffect = false` -> non-blocking.
     - `Reverb` (`FriendlyName` containing `Reverb` or known reverb CLSID): `isReverbSubmix = true` -> always excluded.
     - Audible non-reverb DSP effect: `hasAudibleEffect = true` -> blocks promotion unless `bypassEffectSubmixes == true`; `DisableEffect` clears it cleanly.
  3. All 6 deferred operations (`SetVolume`, `SetChannelVolumes`, `EnableEffect`, `DisableEffect`, `SetOutputMatrix`, `SetOutputFilterParameters`) with `OperationSet != 0`: staged without mutating live snapshots until `CommitChanges(opSet)` OR **`CommitChanges(0 /* XAUDIO2_COMMIT_ALL */)`** (which commits all pending operation sets in FIFO order!).
  4. Control-plane overflow budget & hysteresis: sums `slotCost = (channelCount == 2 && stereoMode == StereoEmitterMode::Split) ? 2 : 1` against `dynamicBudget` (demoting any voice whose `slotCost` would exceed remaining budget). With `dynamicBudget = 2` and 3 active mono 3D sources (`gains = 0.9, 0.7, 0.2`), top 2 are promoted and #3 is demoted (`promoted = false`, emitting a `MatrixRestoreAction` for #3); raising #3 from `0.2` to `0.71` does NOT thrash due to hysteresis band (e.g., `+15%`), while raising #3 to `0.95` cleanly demotes #2 (restoring #2's XAudio2 matrix) and promotes #3 (zeroing #3's non-LFE XAudio2 matrix). Also asserts split-stereo slot cost: with `dynamicBudget = 3` and two active 2-ch `Split` voices (`slotCost = 2` each), only the higher-gain voice is promoted (2 slots) and the second is demoted (cannot fit 2 slots in 1 remaining), while a mono voice (`slotCost = 1`) still fits. Setting `dynamicBudget = 0` demotes all voices cleanly.
  5. Cycle protection & `RemoveVoice` cleanup.
- **Implementation:** Control-thread graph (`std::mutex` guarded, opaque `uint64_t` voice IDs, publishes `VoiceSnapshot` updates to per-voice `Seqlock<VoiceSnapshot>` and returns `std::vector<PromotionTransition>` so `WrappedIXAudio2` restores/re-zeros real XAudio2 matrices under control-plane synchronization).
- **Verification:** All gain, classifier, `XAUDIO2_COMMIT_ALL`, and overflow hysteresis tests pass.

### Task 1.7: Plain INI Parser, MCM Typed Key Support, Hot-Reload Watcher, and Session Logger (`src/config/ini_config.h/.cpp`, `src/config/logger.h/.cpp`)
- **TDD first (`tests/test_ini_config.cpp`):**
  1. Missing INI returns exact spec defaults.
  2. Malformed/out-of-range keys fall back safely per key without crashing.
  3. Precedence: defaults -> root `x3daudio1_7_spatial.ini` (supports clean keys `Enabled=true/false/1/0`, `Mode=unified/split`, `StereoBedMode=stereo/speakers`, `MaxDynamicObjects`, `DistanceScale`, `StereoEmitterMode=downmix/split/bed`, `BypassEffectSubmixes`, `ToggleHotkey`, `ToggleHotkeyShift`, `Level=off/error/warn/info/debug`) -> `Data/MCM/Settings/SpatialAudioBridge.ini` (supports MCM typed keys `bEnabled`, `iMode` `0/1`, `iStereoBedMode` `0/1`, `iMaxDynamicObjects`, `fDistanceScale`, `iStereoEmitterMode` `0/1/2`, `bBypassEffectSubmixes`, `iLogLevel` `0..4`).
  4. Tests MCM typed-key parsing (`bEnabled`, `iMode`, `iStereoBedMode`, `iMaxDynamicObjects`, `fDistanceScale`, `iStereoEmitterMode`, `bBypassEffectSubmixes`, `iLogLevel`) against a temporary fixture INI written by the test (the assertion against the committed `packaging/mcm/.../settings.ini` is added in Task 3.2 when that file is created).
  5. `ConfigWatcher::PollIfChanged()`: returns `false` when unchanged; returns `true` + updated `BridgeConfig` + `requiresStreamRebuild` (`mode` or `stereoBedMode` changed) when either file's mtime advances.
  6. `ResolveLogPath`: writes next to DLL when writable, falls back to `%LOCALAPPDATA%\x3daudio1_7_spatial\x3daudio1_7_spatial.log` when primary fails to open.
- **Verification:** All config, MCM key mapping, hot-reload, and log fallback tests pass.

---

## Phase 2: Proxy DLL, XAudio2.7 ABI Wrapper, XAPOs & Unified/Split Spatial Engine

### Task 2.1: Exact XAudio2.7 ABI Definitions, Dual-IID XAPO Base & Live Binary Tests (`src/proxy/xaudio27_abi.h`, `src/proxy/xapo_base.h/.cpp`, `tests/test_xaudio27_abi.cpp`)
- **TDD first (`tests/test_xaudio27_abi.cpp`):**
  1. Compile-time `static_assert` packing & sizes under x64 + `#pragma pack(push, 1)`:
     - `sizeof(XAUDIO2_VOICE_DETAILS_27) == 12`
     - `sizeof(XAUDIO2_EFFECT_CHAIN_27) == 12`, `offsetof(XAUDIO2_EFFECT_CHAIN_27, pEffectDescriptors) == 4`
     - `sizeof(XAUDIO2_EFFECT_DESCRIPTOR_27) == 16`
     - `sizeof(XAUDIO2_VOICE_SENDS_27) == 12`, `sizeof(XAUDIO2_SEND_DESCRIPTOR_27) == 12`
     - `sizeof(XAUDIO2_VOICE_STATE_27) == 20`, `sizeof(XAUDIO2_BUFFER_27) == 44`, `sizeof(XAUDIO2_DEVICE_DETAILS_27) == 1068`
     - `sizeof(X3DAUDIO_VECTOR_17) == 12`, `sizeof(X3DAUDIO_HANDLE_17) == 20`, `sizeof(X3DAUDIO_CONE_17) == 32`, `sizeof(X3DAUDIO_DISTANCE_CURVE_POINT_17) == 8`
  2. Live COM test against `C:\Windows\System32\XAudio2_7.dll`:
     - Instantiates `CLSID_XAudio2_27`/`IID_IXAudio2_27`, creates `MasteringVoice` with `DualIidXapoBase` subclass, verifies `LockForProcess` and `Process` run.
     - Instantiates `CLSID_AudioVolumeMeter_27` (`{CAC1105F-619B-4D04-831A-44E1CBF12D57}`), runs `InspectEffectMetadata(IUnknown*)` (querying `IID_IXAPO_27` first, falling back to `IID_IXAPO`, freeing with `XAPOFree`), and asserts `isMeter == true, isReverb == false, hasAudibleEffect == false`.
- **Implementation:** `src/proxy/xaudio27_abi.h` + `src/proxy/xapo_base.h/.cpp`.
- **Verification:** `ctest` passes all compile-time assertions and live `XAudio2_7.dll` COM tests.

### Task 2.2: `SpatialTapXAPO` and `MasteringBedXAPO` (`src/proxy/spatial_tap_xapo.h/.cpp`, `src/proxy/mastering_bed_xapo.h/.cpp`)
- **TDD first (added to `tests/test_xaudio27_abi.cpp`):**
  1. `SpatialTapXAPO::Process` with `XAPO_BUFFER_SILENT`: does NOT dereference `pBuffer` (`nullptr`), emits no active voice slot.
  2. `SpatialTapXAPO::Process` with `XAPO_BUFFER_VALID`:
     - Mono promoted voice: applies per-sample gain ramp (including `gain = 2.5f > 1.0f`; `NaN`/`Inf` clamped to `0.0f`, `> 16.0f` clamped to `16.0f`), applies `FilterSvf`, resamples if `inputRate != 48000`, clamps output `<= kMaxQuantumFrames`, guards `slot < kMaxDynamicSlots`, writes staging slot, and leaves `pBuffer` **bit-identical** for XAudio2 reverb sends.
     - Stereo (`2 ch`) promoted voice: `Downmix` writes 1 slot (`(L+R)*0.5f`); `Split` runs per-channel `FilterSvf` + `StatefulResampler` and writes 2 slots tagged `(voiceId << 1) | 0` and `(voiceId << 1) | 1` at `channelPosRH[0]`/`channelPosRH[1]`; `Bed` or `> 2 ch` writes 0 slots.
  3. `MasteringBedXAPO::Process`:
     - Unified Spatial Mode active: copies `2/6/8 ch` bed (clamped `<= kMaxQuantumFrames`, resampled if `!= 48000`), zeroes `pBuffer`, and sets `pOut[0].BufferFlags = XAPO_BUFFER_SILENT`.
     - Bypass / Split Mode: leaves `pBuffer` and `BufferFlags` untouched.
     - `XAPO_BUFFER_SILENT` input: zeroes captured bed without reading `pBuffer`.
- **Implementation:** Zero locks, zero heap allocs in `Process()`. Both inherit `DualIidXapoBase` with all 6 `XAPO_FLAG_INPLACE_REQUIRED` companion flags.
- **Verification:** Synthetic + live `XAudio2_7.dll` tests pass.

### Task 2.3: COM Voice & Engine Wrappers (`src/proxy/wrapped_voices.h/.cpp`, `src/proxy/wrapped_xaudio2.h/.cpp`)
- **TDD first (added to `tests/test_xaudio27_abi.cpp`):**
  1. `CreateMasteringVoice` with `InputChannels = 0, InputSampleRate = 0, pEffectChain = nullptr`: resolves non-zero `OutputChannels` via `GetDeviceDetails(DeviceIndex)` (or post-create `GetVoiceDetails`), attaches `MasteringBedXAPO` at index `0` (`S_OK`).
  2. `SetEffectChain(gameChainWithVolumeMeter)` and `SetEffectChain(nullptr)` on **both** `WrappedMasteringVoice` and `WrappedSourceVoice`: preserves game effect at index `0`, re-appends our XAPO at index `gameEffectCount` with `OutputChannels` matching the prior stage, and forwards `GetEffectParameters(0, ...)` cleanly.
  3. `CreateSubmixVoice` + `CreateSourceVoice` with `WrappedSubmixVoice*` in `pSendList`: unwraps cleanly to real `IXAudio2Voice*`.
  4. Full wiring: `SetVolume`, `SetChannelVolumes`, `SetOutputVoices` (including `nullptr` -> `MasteringVoice` and clearing stale sticky 3D binding), `SetOutputMatrix(nullptr, ...)`, `GetOutputMatrix` (returns cached vanilla matrix while promoted), `SetOutputFilterParameters` / `GetOutputFilterParameters` (tracks `XAUDIO2_SEND_USEFILTER`, resolves `nullptr`), `EnableEffect`, `DisableEffect`, and `WrappedIXAudio2::CommitChanges(opSet / XAUDIO2_COMMIT_ALL)`.
  5. Control-plane `SetSpatialActive(bool)` & `SetDynamicBudget(uint32_t)` safely restore/re-zero promoted voices' XAudio2 matrices under the voice-registry mutex.
  6. Race-free, deadlock-free teardown & Addictol `Swap` order:
     - `WrappedVoice::DestroyVoice()` (3-step order): (1) acquire `voiceRegistryMutex_`, remove `this` from `voiceRegistry_` and `SubmixGraph` (publishing `promoted = false`), and release `voiceRegistryMutex_` (waits for any in-flight `SetSpatialActive`/`SetDynamicBudget` and guarantees no future control-plane call touches `realVoice_`); (2) call `realVoice_->DestroyVoice()` with **no** mutex held (drains XAudio2's realtime audio thread so no in-flight `IXAPO::Process` remains); (3) free wrapper state (`WrappedVoice` and its `Seqlock<VoiceSnapshot>`).
     - `WrappedMasteringVoice::DestroyVoice()` (same 3-step order): (1) detach from `WrappedIXAudio2` / `SubmixGraph` under `voiceRegistryMutex_` and release mutex; (2) call `realMaster->DestroyVoice()` with no mutex held, then pause/stop `SpatialEngine` stream while keeping `QuantumRingBuffer` alive for surviving voices across Addictol `Swap`; (3) free `WrappedMasteringVoice`. Recreating `MasteringVoice` re-attaches `MasteringBedXAPO` and restarts `SpatialEngine`.
     - `WrappedIXAudio2::Release()` at refcount `0` unregisters `EngineQuantumCallback`, stops/joins `SpatialEngine`, releases `realXAudio2_`, then frees `QuantumRingBuffer`.
- **Implementation:** `WrappedMasteringVoice`, `WrappedSubmixVoice`, `WrappedSourceVoice`, `WrappedIXAudio2`, `EngineQuantumCallback`. `CreateSourceVoice` retries without `SpatialTapXAPO` on failure (bed-only).
- **Verification:** All live `XAudio2_7.dll` wrapper, effect-chain, deferred commit, and Addictol `Swap` tests pass.

### Task 2.4: Host IAT Hook, `x3daudio1_7.dll` Entrypoints & `.def` (`src/proxy/iat_hook.h/.cpp`, `src/proxy/x3daudio_proxy.cpp`, `src/proxy/x3daudio1_7.def`)
- **Implementation:**
  - `PatchModuleIat` on `GetModuleHandleW(nullptr)` for `ole32.dll` and `api-ms-win-core-com-l1-1-0.dll` (`CoCreateInstance`).
  - `DllMain`: `DLL_PROCESS_ATTACH` runs `DisableThreadLibraryCalls` + `PatchModuleIat` only (zero `LoadLibrary`/COM/threads/allocs); `DLL_PROCESS_DETACH` skips joins/COM when `lpvReserved != nullptr`.
  - `x3daudio1_7.def`: exact 2 exports `X3DAudioInitialize`, `X3DAudioCalculate`.
  - Lazy `std::call_once` init on first intercepted `CoCreateInstance(CLSID_XAudio2_27)` or `X3DAudioInitialize`: loads `C:\Windows\System32\X3DAudio1_7.dll`, loads INI config, opens session log. Logs diagnostic warning if `X3DAudioInitialize` runs without `WrappedIXAudio2` instantiated.
  - `void __cdecl X3DAudioInitialize(...)` forwards to real `System32\X3DAudio1_7.dll` (never inspects `RAX`) and records `SpeakerChannelMask` + `SpeedOfSound`.
  - `void __cdecl X3DAudioCalculate(...)` forwards to real `System32\X3DAudio1_7.dll`, computes RH positions (mono + split-stereo channel azimuths), and records `CalcRecord` in thread-local ring.
- **Verification:** `dumpbin /EXPORTS build/x3daudio1_7.dll` confirms exact 2 exports; `ctest` remains green.

### Task 2.5: Spatial Audio Render Engine & Endpoint Monitor (`src/spatial/spatial_engine.h/.cpp`, `src/spatial/device_monitor.h/.cpp`)
- **Implementation:**
  - Dedicated render thread: `CoInitializeEx(nullptr, COINIT_MULTITHREADED)` on entry, `AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIdx)` via `avrt.lib`, `CoUninitialize()` on exit. Zero `CoInitializeEx` calls on game threads.
  - Endpoint probe on default `eRender`/`eConsole` `IMMDevice` -> `ISpatialAudioClient` -> `GetMaxDynamicObjectCount(&maxDyn)`:
    - If `maxDyn == 0`: calls `wrappedXAudio2->SetSpatialActive(false)` (restoring cached matrices + un-muting `MasteringBedXAPO`), waits on stop/rebuild/device-change events.
    - If `maxDyn > 0`: builds `StaticObjectTypeMask` via `SpeakerMaskToSpatialBedOrder(...)` (`Unified` mode) or `AudioObjectType_None` (`Split` mode); fills `SpatialAudioObjectRenderStreamActivationParams`:
      ```cpp
      SpatialAudioObjectRenderStreamActivationParams params = {};
      params.ObjectFormat = preferredMono48kFloatFmt;
      params.StaticObjectTypeMask = staticBedMask;
      params.MinDynamicObjectCount = 0; // succeeds even if another app holds objects
      params.MaxDynamicObjectCount = std::min(maxDyn, config.maxDynamicObjects);
      params.Category = AudioCategory_GameEffects;
      params.EventHandle = hSpatialEvent;
      params.NotifyObject = streamNotify.Get();
      // Passed via PROPVARIANT { vt = VT_BLOB, blob = { sizeof(params), &params } }
      ```
      Activates `ISpatialAudioObjectRenderStream` (never `ForHrtf`), notifies `wrappedXAudio2->SetDynamicBudget(params.MaxDynamicObjectCount)` + `SetSpatialActive(true)`, and calls `Start()`.
  - `ISpatialAudioObjectRenderStreamNotify::OnAvailableDynamicObjectCountChange`: stores `availableDynamicObjectCountChange` atomically, calls `wrappedXAudio2->SetDynamicBudget(newCount)` (or `SetSpatialActive(false)` if `0`), and signals the render thread so excess dynamic objects retire (`SetEndOfStream(0)`) before `hnsComplianceDeadlineTime`.
  - Render loop (`WaitForMultipleObjects` on `hSpatialEvent`, `hStopEvent`, `hRebuildEvent`):
    - Polls `Shift+F11` (edge-triggered `GetAsyncKeyState`): toggles `bypassEnabled_` -> calls `wrappedXAudio2->SetSpatialActive(!bypass)` + logs transition.
    - Polls `ConfigWatcher::PollIfChanged()` every 500 ms (root INI + `Data/MCM/Settings/SpatialAudioBridge.ini`): updates live config (`distanceScale`, `maxDynamicObjects`, `stereoEmitterMode`, `bypassEffectSubmixes`, `logLevel`, `enabled`), and triggers clean stream rebuild if `mode` or `stereoBedMode` changed.
    - `BeginUpdatingAudioObjects(&availDyn, &frameCount)`:
      - Pulls `frameCount` frames from `SpatialSampleFifo` (uniform slip/fade across bed + dynamic).
      - Writes static bed channels in `SpeakerMaskToSpatialBedOrder` order (activated once per stream lifetime; never `SetEndOfStream` during playback).
      - Updates/activates dynamic objects by generational `voiceId`: `SetPosition(x, y, z)` + `SetVolume(1.0f)` (smoothed gain already in PCM). Checks `obj->IsActive(&active)`; retires missing/inactive `voiceId`s via `SetEndOfStream(0)` + `Release()`.
      - `EndUpdatingAudioObjects()`.
  - `IMMNotificationClient::OnDefaultDeviceChanged` + `SPTLAUDCLNT_E_RESOURCES_INVALIDATED` / `AUDCLNT_E_DEVICE_INVALIDATED`: signals `hRebuildEvent` to tear down and re-probe default endpoint cleanly (coordinated with `WrappedMasteringVoice` recreate under Addictol).

---

## Phase 3: Hardware Harness, Optional MCM Addon, Docs Spokes & Live Fallout 4 Verification

### Task 3.1: Standalone Hardware Integration Harness (`tests/hw_harness.cpp`)
- **Build wiring:** `target_link_libraries(hw_harness PRIVATE x3daudio1_7 ole32)` (static import so Windows loads our `x3daudio1_7.dll` at process start before `main()`, allowing `DllMain` to patch `hw_harness.exe`'s IAT for `CoCreateInstance`).
- **Deterministic default run (`hw_harness.exe`, exits `0` non-interactively):**
  1. Calls `CoInitializeEx(nullptr, COINIT_MULTITHREADED)` + direct `X3DAudioInitialize` (using `x3daudio17_abi.h`, keeping import alive under `/OPT:REF`) + direct `CoCreateInstance(CLSID_XAudio2_27)`.
  2. Creates `MasteringVoice(0, 0)`, attaches `CLSID_AudioVolumeMeter_27` monitor + reverb submix + dry category submix + 3D orbiting sine/pulse `SourceVoice`.
  3. Orbits emitter 360 deg horizontally + overhead `+Y` + below `-Y`; asserts `GetOutputMatrix` returns the cached non-zero vanilla matrix while promoted.
  4. Tests INI hot-reload by writing, updating (`StereoBedMode=speakers`), and cleaning up a temporary `x3daudio1_7_spatial.ini` next to `hw_harness.exe`, verifying reload in the log.
  5. Simulates Addictol `Swap` by destroying and recreating `MasteringVoice` + re-attaching `AudioVolumeMeter` mid-playback; asserts zero crash and continued spatial rendering.
  6. Optional `--interactive` flag runs an extended orbiting listening session with live `Shift+F11` A/B toggle for ears-on verification.
- **Verification:** `build\hw_harness.exe` exits `0` cleanly on live DTS Headphone:X.

### Task 3.2: Optional Fallout 4 MCM UI Addon (`packaging/mcm/MCM/Config/SpatialAudioBridge/{config.json, settings.ini}`)
- **Produces:**
  - `packaging/mcm/MCM/Config/SpatialAudioBridge/config.json`: `"modName": "SpatialAudioBridge"`, `"displayName": "Spatial Audio Bridge"`, `"minMcmVersion": 1`, `"pluginRequirements": []` (zero `.esp`, zero Papyrus):
    - `bEnabled:General` (`switcher`, `ModSettingBool`)
    - `iMode:General` (`stepper`, `ModSettingInt`, options `["Unified (Recommended)", "Split"]`)
    - `iStereoBedMode:General` (`stepper`, `ModSettingInt`, options `["Head-Locked Stereo", "Virtualized Front Speakers"]`)
    - `iMaxDynamicObjects:General` (`slider`, `ModSettingInt`, `min: 16, max: 128, step: 8`)
    - `fDistanceScale:General` (`slider`, `ModSettingFloat`, `min: 0.0, max: 2.0, step: 0.05`)
    - `iStereoEmitterMode:General` (`stepper`, `ModSettingInt`, options `["Downmix", "Split Stereo", "Static Bed"]`)
    - `bBypassEffectSubmixes:General` (`switcher`, `ModSettingBool`)
    - `iLogLevel:Logging` (`stepper`, `ModSettingInt`, options `["Off", "Error", "Warn", "Info", "Debug"]`)
  - `packaging/mcm/MCM/Config/SpatialAudioBridge/settings.ini`: matching defaults under `[General]` and `[Logging]`.
- **Verification:** Validate JSON via PowerShell `ConvertFrom-Json`, and add a test case in `tests/test_ini_config.cpp` asserting that `packaging/mcm/MCM/Config/SpatialAudioBridge/settings.ini` parses cleanly to exact default `BridgeConfig`.

### Task 3.3: Architecture Spokes & `agent-tenets` Sync
- Write code-accurate spokes from the real source files with `covers:` frontmatter:
  - `docs/architecture/audio-dsp-and-graph.md`
  - `docs/architecture/x3daudio-proxy.md`
  - `docs/architecture/spatial-render-engine.md`
  - `docs/architecture/config-and-packaging.md`
- Update `docs/architecture/project-structure.md`, `docs/architecture/README.md`, `AGENTS.md` Domains index, and `docs/STATUS.md`.
- Verify `node .agents/kit/agent-docs.mjs check --skill "C:\Users\Manum\.claude\skills\agent-docs\kit"` exits `0`.

### Task 3.4: Live Fallout 4 Verification (Manual In-Game Checklist with User)
- Deploy `build/x3daudio1_7.dll` (and optional `packaging/mcm/` via MO2) into `D:\Games\Fallout 4`.
- Launch Fallout 4 (`1.10.163.0`, MO2 `The Midnight Ride` with Addictol 1.9.0 `bAudioSwitch = true`, `bCOMInit = true`, JSRS, LOST Audio Tweaks).
- Verify in `x3daudio1_7_spatial.log`: `Spatial Unified Mode` active, `128` dynamic objects, `2.0` (`StereoLeft | StereoRight`) bed matching `XAudio2_7`'s mastering voice, zero errors.
- Listen-test: vertical height (overpass/stairs/turret/vertibird), 360-degree turn, occlusion LPF behind walls, LOST Audio Tweaks interior reverb sync, Master/Effects/Voice/Radio sliders, pause menu muting, `Shift+F11` live A/B toggle, MCM live toggles, and switching output devices mid-game via Addictol `bAudioSwitch`.
