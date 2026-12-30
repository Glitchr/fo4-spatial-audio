# fo4-spatial-audio (`x3daudio1_7.dll`)

> **Contributors and AI agents:** read [`AGENTS.md`](AGENTS.md) first. It holds the stack, the rules that
> apply everywhere, current project status, and links to deeper docs under `docs/architecture/`.

Drop-in, F4SE-free 64-bit `x3daudio1_7.dll` proxy that bridges legacy `XAudio2_7` / `X3DAudio1_7` games (**Fallout 4 OG / NG / AE**, **Skyrim SE / AE**) to Microsoft's Windows Spatial Sound pipeline (`ISpatialAudioObjectRenderStream`) for true object-based 3D audio with vertical height on **DTS Headphone:X**, **Dolby Atmos for Headphones**, and **Windows Sonic for Headphones**.

## Features

- **Zero F4SE / zero ESP dependency:** Works across Fallout 4 Old-Gen (`1.10.163.0`), Next-Gen, Anniversary Edition, and other 64-bit `XAudio2_7` / `X3DAudio1_7` titles.
- **True 3D object positioning with height:** Captures full 3D coordinates from `X3DAudioCalculate`, promotes 3D emitters to Windows Spatial Audio dynamic objects (up to 128), and preserves XAudio2 reverb sends, occlusion filters, volume sliders, and pause muting.
- **Unified static bed:** Routes 2D audio (menu music, UI SFX, ambient beds, reverb tails, LFE) cleanly through the same Spatial Audio stream (`2.0` / `5.1` / `7.1`).
- **Live A/B comparison hotkey:** Press **`Shift+F11`** at any time in-game to toggle between Windows Spatial Audio and vanilla XAudio2 passthrough.
- **Automatic passthrough fallback:** If Windows Spatial Sound is disabled or the output device does not support dynamic spatial objects, the proxy transparently passes audio straight through vanilla XAudio2.
- **Addictol & audio mod friendly:** Tested with Fallout 4 `1.10.163.0` (MO2), Addictol (`bAudioSwitch` + `bCOMInit`), JSRS, and LOST Audio Tweaks.
- **Self-contained binary:** Static CRT (`/MT`) — only depends on standard Windows OS DLLs (`ole32.dll`, `AVRT.dll`, `USER32.dll`, `KERNEL32.dll`), zero Visual C++ Redistributable required.

## Requirements

- Windows 10 or Windows 11 (64-bit).
- A Windows Spatial Sound format enabled on your playback device (**Settings → System → Sound → [Your Headphones] → Spatial audio**):
  - **Windows Sonic for Headphones** (built into Windows)
  - **Dolby Atmos for Headphones**
  - **DTS Headphone:X**

## Installation

### 1. Core DLL (Required)

1. Download `fo4-spatial-audio-v1.0.0-main.zip`.
2. Extract **`x3daudio1_7.dll`** (and optionally **`x3daudio1_7_spatial.ini`**) directly into your **game root folder** next to `Fallout4.exe` (for example `D:\Games\Fallout 4\`).
   - Do **not** put `x3daudio1_7.dll` inside `Data\`.
   - If you use Mod Organizer 2 with **Root Builder**, you can install the main archive as a root mod instead of copying manually.

### 2. Optional Fallout 4 MCM Addon (Zero-ESP)

1. Requires [Mod Configuration Menu](https://www.nexusmods.com/fallout4/mods/21497) (and F4SE for MCM itself).
2. Install `fo4-spatial-audio-v1.0.0-mcm-addon.zip` normally via MO2 or Vortex.
3. Adjust settings live in-game under **Mod Configuration → Spatial Audio Bridge** — changes hot-reload within ~500 ms without restarting the game.

### Uninstall

Delete `x3daudio1_7.dll`, `x3daudio1_7_spatial.ini`, and `x3daudio1_7_spatial.log` from the game root folder (and remove the optional MCM addon in MO2/Vortex if installed). No save-game data or plugins are touched.

## Controls & Configuration

- **`Shift+F11`** — Live A/B toggle between Spatial Audio and vanilla XAudio2 bypass.
- Settings load in order: built-in defaults → root `x3daudio1_7_spatial.ini` → MCM `Data\MCM\Settings\SpatialAudioBridge.ini`.
- See [`packaging/x3daudio1_7_spatial.ini`](packaging/x3daudio1_7_spatial.ini) for every supported key and default value:

| Section | Key | Default | Description |
| --- | --- | --- | --- |
| `[General]` | `Enabled` | `true` | Master enable switch (`false` = vanilla XAudio2 passthrough) |
| `[General]` | `Mode` | `unified` | `unified` (3D objects + static bed) or `split` (3D objects only) |
| `[General]` | `StereoBedMode` | `stereo` | `stereo` (`StereoLeft\|StereoRight`) or `speakers` (`FrontLeft\|FrontRight`) on 2.0 beds |
| `[General]` | `MaxDynamicObjects` | `128` | Dynamic 3D object cap (`1..128`, clamped to endpoint budget) |
| `[General]` | `DistanceScale` | `0.0` | World-unit to meter scale (`0.0` = auto from `SpeedOfSound`, or `0.001..10.0`) |
| `[General]` | `StereoEmitterMode` | `downmix` | 3D stereo emitters: `downmix`, `split` (2 objects), or `bed` |
| `[General]` | `BypassEffectSubmixes` | `false` | Promote voices routed through audible effect submixes |
| `[General]` | `ToggleHotkey` | `0x7A` | Virtual-key code for A/B toggle (`0x7A` = F11, `0` = disabled) |
| `[General]` | `ToggleHotkeyShift` | `true` | Require `Shift` modifier for `ToggleHotkey` |
| `[Logging]` | `Level` | `info` | `off`, `error`, `warn`, `info`, or `debug` |

## Troubleshooting

- Check **`x3daudio1_7_spatial.log`** in the game root folder (falls back to `%LOCALAPPDATA%\x3daudio1_7_spatial\x3daudio1_7_spatial.log` if the game folder is read-only).
- Look for:
  - `Intercepted CoCreateInstance(CLSID_XAudio2_27); WrappedIXAudio2 attached`
  - `Spatial Unified Mode active: maxDynamic=..., staticBedChannels=..., rate=48000 Hz`
- If the log says `Spatial Audio unavailable on default endpoint`, turn on Windows Sonic, Dolby Atmos for Headphones, or DTS Headphone:X in Windows Sound settings for your active output device.

## Building from Source

Requires Visual Studio 2022/2026 (MSVC x64 C++20), CMake 3.24+, Ninja (or MSBuild), and Windows 11 SDK.

```powershell
# From an x64 Native Tools Command Prompt (or after calling vcvars64.bat)
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

# Optional: run live hardware harness (close games holding Spatial Audio first)
.\build\hw_harness.exe

# Package release ZIPs + SHA256SUMS.txt into out\release\
pwsh -File packaging\package_release.ps1 -Version 1.0.0
```

## License

MIT — see [`LICENSE`](LICENSE).
