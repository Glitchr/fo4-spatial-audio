# Project Status

> Single source of truth for where `fo4-spatial-audio` is right now. Update this file at the end of every phase or milestone so any new session can resume without re-discovering state.

**Current Phase:** Ready for live Fallout 4 in-game verification (Phases 1–3 code, standalone live DTS:X hardware harness, and optional zero-ESP MCM addon complete; 54/54 unit tests + live `hw_harness.exe` passing with zero `/W4 /WX` warnings)
**Last Updated:** 2026-12-30

## Milestones

| Phase | Scope | Status |
| --- | --- | --- |
| **Phase 0: Research & Design** | Windows 11 SDK + live DTS Headphone:X / `XAudio2_7.dll` / `X3DAudio1_7.dll` / `Addictol.dll` probes; adversarial design spec review (3 rounds, CLEARED) | **Done** ([design spec](superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md)) |
| **Repo Setup (`agent-tenets`)** | Git init, `AGENTS.md` hub, `docs/STATUS.md`, `docs/architecture/`, `docs/agents/plan-review.md`, `.agents/kit/` hooks & guards | **Done** (`check exit=0`) |
| **Phase 1: Core Math, DSP, Graph & Unit Tests** | CMake + C++20 scaffold, LH-to-RH coordinate transform, live `X3DAudio1_7.dll` `< 0.01 dB` L1 parity, correlation matcher, 2x SVF/1-pole filter, rational stateful resampler, lock-free SPSC quantum ring + FIFO + seqlock, control-thread submix graph + overflow hysteresis, INI parser + watcher + logger | **Done** (`e3009de`, 40/40 tests passing) |
| **Phase 2: Proxy DLL & Spatial Audio Render Engine** | Exact packed XAudio2.7 COM ABI, `DualIidXapoBase` (`IID_IXAPO_27` + `IID_IXAPO_28`), `SpatialTapXAPO` + `MasteringBedXAPO`, `WrappedIXAudio2` & voice wrappers (Addictol `Swap` safe), pure in-memory IAT hook, 2-export `x3daudio1_7.dll` (`/MT`), dedicated `ISpatialAudioObjectRenderStream` engine + `IMMNotificationClient` + `Shift+F11` toggle + 500 ms INI hot-reload | **Done** (`1842777`, 53/53 tests passing) |
| **Phase 3: Hardware Harness, MCM Addon & Docs** | Standalone live `hw_harness.exe` (statically linked to `x3daudio1_7.dll`, verifying IAT intercept, 3D orbit + `GetOutputMatrix` cache, live INI hot-reload, Addictol `Swap` + live `CLSID_AudioReverb` `{6A93130E-...}`), optional zero-ESP Fallout 4 MCM addon (`packaging/mcm/`), architecture spokes & `agent-docs` sync | **Done** (54/54 unit tests + `hw_harness.exe` exit 0) |
| **Task 3.4: Live Fallout 4 In-Game Verification** | Manual deployment to `D:\Games\Fallout 4` + MO2 listen-test (height localization, occlusion LPF, LOST Audio Tweaks reverb sync, volume sliders, pause muting, `Shift+F11` A/B, MCM live toggles, Addictol `bAudioSwitch` device switch) | **Pending (User Manual Test)** |

## Live Hardware Baseline (Verified 2026-12-29 / 2026-12-30)

- **OS / Toolchain:** Windows 11 24H2, Visual Studio Community 2026 (MSVC `14.52.37025`), Windows 11 SDK `10.0.26100.0`, Node `v24.19.0`.
- **Test Audio Hardware:** `Sennheiser HD560S (Realtek(R) Audio)` with DTS Headphone:X (`GetMaxDynamicObjectCount = 128`, `48000 Hz`, mono `float32`, `480 frames = 10 ms`, supports both `StereoLeft | StereoRight` and `7.1` bed alongside all 128 dynamic objects).
- **Test Game Setup:** Fallout 4 `1.10.163.0` (Old-Gen, MO2 profile `The Midnight Ride`) with Addictol 1.9.0 (`bAudioSwitch = true`, `bCOMInit = true`), JSRS, and LOST Audio Tweaks 7.1.1.
- **Confirmed `XAudio2_7.dll` behavior:** Opens `MasteringVoice` as `2 ch, 48000 Hz, mask 0x00000003` under DTS Headphone:X; queries `IID_IXAPO_27 = {A90BC001-E897-E897-55E4-9E4700000000}`; registers `CLSID_AudioVolumeMeter = {CAC1105F-619B-4D04-831A-44E1CBF12D57}` and `CLSID_AudioReverb = {6A93130E-1D53-41D1-A9CF-E758800BB179}`; runs concurrently with `ISpatialAudioObjectRenderStream`.

## Architecture Spokes

- [audio-dsp-and-graph.md](architecture/audio-dsp-and-graph.md) (live)
- [x3daudio-proxy.md](architecture/x3daudio-proxy.md) (live)
- [spatial-render-engine.md](architecture/spatial-render-engine.md) (live)
- [config-and-packaging.md](architecture/config-and-packaging.md) (live)
