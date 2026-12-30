# AGENTS.md — fo4-spatial-audio

> Read this before writing code. It is the **hub**: strict always-applicable laws live here; project
> status lives in [docs/STATUS.md](docs/STATUS.md) and subsystem docs live in
> [docs/architecture/](docs/architecture/README.md). Load the one spoke you are touching.
>
> **The code is the source of truth.** Every spoke is written from an audit of the real code and cites
> file paths. If a doc and the code disagree, the code wins and the doc needs fixing.

Drop-in, F4SE-free x64 `x3daudio1_7.dll` proxy bridging `XAudio2_7` / `X3DAudio1_7` games (Fallout 4 OG/NG/AE, Skyrim SE/AE) to Microsoft's `ISpatialAudioObjectRenderStream` (DTS Headphone:X, Dolby Atmos, Windows Sonic).

**Agent tooling:** Supported: Antigravity IDE / agy CLI and Claude Code. Without kit support (no guard), per each tool's docs, `AGENTS.md` is read by Cursor and Copilot. These rules apply only through a repo-aware agent, not when pasted into a chat app. agy users need Node 22+ on PATH.

## Domains index — start here

| You're touching… | Read |
| --- | --- |
| Where are we right now? (current phase, milestones, hardware baseline) | [docs/STATUS.md](docs/STATUS.md) |
| Where does a new file go? (repo layout) | [docs/architecture/project-structure.md](docs/architecture/project-structure.md) |
| Spatial math, correlation, SVF filter, resampler, SPSC queue, submix graph | [docs/architecture/audio-dsp-and-graph.md](docs/architecture/audio-dsp-and-graph.md) |
| `x3daudio1_7.dll` proxy, XAudio2.7 COM wrappers, XAPOs, IAT hook | [docs/architecture/x3daudio-proxy.md](docs/architecture/x3daudio-proxy.md) |
| Spatial Audio render thread, static bed, device monitor, Addictol swap | [docs/architecture/spatial-render-engine.md](docs/architecture/spatial-render-engine.md) |
| INI config, MCM keys, hot-reload watcher, session logger | [docs/architecture/config-and-packaging.md](docs/architecture/config-and-packaging.md) |
| Approved architecture & requirements (historical spec reference) | [docs/superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md](docs/superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md) |

## 1. Core stack

- **Language & Build:** C++20 (MSVC x64, VS Community 2026 / MSVC 14.52), CMake, Windows 11 SDK `10.0.26100.0`, static CRT (`/MT`).
- **APIs:** `X3DAudio1_7.dll`, `XAudio2_7` COM (June 2010 DXSDK ABI), `IXAPO`, `ISpatialAudioClient` / `ISpatialAudioObjectRenderStream`, WASAPI `IMMNotificationClient`.
- **UI Config:** Plain INI + background hot-reload + optional zero-ESP Fallout 4 MCM JSON/INI addon (zero F4SE dependency in `x3daudio1_7.dll`).

## 2. Critical rules

- Match the exact packed XAudio2.7 COM ABI and export `void` `X3DAudioInitialize`, never Windows 8+ `HRESULT` or 2.9 structs ([ABI rules](docs/agents/workflow-rules.md#xaudio27-abi-and-packing)).
- Answer both `IID_IXAPO_27` and Windows 8+ `IID_IXAPO` in custom XAPOs, and query `IID_IXAPO_27` first when inspecting game effects ([XAPO rules](docs/agents/workflow-rules.md#dual-iid_ixapo-support)).
- Unwrap all inbound `IXAudio2Voice*` pointers, resolve `nullptr` single-sends, append our XAPOs at `gameEffectCount`, and never pass `OutputChannels == 0` ([delegation rules](docs/agents/workflow-rules.md#com-pointer-unwrapping-and-effect-chains)).
- Never lock, allocate, do I/O, call COM, or walk submix pointers on XAudio2's realtime audio thread; publish flat POD snapshots from the control thread ([realtime safety](docs/agents/workflow-rules.md#realtime-audio-thread-safety)).
- Check `XAPO_BUFFER_SILENT` before reading `pBuffer`, and call `realVoice->DestroyVoice()` before freeing wrapper state ([realtime safety](docs/agents/workflow-rules.md#realtime-audio-thread-safety)).
- Target `ISpatialAudioObjectRenderStream` (never `ForHrtf`), gate spatial mode on `GetMaxDynamicObjectCount() > 0`, and derive the static bed mask from `MasteringVoice` ([spatial rules](docs/agents/workflow-rules.md#spatial-audio-and-math-rules)).
- Extract dry scalar gain via L1 non-LFE amplitude sum, preserve LFE rows when zeroing dry matrices, never leak `NaN`, and apply smoothed gain in PCM with `SetVolume(1.0f)` ([spatial rules](docs/agents/workflow-rules.md#spatial-audio-and-math-rules)).
- Keep `DLL_PROCESS_ATTACH` to pure IAT patching, call `CoInitializeEx` strictly on the Spatial Audio thread, and skip joins/COM in `DLL_PROCESS_DETACH` when `lpvReserved != nullptr` ([lifecycle rules](docs/agents/workflow-rules.md#loader-lock-com-threading-and-shutdown)).
- Write the failing test first (TDD) and run unit tests plus a clean x64 build before claiming done ([testing rules](docs/agents/workflow-rules.md#testing-and-git)).
- Never auto-push to remotes, add `Co-Authored-By`, or run destructive actions without explicit owner confirmation ([git rules](docs/agents/workflow-rules.md#testing-and-git)).
- After a change, update the docs it affects in the same branch; see [how to maintain these docs](docs/agents/maintaining-agent-docs.md#keep-docs-current).

## 3. Specs and plans get a review loop

Before asking the user to approve a design spec or an implementation plan, run an adversarial review loop on it and keep going until the reviewer returns CLEARED (zero BLOCKER and zero SHOULD-FIX). Claude Code uses the `plan-reviewer` subagent and resumes the same agent each round; Antigravity / other tools spawn a separate read-only reviewer subagent or do a cold read-only pass. Use **design** mode for specs and **plan** mode for implementation plans. Project-specific mandatory checks are in [docs/agents/plan-review.md](docs/agents/plan-review.md).

<!-- agent-docs:begin -->
- Repo-wide must-follow rules go in this file as one sentence plus a link; how something works goes in a spoke; a rule for one directory goes in that directory's `AGENTS.md`.
- Never create `CLAUDE.md` or `CLAUDE.local.md`: either one stops Claude loading this file. Claude-only notes go in `.claude/rules/claude.md`. Launch Claude at the repo root: from a subdirectory it runs none of the repo's hooks.
- Review any change to `.agents/` or `.claude/` as code. Agents never bypass the git hooks (`--no-verify`, `HUSKY=0`); a bypass is run by the owner in their own terminal.
- Docs checks run at commit; how to maintain these docs: `docs/agents/maintaining-agent-docs.md`.
- Run `git config core.hooksPath .githooks` once per clone.
<!-- agent-docs:end -->
