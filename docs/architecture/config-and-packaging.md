---
covers:
  - "src/config/**"
  - "tests/test_ini_config.cpp"
  - "packaging/**"
---
# Config, Hot-Reload Watcher, Session Logging, and Optional MCM Addon

Plain INI configuration parser, MCM typed-key overlay support, lightweight metadata hot-reload watcher, thread-safe live-readable session logger, and zero-ESP Fallout 4 MCM UI package.

## Key Files

| File | Responsibility |
| --- | --- |
| [src/config/ini_config.h](../../src/config/ini_config.h), [ini_config.cpp](../../src/config/ini_config.cpp) | `OverlayIniFile`, `LoadBridgeConfig` (defaults -> root INI -> MCM INI), `ConfigWatcher` (`GetFileAttributesExW` mtime + size check), and `ResolveLogPath` (`%LOCALAPPDATA%\x3daudio1_7_spatial` fallback) |
| [src/config/logger.h](../../src/config/logger.h), [logger.cpp](../../src/config/logger.cpp) | Lock-safe `SessionLogger` opened with `_SH_DENYWR` (truncated per launch, live-readable while running, hard 1 MiB per-session size cap) and atomic level fast-path (`Off`/`Error`/`Warn`/`Info`/`Debug`) |
| [packaging/x3daudio1_7_spatial.ini](../../packaging/x3daudio1_7_spatial.ini) | Commented default root INI template shipped with `x3daudio1_7.dll`, verified by `test_ini_config.cpp` to parse to exact default `BridgeConfig` |
| [packaging/package_release.ps1](../../packaging/package_release.ps1) | Release packaging script validating FOMOD XML + `VS_VERSION_INFO` metadata and emitting `fo4-spatial-audio-v*-fomod.zip` (All-in-One MO2 Root Builder / Vortex Engine Injector + Optional MCM), `fo4-spatial-audio-v*-main.zip`, `fo4-spatial-audio-v*-mcm-addon.zip`, and `SHA256SUMS.txt` |
| [packaging/fomod/info.xml](../../packaging/fomod/info.xml), [ModuleConfig.xml](../../packaging/fomod/ModuleConfig.xml) | All-in-One FOMOD installer supporting MO2 with Root Builder (`Root\` + `MCM\`), Vortex Engine Injector (root + `Data\MCM\`), or MCM-only install |
| [packaging/mcm/MCM/Config/SpatialAudioBridge/config.json](../../packaging/mcm/MCM/Config/SpatialAudioBridge/config.json) | Zero-ESP Fallout 4 MCM definition (`"pluginRequirements": []`, 8 controls covering `bEnabled`, `iMode`, `iStereoBedMode`, `iMaxDynamicObjects`, `fDistanceScale`, `iStereoEmitterMode`, `bBypassEffectSubmixes`, `iLogLevel`) |
| [packaging/mcm/MCM/Config/SpatialAudioBridge/settings.ini](../../packaging/mcm/MCM/Config/SpatialAudioBridge/settings.ini) | Matching MCM default values under `[General]` and `[Logging]`, verified by `test_ini_config.cpp` to parse to exact default `BridgeConfig` |

## Precedence & Hot-Reload Rules

- Configuration loads in strict order: built-in defaults -> root `x3daudio1_7_spatial.ini` (clean string/bool keys) -> runtime MCM settings INI under the game's MCM Settings folder (MCM typed `b`/`i`/`f` keys).
- Malformed or out-of-range values are ignored per key, preserving the prior/default setting without failing startup.
- `ConfigWatcher::PollIfChanged` sets `outRequiresStreamRebuild = true` only when `mode` or `stereoBedMode` changes; all other settings apply live without rebuilding `ISpatialAudioObjectRenderStream`.
- `SessionLogger` is strictly for control/proxy/render threads and MUST NEVER be called from XAudio2's realtime audio thread.
