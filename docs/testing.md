# Testing

## Unit tests

Unit tests use GoogleTest and are registered with CTest through `gtest_discover_tests`.

```powershell
.\scripts\test.ps1
```

| Target | Focus |
| --- | --- |
| `volroute_core_tests` (61 tests) | Text helpers, endpoint id packing, volume curve and wheel stepper, localization, configuration serialization/validation/atomic save, catalog assembly and sorting, ignored system audio process matching, rule reconciliation, audio event context matching |
| `volroute_ui_tests` (28 tests) | Flyout layout geometry, scrolling bounds, slider math, panel wheel targets (master, input, application, none), popup item construction, positioning, theme palettes, tray callback event decoding, GUID-based modify flags, tray badge rendering |

Run the executables directly for GoogleTest filters:

```powershell
.\build\vs2022\tests\unit\Release\volroute_core_tests.exe
.\build\vs2022\tests\unit\Release\volroute_ui_tests.exe
```

## End-to-end tests

`VolRoute.E2E.exe` starts the real `VolRoute.exe` with:

- A temporary `VOLROUTE_DATA_DIR` so settings never touch the user's configuration.
- A named test pipe (`--e2e-pipe=<name>`) to read the live UI model, layout rectangles, popup items, and visibility flags, and to send `show`, `hide`, and `quit`.
- Real mouse and keyboard input through `SendInput` at the rectangles reported by the live layout.
- A separate `AudioService` probe and `TestTone.exe` helper processes to verify Windows audio state.

```powershell
.\scripts\e2e.ps1
```

### Safe mode (default)

The default run never changes the system master volume, master mute, or default devices:

- Playback helpers are started through a gated mode. `TestTone play-gated` first opens a capture stream, writes a ready file, waits for the runner to set its persisted render route to a virtual output device detected by name (CABLE Input / VB-Audio / virtual audio), and only then starts the tone. If no virtual output is available, render tests are skipped.
- Application volume and mute tests run against the virtual output only. The runner resets the helper session to 100% through the probe before dragging the slider so that the click always produces a change even though Windows remembers per-application volumes. Mouse wheel notches over the application slider are also checked in safe mode because they only change the helper session volume and its rule.
- Application output and input routing tests use the virtual output and a second input device as targets. Clearing an output route stops the playing helper first and uses a capture-only idle helper as the process holding the route while the UI clears it, so the playing stream never falls back to physical speakers. `TestTone print-default` starts a short capture stream before querying because the persisted-route API rejects processes without an active audio session.
- Changing the system default output or input device, master slider, master mute, input volume slider, input mute, and tray wheel checks are reported as skipped. The safe-mode capture tests exercise application routing and helper persisted routes only; the default capture endpoint volume and mute are left untouched.

Verified result on the development machine in safe mode: 44 passed, 0 failed, 18 skipped when the icon is pinned to the taskbar (42 passed, 0 failed, 19 skipped with the tray icon in the Windows overflow area).

### Full mode

```powershell
.\scripts\e2e.ps1 -AllowAudioChanges
```

This adds the checks that modify system audio: master slider click and drag, master mute/unmute, input volume slider click and drag, input mute/unmute, input wheel with OSD channel check, system default output and input switching, tray wheel up/down, OSD visibility and 1.5 second auto-hide, and wheel unmute. TestTone output is still routed to a virtual output device when one is available. Before starting, the runner backs up the master volume, master mute, input volume, input mute, and both default device ids; cleanup restores the audio state before the probe's `AudioService` is shut down and clears helper persisted routes and terminates helper processes. Use this mode only when system volume changes and a quiet test tone on a virtual device are acceptable.

### Scenarios covered

1. VolRoute starts and answers the state pipe.
2. Tray icon click opens the panel docked to the bottom-right corner of the work area (skipped with an explanation when the icon is in the Windows 11 overflow area; see below); opening the panel creates its drawing resources and shows the application icon on screen.
3. Output selector opens the device list, contains the current default, and Esc closes the list while keeping the panel.
4. Input selector opens the device list, contains the current default, and Esc closes the list while keeping the panel.
5. TestTone creates an active render session and is isolated on the virtual output.
6. The streaming application appears in the panel; the row slider changes the session volume and the rule is written to `settings.json`; mouse wheel notches over the application slider step the volume down and back up and update `settings.json`; restarting TestTone creates a new session and the saved rule is applied automatically.
7. Output chip opens the routing list; selecting a device updates the row and `settings.json`, writes the Windows persisted route, and a new process reports the routed endpoint. "Follow system default" clears the row, the settings entry, the persisted policy, and the endpoint reported by a new process.
8. Capture creates a capture session and exposes the input chip; selecting an input device updates the row, settings, persisted capture route, and endpoint visible to a new process; "Follow system default" clears them.
9. Esc closes the panel; clicking outside closes the panel and releases the Direct2D render targets and application icon cache (checked through `panelResources` in the state reply).
10. VolRoute exits cleanly on the `quit` command.
11. Full mode only: master slider click and drag, master mute/unmute, input slider click and drag, input mute/unmute, wheel over the input slider with the input OSD channel, default output and input switching, tray wheel steps and unmute, OSD shown and hidden after 1.5 seconds.

### Tray icon in the overflow area

Windows 11 places newly registered notification icons in the overflow flyout. `Shell_NotifyIconGetRect` then returns the overflow button rectangle rather than a clickable rectangle for the VolRoute icon, so a synthesized click cannot reach the icon. The runner reports this check as skipped with that reason. Manual verification when the icon is pinned to the taskbar:

1. Pin the VolRoute icon from the overflow flyout to the taskbar.
2. Left-click the icon. Expected: the panel opens in the bottom-right corner of the work area above the taskbar, inside the screen.
3. Left-click again. Expected: the panel closes and does not reopen immediately.
4. With the panel closed, place the pointer over the icon and scroll the wheel up. Expected: master volume rises by 2%, the OSD appears, and it disappears after 1.5 seconds.

### Helper tools

`TestTone.exe` modes:

- `play`: plays a 440 Hz sine tone at low amplitude on the default render endpoint.
- `play-gated <gateFile>`: waits for the route to be applied before starting playback (used by safe mode).
- `capture`: opens the default capture endpoint and keeps an active capture stream.
- `idle`: keeps a capture stream open without processing audio and sleeps; used as a process holding a persisted route.
- `print-default render|capture`: starts a short capture stream and prints the process's persisted default endpoint for the flow.

## Manual verification notes

- The default device switch sets console, multimedia, and communications roles together; verify in Windows Settings that all roles follow.
- External changes through the Windows volume mixer or Quick Settings update the panel within one notification round trip, and application volume/mute changes are written to `settings.json`.
- Theme changes through Windows Settings rebuild colors through `WM_SETTINGCHANGE`.
- Language override from the tray menu persists as `language` in `settings.json`.
- With the panel open, wheel over the master slider changes the master volume by `wheelStepPercent` percent per notch and shows the OSD; wheel over the input slider changes the default input volume and shows the OSD with a microphone icon. Wheel over an application slider changes that application volume and saves its rule. Outside the sliders the wheel does not change any volume; when the application list overflows, it scrolls the list instead.
- Change the default input device volume or mute through Windows Quick Settings or Windows Settings while the panel is open. Expected: the input row in VolRoute updates through endpoint notifications without creating a rule, and the tray icon and tooltip remain tied to the master output volume.
