#include "platform/SystemTheme.h"

#include <windows.h>

namespace volroute {

namespace {

bool ReadPersonalizeDword(const wchar_t* valueName, bool fallback) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,
                                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                        valueName, RRF_RT_REG_DWORD, nullptr, &value, &size);
    if (status != ERROR_SUCCESS) {
        return fallback;
    }
    return value != 0;
}

}  // namespace

SystemThemeInfo QuerySystemTheme() {
    SystemThemeInfo info;
    info.taskbarLight = ReadPersonalizeDword(L"SystemUsesLightTheme", false);
    info.appsLight = ReadPersonalizeDword(L"AppsUseLightTheme", true);

    HIGHCONTRASTW highContrast{};
    highContrast.cbSize = sizeof(highContrast);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(highContrast), &highContrast, 0)) {
        info.highContrast = (highContrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }
    return info;
}

}  // namespace volroute
