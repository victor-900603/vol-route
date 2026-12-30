#pragma once

namespace volroute {

struct SystemThemeInfo {
    bool taskbarLight = false;  // SystemUsesLightTheme: taskbar and tray icon background
    bool appsLight = false;     // AppsUseLightTheme: application windows
    bool highContrast = false;
};

SystemThemeInfo QuerySystemTheme();

}  // namespace volroute
