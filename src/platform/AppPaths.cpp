#include "platform/AppPaths.h"

#include <windows.h>

#include <shlobj.h>

#include <string>
#include <vector>

namespace volroute {

std::filesystem::path GetExecutablePath() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return {};
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer);
        }
        buffer.resize(buffer.size() * 2);
    }
}

std::filesystem::path GetDataDir() {
    wchar_t overrideDir[32768];
    const DWORD overrideLength = GetEnvironmentVariableW(L"VOLROUTE_DATA_DIR", overrideDir, 32768);
    if (overrideLength > 0 && overrideLength < 32768) {
        return std::filesystem::path(std::wstring(overrideDir, overrideLength));
    }
    PWSTR roaming = nullptr;
    std::filesystem::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)) && roaming != nullptr) {
        result = std::filesystem::path(roaming) / L"VolRoute";
    }
    if (roaming != nullptr) {
        CoTaskMemFree(roaming);
    }
    if (result.empty()) {
        wchar_t appData[32768];
        const DWORD length = GetEnvironmentVariableW(L"APPDATA", appData, 32768);
        if (length > 0 && length < 32768) {
            result = std::filesystem::path(std::wstring(appData, length)) / L"VolRoute";
        } else {
            result = std::filesystem::path(L"VolRoute");
        }
    }
    return result;
}

std::filesystem::path GetSettingsFilePath() {
    return GetDataDir() / L"settings.json";
}

}  // namespace volroute
