# Architecture Docs

> Every spoke in this directory is written from an audit of the real source code and cites exact file paths. If a doc and the code disagree, the code wins and the doc must be updated.

| Doc | What it covers |
| --- | --- |
| [project-structure.md](project-structure.md) | Repository layout, directory ownership, and where new files go |
| [audio-dsp-and-graph.md](audio-dsp-and-graph.md) | Spatial math, correlation matcher, SVF filter, rational resampler, lock-free SPSC queue/FIFO, and control-thread submix graph |
| [config-and-packaging.md](config-and-packaging.md) | Plain INI + MCM typed-key parser, mtime hot-reload watcher, and session logger |

Remaining spokes (`x3daudio-proxy.md`, `spatial-render-engine.md`) will be added from real code as Phase 2 ships. See also [STATUS.md](../STATUS.md) and [2026-12-29-x3daudio-spatial-bridge-design.md](../superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md).
