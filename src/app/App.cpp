#include "app/App.h"

#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "app/AppMessages.h"
#include "core/DeviceIdCodec.h"
#include "core/Localization.h"
#include "core/Text.h"
#include "platform/AppPaths.h"
#include "platform/AutoStart.h"
#include "platform/GlyphIcon.h"
#include "platform/Processes.h"

namespace volroute {

namespace {

constexpr wchar_t kHiddenClass[] = L"VolRoute.HiddenWindow";
constexpr GUID kTrayGuid = {0x7f3c2d5a, 0x9b1e, 0x4c8a, {0xa6, 0xd2, 0x5e, 0x4f, 0x8b, 0x1c, 0x3a, 0x70}};
constexpr ULONGLONG kToggleSuppressMs = 200;
constexpr UINT_PTR kSaveTimerId = 1;
constexpr UINT kSaveDelayMs = 300;
constexpr UINT_PTR kTooltipTimerId = 2;
constexpr UINT kTooltipDelayMs = 80;

constexpr UINT kMenuOpen = 1;
constexpr UINT kMenuAutoStart = 2;
constexpr UINT kMenuLanguageSystem = 10;
constexpr UINT kMenuLanguageZhTw = 11;
constexpr UINT kMenuLanguageEn = 12;
constexpr UINT kMenuExit = 20;

}  // namespace

App::App(HINSTANCE instance) : instance_(instance) {}

App::~App() {
    Shutdown();
}

bool App::CreateHiddenWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance_;
    wc.lpszClassName = kHiddenClass;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
    hwnd_ = CreateWindowExW(0, kHiddenClass, L"VolRoute", WS_OVERLAPPEDWINDOW, 0, 0, 0, 0, nullptr, nullptr,
                            instance_, this);
    return hwnd_ != nullptr;
}

HWND App::FindExistingInstance() {
    return FindWindowW(kHiddenClass, nullptr);
}

bool App::Initialize(const std::wstring& pipeName) {
    systemTheme_ = QuerySystemTheme();
    if (!CreateHiddenWindow()) {
        return false;
    }
    config_ = std::make_unique<ConfigStore>(GetSettingsFilePath());
    config_->Load();
    themeColors_ = MakeThemeColors(config_->GetSettings().theme, systemTheme_);
    model_.language = CurrentLanguage(config_->GetSettings().language);

    if (!flyout_.Create(instance_, this)) {
        return false;
    }
    flyout_.SetTheme(themeColors_);
    osd_.Create(instance_);

    audio_.SetChangeCallback([this]() {
        if (!refreshPending_.exchange(true)) {
            if (hwnd_ != nullptr) {
                PostMessageW(hwnd_, messages::kAudioChanged, 0, 0);
            }
        }
    });
    audio_.Initialize();

    RefreshAll();
    UpdateTrayIcon(true);
    const std::wstring tooltip = FormatMasterVolumeTooltip(model_.masterVolumePercent, model_.masterMuted, model_.language);
    tray_.Add(hwnd_, messages::kTray, kTrayGuid, trayIcon_, tooltip);
    lastTrayTooltip_ = tooltip;
    wheelHook_.Install(hwnd_, messages::kWheel, [this](RECT& rect) { return tray_.GetRect(rect); });

    if (!pipeName.empty()) {
        testChannel_.Start(pipeName, hwnd_, messages::kTestState, messages::kTestQuit, messages::kTestShow,
                           messages::kTestHide);
    }
    return true;
}

int App::Run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    Shutdown();
    return static_cast<int>(msg.wParam);
}

