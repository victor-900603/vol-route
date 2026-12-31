#pragma once

#include <windows.h>

namespace volroute::messages {

inline constexpr UINT kTray = WM_APP + 1;
inline constexpr UINT kAudioChanged = WM_APP + 2;
inline constexpr UINT kWheel = WM_APP + 3;
inline constexpr UINT kShowPanel = WM_APP + 4;
inline constexpr UINT kTestState = WM_APP + 10;
inline constexpr UINT kTestQuit = WM_APP + 11;
inline constexpr UINT kTestShow = WM_APP + 12;
inline constexpr UINT kTestHide = WM_APP + 13;

}  // namespace volroute::messages
