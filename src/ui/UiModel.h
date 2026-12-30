#pragma once

#include <string>
#include <vector>

#include "core/AppCatalog.h"
#include "core/Localization.h"

namespace volroute {

// Everything the flyout and OSD render. Built by the application layer after each refresh.
struct UiModel {
    ResolvedLanguage language = ResolvedLanguage::En;
    bool routingAvailable = true;

    int masterVolumePercent = 100;
    bool masterMuted = false;

    int inputVolumePercent = 100;
    bool inputMuted = false;

    std::wstring outputDeviceId;  // current default render endpoint, empty when none
    std::wstring outputDeviceName;
    std::vector<DeviceItem> outputDevices;

    std::wstring inputDeviceId;  // current default capture endpoint, empty when none
    std::wstring inputDeviceName;
    std::vector<DeviceItem> inputDevices;

    std::vector<AppRow> apps;
};

}  // namespace volroute