void App::Shutdown() {
    if (shuttingDown_) {
        return;
    }
    shuttingDown_ = true;
    if (config_ != nullptr && hwnd_ != nullptr) {
        if (savePending_) {
            SaveNow();
        }
    }
    wheelHook_.Uninstall();
    testChannel_.Stop();
    tray_.Remove();
    if (trayIcon_ != nullptr) {
        DestroyIcon(trayIcon_);
        trayIcon_ = nullptr;
    }
    audio_.SetChangeCallback(nullptr);
    audio_.Shutdown();
    flyout_.Destroy();
    osd_.Destroy();
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

// ---- Refresh pipeline -------------------------------------------------------------

void App::RefreshAll() {
    if (shuttingDown_ || hwnd_ == nullptr) {
        return;
    }
    const Settings& settings = config_->GetSettings();

    std::vector<DeviceItem> outputDevices;
    std::vector<DeviceItem> inputDevices;
    std::wstring defaultOutputId;
    std::wstring defaultInputId;
    double masterVolume = 1.0;
    bool masterMuted = false;
    bool masterValid = false;
    double inputVolume = 1.0;
    bool inputMuted = false;
    bool inputValid = false;
    const bool audioReady = audio_.IsInitialized();

    if (audioReady) {
        audio_.RefreshEndpointRegistrations();
        masterValid = audio_.GetMasterVolume(masterVolume, masterMuted);
        inputValid = audio_.GetInputVolume(inputVolume, inputMuted);
        defaultOutputId = audio_.GetDefaultDeviceId(Flow::Render);
        defaultInputId = audio_.GetDefaultDeviceId(Flow::Capture);
        const std::wstring defaultOutputKey = ToLowerInvariant(defaultOutputId);
        const std::wstring defaultInputKey = ToLowerInvariant(defaultInputId);
        for (const AudioDevice& device : audio_.GetDevices(Flow::Render)) {
            outputDevices.push_back(DeviceItem{device.id, device.name, ToLowerInvariant(device.id) == defaultOutputKey});
        }
        for (const AudioDevice& device : audio_.GetDevices(Flow::Capture)) {
            inputDevices.push_back(DeviceItem{device.id, device.name, ToLowerInvariant(device.id) == defaultInputKey});
        }
    }

    pidToExe_.clear();
    pidToKey_.clear();
    runningProcesses_.clear();
    sessionPidsByKey_.clear();
    for (const ProcessEntry& entry : SnapshotProcesses()) {
        if (entry.pid == 0 || entry.exePath.empty()) {
            continue;
        }
        const std::wstring key = MakeAppKey(entry.exePath);
        if (key.empty()) {
            continue;
        }
        pidToExe_[entry.pid] = entry.exePath;
        pidToKey_[entry.pid] = key;
        runningProcesses_[key].push_back(entry.pid);
    }

    std::vector<SessionInfo> renderSessions;
    std::vector<SessionInfo> captureSessions;
    std::set<std::wstring> currentInstances;
    auto collectSessions = [&](Flow flow, std::vector<SessionInfo>& out,
                               std::map<std::wstring, std::vector<std::wstring>>& instancesByKey) {
        instancesByKey.clear();
        if (!audioReady) {
            return;
        }
        for (const AudioSession& session : audio_.GetSessions(flow)) {
            std::wstring exePath;
            const auto exeIt = pidToExe_.find(session.pid);
            if (exeIt != pidToExe_.end()) {
                exePath = exeIt->second;
            } else {
                exePath = QueryProcessImagePath(session.pid);
                if (!exePath.empty()) {
                    pidToExe_[session.pid] = exePath;
                    pidToKey_[session.pid] = MakeAppKey(exePath);
                }
            }
            if (exePath.empty()) {
                continue;
            }
            const std::wstring key = MakeAppKey(exePath);
            if (key.empty() || IsIgnoredAudioProcess(key)) {
                continue;
            }
            SessionInfo info;
            info.instanceId = session.instanceId;
            info.endpointId = session.endpointId;
            info.exePath = exePath;
            info.pid = session.pid;
            info.active = session.active;
            info.volume = session.volume;
            info.muted = session.muted;
            out.push_back(std::move(info));
            instancesByKey[key].push_back(session.instanceId);
            currentInstances.insert(session.instanceId);
            sessionPidsByKey_[key].push_back(session.pid);
        }
    };
    collectSessions(Flow::Render, renderSessions, renderInstancesByKey_);
    collectSessions(Flow::Capture, captureSessions, captureInstancesByKey_);

    for (auto it = appliedSessions_.begin(); it != appliedSessions_.end();) {
        if (!currentInstances.contains(it->first)) {
            it = appliedSessions_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = appliedRoutes_.begin(); it != appliedRoutes_.end();) {
        const std::wstring& routeKey = it->first;
        const std::size_t first = routeKey.find(L'|');
        const std::size_t second = first == std::wstring::npos ? std::wstring::npos : routeKey.find(L'|', first + 1);
        bool keep = false;
        if (first != std::wstring::npos && second != std::wstring::npos) {
            const uint32_t pid = static_cast<uint32_t>(_wtoi(routeKey.substr(first + 1, second - first - 1).c_str()));
            keep = pidToKey_.contains(pid);
        }
        if (!keep) {
            it = appliedRoutes_.erase(it);
        } else {
            ++it;
        }
    }

    SyncExternalSessionChanges(renderSessions);
    ApplyRules(renderSessions, captureSessions);

    model_.language = CurrentLanguage(settings.language);
    model_.routingAvailable = audioReady && audio_.RoutingAvailable();
    if (masterValid) {
        model_.masterVolumePercent = VolumeScalarToPercent(static_cast<float>(masterVolume));
        model_.masterMuted = masterMuted;
        if (model_.masterVolumePercent > kMinVolumePercent) {
            lastNonZeroMasterPercent_ = model_.masterVolumePercent;
        }
    }
    if (inputValid) {
        model_.inputVolumePercent = VolumeScalarToPercent(static_cast<float>(inputVolume));
        model_.inputMuted = inputMuted;
        if (model_.inputVolumePercent > kMinVolumePercent) {
            lastNonZeroInputPercent_ = model_.inputVolumePercent;
        }
    }
    model_.outputDeviceId = defaultOutputId;
    model_.outputDeviceName.clear();
    for (const DeviceItem& device : outputDevices) {
        if (ToLowerInvariant(device.id) == ToLowerInvariant(defaultOutputId)) {
            model_.outputDeviceName = device.name;
            break;
        }
    }
    model_.outputDevices = outputDevices;
    model_.inputDeviceId = defaultInputId;
    model_.inputDeviceName.clear();
    for (const DeviceItem& device : inputDevices) {
        if (ToLowerInvariant(device.id) == ToLowerInvariant(defaultInputId)) {
            model_.inputDeviceName = device.name;
            break;
        }
    }
    model_.inputDevices = inputDevices;

    CatalogInput input;
    input.renderSessions = renderSessions;
    input.captureSessions = captureSessions;
    input.rules = config_->GetRules();
    for (const std::wstring& key : ReadRecentMicrophoneApps()) {
        if (key.empty()) {
            continue;
        }
        if (runningProcesses_.contains(key)) {
            input.recentMicApps.insert(key);
            continue;
        }
        // Windows keeps an entry per installed version, so stale paths that no longer exist
        // on disk are ignored.
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::path(key), ec)) {
            input.recentMicApps.insert(key);
        }
    }
    input.runningProcesses = runningProcesses_;
    input.outputDevices = outputDevices;
    input.inputDevices = inputDevices;

    // Display names and persisted output routes for the executables we know about.
    std::map<std::wstring, std::pair<uint32_t, std::wstring>> keyPidAndPath;
    for (const SessionInfo& session : renderSessions) {
        const std::wstring key = MakeAppKey(session.exePath);
        if (!key.empty() && !keyPidAndPath.contains(key)) {
            keyPidAndPath[key] = {session.pid, session.exePath};
        }
    }
    for (const SessionInfo& session : captureSessions) {
        const std::wstring key = MakeAppKey(session.exePath);
        if (!key.empty() && !keyPidAndPath.contains(key)) {
            keyPidAndPath[key] = {session.pid, session.exePath};
        }
    }
    for (const auto& [key, rule] : input.rules) {
        if (!keyPidAndPath.contains(key) && !rule.Empty()) {
            const auto pids = runningProcesses_.find(key);
            const uint32_t pid = pids != runningProcesses_.end() && !pids->second.empty() ? pids->second.front() : 0;
            keyPidAndPath[key] = {pid, key};
        }
    }
    for (const std::wstring& key : input.recentMicApps) {
        if (!key.empty() && !keyPidAndPath.contains(key)) {
            const auto pids = runningProcesses_.find(key);
            const uint32_t pid = pids != runningProcesses_.end() && !pids->second.empty() ? pids->second.front() : 0;
            keyPidAndPath[key] = {pid, key};
        }
    }
    std::map<std::wstring, uint32_t> capturePidByKey;
    for (const SessionInfo& session : captureSessions) {
        const std::wstring key = MakeAppKey(session.exePath);
        if (!key.empty() && !capturePidByKey.contains(key)) {
            capturePidByKey[key] = session.pid;
        }
    }
    for (const auto& [key, entry] : keyPidAndPath) {
        const uint32_t pid = entry.first;
        const std::wstring& exePath = entry.second;
        input.displayNames[key] = DisplayNameFor(key, exePath);
        const auto ruleIt = input.rules.find(key);
        AppRule updated = ruleIt != input.rules.end() ? ruleIt->second : AppRule{};
        bool ruleChanged = false;
        const uint32_t capturePid = capturePidByKey.contains(key) ? capturePidByKey[key] : pid;
        if (audioReady) {
            std::wstring persisted;
            if (!updated.outputDeviceId.empty() && pid != 0 &&
                audio_.GetPersistedRoute(pid, Flow::Render, persisted)) {
                ruleChanged |= ReconcilePersistedRoute(Flow::Render, persisted, updated);
            }
            if (!updated.inputDeviceId.empty() && capturePid != 0 &&
                audio_.GetPersistedRoute(capturePid, Flow::Capture, persisted)) {
                ruleChanged |= ReconcilePersistedRoute(Flow::Capture, persisted, updated);
            }
        }
        if (ruleChanged) {
            ApplyRuleMutation(key, [&updated](AppRule& rule) { rule = updated; });
        }
        const auto refreshedRule = config_->GetRules().find(key);
        const bool ruleHasOutput = refreshedRule != config_->GetRules().end() && !refreshedRule->second.outputDeviceId.empty();
        if (!ruleHasOutput && pid != 0 && audioReady) {
            std::wstring persisted;
            if (audio_.GetPersistedRoute(pid, Flow::Render, persisted)) {
                input.persistedOutputRoutes[key] = UnpackPolicyDeviceId(persisted);
            }
        }
    }
    input.rules = config_->GetRules();

    model_.apps = BuildAppCatalog(input);

    flyout_.SetModel(model_);
    UpdateTrayIcon(false);
    UpdateTrayTooltip();
}

