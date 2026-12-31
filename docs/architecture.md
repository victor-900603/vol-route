# Architecture

## Overview

VolRoute is a single native Windows executable (`VolRoute.exe`) built with C++20, Win32, Direct2D, and DirectWrite. It has no installer and uses a static C runtime (`/MT`). The only third-party libraries are nlohmann/json for settings and GoogleTest for unit tests, both fetched by CMake.

The process runs a single UI thread with a multithreaded COM apartment (`COINIT_MULTITHREADED`). Core Audio objects are created and used on that thread. Audio notifications arrive on arbitrary COM threads and only signal the controller.

```text
main.cpp
  single instance mutex -> post kShowPanel to an existing instance
  App::Initialize
    ConfigStore::Load
    FlyoutWindow::Create, OsdWindow::Create
    AudioService::Initialize, RefreshEndpointRegistrations
    RefreshAll
    tray icon, tray wheel hook, test channel
  App::Run -> message loop on the hidden top-level window
```

## Modules

### src/core (pure logic, unit tested)

- `Text`: UTF-8/UTF-16 conversion, invariant lowercasing, trimming, path helpers.
- `DeviceIdCodec`: packs and unpacks the Windows persisted-route device identifier from a Core Audio endpoint id and flow.
- `VolumeCurve`: percent to WASAPI scalar conversion, clamping, and the wheel stepper that accumulates wheel delta into percentage steps.
- `Localization`: string table (Traditional Chinese and English), language resolution from the Windows UI language, tooltip and chip formatting.
- `Config`: `settings.json` serialization, strict type validation, rule storage keyed by lowercased executable path, atomic save.
- `AppCatalog`: builds the display model from render and capture sessions, rules, recent microphone applications, process names, devices, and persisted routes.
- `RuleSync`: pure comparison helpers used to decide whether an observed session or persisted route differs from the expected state and must update the rule.

### src/audio

`AudioService` wraps Core Audio and the undocumented routing interfaces:

- Enumerates active endpoints and reads friendly names.
- Owns `IMMNotificationClient`, `IAudioSessionNotification`, `IAudioEndpointVolumeCallback`, and `IAudioSessionEvents` in one reference-counted implementation object that is owned by the service (the COM reference count does not delete it).
- Registers session notifications on every active endpoint manager and keeps the managers alive until shutdown.
- Caches `ISimpleAudioVolume` and `IAudioSessionControl` per flow so panel sliders update the live session immediately and disconnect notifications unregister cleanly.
- Exposes master volume/mute, input volume/mute, session volume/mute, default device switching, and persisted route get/set. Default output and input endpoints share one flow-indexed endpoint implementation.

See [audio.md](audio.md) for API details and constraints.

### src/platform

- `TrayIcon`: `Shell_NotifyIcon` with a fixed GUID and `NOTIFYICON_VERSION_4`, tooltip, icon updates, and `Shell_NotifyIconGetRect`.
- `TrayWheelHook`: `WH_MOUSE_LL` hook that posts a private message only when a wheel event occurs while the cursor is inside the tray icon rectangle.
- `GlyphIcon`: renders Segoe Fluent Icons glyphs for panel and OSD controls, and draws the custom tray badge (rounded square with equalizer bars, diagonal slash while muted) with 4x supersampling into an HICON using the taskbar theme color.
- `Processes`: Toolhelp32 snapshot, `QueryFullProcessImageNameW`, executable file description, and recent microphone entries from the consent store registry key.
- `SystemTheme`: taskbar and application light/dark preference and high contrast flag.
- `AutoStart`: current user Run key value.
- `AppPaths`: `%APPDATA%\VolRoute` or the `VOLROUTE_DATA_DIR` override.

### src/ui

- `Layout`: computes the flyout geometry in device-independent pixels (dip), hit rectangles, scrolling bounds, slider math, docking the flyout to the bottom-right corner of the monitor work area, and popup items. The output and input sections each place the device selector, mute button, slider, and percentage on one horizontal row below its caption.
- `Theme`: palette for light, dark, and high contrast themes, plus taskbar icon contrast.
- `DrawUtil`: shared Direct2D helpers for pills, glyphs, labels, sliders, and rounded corners.
- `FlyoutWindow`: borderless topmost tool window with a Direct2D/DirectWrite render target, application icon cache, hover and drag handling, scrollable application list, and a separate scrollable popup window for device menus. The popup window uses `WS_EX_NOACTIVATE` and handles `WM_MOUSEACTIVATE` with `MA_NOACTIVATE` so clicking an item does not deactivate the flyout. Hiding the panel releases both Direct2D render targets and the application icon cache (DirectWrite formats and factories stay allocated), ignores queued `WM_PAINT` messages while hidden, and recreates device resources on the next paint; `HasDeviceResources()` exposes this state to the test channel.
- `OsdWindow`: non-activating topmost OSD shown for 1.5 seconds by the tray wheel shortcut and by volume wheel changes over the master or input slider. It records an `OsdChannel` (output or input) and uses a microphone glyph for input volume.

