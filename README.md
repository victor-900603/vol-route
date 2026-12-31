# VolRoute

English | [繁體中文](README.zh-TW.md)

VolRoute is a lightweight Windows notification-area utility for managing audio per application. It opens a compact panel from the system tray where you can adjust the system output and input volume, choose the default output and input devices, and set the volume, mute state, output device, and input device for each application. Settings are stored as per-application rules and applied automatically the next time an application starts.

## Features

- Per-application volume and mute, with rules keyed by the executable path.
- Per-application output routing and input routing, stored in Windows through the persisted endpoint API and kept in VolRoute rules for applications that are not running.
- System default output and input device selection.
- System master volume and mute control from the panel.
- Input device volume and mute control for the default capture endpoint from the panel.
- Tray mouse wheel shortcut for the master volume: each wheel notch changes the volume by 2% (configurable), shows an on-screen display (OSD) for 1.5 seconds, and unmutes when the volume is raised.
- Two-way synchronization with Windows: changes made through the panel, the Windows volume mixer, the Quick Settings flyout, hardware volume keys, or the Windows per-application device preferences are reflected in the panel and in VolRoute rules.
- Interface language follows the Windows display language (Traditional Chinese or English) and can be overridden from the tray menu.
- Light, dark, and system themes; high contrast colors are respected.
- Start with Windows option, stored in the current user's Run key.
- Tray icon is a custom rounded mixer badge rendered at runtime, distinct from the Windows speaker icon and crossed out while muted; there are no image or resource dependencies.
- No background polling: audio changes are delivered through Core Audio notifications, the UI is created lazily, and only the OSD uses a timer.

## Requirements

- Windows 10 version 2004 (build 19041) or later; Windows 11 is recommended.
- x64 build, static C runtime.
- Output and input device selection requires the Windows persisted endpoint API. Route changes are applied to processes that currently own an active audio session; Windows rejects the call with `E_INVALIDARG` for processes without an audio session.

## Build

Prerequisites:

- Visual Studio 2022 Build Tools with the "Desktop development with C++" workload (MSVC v143 and a Windows 10/11 SDK), including the CMake component that ships with Visual Studio, or a standalone CMake 3.24 or later.
- PowerShell 5.1 or later.

The build uses CMake presets and downloads nlohmann/json 3.11.3 and GoogleTest 1.14.0 through `FetchContent` on the first configure.

```powershell
.\scripts\build.ps1
```

Build a single target or the Debug configuration:

```powershell
.\scripts\build.ps1 -Target VolRoute
.\scripts\build.ps1 -Configuration Debug
```

Artifacts are written to `build\vs2022\Release\VolRoute.exe`.

The scripts locate `cmake.exe` and `ctest.exe` on `PATH` first, then fall back to the copy bundled with Visual Studio found through `vswhere.exe`.

## Packaging and release

Create a portable release archive containing `VolRoute.exe`, both README files, and `docs`:

```powershell
.\scripts\package.ps1 -Version v1.0.0
```

The archive and its SHA-256 checksum are written to `dist\VolRoute-v1.0.0-win-x64.zip` and `dist\VolRoute-v1.0.0-win-x64.zip.sha256`. Pushing a tag such as `v1.0.0` runs `.github/workflows/release.yml`, which builds the project, runs the unit tests, packages the archive, and publishes a GitHub Release. See [Releasing](docs/releasing.md) for repository visibility, manual publishing, and the release checklist.

## Usage

- Left-click the tray icon to open or close the panel. The panel docks to the bottom-right corner of the work area above the taskbar and closes when it loses focus or when Esc is pressed.
- Right-click the tray icon for the context menu: open the panel, toggle Start with Windows, choose the interface language, or exit.
- The panel contains, from top to bottom:
  - System default output row: output device selector, master mute button, master volume slider, and percentage on one line.
  - System default input row: input device selector, input mute button, input volume slider, and percentage on one line.
  - Application list. Only applications that currently have a playback or recording audio session are listed; saved rules for other applications stay stored and apply when they next open a session. Each row shows the application icon and name, the volume percentage, a mute button, a volume slider, an output device chip, and, when the application uses an input device, an input device chip. Select "Follow system default" in a chip menu to remove an application route.
- Mouse wheel inside the panel:
  - Over the master volume slider adjusts the master volume by `wheelStepPercent` percent per notch, shows the OSD, and unmutes when the volume is raised.
  - Over the input volume slider adjusts the input volume by `wheelStepPercent` percent per notch and shows the OSD with a microphone icon.
  - Over an application volume slider adjusts that application's volume by `wheelStepPercent` percent per notch and saves its rule.
  - Outside the sliders the wheel never changes a volume; it scrolls the application list when the list overflows and the pointer is inside the list.
- Scroll the mouse wheel over the tray icon to change the master volume. Each notch steps by `wheelStepPercent` percent (default 2), shows the OSD for 1.5 seconds, and unmutes the master volume when the volume is raised. The `wheelEnabled` setting controls this tray shortcut; the panel wheel always uses `wheelStepPercent`.
- A newly registered tray icon may be placed in the Windows 11 overflow flyout. Drag it onto the taskbar to keep it visible; the tray wheel shortcut and left-click activation require the icon to be reachable on the taskbar or in the opened overflow flyout.

