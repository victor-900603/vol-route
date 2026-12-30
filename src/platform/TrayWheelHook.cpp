#include "platform/TrayWheelHook.h"

#include <utility>

namespace volroute {

namespace {

TrayWheelHook* g_activeHook = nullptr;

}  // namespace

TrayWheelHook::~TrayWheelHook() {
    Uninstall();
}

bool TrayWheelHook::Install(HWND target, UINT wheelMessage, RectProvider rectProvider) {
    Uninstall();
    if (g_activeHook != nullptr || target == nullptr) {
        return false;
    }
    m_target = target;
    m_wheelMessage = wheelMessage;
    m_rectProvider = std::move(rectProvider);
    g_activeHook = this;
    m_hook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, GetModuleHandleW(nullptr), 0);
    if (m_hook == nullptr) {
        g_activeHook = nullptr;
        m_rectProvider = nullptr;
        return false;
    }
    return true;
}

void TrayWheelHook::Uninstall() {
    if (m_hook != nullptr) {
        UnhookWindowsHookEx(m_hook);
        m_hook = nullptr;
    }
    if (g_activeHook == this) {
        g_activeHook = nullptr;
    }
    m_rectProvider = nullptr;
    m_target = nullptr;
    m_wheelMessage = 0;
}

LRESULT CALLBACK TrayWheelHook::MouseProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && wParam == WM_MOUSEWHEEL && g_activeHook != nullptr && g_activeHook->m_rectProvider) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        RECT rect{};
        if (info != nullptr && g_activeHook->m_rectProvider(rect) && PtInRect(&rect, info->pt) != FALSE) {
            const int delta = static_cast<short>(HIWORD(info->mouseData));
            if (delta != 0) {
                // Store the delta as a 16-bit two's complement value so the receiver can read
                // it with GET_WHEEL_DELTA_WPARAM / static_cast<short>(HIWORD(wParam)).
                PostMessageW(g_activeHook->m_target, g_activeHook->m_wheelMessage,
                             static_cast<WPARAM>(static_cast<WORD>(delta)), 0);
            }
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

}  // namespace volroute