void App::SyncExternalSessionChanges(const std::vector<SessionInfo>& renderSessions) {
    if (!audio_.IsInitialized()) {
        return;
    }
    for (const SessionInfo& session : renderSessions) {
        const auto it = appliedSessions_.find(session.instanceId);
        if (it == appliedSessions_.end()) {
            continue;
        }
        const std::wstring key = MakeAppKey(session.exePath);
        if (key.empty() || key != it->second.key) {
            continue;
        }
        const AppRule rule = config_->FindRule(key).value_or(AppRule{});
        const RuleSyncResult result = ReconcileSessionState(
            it->second.observed, VolumeMuteState{session.volume, session.muted}, rule);
        it->second.observed = result.observed;
        if (result.changed) {
            const AppRule updated = result.rule;
            ApplyRuleMutation(key, [&updated](AppRule& target) { target = updated; });
        }
    }
}

void App::ApplyRules(std::vector<SessionInfo>& renderSessions, const std::vector<SessionInfo>& /*captureSessions*/) {
    const auto& rules = config_->GetRules();
    for (SessionInfo& session : renderSessions) {
        const std::wstring key = MakeAppKey(session.exePath);
        if (key.empty() || appliedSessions_.contains(session.instanceId)) {
            continue;
        }
        const auto ruleIt = rules.find(key);
        if (ruleIt != rules.end()) {
            const AppRule& rule = ruleIt->second;
            if (audio_.IsInitialized() && rule.volume.has_value()) {
                audio_.SetSessionVolume(session.instanceId, *rule.volume);
                session.volume = *rule.volume;
            }
            if (audio_.IsInitialized() && rule.muted.has_value()) {
                audio_.SetSessionMuted(session.instanceId, *rule.muted);
                session.muted = *rule.muted;
            }
        }
        appliedSessions_[session.instanceId] = AppliedSession{key, VolumeMuteState{session.volume, session.muted}};
    }
    if (!audio_.IsInitialized()) {
        return;
    }

    const Flow flows[] = {Flow::Render, Flow::Capture};
    for (const auto& [key, rule] : rules) {
        for (const Flow flow : flows) {
            const std::wstring& deviceId = flow == Flow::Render ? rule.outputDeviceId : rule.inputDeviceId;
            if (deviceId.empty()) {
                continue;
            }
            const std::wstring policy = PackPolicyDeviceId(flow, deviceId);
            if (policy.empty()) {
                continue;
            }
            std::set<uint32_t> pids;
            if (const auto running = runningProcesses_.find(key); running != runningProcesses_.end()) {
                pids.insert(running->second.begin(), running->second.end());
            }
            if (const auto sessionPids = sessionPidsByKey_.find(key); sessionPids != sessionPidsByKey_.end()) {
                pids.insert(sessionPids->second.begin(), sessionPids->second.end());
            }
            for (const uint32_t pid : pids) {
                if (pid == 0) {
                    continue;
                }
                const std::wstring routeKey =
                    key + L"|" + std::to_wstring(pid) + L"|" + std::to_wstring(static_cast<int>(flow));
                const auto applied = appliedRoutes_.find(routeKey);
                if (applied != appliedRoutes_.end() &&
                    ToLowerInvariant(applied->second) == ToLowerInvariant(policy)) {
                    continue;
                }
                std::wstring current;
                if (audio_.GetPersistedRoute(pid, flow, current) &&
                    ToLowerInvariant(current) == ToLowerInvariant(policy)) {
                    appliedRoutes_[routeKey] = policy;
                    continue;
                }
                if (audio_.SetPersistedRoute(pid, flow, policy)) {
                    appliedRoutes_[routeKey] = policy;
                }
            }
        }
    }
}

