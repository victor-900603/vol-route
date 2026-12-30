#pragma once

#include <d2d1.h>

#include "core/Config.h"
#include "core/Localization.h"
#include "platform/SystemTheme.h"

namespace volroute {

struct ThemeColors {
    bool dark = false;
    D2D1_COLOR_F windowBackground{};
    D2D1_COLOR_F cardBackground{};
    D2D1_COLOR_F cardHover{};
    D2D1_COLOR_F controlBackground{};
    D2D1_COLOR_F controlHover{};
    D2D1_COLOR_F border{};
    D2D1_COLOR_F text{};
    D2D1_COLOR_F textSecondary{};
    D2D1_COLOR_F accent{};
    D2D1_COLOR_F track{};
    D2D1_COLOR_F thumb{};
    D2D1_COLOR_F mutedAccent{};
    D2D1_COLOR_F divider{};
    D2D1_COLOR_F iconTile{};
    D2D1_COLOR_F popupBackground{};
    D2D1_COLOR_F popupHover{};
    D2D1_COLOR_F osdBackground{};
    D2D1_COLOR_F osdText{};
    D2D1_COLOR_F osdTrack{};
};

// ThemePreference::System follows AppsUseLightTheme. High contrast overrides the window
// colours with system colours so the panel stays readable.
ThemeColors MakeThemeColors(ThemePreference preference, const SystemThemeInfo& system);

// Icon colour for the notification area, based on SystemUsesLightTheme.
COLORREF TrayIconColor(const SystemThemeInfo& system);

}  // namespace volroute