### src/app

`App` is the controller and implements `IUiHost`:

- Creates the hidden top-level window (required to receive the `TaskbarCreated` broadcast and `WM_SETTINGCHANGE`).
- Handles tray notifications: left click toggles the flyout; right click shows the native context menu.
- `RefreshAll` pipeline:
  1. Re-register newly added endpoints.
  2. Read master and input volume/mute, default devices, and device lists.
  3. Snapshot processes and enumerate render and capture sessions.
  4. Reconcile observed session state against rules (external changes made through Windows).
  5. Apply rules to new sessions and apply routes to processes that do not yet have the desired persisted route.
  6. Reconcile non-empty route rules with persisted routes.
  7. Build the catalog and update the flyout model, tray tooltip, and icon.
- `OnWheel`: applies the wheel stepper, changes master volume, unmutes if needed, shows the OSD, and updates the tray icon and tooltip. `OnMasterWheel` from the panel shares the same adjustment path without the tray-only `wheelEnabled` gate.
- `OnInputVolumeChanged`, `OnInputVolumeWheel`, and `OnInputMuteToggled`: mirror the master slider, wheel, and mute behavior on the default input endpoint, updating the flyout through `FlyoutWindow::SetInputVolumeState` and showing the OSD with `OsdChannel::Input` for wheel changes. Input volume state is not stored in rules and does not change the tray icon or tooltip.
- `OnAppVolumeWheel`: steps the application volume with a per-application wheel stepper, applies the session volume, updates the rule, and updates the flyout row through `FlyoutWindow::SetAppVolumeState`.
- `OnFlyoutHidden`: records the hide timestamp and trims the process working set with `SetProcessWorkingSetSize(-1, -1)` so pages freed by `FlyoutWindow::Hide` return to the OS immediately.
- `TestChannel`: optional named pipe server enabled with `--e2e-pipe=<name>` for the end-to-end runner. It handles `state`, `show`, `hide`, and `quit` on the UI thread through `SendMessage`.

## Message flow

- Audio COM callbacks call the registered callback, which sets an atomic flag and posts `kAudioChanged` once. The UI thread performs one refresh per batch of notifications. Writes made by VolRoute itself pass a unique per-instance event context, and notifications carrying that context are ignored, so slider drags never trigger a full refresh.
- Panel interactions call `IUiHost` methods synchronously. Slider drags update the cached session or endpoint directly, update the flyout model optimistically, and refresh the tray presentation without re-enumerating sessions on every mouse move. The tray tooltip is coalesced with an 80 ms timer and only sent when its text changes.
- Rule mutations are coalesced with a 300 ms debounce timer and written to `settings.json` through the atomic save path; pending changes are flushed on session end and shutdown.
- The tray icon click handler ignores a new click for 200 ms after the flyout hid itself, so clicking the tray icon while the panel is open closes it instead of reopening it.

## Data and persistence

`%APPDATA%\VolRoute\settings.json` stores global settings and per-application rules. The schema is described in the README. Missing or invalid files fall back to defaults; unknown fields and wrong value types are ignored while preserving valid entries. Application entries with no fields left are removed.

## UI behavior

- The flyout size is derived from the number of applications; the application list is capped at 420 dip and scrolls with the mouse wheel. `ResolveWheelTarget` decides what a panel wheel notch does: only the master slider, input volume slider, and application volume sliders adjust volume; a scrollable application list scrolls when the pointer is outside the sliders; every other position is ignored.
- `WM_MOUSEWHEEL` uses the screen-space cursor position from `lParam` to pick the target, so the wheel acts on the control under the pointer rather than the focused control.
- Each application row always shows an output device chip. The input chip appears only when `AppRow::showInput` is set.
- Selecting an item in a selector or chip popup closes the popup and calls the host, which persists the rule or changes the system default device.
- Device menu items that no longer exist in the active device list are shown as an unavailable disabled entry.
- Pressing Esc closes the popup first and then the panel. Clicking outside or deactivating the panel hides it.
