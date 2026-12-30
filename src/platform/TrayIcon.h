#pragma once

#include <windows.h>

#include <shellapi.h>

#include <string>

namespace volroute {

// Extracts the notification event (NIN_SELECT, WM_CONTEXTMENU, ...) from a
// NOTIFYICON_VERSION_4 callback message. lParam holds the event in its low word and the icon id
// in its high word; wParam holds the cursor coordinates.
inline UINT TrayNotificationEvent(WPARAM wParam, LPARAM lParam) noexcept {
    (void)wParam;
    return LOWORD(lParam);
}

// Flags for NIM_MODIFY updates. The icon is identified by its stable GUID, so NIF_GUID must
// stay set together with the fields being changed; otherwise the shell cannot find the icon.
inline UINT TrayModifyFlags(bool updateIcon, bool updateTooltip) noexcept {
    UINT flags = NIF_GUID;
    if (updateIcon) {
        flags |= NIF_ICON;
    }
    if (updateTooltip) {
        flags |= NIF_TIP | NIF_SHOWTIP;
    }
    return flags;
}

// Notification-area icon identified by a stable GUID (version 4 notifications).
// Callback message: LOWORD(lParam) carries the event (NIN_SELECT, NIN_KEYSELECT,
// WM_CONTEXTMENU, ...), HIWORD(lParam) the icon id, wParam the cursor position.
class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();
    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool Add(HWND owner, UINT callbackMessage, const GUID& guid, HICON icon, const std::wstring& tooltip);
    void Remove();
    bool SetIcon(HICON icon);
    bool SetTooltip(const std::wstring& tooltip);
    // Screen rectangle of the icon; fails when the icon is hidden in the overflow area.
    bool GetRect(RECT& rect) const;
    bool IsAdded() const { return m_added; }

private:
    NOTIFYICONDATAW MakeData() const;

    HWND m_owner = nullptr;
    UINT m_callbackMessage = 0;
    GUID m_guid{};
    HICON m_icon = nullptr;
    std::wstring m_tooltip;
    bool m_added = false;
};

}  // namespace volroute
