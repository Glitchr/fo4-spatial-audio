# Project Status

> Single source of truth for where `fo4-spatial-audio` is right now. Update this file at the end of every phase or milestone so any new session can resume without re-discovering state.

**Current Phase:** Ready to implement Phase 1 (design spec approved, `agent-tenets` installed, implementation plan CLEARED)
**Last Updated:** 2026-12-29

## Milestones

| Phase | Scope | Status |
| --- | --- | --- |
| **Phase 0: Research & Design** | Windows 11 SDK + live DTS Headphone:X / `XAudio2_7.dll` / `X3DAudio1_7.dll` / `Addictol.dll` probes; adversarial design spec review (3 rounds, CLEARED) | **Done** ([design spec](superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md)) |
| **Repo Setup (`agent-tenets`)** | Git init, `AGENTS.md` hub, `docs/STATUS.md`, `docs/architecture/`, `docs/agents/plan-review.md`, `.agents/kit/` hooks & guards | **Done** (`check exit=0`, 52 lines / 5,759 bytes) |
| **Phase 1: Core Math, DSP, Graph & Unit Tests** | CMake + C++20 project scaffold, LH-to-RH coordinate transform, L1 dry gain (live `X3DAudio1_7.dll` parity tests), correlation matcher, SVF/1-pole filter, stateful resampler, lock-free SPSC quantum ring + sample FIFO, control-thread submix graph, INI parser | **Pending** |
| **Phase 2: Proxy DLL (Split-Stream Milestone)** | `x3daudio1_7.dll` exports, host IAT `CoCreateInstance` hook, `WrappedIXAudio2` (full 2.7 ABI), `SpatialTapXAPO` (`IID_IXAPO_27` + `IID_IXAPO`), `ISpatialAudioObjectRenderStream` dynamic objects, standalone hardware integration harness | **Pending** |
| **Phase 3: Unified Stream + Addictol + MCM** | `MasteringBedXAPO`, `IXAudio2EngineCallback` quantum commit, dynamic bed mask (`2.0 stereo/speakers`, `5.1`, `7.1`), adaptive slip, `IMMNotificationClient` + Addictol `MasteringVoice` swap sync, `Shift+F11` live A/B toggle, INI hot-reload + optional 2-file MCM addon | **Pending** |

## Live Hardware Baseline (Verified 2026-12-29)

- **OS / Toolchain:** Windows 11 24H2, Visual Studio Community 2026 (MSVC `14.52.37025`), Windows 11 SDK `10.0.26100.0`, Node `v24.19.0`.
- **Test Audio Hardware:** `Sennheiser HD560S (Realtek(R) Audio)` with DTS Headphone:X (`GetMaxDynamicObjectCount = 128`, `48000 Hz`, mono `float32`, `480 frames = 10 ms`, supports both `StereoLeft | StereoRight` and `7.1` bed alongside all 128 dynamic objects).
- **Test Game Setup:** Fallout 4 `1.10.163.0` (Old-Gen, MO2 profile `The Midnight Ride`) with Addictol 1.9.0 (`bAudioSwitch = true`, `bCOMInit = true`), JSRS, and LOST Audio Tweaks 7.1.1.
- **Confirmed `XAudio2_7.dll` behavior:** Opens `MasteringVoice` as `2 ch, 48000 Hz, mask 0x00000003` under DTS Headphone:X; queries `IID_IXAPO_27 = {A90BC001-E897-E897-55E4-9E4700000000}`; runs concurrently with `ISpatialAudioObjectRenderStream`.

## Planned Architecture Spokes (Create From Real Code As Each Phase Ships)

- `docs/architecture/x3daudio-proxy.md` (Phase 2)
- `docs/architecture/audio-dsp-and-graph.md` (Phase 1 / 2)
- `docs/architecture/spatial-render-engine.md` (Phase 2 / 3)
- `docs/architecture/config-and-packaging.md` (Phase 1 / 3)
