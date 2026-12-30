#pragma once

#include <windows.h>

#include <functional>

namespace volroute {

// Low-level mouse hook that detects wheel rotation over the tray icon and forwards it
// to a window as a posted message (wParam = signed wheel delta). The hook is only
// installed on the UI thread, which must run a message loop.
class TrayWheelHook {
public:
    using RectProvider = std::function<bool(RECT&)>;

    TrayWheelHook() = default;
    ~TrayWheelHook();
    TrayWheelHook(const TrayWheelHook&) = delete;
    TrayWheelHook& operator=(const TrayWheelHook&) = delete;

    bool Install(HWND target, UINT wheelMessage, RectProvider rectProvider);
    void Uninstall();
    bool IsInstalled() const { return m_hook != nullptr; }

private:
    static LRESULT CALLBACK MouseProc(int code, WPARAM wParam, LPARAM lParam);

    HHOOK m_hook = nullptr;
    HWND m_target = nullptr;
    UINT m_wheelMessage = 0;
    RectProvider m_rectProvider;
};

}  // namespace volroute