std::wstring App::ResolveExeKeyForPid(uint32_t pid) {
    const auto it = pidToKey_.find(pid);
    if (it != pidToKey_.end()) {
        return it->second;
    }
    const std::wstring path = QueryProcessImagePath(pid);
    if (path.empty()) {
        return std::wstring();
    }
    pidToExe_[pid] = path;
    pidToKey_[pid] = MakeAppKey(path);
    return pidToKey_[pid];
}

const std::wstring& App::DisplayNameFor(const std::wstring& key, const std::wstring& exePath) {
    const auto it = displayNameCache_.find(key);
    if (it != displayNameCache_.end() && !it->second.empty()) {
        return it->second;
    }
    std::wstring name = QueryFileDescription(exePath);
    if (name.empty()) {
        name = FileStemFromPath(exePath);
    }
    std::wstring& slot = displayNameCache_[key];
    slot = name;
    return slot;
}

// ---- Presentation -----------------------------------------------------------------

void App::UpdateTrayIcon(bool force) {
    const bool muted = IsMasterMuted(model_.masterVolumePercent, model_.masterMuted);
    const bool light = systemTheme_.taskbarLight;
    if (!force && trayIcon_ != nullptr && muted == trayIconMuted_ && light == trayIconLight_) {
        return;
    }
    HICON icon = RenderTrayStatusIcon(muted, GetSystemMetrics(SM_CXSMICON), TrayIconColor(systemTheme_));
    if (icon == nullptr) {
        return;
    }
    tray_.SetIcon(icon);
    if (trayIcon_ != nullptr) {
        DestroyIcon(trayIcon_);
    }
    trayIcon_ = icon;
    trayIconMuted_ = muted;
    trayIconLight_ = light;
}

void App::UpdateTrayTooltip() {
    if (!tray_.IsAdded() || hwnd_ == nullptr || shuttingDown_) {
        return;
    }
    // Sending NIM_MODIFY on every slider step makes dragging stutter, so updates are coalesced.
    SetTimer(hwnd_, kTooltipTimerId, kTooltipDelayMs, nullptr);
}

void App::ApplyTrayTooltip() {
    if (!tray_.IsAdded()) {
        return;
    }
    const std::wstring tooltip = FormatMasterVolumeTooltip(
        model_.masterVolumePercent, IsMasterMuted(model_.masterVolumePercent, model_.masterMuted), model_.language);
    if (tooltip == lastTrayTooltip_) {
        return;
    }
    tray_.SetTooltip(tooltip);
    lastTrayTooltip_ = tooltip;
}

void App::UpdatePresentation() {
    flyout_.SetModel(model_);
    UpdateTrayIcon(false);
    UpdateTrayTooltip();
}

// ---- Tray and menu ----------------------------------------------------------------

