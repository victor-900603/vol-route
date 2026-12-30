#include "platform/TrayIcon.h"

#include <gtest/gtest.h>

namespace volroute {
namespace {

TEST(TrayIconTests, DecodesEventFromLowWordOfLParam) {
    const WPARAM position = MAKEWPARAM(1490, 1042);
    const LPARAM payload = MAKELPARAM(NIN_SELECT, 0);
    EXPECT_EQ(TrayNotificationEvent(position, payload), static_cast<UINT>(NIN_SELECT));
}

TEST(TrayIconTests, IgnoresCursorCoordinatesInWParam) {
    // A click at a y coordinate that could be mistaken for an event must still decode lParam.
    const WPARAM position = MAKEWPARAM(1500, 0x0400);
    EXPECT_EQ(TrayNotificationEvent(position, MAKELPARAM(WM_CONTEXTMENU, 7)),
              static_cast<UINT>(WM_CONTEXTMENU));
    EXPECT_EQ(TrayNotificationEvent(position, MAKELPARAM(NIN_KEYSELECT, 0)),
              static_cast<UINT>(NIN_KEYSELECT));
}

TEST(TrayIconTests, PreservesHighWordIconId) {
    const LPARAM payload = MAKELPARAM(NIN_SELECT, 42);
    EXPECT_EQ(TrayNotificationEvent(0, payload), static_cast<UINT>(NIN_SELECT));
}

TEST(TrayIconTests, IconModifyKeepsGuidIdentity) {
    const UINT flags = TrayModifyFlags(true, false);
    EXPECT_EQ(flags & NIF_GUID, static_cast<UINT>(NIF_GUID));
    EXPECT_EQ(flags & NIF_ICON, static_cast<UINT>(NIF_ICON));
    EXPECT_EQ(flags & NIF_TIP, 0u);
}

TEST(TrayIconTests, TooltipModifyKeepsGuidIdentity) {
    const UINT flags = TrayModifyFlags(false, true);
    EXPECT_EQ(flags & NIF_GUID, static_cast<UINT>(NIF_GUID));
    EXPECT_EQ(flags & NIF_TIP, static_cast<UINT>(NIF_TIP));
    EXPECT_EQ(flags & NIF_SHOWTIP, static_cast<UINT>(NIF_SHOWTIP));
    EXPECT_EQ(flags & NIF_ICON, 0u);
}

}  // namespace
}  // namespace volroute
