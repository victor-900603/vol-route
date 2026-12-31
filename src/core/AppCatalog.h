#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/Config.h"

namespace volroute {

struct DeviceItem {
    std::wstring id;
    std::wstring name;
    bool isDefault = false;
};

// Audio session data needed to build the application list. Populated from the audio layer.
struct SessionInfo {
    std::wstring instanceId;
    std::wstring endpointId;
    std::wstring exePath;
    uint32_t pid = 0;
    bool active = false;
    double volume = 1.0;
    bool muted = false;
};

struct AppRow {
    std::wstring key;
    std::wstring exePath;
    std::wstring displayName;
    int volumePercent = 100;
    bool muted = false;
    bool active = false;
    bool running = false;
    uint32_t pid = 0;
    bool showInput = false;
    std::wstring outputDeviceId;    // empty = follow system default
    std::wstring outputDeviceName;
    bool outputMissing = false;
    std::wstring inputDeviceId;
    std::wstring inputDeviceName;
    bool inputMissing = false;
};

struct CatalogInput {
    std::vector<SessionInfo> renderSessions;
    std::vector<SessionInfo> captureSessions;
    std::map<std::wstring, AppRule> rules;
    std::set<std::wstring> recentMicApps;  // used only to expose the input chip on session rows
    std::map<std::wstring, std::wstring> persistedOutputRoutes;  // exeKey -> endpoint id ("" = default)
    std::map<std::wstring, std::wstring> displayNames;          // exeKey -> friendly name
    std::map<std::wstring, std::vector<uint32_t>> runningProcesses;
    std::vector<DeviceItem> outputDevices;
    std::vector<DeviceItem> inputDevices;
};

// Builds the rows shown in the panel from applications that currently own at least one
// render or capture session. Saved rules and recent microphone usage decorate those rows.
// Rows are ordered with playing applications first, then running applications, each group
// sorted by display name.
std::vector<AppRow> BuildAppCatalog(const CatalogInput& input);

// Windows system audio processes (for example audiodg.exe, the audio device graph isolation
// host) can own sessions but are not user-facing applications, so they are left out of the
// panel. The key must be normalized with MakeAppKey.
bool IsIgnoredAudioProcess(const std::wstring& exeKey);

}  // namespace volroute
