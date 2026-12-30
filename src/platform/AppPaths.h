#pragma once

#include <filesystem>
#include <string>

namespace volroute {

// Full path of the running VolRoute.exe.
std::filesystem::path GetExecutablePath();

// Directory for settings.json: %VOLROUTE_DATA_DIR% when set, otherwise %APPDATA%\VolRoute.
std::filesystem::path GetDataDir();

std::filesystem::path GetSettingsFilePath();

}  // namespace volroute
