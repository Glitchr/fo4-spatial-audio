# fo4-spatial-audio (`x3daudio1_7.dll`)

> **Contributors and AI agents:** read [`AGENTS.md`](AGENTS.md) first. It holds the stack, the rules that
> apply everywhere, current project status, and links to deeper docs under `docs/architecture/`.

Drop-in, F4SE-free 64-bit `x3daudio1_7.dll` proxy that bridges legacy `XAudio2_7` / `X3DAudio1_7` games (Fallout 4 OG/NG/AE, Skyrim SE/AE) to Microsoft's Spatial Sound pipeline (`ISpatialAudioObjectRenderStream`) for true object-based 3D audio with vertical height on DTS Headphone:X, Dolby Atmos for Headphones, and Windows Sonic.

## Current status

See [`docs/STATUS.md`](docs/STATUS.md) for current phase, completed milestones, and active next steps.
See [`docs/superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md`](docs/superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md) for the approved design specification.
