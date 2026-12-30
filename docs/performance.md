# Performance

## Targets

| Metric | Target |
| --- | --- |
| Startup to ready (test pipe accepts a connection) | 300 ms or less |
| Idle CPU over 60 seconds, panel hidden | below 0.1% |
| Hidden private working set | 15 MB or less |
| Panel open private working set | 30 MB or less |

## Measurement

```powershell
.\scripts\perf.ps1
```

The script requires that no other `VolRoute.exe` instance is running. It:

1. Creates a temporary `VOLROUTE_DATA_DIR`.
2. Starts `build\vs2022\Release\VolRoute.exe --e2e-pipe=volroute-perf-<pid>` and measures the time from `Process.Start` until a named pipe client connects.
3. Sends `state` to confirm initialization, waits 0.5 seconds, and records the private working set from `Win32_PerfFormattedData_PerfProc_Process.WorkingSetPrivate` (bytes).
4. Samples `TotalProcessorTime` before and after a 60 second idle period with the panel hidden, then reports `delta / elapsed / logical processor count * 100`.
5. Records the hidden private working set again.
6. Sends `show`, waits 0.6 seconds, confirms `flyoutVisible` through `state`, and records the panel-open private working set.
7. Sends `quit`, waits for exit, removes the temporary directory, and exits with a non-zero status if any target is missed.

Shorter idle runs can be used during development:

```powershell
.\scripts\perf.ps1 -IdleSeconds 5
```

## Measured results

Windows 11 (build 26300), x64, Release, 125% display scaling, 60 second idle run:

| Metric | Measured | Target | Result |
| --- | --- | --- | --- |
| Startup to test pipe | 131 ms | 300 ms or less | Pass |
| Hidden private working set | 2.14 MB | 15 MB or less | Pass |
| Panel open private working set | 26.50 MB | 30 MB or less | Pass |
| Idle CPU over 60 seconds | 0.000% | below 0.1% | Pass |

Startup times in repeated shorter runs were 112 to 131 ms.

## Design choices that protect these numbers

- No polling timers or background sampling threads. Audio changes arrive through Core Audio notifications; COM callbacks coalesce through one atomic flag into a single posted message.
- The tray wheel shortcut uses a low-level mouse hook that filters immediately to wheel messages inside the tray icon rectangle and returns without work otherwise.
- The flyout window is created once at startup but its Direct2D render target, DirectWrite formats, WIC factory, and application icon bitmaps are created lazily on the first paint. Device resources are released and recreated on `D2DERR_RECREATE_TARGET`.
- Application icons are cached per lowercased executable path for the lifetime of a device-resource set.
- Refresh work is batched: a flood of session notifications results in one refresh; slider drags update the cached session and endpoint directly and repaint without re-enumerating sessions.
- The tray icon is a small runtime-rendered badge bitmap rather than embedded image resources, and is rebuilt only when the muted state or taskbar theme changes.
- The settings file is only written when a rule or setting actually changes.
