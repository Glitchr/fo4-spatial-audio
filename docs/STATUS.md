# Project Status

> Single source of truth for where `fo4-spatial-audio` is right now. Update this file at the end of every phase or milestone so any new session can resume without re-discovering state.

**Current Phase:** Ready to implement Phase 3 (Phase 2 proxy DLL `x3daudio1_7.dll`, XAudio2.7 COM wrappers, XAPOs, IAT hook, and live DTS Headphone:X Spatial Audio render engine shipped with 53/53 passing tests and zero `/W4 /WX` warnings)
**Last Updated:** 2026-12-30

## Milestones

| Phase | Scope | Status |
| --- | --- | --- |
| **Phase 0: Research & Design** | Windows 11 SDK + live DTS Headphone:X / `XAudio2_7.dll` / `X3DAudio1_7.dll` / `Addictol.dll` probes; adversarial design spec review (3 rounds, CLEARED) | **Done** ([design spec](superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md)) |
| **Repo Setup (`agent-tenets`)** | Git init, `AGENTS.md` hub, `docs/STATUS.md`, `docs/architecture/`, `docs/agents/plan-review.md`, `.agents/kit/` hooks & guards | **Done** (`check exit=0`) |
| **Phase 1: Core Math, DSP, Graph & Unit Tests** | CMake + C++20 scaffold, LH-to-RH coordinate transform, live `X3DAudio1_7.dll` `< 0.01 dB` L1 parity, correlation matcher, 2x SVF/1-pole filter, rational stateful resampler, lock-free SPSC quantum ring + FIFO + seqlock, control-thread submix graph + overflow hysteresis, INI parser + watcher + logger | **Done** (`e3009de`, 40/40 tests passing) |
| **Phase 2: Proxy DLL & Spatial Audio Render Engine** | Exact packed XAudio2.7 COM ABI, `DualIidXapoBase` (`IID_IXAPO_27` + `IID_IXAPO_28`), `SpatialTapXAPO` + `MasteringBedXAPO`, `WrappedIXAudio2` & voice wrappers (Addictol `Swap` safe), pure in-memory IAT hook, 2-export `x3daudio1_7.dll` (`/MT`), dedicated `ISpatialAudioObjectRenderStream` engine + `IMMNotificationClient` + `Shift+F11` toggle + 500 ms INI hot-reload | **Done** (53/53 tests passing incl. live DTS:X + `XAudio2_7.dll`, `/W4 /WX` clean) |
| **Phase 3: Hardware Harness, MCM Addon & Live FO4 Verification** | Standalone live DTS:X + `XAudio2_7` harness (`hw_harness.exe`), optional zero-ESP Fallout 4 MCM JSON/INI addon (`packaging/mcm`), in-game Fallout 4 + Addictol verification | **Pending** |

## Live Hardware Baseline (Verified 2026-12-29)

- **OS / Toolchain:** Windows 11 24H2, Visual Studio Community 2026 (MSVC `14.52.37025`), Windows 11 SDK `10.0.26100.0`, Node `v24.19.0`.
- **Test Audio Hardware:** `Sennheiser HD560S (Realtek(R) Audio)` with DTS Headphone:X (`GetMaxDynamicObjectCount = 128`, `48000 Hz`, mono `float32`, `480 frames = 10 ms`, supports both `StereoLeft | StereoRight` and `7.1` bed alongside all 128 dynamic objects).
- **Test Game Setup:** Fallout 4 `1.10.163.0` (Old-Gen, MO2 profile `The Midnight Ride`) with Addictol 1.9.0 (`bAudioSwitch = true`, `bCOMInit = true`), JSRS, and LOST Audio Tweaks 7.1.1.
- **Confirmed `XAudio2_7.dll` behavior:** Opens `MasteringVoice` as `2 ch, 48000 Hz, mask 0x00000003` under DTS Headphone:X; queries `IID_IXAPO_27 = {A90BC001-E897-E897-55E4-9E4700000000}`; runs concurrently with `ISpatialAudioObjectRenderStream`.

## Architecture Spokes

- [audio-dsp-and-graph.md](architecture/audio-dsp-and-graph.md) (Phase 1 — live)
- [config-and-packaging.md](architecture/config-and-packaging.md) (Phase 1 — live; MCM packaging added in Phase 3)
- [x3daudio-proxy.md](architecture/x3daudio-proxy.md) (Phase 2 — live)
- [spatial-render-engine.md](architecture/spatial-render-engine.md) (Phase 2 — live)