void App::ToggleFlyout() {
    if (flyout_.IsVisible()) {
        flyout_.Hide(true);
        return;
    }
    if (GetTickCount64() - lastHiddenTick_ < kToggleSuppressMs) {
        return;
    }
    ShowFlyout();
}

void App::ShowFlyout() {
    RefreshAll();
    RECT trayRect{};
    const bool hasRect = tray_.GetRect(trayRect);
    flyout_.Show(hasRect ? &trayRect : nullptr);
}

void App::ShowContextMenu() {
    const ResolvedLanguage language = model_.language;
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        return;
    }
    AppendMenuW(menu, MF_STRING, kMenuOpen, Translate(Str::OpenPanel, language));
    AppendMenuW(menu, MF_STRING, kMenuAutoStart, Translate(Str::StartWithWindows, language));
    CheckMenuItem(menu, kMenuAutoStart, MF_BYCOMMAND | (IsAutoStartEnabled() ? MF_CHECKED : MF_UNCHECKED));

    HMENU languageMenu = CreatePopupMenu();
    if (languageMenu != nullptr) {
        const Language current = config_->GetSettings().language;
        AppendMenuW(languageMenu, MF_STRING, kMenuLanguageSystem, Translate(Str::LanguageSystem, language));
        CheckMenuItem(languageMenu, kMenuLanguageSystem,
                      MF_BYCOMMAND | (current == Language::System ? MF_CHECKED : MF_UNCHECKED));
        AppendMenuW(languageMenu, MF_STRING, kMenuLanguageZhTw, Translate(Str::LanguageZhTw, language));
        CheckMenuItem(languageMenu, kMenuLanguageZhTw,
                      MF_BYCOMMAND | (current == Language::ZhTw ? MF_CHECKED : MF_UNCHECKED));
        AppendMenuW(languageMenu, MF_STRING, kMenuLanguageEn, Translate(Str::LanguageEn, language));
        CheckMenuItem(languageMenu, kMenuLanguageEn,
                      MF_BYCOMMAND | (current == Language::En ? MF_CHECKED : MF_UNCHECKED));
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(languageMenu), Translate(Str::LanguageMenu, language));
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, Translate(Str::Exit, language));
    SetMenuDefaultItem(menu, kMenuOpen, FALSE);

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    const UINT command = static_cast<UINT>(
        TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, hwnd_, nullptr));
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    switch (command) {
        case kMenuOpen:
            ShowFlyout();
            break;
        case kMenuAutoStart:
            SetAutoStartEnabled(!IsAutoStartEnabled());
            break;
        case kMenuLanguageSystem:
            ChangeLanguage(Language::System);
            break;
        case kMenuLanguageZhTw:
            ChangeLanguage(Language::ZhTw);
            break;
        case kMenuLanguageEn:
            ChangeLanguage(Language::En);
            break;
        case kMenuExit:
            PostQuitMessage(0);
            break;
        default:
            break;
    }
}

void App::ChangeLanguage(Language language) {
    config_->GetSettings().language = language;
    MarkDirty();
    RefreshAll();
}

void App::OnWheel(int delta) {
    const Settings& settings = config_->GetSettings();
    if (!settings.wheelEnabled || delta == 0) {
        return;
    }
    AdjustMasterVolumeByWheel(delta);
}

void App::AdjustMasterVolumeByWheel(int delta) {
    if (delta == 0) {
        return;
    }
    const Settings& settings = config_->GetSettings();
    const int next = wheelStepper_.Apply(model_.masterVolumePercent, delta, settings.wheelStepPercent);
    if (next == model_.masterVolumePercent) {
        return;
    }
    model_.masterVolumePercent = next;
    audio_.SetMasterVolume(VolumePercentToScalar(next));
    if (next > kMinVolumePercent) {
        lastNonZeroMasterPercent_ = next;
    }
    const bool shouldMute = next == kMinVolumePercent;
    if (model_.masterMuted != shouldMute) {
        model_.masterMuted = shouldMute;
        audio_.SetMasterMuted(shouldMute);
    }
    osd_.Show(themeColors_, next, model_.masterMuted, model_.language);
    flyout_.SetMasterVolumeState(next, model_.masterMuted);
    UpdateTrayIcon(false);
    UpdateTrayTooltip();
}

void App::OnSettingChange() {
    systemTheme_ = QuerySystemTheme();
    themeColors_ = MakeThemeColors(config_->GetSettings().theme, systemTheme_);
    flyout_.SetTheme(themeColors_);
    UpdateTrayIcon(true);
    UpdateTrayTooltip();
}

void App::OnAudioChanged() {
    refreshPending_.store(false);
    RefreshAll();
}

// ---- Saving -----------------------------------------------------------------------

void App::MarkDirty() {
    savePending_ = true;
    if (hwnd_ == nullptr) {
        SaveNow();
        return;
    }
    // Coalesce rapid changes such as slider drags into a single write once the input settles.
    SetTimer(hwnd_, kSaveTimerId, kSaveDelayMs, nullptr);
}

void App::SaveNow() {
    if (config_ != nullptr) {
        config_->Save();
    }
    savePending_ = false;
    if (hwnd_ != nullptr) {
        KillTimer(hwnd_, kSaveTimerId);
    }
}

