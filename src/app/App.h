#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/TestChannel.h"
#include "audio/AudioService.h"
#include "core/AppCatalog.h"
#include "core/Config.h"
#include "core/RuleSync.h"
#include "core/VolumeCurve.h"
#include "platform/SystemTheme.h"
#include "platform/TrayIcon.h"
#include "platform/TrayWheelHook.h"
#include "ui/FlyoutWindow.h"
#include "ui/IUiHost.h"
#include "ui/OsdWindow.h"
#include "ui/Theme.h"
#include "ui/UiModel.h"

namespace volroute {

// Owns the hidden message window, tray icon, audio service, flyout and OSD. All methods
// run on the UI thread that created the object.
class App : public IUiHost {
public:
    explicit App(HINSTANCE instance);
    ~App() override;

    // pipeName is empty unless --e2e-pipe=<name> was passed.
    bool Initialize(const std::wstring& pipeName);
    int Run();
    void Shutdown();

    // IUiHost
    void OnMasterVolumeChanged(int percent) override;
    void OnMasterWheel(int wheelDelta) override;
    void OnMasterMuteToggled() override;
    void OnInputVolumeChanged(int percent) override;
    void OnInputVolumeWheel(int wheelDelta) override;
    void OnInputMuteToggled() override;
    void OnDefaultDeviceSelected(Flow flow, const std::wstring& deviceId) override;
    void OnAppVolumeChanged(const std::wstring& key, int percent) override;
    void OnAppVolumeWheel(const std::wstring& key, int wheelDelta) override;
    void OnAppMuteToggled(const std::wstring& key) override;
    void OnAppRouteSelected(const std::wstring& key, Flow flow, const std::wstring& deviceId) override;
    void OnFlyoutHidden() override;

    // Position of the hidden window (used by the single-instance handoff).
    static HWND FindExistingInstance();

private:
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    bool CreateHiddenWindow();
    void RefreshAll();
    void ApplyRules(std::vector<SessionInfo>& renderSessions, const std::vector<SessionInfo>& captureSessions);
    void UpdatePresentation();
    void UpdateTrayIcon(bool force);
    void UpdateTrayTooltip();
    void ApplyTrayTooltip();

    void ToggleFlyout();
    void ShowFlyout();
    void ShowContextMenu();
    void OnWheel(int delta);
    void AdjustMasterVolumeByWheel(int delta);
    void OnSettingChange();
    void OnAudioChanged();

    void MarkDirty();
    void SaveNow();
    void FlushPendingSave();
    void ApplyRuleMutation(const std::wstring& key, const std::function<void(AppRule&)>& mutate);
    std::wstring ResolveExeKeyForPid(uint32_t pid);
    const std::wstring& DisplayNameFor(const std::wstring& key, const std::wstring& exePath);
    void ChangeLanguage(Language language);

    std::string BuildStateJson();

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT taskbarCreatedMessage_ = 0;
    HICON trayIcon_ = nullptr;
    bool trayIconLight_ = false;
    bool trayIconMuted_ = false;
    int lastNonZeroMasterPercent_ = 10;
    int lastNonZeroInputPercent_ = 10;

    AudioService audio_;
    std::unique_ptr<ConfigStore> config_;

    FlyoutWindow flyout_;
    OsdWindow osd_;
    TrayIcon tray_;
    TrayWheelHook wheelHook_;
    WheelVolumeStepper wheelStepper_;
    WheelVolumeStepper inputWheelStepper_;
    std::map<std::wstring, WheelVolumeStepper> appWheelSteppers_;
    TestChannel testChannel_;

    UiModel model_;
    SystemThemeInfo systemTheme_;
    ThemeColors themeColors_;

    // Cached process and session information from the last refresh.
    std::map<uint32_t, std::wstring> pidToExe_;
    std::map<uint32_t, std::wstring> pidToKey_;
    std::map<std::wstring, std::wstring> displayNameCache_;
    std::map<std::wstring, std::vector<std::wstring>> renderInstancesByKey_;
    std::map<std::wstring, std::vector<std::wstring>> captureInstancesByKey_;
    std::map<std::wstring, std::vector<uint32_t>> runningProcesses_;
    std::map<std::wstring, std::vector<uint32_t>> sessionPidsByKey_;

    // Rules application bookkeeping.
    struct AppliedSession {
        std::wstring key;
        VolumeMuteState observed;
    };
    std::map<std::wstring, AppliedSession> appliedSessions_;  // instance id -> baseline
    void SyncExternalSessionChanges(const std::vector<SessionInfo>& renderSessions);
    std::map<std::wstring, std::wstring> appliedRoutes_;  // key|pid|flow -> policy device id

    // Timers and redraw coalescing.
    bool savePending_ = false;
    std::wstring lastTrayTooltip_;
    std::atomic<bool> refreshPending_{false};

    ULONGLONG lastHiddenTick_ = 0;
    bool shuttingDown_ = false;
};

}  // namespace volroute
