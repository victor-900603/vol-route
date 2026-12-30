#pragma once

namespace volroute {

// Per-user startup entry: HKCU\Software\Microsoft\Windows\CurrentVersion\Run\VolRoute.
bool IsAutoStartEnabled();
bool SetAutoStartEnabled(bool enabled);

}  // namespace volroute
