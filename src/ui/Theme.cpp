#include "ui/Theme.h"

#include <algorithm>

namespace volroute {

namespace {

D2D1_COLOR_F Rgb(unsigned int rgb, float alpha = 1.0f) {
    return D2D1::ColorF(rgb, alpha);
}

ThemeColors LightColors() {
    ThemeColors colors;
    colors.dark = false;
    colors.windowBackground = Rgb(0xF3F3F3);
    colors.cardBackground = Rgb(0xFFFFFF);
    colors.cardHover = Rgb(0xEEF4FC);
    colors.controlBackground = Rgb(0xFFFFFF);
    colors.controlHover = Rgb(0xE9EEF5);
    colors.border = Rgb(0xD4D4D4);
    colors.text = Rgb(0x1A1A1A);
    colors.textSecondary = Rgb(0x5D5D5D);
    colors.accent = Rgb(0x0067C0);
    colors.track = Rgb(0xD6D6D6);
    colors.thumb = Rgb(0x0067C0);
    colors.mutedAccent = Rgb(0xC42B1C);
    colors.divider = Rgb(0xDFDFDF);
    colors.iconTile = Rgb(0xE6E6E6);
    colors.popupBackground = Rgb(0xFFFFFF);
    colors.popupHover = Rgb(0xEEF4FC);
    return colors;
}

ThemeColors DarkColors() {
    ThemeColors colors;
    colors.dark = true;
    colors.windowBackground = Rgb(0x202020);
    colors.cardBackground = Rgb(0x2C2C2C);
    colors.cardHover = Rgb(0x383838);
    colors.controlBackground = Rgb(0x333333);
    colors.controlHover = Rgb(0x404040);
    colors.border = Rgb(0x4A4A4A);
    colors.text = Rgb(0xFFFFFF);
    colors.textSecondary = Rgb(0xB8B8B8);
    colors.accent = Rgb(0x60CDFF);
    colors.track = Rgb(0x555555);
    colors.thumb = Rgb(0x60CDFF);
    colors.mutedAccent = Rgb(0xFF6B6B);
    colors.divider = Rgb(0x3A3A3A);
    colors.iconTile = Rgb(0x3A3A3A);
    colors.popupBackground = Rgb(0x2B2B2B);
    colors.popupHover = Rgb(0x3D3D3D);
    return colors;
}

D2D1_COLOR_F SystemColor(int index) {
    const COLORREF color = GetSysColor(index);
    return D2D1::ColorF(GetRValue(color) / 255.0f, GetGValue(color) / 255.0f, GetBValue(color) / 255.0f, 1.0f);
}

}  // namespace

ThemeColors MakeThemeColors(ThemePreference preference, const SystemThemeInfo& system) {
    bool dark = false;
    switch (preference) {
        case ThemePreference::Dark:
            dark = true;
            break;
        case ThemePreference::Light:
            dark = false;
            break;
        case ThemePreference::System:
        default:
            dark = !system.appsLight;
            break;
    }
    ThemeColors colors = dark ? DarkColors() : LightColors();
    colors.osdBackground = Rgb(0x2B2B2B);
    colors.osdText = Rgb(0xFFFFFF);
    colors.osdTrack = Rgb(0x5A5A5A);

    if (system.highContrast) {
        colors.windowBackground = SystemColor(COLOR_WINDOW);
        colors.cardBackground = SystemColor(COLOR_WINDOW);
        colors.cardHover = SystemColor(COLOR_HIGHLIGHT);
        colors.controlBackground = SystemColor(COLOR_WINDOW);
        colors.controlHover = SystemColor(COLOR_HIGHLIGHT);
        colors.popupBackground = SystemColor(COLOR_WINDOW);
        colors.popupHover = SystemColor(COLOR_HIGHLIGHT);
        colors.border = SystemColor(COLOR_WINDOWTEXT);
        colors.text = SystemColor(COLOR_WINDOWTEXT);
        colors.textSecondary = SystemColor(COLOR_WINDOWTEXT);
        colors.accent = SystemColor(COLOR_HIGHLIGHT);
        colors.thumb = SystemColor(COLOR_HIGHLIGHT);
        colors.track = SystemColor(COLOR_GRAYTEXT);
        colors.mutedAccent = SystemColor(COLOR_HIGHLIGHT);
        colors.divider = SystemColor(COLOR_WINDOWTEXT);
        colors.iconTile = SystemColor(COLOR_BTNFACE);
        colors.osdBackground = SystemColor(COLOR_WINDOW);
        colors.osdText = SystemColor(COLOR_WINDOWTEXT);
        colors.osdTrack = SystemColor(COLOR_GRAYTEXT);
    }
    return colors;
}

COLORREF TrayIconColor(const SystemThemeInfo& system) {
    return system.taskbarLight ? RGB(0x1A, 0x1A, 0x1A) : RGB(0xFF, 0xFF, 0xFF);
}

}  // namespace volroute
