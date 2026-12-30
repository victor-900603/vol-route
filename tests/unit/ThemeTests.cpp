#include "ui/Theme.h"

#include <gtest/gtest.h>

#include <cmath>

namespace volroute {
namespace {

bool Near(float a, float b) {
    return std::fabs(a - b) < 0.002f;
}

TEST(ThemeTests, SystemPreferenceFollowsAppsLightSetting) {
    SystemThemeInfo light;
    light.appsLight = true;
    const ThemeColors lightColors = MakeThemeColors(ThemePreference::System, light);
    EXPECT_FALSE(lightColors.dark);
    EXPECT_TRUE(Near(lightColors.windowBackground.r, 0xF3 / 255.0f));

    SystemThemeInfo dark;
    dark.appsLight = false;
    const ThemeColors darkColors = MakeThemeColors(ThemePreference::System, dark);
    EXPECT_TRUE(darkColors.dark);
    EXPECT_TRUE(Near(darkColors.windowBackground.r, 0x20 / 255.0f));
}

TEST(ThemeTests, ExplicitPreferenceOverridesSystem) {
    SystemThemeInfo system;
    system.appsLight = true;
    EXPECT_TRUE(MakeThemeColors(ThemePreference::Dark, system).dark);

    system.appsLight = false;
    EXPECT_FALSE(MakeThemeColors(ThemePreference::Light, system).dark);
}

TEST(ThemeTests, OsdColorsAreAlwaysDefined) {
    SystemThemeInfo system;
    for (const ThemePreference preference :
         {ThemePreference::System, ThemePreference::Light, ThemePreference::Dark}) {
        const ThemeColors colors = MakeThemeColors(preference, system);
        EXPECT_TRUE(Near(colors.osdBackground.r, 0x2B / 255.0f));
        EXPECT_TRUE(Near(colors.osdText.r, 1.0f));
        EXPECT_TRUE(Near(colors.osdTrack.r, 0x5A / 255.0f));
    }
}

TEST(ThemeTests, HighContrastUsesSystemColours) {
    SystemThemeInfo system;
    system.highContrast = true;
    const ThemeColors colors = MakeThemeColors(ThemePreference::Dark, system);
    const COLORREF window = GetSysColor(COLOR_WINDOW);
    const COLORREF text = GetSysColor(COLOR_WINDOWTEXT);
    EXPECT_TRUE(Near(colors.windowBackground.r, GetRValue(window) / 255.0f));
    EXPECT_TRUE(Near(colors.windowBackground.b, GetBValue(window) / 255.0f));
    EXPECT_TRUE(Near(colors.text.r, GetRValue(text) / 255.0f));
    EXPECT_TRUE(Near(colors.osdBackground.r, GetRValue(window) / 255.0f));
    EXPECT_TRUE(Near(colors.popupBackground.r, GetRValue(window) / 255.0f));
}

TEST(ThemeTests, TrayIconColorContrastsWithTaskbar) {
    SystemThemeInfo light;
    light.taskbarLight = true;
    EXPECT_EQ(TrayIconColor(light), RGB(0x1A, 0x1A, 0x1A));

    SystemThemeInfo dark;
    dark.taskbarLight = false;
    EXPECT_EQ(TrayIconColor(dark), RGB(0xFF, 0xFF, 0xFF));
}

}  // namespace
}  // namespace volroute
