#include "core/AppCatalog.h"

#include <algorithm>
#include <cmath>

#include "core/Text.h"
#include "core/VolumeCurve.h"

namespace volroute {

namespace {

struct Accumulator {
    std::wstring key;
    std::wstring exePath;
    std::wstring displayName;
    bool hasRender = false;
    bool hasCapture = false;
    bool active = false;
    bool muted = false;
    double volume = 1.0;
    uint32_t pid = 0;
    bool running = false;
};

struct DeviceNameLookup {
    std::map<std::wstring, std::wstring> byId;

    explicit DeviceNameLookup(const std::vector<DeviceItem>& devices) {
        for (const DeviceItem& device : devices) {
            byId[ToLowerInvariant(device.id)] = device.name;
        }
    }

    void Resolve(const std::wstring& id, std::wstring& name, bool& missing) const {
        name.clear();
        missing = false;
        if (id.empty()) {
            return;
        }
        const auto it = byId.find(ToLowerInvariant(id));
        if (it == byId.end()) {
            missing = true;
            return;
        }
        name = it->second;
    }
};

int RuleVolumePercent(const AppRule* rule, int fallback) {
    if (rule == nullptr || !rule->volume.has_value()) {
        return fallback;
    }
    const double clamped = std::clamp(*rule->volume, 0.0, 1.0);
    return ClampVolumePercent(static_cast<int>(std::lround(clamped * 100.0)));
}

}  // namespace

bool IsIgnoredAudioProcess(const std::wstring& exeKey) {
    const std::wstring fileName = ToLowerInvariant(FileNameFromPath(exeKey));
    return fileName == L"audiodg.exe";
}

std::vector<AppRow> BuildAppCatalog(const CatalogInput& input) {
    std::map<std::wstring, Accumulator> apps;

    auto getApp = [&apps, &input](const std::wstring& key, const std::wstring& exePath) -> Accumulator& {
        const auto it = apps.find(key);
        if (it != apps.end()) {
            if (it->second.exePath.empty() && !exePath.empty()) {
                it->second.exePath = exePath;
            }
            return it->second;
        }
        Accumulator& acc = apps[key];
        acc.key = key;
        acc.exePath = exePath.empty() ? key : exePath;
        const auto nameIt = input.displayNames.find(key);
        acc.displayName = nameIt != input.displayNames.end() && !nameIt->second.empty() ? nameIt->second
                                                                                     : FileStemFromPath(acc.exePath);
        return acc;
    };

    for (const SessionInfo& session : input.renderSessions) {
        const std::wstring key = MakeAppKey(session.exePath);
        if (key.empty()) {
            continue;
        }
        Accumulator& acc = getApp(key, session.exePath);
        const bool takeVolume = !acc.hasRender || (session.active && !acc.active);
        if (takeVolume) {
            // The active session is the one the user hears, so its volume, mute state and
            // process id represent the application.
            acc.volume = session.volume;
            acc.muted = session.muted;
            acc.pid = session.pid;
        }
        acc.hasRender = true;
        acc.active = acc.active || session.active;
        if (acc.pid == 0) {
            acc.pid = session.pid;
        }
    }

    for (const SessionInfo& session : input.captureSessions) {
        const std::wstring key = MakeAppKey(session.exePath);
        if (key.empty()) {
            continue;
        }
        Accumulator& acc = getApp(key, session.exePath);
        acc.hasCapture = true;
        if (acc.pid == 0) {
            acc.pid = session.pid;
        }
    }

    // Only applications with a current render or capture session are listed. Saved rules and
    // recent microphone history never add rows on their own; they still apply to the rows of
    // session-owning applications.
    const DeviceNameLookup outputs(input.outputDevices);
    const DeviceNameLookup inputs(input.inputDevices);

    std::vector<AppRow> rows;
    rows.reserve(apps.size());
    for (auto& [key, acc] : apps) {
        AppRow row;
        row.key = key;
        row.exePath = acc.exePath;
        row.displayName = acc.displayName;

        const auto runningIt = input.runningProcesses.find(key);
        if (runningIt != input.runningProcesses.end() && !runningIt->second.empty()) {
            row.running = true;
            row.pid = runningIt->second.front();
        } else if (acc.pid != 0) {
            row.running = true;
            row.pid = acc.pid;
        }

        const auto ruleIt = input.rules.find(key);
        const AppRule* rule = ruleIt != input.rules.end() ? &ruleIt->second : nullptr;

        if (acc.hasRender) {
            row.volumePercent = VolumeScalarToPercent(static_cast<float>(acc.volume));
            row.muted = acc.muted;
        } else {
            row.volumePercent = RuleVolumePercent(rule, 100);
            row.muted = rule != nullptr && rule->muted.value_or(false);
        }
        row.active = acc.active;

        const bool hasRuleOutput = rule != nullptr && !rule->outputDeviceId.empty();
        if (hasRuleOutput) {
            row.outputDeviceId = rule->outputDeviceId;
        } else {
            const auto routeIt = input.persistedOutputRoutes.find(key);
            if (routeIt != input.persistedOutputRoutes.end()) {
                row.outputDeviceId = routeIt->second;
            }
        }
        outputs.Resolve(row.outputDeviceId, row.outputDeviceName, row.outputMissing);

        if (rule != nullptr) {
            row.inputDeviceId = rule->inputDeviceId;
        }
        inputs.Resolve(row.inputDeviceId, row.inputDeviceName, row.inputMissing);

        row.showInput = acc.hasCapture || !row.inputDeviceId.empty() || input.recentMicApps.contains(key);
        rows.push_back(std::move(row));
    }

    auto rank = [](const AppRow& row) {
        if (row.active) {
            return 0;
        }
        return row.running ? 1 : 2;
    };
    std::sort(rows.begin(), rows.end(), [&rank](const AppRow& a, const AppRow& b) {
        const int rankA = rank(a);
        const int rankB = rank(b);
        if (rankA != rankB) {
            return rankA < rankB;
        }
        const std::wstring nameA = ToLowerInvariant(a.displayName);
        const std::wstring nameB = ToLowerInvariant(b.displayName);
        if (nameA != nameB) {
            return nameA < nameB;
        }
        return a.key < b.key;
    });
    return rows;
}

}  // namespace volroute
