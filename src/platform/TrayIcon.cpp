#include "platform/TrayIcon.h"

#include <shellapi.h>

#include <algorithm>
#include <cwchar>

namespace volroute {

namespace {

constexpr size_t kMaxTooltipChars = 127;

void CopyTooltip(wchar_t (&destination)[128], const std::wstring& tooltip) {
    const size_t count = std::min(tooltip.size(), kMaxTooltipChars);
    std::wmemcpy(destination, tooltip.data(), count);
    destination[count] = L'\0';
}

}  // namespace

TrayIcon::~TrayIcon() {
    Remove();
}

NOTIFYICONDATAW TrayIcon::MakeData() const {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = m_owner;
    data.uID = 0;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_GUID | NIF_SHOWTIP;
    data.uCallbackMessage = m_callbackMessage;
    data.hIcon = m_icon;
    CopyTooltip(data.szTip, m_tooltip);
    data.guidItem = m_guid;
    return data;
}

bool TrayIcon::Add(HWND owner, UINT callbackMessage, const GUID& guid, HICON icon, const std::wstring& tooltip) {
    if (m_added) {
        Remove();
    }
    m_owner = owner;
    m_callbackMessage = callbackMessage;
    m_guid = guid;
    m_icon = icon;
    m_tooltip = tooltip;
    NOTIFYICONDATAW data = MakeData();
    if (Shell_NotifyIconW(NIM_ADD, &data) == FALSE) {
        return false;
    }
    m_added = true;
    // GUID-identified icons must carry the same guidItem and NIF_GUID flag when switching to
    // version 4 notifications; otherwise the shell cannot match the icon and keeps legacy callbacks.
    NOTIFYICONDATAW version = MakeData();
    version.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &version);
    return true;
}

void TrayIcon::Remove() {
    if (!m_added) {
        return;
    }
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = m_owner;
    data.uID = 0;
    data.uFlags = NIF_GUID;
    data.guidItem = m_guid;
    Shell_NotifyIconW(NIM_DELETE, &data);
    m_added = false;
}

bool TrayIcon::SetIcon(HICON icon) {
    m_icon = icon;
    if (!m_added) {
        return false;
    }
    NOTIFYICONDATAW data = MakeData();
    data.uFlags = TrayModifyFlags(true, false);
    return Shell_NotifyIconW(NIM_MODIFY, &data) != FALSE;
}

bool TrayIcon::SetTooltip(const std::wstring& tooltip) {
    m_tooltip = tooltip;
    if (!m_added) {
        return false;
    }
    NOTIFYICONDATAW data = MakeData();
    data.uFlags = TrayModifyFlags(false, true);
    return Shell_NotifyIconW(NIM_MODIFY, &data) != FALSE;
}

bool TrayIcon::GetRect(RECT& rect) const {
    if (!m_added) {
        return false;
    }
    NOTIFYICONIDENTIFIER identifier{};
    identifier.cbSize = sizeof(identifier);
    identifier.hWnd = m_owner;
    identifier.uID = 0;
    identifier.guidItem = m_guid;
    return SUCCEEDED(Shell_NotifyIconGetRect(&identifier, &rect));
}

}  // namespace volroute
