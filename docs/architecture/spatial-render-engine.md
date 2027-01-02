---
covers:
  - "src/spatial/**"
---
# Spatial Audio Render Engine & Endpoint Monitor

Dedicated Windows Spatial Audio render thread (`ISpatialAudioClient` / `ISpatialAudioObjectRenderStream`) synchronized with `WrappedIXAudio2`, `SpatialSampleFifo`, Addictol `MasteringVoice` swaps, INI hot-reload, and `Shift+F11` A/B toggle.

## Key Files

| File | Responsibility |
| --- | --- |
| [src/spatial/device_monitor.h](../../src/spatial/device_monitor.h), [device_monitor.cpp](../../src/spatial/device_monitor.cpp) | `IMMNotificationClient` signaling `hRebuildEvent_` on `eRender` default endpoint switches (`eConsole` / `eMultimedia`) |
| [src/spatial/spatial_engine.h](../../src/spatial/spatial_engine.h), [spatial_engine.cpp](../../src/spatial/spatial_engine.cpp) | `SpatialEngine` (`ISpatialLifecycleSink`), dedicated `COINIT_MULTITHREADED` + MMCSS `"Pro Audio"` thread, `StreamBudgetNotify` (`ISpatialAudioObjectRenderStreamNotify`), static bed + dynamic object lifecycle, hotkey & 500 ms `ConfigWatcher` poll |

## Runtime Lifecycle Rules

- `CoInitializeEx(nullptr, COINIT_MULTITHREADED)` is called strictly on `SpatialEngine`'s render thread, never on game threads (preserves Addictol `bCOMInit = true` compatibility).
- Spatial Audio activates strictly when `ISpatialAudioClient::GetMaxDynamicObjectCount(&maxDyn)` returns `maxDyn > 0`; otherwise the engine keeps `WrappedIXAudio2::SetSpatialActive(false)` (transparent XAudio2 passthrough).
- Static bed objects are activated inside `BeginUpdatingAudioObjects` / `EndUpdatingAudioObjects` (after `stream->Start()`, per Microsoft's `ISpatialAudioObjectRenderStream` contract) in `SpeakerMaskToSpatialBedOrder` order (`AudioObjectType_StereoLeft | StereoRight` or `FrontLeft | FrontRight` for 2.0, `5.1`, or `7.1`), checked via `IsActive()` each pass, and never receive `SetEndOfStream` while active.
- Static bed channels pass through `StaticBedLimiter` (channel-linked 1 ms look-ahead peak limiter with 2 ms hold and 45 ms smooth release) configured to `ComputeStaticBedLimiterCeiling(bedChannels)` (`0.90` for 2.0, `0.635` for 5.1, `0.55` for 7.1): normal audio below ceiling passes at exact `1.0x` unity loudness, while loud transients are smoothly capped before DTS:X / Atmos / Sonic's internal `0.985` brickwall.
- Dynamic objects are keyed by generational `voiceId`, always receive `SetVolume(1.0f)` (smoothed gain is already baked into float32 PCM), check `IsActive()` each pass, and retire via `SetEndOfStream(0)` + `Release()` when absent or over budget.
- On `WrappedMasteringVoice::DestroyVoice()` (Addictol `Swap`), `OnMasteringVoiceDestroyed()` pauses and releases the active stream while leaving `WrappedIXAudio2`'s `QuantumRingBuffer` alive for surviving voices, then restarts cleanly on `OnMasteringVoiceCreated()`.
- Process-wide single active `SpatialEngine` ownership (`g_activeEngine`): when a new `SpatialEngine::Start()` runs (e.g., Addictol `bAudioSwitch` creating a new `IXAudio2` without releasing the previous one), the prior engine is immediately marked `superseded_`, tears down its stream, sets `owner_->SetSpatialActive(false)`, and parks permanently so stale instances never fight over the dynamic object budget.
- Interruptible cooldown after stream teardown (`200 ms` on device/resource invalidation, `500 ms` on zero dynamic budget) coalesces bursty OS spatial-provider notifications and prevents tight 12 ms rebuild storms.
- Static bed safety: queries `GetNativeStaticObjectTypeMask()` for diagnostics; if `ActivateSpatialAudioStream` rejects `StereoLeft|StereoRight`, retries `FrontLeft|FrontRight` via `ResolveFallbackStaticBedTypes`; if a static bed mask or bed channel activation still fails, automatically falls back to Split mode (`owner_->SetSpatialActive(true, false)`) so XAudio2's bed remains unmuted and dialogue/gunfire never vanish silently.
- Unavailable-endpoint log lines are deduplicated to once per state transition.
