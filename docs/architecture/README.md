# Architecture Docs

> Every spoke in this directory is written from an audit of the real source code and cites exact file paths. If a doc and the code disagree, the code wins and the doc must be updated.

| Doc | What it covers |
| --- | --- |
| [project-structure.md](project-structure.md) | Repository layout, directory ownership, and where new files go |
| [audio-dsp-and-graph.md](audio-dsp-and-graph.md) | Spatial math, correlation matcher, SVF filter, rational resampler, lock-free SPSC queue/FIFO, and control-thread submix graph |
| [x3daudio-proxy.md](x3daudio-proxy.md) | `x3daudio1_7.dll` exports, host IAT hook, packed XAudio2.7 COM wrappers, `SpatialTapXAPO`, and `MasteringBedXAPO` |
| [spatial-render-engine.md](spatial-render-engine.md) | Dedicated `ISpatialAudioObjectRenderStream` render thread, `IMMNotificationClient` hot-swap, Addictol sync, and `Shift+F11` toggle |
| [config-and-packaging.md](config-and-packaging.md) | Plain INI + MCM typed-key parser, mtime hot-reload watcher, and session logger |

See also [STATUS.md](../STATUS.md) and [2026-12-29-x3daudio-spatial-bridge-design.md](../superpowers/specs/2026-12-29-x3daudio-spatial-bridge-design.md).
