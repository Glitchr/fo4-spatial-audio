---
covers:
  - "src/config/**"
  - "tests/test_ini_config.cpp"
---
# Config, Hot-Reload Watcher, and Session Logging

Plain INI configuration parser, MCM typed-key overlay support, lightweight metadata hot-reload watcher, and thread-safe session logger.

## Key Files

| File | Responsibility |
| --- | --- |
| [src/config/ini_config.h](../../src/config/ini_config.h), [ini_config.cpp](../../src/config/ini_config.cpp) | `OverlayIniFile`, `LoadBridgeConfig` (defaults -> root INI -> MCM INI), `ConfigWatcher` (`GetFileAttributesExW` mtime + size check), and `ResolveLogPath` (`%LOCALAPPDATA%\x3daudio1_7_spatial` fallback) |
| [src/config/logger.h](../../src/config/logger.h), [logger.cpp](../../src/config/logger.cpp) | Lock-safe `SessionLogger` with atomic level fast-path (`Off`/`Error`/`Warn`/`Info`/`Debug`) |

## Precedence & Hot-Reload Rules

- Configuration loads in strict order: built-in defaults -> root `x3daudio1_7_spatial.ini` (clean string/bool keys) -> runtime MCM settings INI under the game's MCM Settings folder (MCM typed `b`/`i`/`f` keys).
- Malformed or out-of-range values are ignored per key, preserving the prior/default setting without failing startup.
- `ConfigWatcher::PollIfChanged` sets `outRequiresStreamRebuild = true` only when `mode` or `stereoBedMode` changes; all other settings apply live without rebuilding `ISpatialAudioObjectRenderStream`.
- `SessionLogger` is strictly for control/proxy/render threads and MUST NEVER be called from XAudio2's realtime audio thread.