void App::FlushPendingSave() {
    if (savePending_) {
        SaveNow();
    }
}

void App::ApplyRuleMutation(const std::wstring& key, const std::function<void(AppRule&)>& mutate) {
    if (key.empty()) {
        return;
    }
    AppRule rule = config_->FindRule(key).value_or(AppRule{});
    mutate(rule);
    config_->SetRule(key, rule);
    MarkDirty();
}

// ---- IUiHost ----------------------------------------------------------------------

void App::OnMasterVolumeChanged(int percent) {
    const int clamped = ClampVolumePercent(percent);
    model_.masterVolumePercent = clamped;
    audio_.SetMasterVolume(VolumePercentToScalar(clamped));
    if (clamped > kMinVolumePercent) {
        lastNonZeroMasterPercent_ = clamped;
    }
    const bool shouldMute = clamped == kMinVolumePercent;
    if (model_.masterMuted != shouldMute) {
        model_.masterMuted = shouldMute;
        audio_.SetMasterMuted(shouldMute);
    }
    flyout_.SetMasterVolumeState(clamped, model_.masterMuted);
    UpdateTrayIcon(false);
    UpdateTrayTooltip();
}

void App::OnMasterWheel(int wheelDelta) {
    AdjustMasterVolumeByWheel(wheelDelta);
}

void App::OnMasterMuteToggled() {
    if (IsMasterMuted(model_.masterVolumePercent, model_.masterMuted)) {
        if (model_.masterVolumePercent == kMinVolumePercent) {
            const int restored = ClampVolumePercent(std::max(lastNonZeroMasterPercent_, 1));
            model_.masterVolumePercent = restored;
            audio_.SetMasterVolume(VolumePercentToScalar(restored));
        }
        model_.masterMuted = false;
        audio_.SetMasterMuted(false);
    } else {
        model_.masterMuted = true;
        audio_.SetMasterMuted(true);
    }
    UpdatePresentation();
}

void App::OnInputVolumeChanged(int percent) {
    const int clamped = ClampVolumePercent(percent);
    model_.inputVolumePercent = clamped;
    audio_.SetInputVolume(VolumePercentToScalar(clamped));
    if (clamped > kMinVolumePercent) {
        lastNonZeroInputPercent_ = clamped;
    }
    const bool shouldMute = clamped == kMinVolumePercent;
    if (model_.inputMuted != shouldMute) {
        model_.inputMuted = shouldMute;
        audio_.SetInputMuted(shouldMute);
    }
    flyout_.SetInputVolumeState(clamped, model_.inputMuted);
}

void App::OnInputVolumeWheel(int wheelDelta) {
    if (wheelDelta == 0) {
        return;
    }
    const Settings& settings = config_->GetSettings();
    const int next = inputWheelStepper_.Apply(model_.inputVolumePercent, wheelDelta, settings.wheelStepPercent);
    if (next == model_.inputVolumePercent) {
        return;
    }
    model_.inputVolumePercent = next;
    audio_.SetInputVolume(VolumePercentToScalar(next));
    if (next > kMinVolumePercent) {
        lastNonZeroInputPercent_ = next;
    }
    const bool shouldMute = next == kMinVolumePercent;
    if (model_.inputMuted != shouldMute) {
        model_.inputMuted = shouldMute;
        audio_.SetInputMuted(shouldMute);
    }
    osd_.Show(themeColors_, next, model_.inputMuted, model_.language, OsdChannel::Input);
    flyout_.SetInputVolumeState(next, model_.inputMuted);
}

void App::OnInputMuteToggled() {
    if (IsMasterMuted(model_.inputVolumePercent, model_.inputMuted)) {
        if (model_.inputVolumePercent == kMinVolumePercent) {
            const int restored = ClampVolumePercent(std::max(lastNonZeroInputPercent_, 1));
            model_.inputVolumePercent = restored;
            audio_.SetInputVolume(VolumePercentToScalar(restored));
        }
        model_.inputMuted = false;
        audio_.SetInputMuted(false);
    } else {
        model_.inputMuted = true;
        audio_.SetInputMuted(true);
    }
    flyout_.SetInputVolumeState(model_.inputVolumePercent, model_.inputMuted);
}

void App::OnDefaultDeviceSelected(Flow flow, const std::wstring& deviceId) {
    if (!deviceId.empty()) {
        audio_.SetDefaultDevice(flow, deviceId);
    }
    RefreshAll();
}

void App::OnAppVolumeChanged(const std::wstring& key, int percent) {
    if (key.empty()) {
        return;
    }
    const int clamped = ClampVolumePercent(percent);
    const float scalar = VolumePercentToScalar(clamped);
    for (AppRow& row : model_.apps) {
        if (row.key == key) {
            row.volumePercent = clamped;
            break;
        }
    }
    if (const auto it = renderInstancesByKey_.find(key); it != renderInstancesByKey_.end()) {
        for (const std::wstring& instanceId : it->second) {
            audio_.SetSessionVolume(instanceId, scalar);
        }
    }
    ApplyRuleMutation(key, [scalar](AppRule& rule) { rule.volume = scalar; });
}