## Settings

VolRoute stores its configuration in `%APPDATA%\VolRoute\settings.json`. The file is written atomically through a temporary file and replaced with `MoveFileExW`. Set the `VOLROUTE_DATA_DIR` environment variable to use a different directory, which is how the end-to-end tests isolate their data.

```json
{
  "version": 1,
  "settings": {
    "language": "system",
    "wheelEnabled": true,
    "wheelStepPercent": 2,
    "theme": 0
  },
  "apps": {
    "c:\\program files\\example\\player.exe": {
      "volume": 0.3,
      "muted": false,
      "outputDeviceId": "{0.0.0.00000000}.{...}",
      "inputDeviceId": ""
    }
  }
}
```

- `language`: `system`, `zh-TW`, or `en`.
- `wheelStepPercent`: integer from 1 to 20.
- `theme`: `0` system, `1` light, `2` dark.
- `apps` keys are lowercased absolute executable paths.
- `volume` is the WASAPI scalar from 0.0 to 1.0 (`percent / 100`). `outputDeviceId` and `inputDeviceId` are Core Audio endpoint identifiers; an empty string means follow the system default.
- An application entry is removed automatically when none of its fields are set.

## How rules and Windows state interact

- Master volume and mute, and input device volume and mute, are Windows endpoint state and are not duplicated in rules. Changes made through the panel, Quick Settings, Windows Settings, or hardware controls for the default input device are reflected in the panel through endpoint volume notifications; the tray icon and tooltip represent the master output volume only.
- Application volume and mute are session state in Windows; Windows has no API to preset them for an application that is not running, so VolRoute keeps them in rules. When a new render session appears, its rule volume and mute are applied once. Changes made later through the Windows volume mixer are detected through `IAudioSessionEvents` and written back to the rule. Changes made through the panel update the rule immediately.
- Application routing is persisted by Windows through the undocumented `Windows.Media.Internal.AudioPolicyConfig` activation factory (`SetPersistedDefaultAudioEndpoint` / `GetPersistedDefaultAudioEndpoint`). VolRoute applies a route to all running processes of the executable and stores the route in the rule so that it remains visible and can be applied to new processes. If a non-empty route rule differs from the Windows persisted route, the Windows value wins and updates the rule. Clearing a route removes the rule field and clears the persisted endpoint with a null string.
- Changing the system default device through VolRoute sets the console, multimedia, and communications roles together. Windows normally allows these roles to be configured separately.
- "Follow system default" always corresponds to an empty device identifier.

## Limitations

- Exclusive-mode audio streams bypass the Windows audio engine and cannot be controlled.
- Protected content paths may prevent routing or volume changes.
- System sounds (process id 0) and the Windows audio device graph isolation process (`audiodg.exe`) are skipped.
- Input controls are shown for applications that currently own a capture session, have an input route rule, or appear in the Windows recent microphone list while the executable still exists or is running.
- Only applications that currently own a playback or capture audio session are listed; an application that is simply running without an audio stream is not listed.

## Testing

Run unit tests:

```powershell
.\scripts\test.ps1
```

Run the end-to-end tests in the default safe mode:

```powershell
.\scripts\e2e.ps1
```

Safe mode never changes the system master volume, master mute, input volume, input mute, or default devices. Playback helpers are routed to a virtual output device (for example VB-Audio Virtual Cable) before they produce sound, and only checks that leave the system audio configuration untouched are executed. Checks that modify system audio are reported as skipped.

To include the system-level audio checks (master slider, master mute, input volume slider, input mute, default device switching, tray wheel and OSD), close any audio that should not be heard and run:

```powershell
.\scripts\e2e.ps1 -AllowAudioChanges
```

The runner backs up and restores the master volume, master mute, input volume, input mute, and both default devices, and clears persisted routes of its helper processes.

Measure performance:

```powershell
.\scripts\perf.ps1
```

The script starts an isolated VolRoute instance, measures the time until the test pipe accepts a connection, idle CPU usage and private working set over 60 seconds, the private working set with the panel open, and the private working set after the panel is closed and releases its drawing resources, then compares them with the targets.

## Documentation

- [Architecture](docs/architecture.md)
- [Audio implementation notes](docs/audio.md)
- [Testing](docs/testing.md)
- [Performance](docs/performance.md)
- [Releasing](docs/releasing.md)

## Project layout

```text
src/core      Pure logic: rules, catalog assembly, configuration, localization, volume curve, routing reconciliation
src/audio     Core Audio wrapper, notifications, persisted routing, default device switching
src/platform  Win32 helpers: tray icon, wheel hook, processes, glyph icons, theme, auto start, paths
src/ui        Direct2D/DirectWrite flyout window, popup menu, OSD, layout, theme
src/app       Application controller, tray menu, message loop, test channel
src/res       Manifest and resource script
tests/unit    GoogleTest unit tests
tests/e2e     TestTone helper and VolRoute.E2E runner
scripts       Build, unit test, end-to-end test, performance, and packaging scripts
docs          Technical documentation
```

## License

MIT License. See [LICENSE](LICENSE).
