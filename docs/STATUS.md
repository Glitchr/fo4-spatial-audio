# Project Status

> Single source of truth for where `fo4-spatial-audio` is right now. Update this file at the end of every phase or milestone so any new session can resume without re-discovering state.

**Current Phase:** v1.0.1 live-verified and release-packaged (70/70 unit tests + `hw_harness` + live Fallout 4 `1.10.163.0` + Addictol 1.9.0 verified across 11 consecutive live DTS:X <-> Windows Sonic <-> Off switches with zero crashes and ~120 ms handoffs; fixes `XAudio2_7.dll+0034C29` commit-drain crash and multi-engine budget storm, adds Windows Sonic / USB DAC static bed fallback & `> 96 kHz` `MasteringBedXAPO` chunking, and adds All-in-One FOMOD for MO2 Root Builder and Vortex Engine Injector)
**Last Updated:** 2027-01-01

## Milestones

| Phase | Scope | Status |
| --- | --- | --- |
| **Phase 0: Research & Design** | Windows 11 SDK + live DTS Headphone:X / `XAudio2_7.dll` / `X3DAudio1_7.dll` / `Addictol.dll` probes; adversarial design spec review (3 rounds, CLEARED) | **Done** ([design spec](superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md)) |
| **Repo Setup (`agent-tenets`)** | Git init, `AGENTS.md` hub, `docs/STATUS.md`, `docs/architecture/`, `docs/agents/plan-review.md`, `.agents/kit/` hooks & guards | **Done** (`check exit=0`) |
| **Phase 1: Core Math, DSP, Graph & Unit Tests** | CMake + C++20 scaffold, LH-to-RH coordinate transform, live `X3DAudio1_7.dll` `< 0.01 dB` L1 parity, correlation matcher, 2x SVF/1-pole filter, rational stateful resampler, lock-free SPSC quantum ring + FIFO + seqlock, control-thread submix graph + overflow hysteresis, INI parser + watcher + logger | **Done** (`e3009de`, 40/40 tests passing) |
| **Phase 2: Proxy DLL & Spatial Audio Render Engine** | Exact packed XAudio2.7 COM ABI, `DualIidXapoBase` (`IID_IXAPO_27` + `IID_IXAPO_28`), `SpatialTapXAPO` + `MasteringBedXAPO`, `WrappedIXAudio2` & voice wrappers (Addictol `Swap` safe), pure in-memory IAT hook, 2-export `x3daudio1_7.dll` (`/MT`), dedicated `ISpatialAudioObjectRenderStream` engine + `IMMNotificationClient` + `Shift+F11` toggle + 500 ms INI hot-reload | **Done** (`1842777`, 53/53 tests passing) |
| **Phase 3: Hardware Harness, MCM Addon & Docs** | Standalone live `hw_harness.exe` (statically linked to `x3daudio1_7.dll`, verifying IAT intercept, 3D orbit + `GetOutputMatrix` cache, live INI hot-reload, Addictol `Swap` + live `CLSID_AudioReverb` `{6A93130E-...}`), optional zero-ESP Fallout 4 MCM addon (`packaging/mcm/`), architecture spokes & `agent-docs` sync | **Done** (`d160ad8`, 54/54 unit tests + `hw_harness.exe` exit 0) |
| **Task 3.4: Live Fallout 4 In-Game Verification** | Live deployment to `D:\Games\Fallout 4` + MO2 listen-test; fixed two real runtime quirks (`ISpatialAudioObjectRenderStream` static bed activation inside `BeginUpdatingAudioObjects`, and `XAudio2_7.dll` `SetEffectChain` send-mixer reset on Fallout 4's post-matrix `SetEffectChain(nullptr)`); verified menu, gameplay SFX, dialogue, static bed, dynamic 3D objects, and `Shift+F11` A/B toggle | **Done** (55/55 unit tests + `hw_harness.exe` + live Fallout 4 verified) |

## Live Hardware Baseline (Verified 2026-12-29 / 2026-12-30)

- **OS / Toolchain:** Windows 11 24H2, Visual Studio Community 2026 (MSVC `14.52.37025`), Windows 11 SDK `10.0.26100.0`, Node `v24.19.0`.
- **Test Audio Hardware:** `Sennheiser HD560S (Realtek(R) Audio)` with DTS Headphone:X (`GetMaxDynamicObjectCount = 128`, `48000 Hz`, mono `float32`, `480 frames = 10 ms`, supports both `StereoLeft | StereoRight` and `7.1` bed alongside all 128 dynamic objects).
- **Test Game Setup:** Fallout 4 `1.10.163.0` (Old-Gen, MO2 profile `The Midnight Ride`) with Addictol 1.9.0 (`bAudioSwitch = true`, `bCOMInit = true`), JSRS, and LOST Audio Tweaks 7.1.1.
- **Confirmed `XAudio2_7.dll` behavior:** Opens `MasteringVoice` as `8 ch, 48000 Hz, mask 0x0000063F` in Fallout 4 (and `2 ch, 48000 Hz, mask 0x00000003` in console harness) under DTS Headphone:X; queries `IID_IXAPO_27 = {A90BC001-E897-E897-55E4-9E4700000000}`; registers `CLSID_AudioVolumeMeter = {CAC1105F-619B-4D04-831A-44E1CBF12D57}` and `CLSID_AudioReverb = {6A93130E-1D53-41D1-A9CF-E758800BB179}`; runs concurrently with `ISpatialAudioObjectRenderStream`; and resets a `SourceVoice`'s send mixer if `SetEffectChain` installs a non-empty chain after `SetOutputMatrix` (handled by skipping `0 -> 0` no-ops and re-applying cached sends + matrices on genuine chain changes).

## Architecture Spokes

- [audio-dsp-and-graph.md](architecture/audio-dsp-and-graph.md) (live)
- [x3daudio-proxy.md](architecture/x3daudio-proxy.md) (live)
- [spatial-render-engine.md](architecture/spatial-render-engine.md) (live)
- [config-and-packaging.md](architecture/config-and-packaging.md) (live)