void App::OnAppVolumeWheel(const std::wstring& key, int wheelDelta) {
    if (key.empty() || wheelDelta == 0) {
        return;
    }
    int current = -1;
    for (const AppRow& row : model_.apps) {
        if (row.key == key) {
            current = row.volumePercent;
            break;
        }
    }
    if (current < 0) {
        return;
    }
    const Settings& settings = config_->GetSettings();
    const int next = appWheelSteppers_[key].Apply(current, wheelDelta, settings.wheelStepPercent);
    if (next == current) {
        return;
    }
    OnAppVolumeChanged(key, next);
    flyout_.SetAppVolumeState(key, next);
}

void App::OnAppMuteToggled(const std::wstring& key) {
    if (key.empty()) {
        return;
    }
    bool newMuted = false;
    bool found = false;
    for (AppRow& row : model_.apps) {
        if (row.key == key) {
            row.muted = !row.muted;
            newMuted = row.muted;
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }
    if (const auto it = renderInstancesByKey_.find(key); it != renderInstancesByKey_.end()) {
        for (const std::wstring& instanceId : it->second) {
            audio_.SetSessionMuted(instanceId, newMuted);
        }
    }
    ApplyRuleMutation(key, [newMuted](AppRule& rule) { rule.muted = newMuted; });
    UpdatePresentation();
}

void App::OnAppRouteSelected(const std::wstring& key, Flow flow, const std::wstring& deviceId) {
    if (key.empty()) {
        return;
    }
    const std::wstring targetId = deviceId;
    ApplyRuleMutation(key, [&](AppRule& rule) {
        if (flow == Flow::Render) {
            rule.outputDeviceId = targetId;
        } else {
            rule.inputDeviceId = targetId;
        }
    });
    if (audio_.IsInitialized()) {
        const std::wstring policy = PackPolicyDeviceId(flow, targetId);
        std::set<uint32_t> pids;
        if (const auto sessionPids = sessionPidsByKey_.find(key); sessionPids != sessionPidsByKey_.end()) {
            pids.insert(sessionPids->second.begin(), sessionPids->second.end());
        }
        // Take a fresh process snapshot so a helper or application that started since the last
        // refresh still receives the route.
        for (const ProcessEntry& entry : SnapshotProcesses()) {
            if (entry.pid != 0 && !entry.exePath.empty() && MakeAppKey(entry.exePath) == key) {
                pids.insert(entry.pid);
            }
        }
        for (const uint32_t pid : pids) {
            if (pid == 0) {
                continue;
            }
            if (audio_.SetPersistedRoute(pid, flow, policy)) {
                appliedRoutes_[key + L"|" + std::to_wstring(pid) + L"|" + std::to_wstring(static_cast<int>(flow))] =
                    policy;
            }
        }
    }
    RefreshAll();
}

void App::OnFlyoutHidden() {
    lastHiddenTick_ = GetTickCount64();
    // The flyout has already released its Direct2D targets and icon cache. Trim the working set
    // once so those freed pages return to the OS now instead of waiting for memory pressure.
    ::SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

// ---- Test channel -----------------------------------------------------------------

std::string App::BuildStateJson() {
    const auto rectJson = [](const RECT& r) {
        return nlohmann::json{{"left", r.left}, {"top", r.top}, {"right", r.right}, {"bottom", r.bottom}};
    };
    const auto text = [](const std::wstring& value) { return WideToUtf8(value); };

    const FlyoutWindow::Snapshot snapshot = flyout_.GetSnapshot();
    nlohmann::json root;
    root["ok"] = true;
    root["flyoutVisible"] = snapshot.visible;
    root["panelResources"] = flyout_.HasDeviceResources();
    root["popupVisible"] = snapshot.popupVisible;
    root["osdVisible"] = osd_.IsVisible();
    root["osdChannel"] = osd_.Channel() == OsdChannel::Input ? "input" : "output";
    root["scrollOffset"] = snapshot.scrollOffset;
    RECT trayRect{};
    const bool hasTrayRect = tray_.GetRect(trayRect);
    root["trayRectValid"] = hasTrayRect;
    root["trayRect"] = hasTrayRect ? rectJson(trayRect) : nlohmann::json(nullptr);

    nlohmann::json model;
    model["language"] = model_.language == ResolvedLanguage::ZhTw ? "zh-TW" : "en";
    model["routingAvailable"] = model_.routingAvailable;
    model["masterVolumePercent"] = model_.masterVolumePercent;
    model["masterMuted"] = model_.masterMuted;
    model["inputVolumePercent"] = model_.inputVolumePercent;
    model["inputMuted"] = model_.inputMuted;
    model["outputDeviceId"] = text(model_.outputDeviceId);
    model["outputDeviceName"] = text(model_.outputDeviceName);
    model["inputDeviceId"] = text(model_.inputDeviceId);
    model["inputDeviceName"] = text(model_.inputDeviceName);
    auto devicesJson = [&text](const std::vector<DeviceItem>& devices) {
        nlohmann::json array = nlohmann::json::array();
        for (const DeviceItem& device : devices) {
            array.push_back({{"id", text(device.id)}, {"name", text(device.name)}, {"isDefault", device.isDefault}});
        }
        return array;
    };
    model["outputDevices"] = devicesJson(model_.outputDevices);
    model["inputDevices"] = devicesJson(model_.inputDevices);
    nlohmann::json apps = nlohmann::json::array();
    for (const AppRow& row : model_.apps) {
        apps.push_back({{"key", text(row.key)},
                        {"exePath", text(row.exePath)},
                        {"displayName", text(row.displayName)},
                        {"volumePercent", row.volumePercent},
                        {"muted", row.muted},
                        {"active", row.active},
                        {"running", row.running},
                        {"pid", row.pid},
                        {"showInput", row.showInput},
                        {"outputDeviceId", text(row.outputDeviceId)},
                        {"outputDeviceName", text(row.outputDeviceName)},
                        {"outputMissing", row.outputMissing},
                        {"inputDeviceId", text(row.inputDeviceId)},
                        {"inputDeviceName", text(row.inputDeviceName)},
                        {"inputMissing", row.inputMissing}});
    }
    model["apps"] = apps;
    root["model"] = model;

    nlohmann::json layout;
    layout["client"] = rectJson(snapshot.client);
    layout["list"] = rectJson(snapshot.list);
    layout["outputSelector"] = rectJson(snapshot.outputSelector);
    layout["masterMute"] = rectJson(snapshot.masterMute);
    layout["masterSliderTrack"] = rectJson(snapshot.masterSliderTrack);
    layout["inputSelector"] = rectJson(snapshot.inputSelector);
    layout["inputMute"] = rectJson(snapshot.inputMute);
    layout["inputSliderTrack"] = rectJson(snapshot.inputSliderTrack);
    nlohmann::json rows = nlohmann::json::array();
    for (const FlyoutWindow::SnapshotRow& row : snapshot.rows) {
        rows.push_back({{"key", text(row.key)},
                        {"sliderTrack", rectJson(row.sliderTrack)},
                        {"mute", rectJson(row.mute)},
                        {"outputChip", rectJson(row.outputChip)},
                        {"inputChip", rectJson(row.inputChip)},
                        {"hasInput", row.hasInput}});
    }
    layout["rows"] = rows;
    nlohmann::json popupItems = nlohmann::json::array();
    for (std::size_t i = 0; i < snapshot.popupItemIds.size() && i < snapshot.popupItemRects.size(); ++i) {
        popupItems.push_back({{"id", text(snapshot.popupItemIds[i])}, {"rect", rectJson(snapshot.popupItemRects[i])}});
    }
    layout["popupItems"] = popupItems;
    root["layout"] = layout;

    const Settings& settings = config_->GetSettings();
    const char* languageName = "system";
    if (settings.language == Language::ZhTw) {
        languageName = "zh-TW";
    } else if (settings.language == Language::En) {
        languageName = "en";
    }
    root["settings"] = {{"language", languageName},
                        {"wheelEnabled", settings.wheelEnabled},
                        {"wheelStepPercent", settings.wheelStepPercent},
                        {"theme", static_cast<int>(settings.theme)},
                        {"autoStart", IsAutoStartEnabled()}};
    return root.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// ---- Window procedure -------------------------------------------------------------

LRESULT CALLBACK App::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    App* self = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<App*>(create->lpCreateParams);
        self->hwnd_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self == nullptr) {
        return DefWindowProcW(window, message, wParam, lParam);
    }
    return self->HandleMessage(message, wParam, lParam);
}

LRESULT App::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMessage_ != 0 && message == taskbarCreatedMessage_) {
        tray_.Remove();
        const std::wstring tooltip = FormatMasterVolumeTooltip(
            model_.masterVolumePercent, IsMasterMuted(model_.masterVolumePercent, model_.masterMuted), model_.language);
        tray_.Add(hwnd_, messages::kTray, kTrayGuid, trayIcon_, tooltip);
        lastTrayTooltip_ = tooltip;
        KillTimer(hwnd_, kTooltipTimerId);
        return 0;
    }
    switch (message) {
        case messages::kTray: {
            const UINT event = TrayNotificationEvent(wParam, lParam);
            // Version 4 notifications also forward raw mouse messages such as WM_LBUTTONDOWN and
            // WM_LBUTTONUP; only the high-level events must trigger actions, otherwise a single
            // click would toggle the flyout twice.
            if (event == WM_CONTEXTMENU) {
                ShowContextMenu();
            } else if (event == NIN_SELECT || event == NIN_KEYSELECT) {
                ToggleFlyout();
            }
            return 0;
        }
        case messages::kAudioChanged:
            OnAudioChanged();
            return 0;
        case messages::kWheel:
            OnWheel(static_cast<short>(LOWORD(wParam)));
            return 0;
        case messages::kShowPanel:
            ShowFlyout();
            return 0;
        case messages::kTestState: {
            auto* output = reinterpret_cast<std::string*>(lParam);
            if (output != nullptr) {
                *output = BuildStateJson();
            }
            return 1;
        }
        case messages::kTestQuit:
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            return 1;
        case messages::kTestShow:
            ShowFlyout();
            return 1;
        case messages::kTestHide:
            flyout_.Hide(true);
            return 1;
        case WM_SETTINGCHANGE:
            OnSettingChange();
            return 0;
        case WM_TIMER:
            if (wParam == kSaveTimerId) {
                SaveNow();
                return 0;
            }
            if (wParam == kTooltipTimerId) {
                KillTimer(hwnd_, kTooltipTimerId);
                ApplyTrayTooltip();
                return 0;
            }
            break;
        case WM_ENDSESSION:
            if (wParam != 0) {
                FlushPendingSave();
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd_);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace volroute
