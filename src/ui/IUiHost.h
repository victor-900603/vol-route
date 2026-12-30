#pragma once

#include <string>

#include "core/AudioFlow.h"

namespace volroute {

// Callbacks from the flyout UI to the application layer. All are invoked on the UI thread.
class IUiHost {
public:
    virtual ~IUiHost() = default;

    virtual void OnMasterVolumeChanged(int percent) = 0;
    virtual void OnMasterWheel(int wheelDelta) = 0;
    virtual void OnMasterMuteToggled() = 0;
    virtual void OnInputVolumeChanged(int percent) = 0;
    virtual void OnInputVolumeWheel(int wheelDelta) = 0;
    virtual void OnInputMuteToggled() = 0;
    virtual void OnDefaultDeviceSelected(Flow flow, const std::wstring& deviceId) = 0;
    virtual void OnAppVolumeChanged(const std::wstring& key, int percent) = 0;
    virtual void OnAppVolumeWheel(const std::wstring& key, int wheelDelta) = 0;
    virtual void OnAppMuteToggled(const std::wstring& key) = 0;
    virtual void OnAppRouteSelected(const std::wstring& key, Flow flow, const std::wstring& deviceId) = 0;
    // Raised after the flyout became hidden (deactivation, Esc, or explicit hide).
    virtual void OnFlyoutHidden() = 0;
};

}  // namespace volroute
