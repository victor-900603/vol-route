# Audio Implementation Notes

## Core Audio

- Endpoints are enumerated with `IMMDeviceEnumerator::EnumAudioEndpoints(DEVICE_STATE_ACTIVE)` for `eRender` and `eCapture`.
- Friendly names come from `IPropertyStore` with `PKEY_Device_FriendlyName` (`{a45c254e-df1c-4efd-8020-67d146a850e0}`, pid 14). The endpoint id is used when the property is missing.
- The default output and default input endpoints are each tracked with an `IAudioEndpointVolume` instance, stored in an array indexed by flow. Volume and mute notifications for both endpoints use `IAudioEndpointVolumeCallback::OnNotify`, registered with `RegisterControlChangeNotify`. An endpoint is recreated when the default device id for its flow changes. The input endpoint uses `eCapture` with the console role; Windows stores its volume and mute without any VolRoute rule.
- Sessions are enumerated through `IAudioSessionManager2` on every active endpoint of both flows. Sessions with process id 0 (system sounds) are skipped, as is the Windows audio device graph isolation process (`audiodg.exe`), which can own an internal session but is not a user-facing application. Duplicate instance ids are avoided. `ISimpleAudioVolume` and `IAudioSessionControl` are cached per flow in `std::array<..., 2>` indexed by flow.
- `RegisterSessionNotification` and `RegisterAudioSessionNotification` are both used. Windows does not deliver `OnSessionCreated` notifications for a manager until its session enumerator has been queried at least once, so endpoint registration calls `GetSessionEnumerator` and `GetCount` immediately after registering.
- `IAudioSessionEvents` reports volume/mute changes and state or disconnect changes. All callbacks only signal the application; they do not perform audio work on the COM callback thread.
- The COM implementation object starts with one reference owned by the service. `Release` decrements the count but never deletes the object; ownership stays with `AudioService`.

## Volume conversion

The Windows slider maps linearly to amplitude. VolRoute converts percent to scalar as `percent / 100` and rounds scalar back to the nearest percent, clamped to 0..100. The same conversion is used for the tray wheel and the UI sliders.

## Default device switching

Switching the system default output or input device uses the undocumented `IPolicyConfig` COM class:

- CLSID `870af99c-171d-4f9e-af0d-e63df40c2bc9`
- IID `f8679f50-850a-41cf-9c72-430f290290c8`
- `SetDefaultEndpoint` is the method at vtable slot 13 after the ten `IUnknown`, `GetMixFormat`, `GetDeviceFormat`, `ResetDeviceFormat`, `SetDeviceFormat`, `GetProcessingPeriod`, `SetProcessingPeriod`, `GetShareMode`, `SetShareMode`, `GetPropertyValue`, and `SetPropertyValue` entries.

VolRoute calls `SetDefaultEndpoint` for the console, multimedia, and communications roles. This differs from Windows, which can keep a different communications default. The method is invoked with the target endpoint id even for capture devices; the flow is implied by the endpoint id.

## Persisted per-application routing

Per-application routes use the `Windows.Media.Internal.AudioPolicyConfig` activation factory, obtained from `combase.dll` through `RoGetActivationFactory` (the WinRT string functions are loaded dynamically from the same DLL):

- Factory IID: `ab3d4648-e242-459f-b02f-541c70306324`
- Vtable: `IUnknown` (0-2), `IInspectable` (3-5), 19 reserved placeholders (6-24), `SetPersistedDefaultAudioEndpoint` (25), `GetPersistedDefaultAudioEndpoint` (26), `ClearAllPersistedApplicationDefaultEndpoints` (27). The placeholders must not be removed.

Device identifiers passed to these methods are packed strings:

```text
\\?\SWD#MMDEVAPI#<mmdevice-id>#<flow-interface-guid>
render interface guid : {e6327cad-dcec-4949-ae8a-991e976a79d2}
capture interface guid: {2eef81be-33fa-4800-9670-1cd474972c3f}
```

The methods behave as follows:

- Roles: console = 0, multimedia = 1, communications = 2. `Set` is called for the console and multimedia roles; `Get` reads the multimedia role.
- Setting or getting a route requires the target process to own an active audio session. For a process without an active session (including a suspended process or a process whose session has not started yet) Windows returns `E_INVALIDARG` (`0x80070057`).
- Clearing a route is done by passing a null `HSTRING` to `Set`. Reading back a cleared route succeeds and returns an empty string.
- The persisted route is keyed by process id. VolRoute therefore keeps the route in its own rules and reapplies it to every running process of the executable, including newly started processes and helper processes.

### Applying routes to processes

- When the user chooses a device for an application, VolRoute updates the rule, snapshots processes, and calls `SetPersistedRoute` for every process and session process id of that executable. Selecting "Follow system default" passes an empty device id, which clears the route.
- During refresh, VolRoute computes the desired packed route from the rule. If the process has not been marked as applied for this `(executable, pid, flow)` key, it reads the persisted route. If the persisted value already matches, no write occurs. Otherwise it writes the route and records success. A failed write is retried on the next refresh.
- Only non-empty route rules are reconciled back from Windows. This prevents VolRoute from importing Windows' implicit default routes (such as a helper process routed to a virtual device by a test) into the rules for applications that have no explicit route configured.
- If a Windows-side preference changes the route for a process of an application with an existing route rule, the observed persisted value replaces the rule value so the panel and rule follow Windows.

## Synchronization with Windows-side changes

- Master volume and mute, and input volume and mute, changed outside VolRoute (hardware keys, Quick Settings, Windows Settings, the Windows volume mixer) arrive through `IAudioEndpointVolumeCallback` and trigger a refresh. Master changes update the panel, tray icon, and tooltip; input changes update the panel. Neither creates rules. Changes initiated by VolRoute pass a per-instance event context and are filtered out of this notification path, because the UI already reflects them optimistically.
- As in Windows, 0% master volume is treated as muted for the panel, tray icon, tooltip, and OSD even if the endpoint mute flag is clear; the same 0% mute and last non-zero restore behavior applies to the input volume slider, input mute button, input wheel OSD, and input percentage. Moving a slider or wheel to 0% sets mute; moving it above 0% clears mute. Clicking mute at 0% restores the last non-zero percentage.
- The wheel over the input volume slider adjusts the default input endpoint and shows the OSD with a microphone glyph; the tray wheel shortcut remains output-only.
- Per-application volume and mute changes made outside VolRoute arrive through `IAudioSessionEvents`. `ReconcileSessionState` compares the observed baseline with the new value and updates the rule only when the observed value actually changed and differs from what the rule already expects (epsilon 0.0005 for volume).
- Rules for volume and mute are applied only when a new render session instance first appears. Later refreshes leave existing sessions alone, which avoids overwriting external changes.
- The Windows volume mixer and the Windows "App volume and device preferences" page share the same underlying endpoint, session, and persisted-route state that VolRoute uses, so both directions of synchronization operate on the same source of truth.

## Model display rules

- An application row is shown only when the application currently owns at least one render or capture session. Saved rules and recent microphone history never create rows on their own; saved rules remain stored and are applied when the application later opens a session.
- Volume and mute come from the active (or first) render session, otherwise from the rule, otherwise from 100%.
- Output device: rule value if non-empty, otherwise the process's persisted route read back from Windows. Input device: rule value if non-empty.
- A configured device id that is not in the active device list is marked as unavailable; Windows falls back to the system default for such a route.
- The input chip is shown when the application has a capture session, an input route rule, or a recent microphone entry.

## Known limitations

- Exclusive-mode streams bypass the audio engine and cannot be controlled.
- Protected audio paths may reject routing or volume changes.
- System sounds (process id 0) are excluded.
- Changing the default device through the undocumented interface sets all three roles together.
