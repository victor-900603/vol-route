#include "audio/AudioService.h"

#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <propkeydef.h>
#include <propvarutil.h>
#include <wrl/client.h>

#include <objbase.h>

#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include <set>
#include <utility>

#include "audio/RawAudioInterfaces.h"
#include "core/AudioEventContext.h"
#include "core/DeviceIdCodec.h"

namespace volroute {

namespace {

using Microsoft::WRL::ComPtr;

using RoGetActivationFactoryFn = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
using WindowsCreateStringFn = HRESULT(WINAPI*)(const wchar_t*, UINT32, HSTRING*);
using WindowsDeleteStringFn = HRESULT(WINAPI*)(HSTRING);
using WindowsGetStringRawBufferFn = PCWSTR(WINAPI*)(HSTRING, UINT32*);

constexpr PROPERTYKEY kPkeyDeviceFriendlyName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

constexpr wchar_t kPolicyConfigClassName[] = L"Windows.Media.Internal.AudioPolicyConfig";

// Role values accepted by the persisted-endpoint API. A route is written for the console
// and multimedia roles and read back through the combined multimedia value.
constexpr int kRoleConsole = 0;
constexpr int kRoleMultimedia = 1;

EDataFlow ToDataFlow(Flow flow) {
    return static_cast<EDataFlow>(static_cast<int>(flow));
}

double ClampUnit(double value) {
    if (!(value > 0.0)) {
        return 0.0;
    }
    return value > 1.0 ? 1.0 : value;
}

std::wstring ReadDeviceId(IMMDevice* device) {
    std::wstring result;
    LPWSTR raw = nullptr;
    if (device != nullptr && SUCCEEDED(device->GetId(&raw)) && raw != nullptr) {
        result = raw;
        CoTaskMemFree(raw);
    }
    return result;
}

std::wstring ReadDeviceName(IMMDevice* device, const std::wstring& fallback) {
    if (device == nullptr) {
        return fallback;
    }
    ComPtr<IPropertyStore> store;
    if (FAILED(device->OpenPropertyStore(STGM_READ, store.GetAddressOf())) || !store) {
        return fallback;
    }
    PROPVARIANT value;
    PropVariantInit(&value);
    std::wstring name;
    if (SUCCEEDED(store->GetValue(kPkeyDeviceFriendlyName, &value)) && value.vt == VT_LPWSTR &&
        value.pwszVal != nullptr && value.pwszVal[0] != L'\0') {
        name = value.pwszVal;
    }
    PropVariantClear(&value);
    return name.empty() ? fallback : name;
}

}  // namespace

struct AudioService::Impl final : public IMMNotificationClient,
                                   public IAudioSessionNotification,
                                   public IAudioEndpointVolumeCallback,
                                   public IAudioSessionEvents {
    LONG m_refs = 1;
    bool m_initialized = false;
    // Unique per service instance; passed to every setter so its own notifications can be
    // ignored and only external changes trigger a full refresh.
    GUID m_eventContext{};
    bool m_hasEventContext = false;

    ComPtr<IMMDeviceEnumerator> m_enumerator;
    ComPtr<IAudioPolicyConfigFactory> m_policyFactory;
    ComPtr<IPolicyConfig> m_policyConfig;

    HMODULE m_combase = nullptr;
    RoGetActivationFactoryFn m_roGetActivationFactory = nullptr;
    WindowsCreateStringFn m_windowsCreateString = nullptr;
    WindowsDeleteStringFn m_windowsDeleteString = nullptr;
    WindowsGetStringRawBufferFn m_windowsGetStringRawBuffer = nullptr;

    struct EndpointState {
        ComPtr<IAudioEndpointVolume> volume;
        std::wstring deviceId;
        bool notifyRegistered = false;
    };
    // Indexed by Flow (Render = master output, Capture = default microphone).
    mutable std::array<EndpointState, 2> m_endpoints;
    mutable std::array<std::map<std::wstring, ComPtr<ISimpleAudioVolume>>, 2> m_sessionVolumes;

    std::set<std::wstring> m_registeredEndpoints;
    std::vector<ComPtr<IAudioSessionManager2>> m_registeredManagers;
    std::array<std::map<std::wstring, ComPtr<IAudioSessionControl>>, 2> m_sessionControls;

    std::mutex m_callbackMutex;
    std::function<void()> m_changeCallback;

    // IUnknown (shared by all notification interfaces).
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (object == nullptr) {
            return E_POINTER;
        }
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *object = static_cast<IMMNotificationClient*>(this);
        } else if (riid == __uuidof(IAudioSessionNotification)) {
            *object = static_cast<IAudioSessionNotification*>(this);
        } else if (riid == __uuidof(IAudioEndpointVolumeCallback)) {
            *object = static_cast<IAudioEndpointVolumeCallback*>(this);
        } else if (riid == __uuidof(IAudioSessionEvents)) {
            *object = static_cast<IAudioSessionEvents*>(this);
        } else {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_refs));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        // The instance is owned by AudioService through a unique_ptr and is only destroyed
        // after every notification registration has been removed in Shutdown().
        const LONG remaining = InterlockedDecrement(&m_refs);
        return remaining > 0 ? static_cast<ULONG>(remaining) : 0;
    }

    // IMMNotificationClient.
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(PCWSTR, DWORD) override {
        NotifyChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(PCWSTR) override {
        NotifyChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(PCWSTR) override {
        NotifyChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, PCWSTR) override {
        NotifyChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(PCWSTR, const PROPERTYKEY) override {
        NotifyChange();
        return S_OK;
    }

    // IAudioSessionNotification.
    HRESULT STDMETHODCALLTYPE OnSessionCreated(IAudioSessionControl*) override {
        NotifyChange();
        return S_OK;
    }

    // IAudioEndpointVolumeCallback: master volume or mute changed outside VolRoute.
    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) override {
        if (data != nullptr && m_hasEventContext &&
            IsOwnAudioEventContext(&data->guidEventContext, m_eventContext)) {
            return S_OK;
        }
        NotifyChange();
        return S_OK;
    }

    // IAudioSessionEvents: per-session volume, mute or state changed outside VolRoute.
    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float, BOOL, LPCGUID eventContext) override {
        if (m_hasEventContext && IsOwnAudioEventContext(eventContext, m_eventContext)) {
            return S_OK;
        }
        NotifyChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float*, DWORD, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState) override {
        NotifyChange();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override {
        NotifyChange();
        return S_OK;
    }

    void NotifyChange() {
        std::function<void()> callback;
        {
            std::lock_guard<std::mutex> lock(m_callbackMutex);
            callback = m_changeCallback;
        }
        if (callback) {
            callback();
        }
    }

    void SetChangeCallback(std::function<void()> callback) {
        std::lock_guard<std::mutex> lock(m_callbackMutex);
        m_changeCallback = std::move(callback);
    }

    LPCGUID EventContext() const { return m_hasEventContext ? &m_eventContext : nullptr; }

    bool Initialize() {
        if (m_initialized) {
            return true;
        }
        m_hasEventContext = SUCCEEDED(CoCreateGuid(&m_eventContext));
        const HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                            __uuidof(IMMDeviceEnumerator),
                                            reinterpret_cast<void**>(m_enumerator.GetAddressOf()));
        if (FAILED(hr) || !m_enumerator) {
            return false;
        }
        m_enumerator->RegisterEndpointNotificationCallback(this);

        m_combase = GetModuleHandleW(L"combase.dll");
        if (m_combase != nullptr) {
            m_roGetActivationFactory = reinterpret_cast<RoGetActivationFactoryFn>(
                reinterpret_cast<void*>(GetProcAddress(m_combase, "RoGetActivationFactory")));
            m_windowsCreateString = reinterpret_cast<WindowsCreateStringFn>(
                reinterpret_cast<void*>(GetProcAddress(m_combase, "WindowsCreateString")));
            m_windowsDeleteString = reinterpret_cast<WindowsDeleteStringFn>(
                reinterpret_cast<void*>(GetProcAddress(m_combase, "WindowsDeleteString")));
            m_windowsGetStringRawBuffer = reinterpret_cast<WindowsGetStringRawBufferFn>(
                reinterpret_cast<void*>(GetProcAddress(m_combase, "WindowsGetStringRawBuffer")));
        }
        CreatePolicyFactory();

        m_policyConfig.Reset();
        CoCreateInstance(kClsidPolicyConfig, nullptr, CLSCTX_ALL, __uuidof(IPolicyConfig),
                         reinterpret_cast<void**>(m_policyConfig.GetAddressOf()));

        m_initialized = true;
        RefreshEndpointRegistrations();
        return true;
    }

    void CreatePolicyFactory() {
        m_policyFactory.Reset();
        if (m_combase == nullptr || m_roGetActivationFactory == nullptr || m_windowsCreateString == nullptr ||
            m_windowsDeleteString == nullptr) {
            return;
        }
        constexpr std::wstring_view className = kPolicyConfigClassName;
        HSTRING classId = nullptr;
        if (FAILED(m_windowsCreateString(className.data(), static_cast<UINT32>(className.size()), &classId)) ||
            classId == nullptr) {
            return;
        }
        ComPtr<IAudioPolicyConfigFactory> factory;
        const HRESULT hr = m_roGetActivationFactory(classId, __uuidof(IAudioPolicyConfigFactory),
                                                    reinterpret_cast<void**>(factory.GetAddressOf()));
        m_windowsDeleteString(classId);
        if (SUCCEEDED(hr) && factory) {
            m_policyFactory = factory;
        }
    }

    void Shutdown() {
        if (!m_initialized) {
            return;
        }
        m_initialized = false;
        if (m_enumerator) {
            m_enumerator->UnregisterEndpointNotificationCallback(this);
        }
        for (auto& manager : m_registeredManagers) {
            if (manager) {
                manager->UnregisterSessionNotification(this);
            }
        }
        m_registeredManagers.clear();
        m_registeredEndpoints.clear();
        for (auto& controls : m_sessionControls) {
            for (auto& [instanceId, control] : controls) {
                if (control) {
                    control->UnregisterAudioSessionNotification(this);
                }
            }
            controls.clear();
        }
        for (auto& volumes : m_sessionVolumes) {
            volumes.clear();
        }
        ReleaseEndpointVolume(Flow::Render);
        ReleaseEndpointVolume(Flow::Capture);
        m_policyFactory.Reset();
        m_policyConfig.Reset();
        m_enumerator.Reset();
    }

    std::vector<AudioDevice> GetDevices(Flow flow) const {
        std::vector<AudioDevice> devices;
        if (!m_enumerator) {
            return devices;
        }
        ComPtr<IMMDeviceCollection> collection;
        if (FAILED(m_enumerator->EnumAudioEndpoints(ToDataFlow(flow), DEVICE_STATE_ACTIVE,
                                                    collection.GetAddressOf())) ||
            !collection) {
            return devices;
        }
        UINT count = 0;
        collection->GetCount(&count);
        devices.reserve(count);
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(i, device.GetAddressOf())) || !device) {
                continue;
            }
            AudioDevice item;
            item.id = ReadDeviceId(device.Get());
            if (item.id.empty()) {
                continue;
            }
            item.name = ReadDeviceName(device.Get(), item.id);
            devices.push_back(std::move(item));
        }
        return devices;
    }

    std::wstring GetDefaultDeviceId(Flow flow) const {
        if (!m_enumerator) {
            return {};
        }
        ComPtr<IMMDevice> device;
        if (FAILED(m_enumerator->GetDefaultAudioEndpoint(ToDataFlow(flow), eConsole, device.GetAddressOf())) ||
            !device) {
            return {};
        }
        return ReadDeviceId(device.Get());
    }

    bool SetDefaultDevice(const std::wstring& deviceId) {
        if (!m_policyConfig || deviceId.empty()) {
            return false;
        }
        HRESULT consoleResult = E_FAIL;
        for (const ERole role : {eConsole, eMultimedia, eCommunications}) {
            const HRESULT hr = m_policyConfig->SetDefaultEndpoint(deviceId.c_str(), role);
            if (role == eConsole) {
                consoleResult = hr;
            }
        }
        return SUCCEEDED(consoleResult);
    }

    bool EnsureEndpointVolume(Flow flow) {
        EndpointState& state = m_endpoints[static_cast<std::size_t>(flow)];
        if (!m_enumerator) {
            return false;
        }
        ComPtr<IMMDevice> device;
        if (FAILED(m_enumerator->GetDefaultAudioEndpoint(ToDataFlow(flow), eConsole, device.GetAddressOf())) ||
            !device) {
            ReleaseEndpointVolume(flow);
            return false;
        }
        const std::wstring id = ReadDeviceId(device.Get());
        if (state.volume && id == state.deviceId) {
            return true;
        }
        ReleaseEndpointVolume(flow);
        state.deviceId = id;
        ComPtr<IAudioEndpointVolume> volume;
        if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(volume.GetAddressOf()))) ||
            !volume) {
            return false;
        }
        state.volume.Attach(volume.Detach());
        state.notifyRegistered = SUCCEEDED(state.volume->RegisterControlChangeNotify(this));
        return state.volume != nullptr;
    }

    void ReleaseEndpointVolume(Flow flow) {
        EndpointState& state = m_endpoints[static_cast<std::size_t>(flow)];
        if (state.volume && state.notifyRegistered) {
            state.volume->UnregisterControlChangeNotify(this);
        }
        state.notifyRegistered = false;
        state.volume.Reset();
        state.deviceId.clear();
    }

    bool GetEndpointVolume(Flow flow, double& volume, bool& muted) {
        if (!EnsureEndpointVolume(flow)) {
            return false;
        }
        IAudioEndpointVolume* endpoint = m_endpoints[static_cast<std::size_t>(flow)].volume.Get();
        float level = 0.0f;
        BOOL mute = FALSE;
        if (FAILED(endpoint->GetMasterVolumeLevelScalar(&level))) {
            return false;
        }
        if (FAILED(endpoint->GetMute(&mute))) {
            return false;
        }
        volume = ClampUnit(static_cast<double>(level));
        muted = mute != FALSE;
        return true;
    }

    bool SetEndpointVolume(Flow flow, double volume) {
        if (!EnsureEndpointVolume(flow)) {
            return false;
        }
        return SUCCEEDED(m_endpoints[static_cast<std::size_t>(flow)].volume->SetMasterVolumeLevelScalar(
            static_cast<float>(ClampUnit(volume)), EventContext()));
    }

    bool SetEndpointMuted(Flow flow, bool muted) {
        if (!EnsureEndpointVolume(flow)) {
            return false;
        }
        return SUCCEEDED(m_endpoints[static_cast<std::size_t>(flow)].volume->SetMute(muted ? TRUE : FALSE,
                                                                                      EventContext()));
    }

    bool GetMasterVolume(double& volume, bool& muted) {
        return GetEndpointVolume(Flow::Render, volume, muted);
    }

    bool SetMasterVolume(double volume) {
        return SetEndpointVolume(Flow::Render, volume);
    }

    bool SetMasterMuted(bool muted) {
        return SetEndpointMuted(Flow::Render, muted);
    }

    bool GetInputVolume(double& volume, bool& muted) {
        return GetEndpointVolume(Flow::Capture, volume, muted);
    }

    bool SetInputVolume(double volume) {
        return SetEndpointVolume(Flow::Capture, volume);
    }

    bool SetInputMuted(bool muted) {
        return SetEndpointMuted(Flow::Capture, muted);
    }

    std::vector<AudioSession> GetSessions(Flow flow) {
        std::vector<AudioSession> sessions;
        std::map<std::wstring, ComPtr<ISimpleAudioVolume>> volumes;
        std::map<std::wstring, ComPtr<IAudioSessionControl>> controls;
        if (!m_enumerator) {
            return sessions;
        }
        ComPtr<IMMDeviceCollection> collection;
        if (FAILED(m_enumerator->EnumAudioEndpoints(ToDataFlow(flow), DEVICE_STATE_ACTIVE,
                                                    collection.GetAddressOf())) ||
            !collection) {
            ReleaseSessionControls();
            return sessions;
        }
        UINT deviceCount = 0;
        collection->GetCount(&deviceCount);
        std::set<std::wstring> seen;
        for (UINT d = 0; d < deviceCount; ++d) {
            ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(d, device.GetAddressOf())) || !device) {
                continue;
            }
            const std::wstring endpointId = ReadDeviceId(device.Get());
            ComPtr<IAudioSessionManager2> manager;
            if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                        reinterpret_cast<void**>(manager.GetAddressOf()))) ||
                !manager) {
                continue;
            }
            ComPtr<IAudioSessionEnumerator> enumerator;
            if (FAILED(manager->GetSessionEnumerator(enumerator.GetAddressOf())) || !enumerator) {
                continue;
            }
            int count = 0;
            if (FAILED(enumerator->GetCount(&count))) {
                continue;
            }
            for (int i = 0; i < count; ++i) {
                ComPtr<IAudioSessionControl> control;
                if (FAILED(enumerator->GetSession(i, control.GetAddressOf())) || !control) {
                    continue;
                }
                ComPtr<IAudioSessionControl2> control2;
                if (FAILED(control.As(&control2)) || !control2) {
                    continue;
                }
                if (control2->IsSystemSoundsSession() == S_OK) {
                    continue;
                }
                DWORD pid = 0;
                if (FAILED(control2->GetProcessId(&pid)) || pid == 0) {
                    continue;
                }
                LPWSTR rawInstance = nullptr;
                if (FAILED(control2->GetSessionInstanceIdentifier(&rawInstance)) || rawInstance == nullptr) {
                    continue;
                }
                std::wstring instanceId(rawInstance);
                CoTaskMemFree(rawInstance);
                if (instanceId.empty() || !seen.insert(instanceId).second) {
                    continue;
                }
                AudioSessionState state = AudioSessionStateInactive;
                control->GetState(&state);

                float level = 1.0f;
                BOOL mute = FALSE;
                ComPtr<ISimpleAudioVolume> volume;
                if (SUCCEEDED(control.As(&volume)) && volume) {
                    volume->GetMasterVolume(&level);
                    volume->GetMute(&mute);
                    volumes[instanceId] = volume;
                }

                AudioSession session;
                session.instanceId = std::move(instanceId);
                controls[session.instanceId] = control;
                session.endpointId = endpointId;
                session.pid = static_cast<uint32_t>(pid);
                session.flow = flow;
                session.active = state == AudioSessionStateActive;
                session.volume = ClampUnit(static_cast<double>(level));
                session.muted = mute != FALSE;
                sessions.push_back(std::move(session));
            }
        }

        // Watch volume and mute changes made through Windows' own mixer. Render and capture
        // sessions keep separate caches and event registrations so one flow never drops the other.
        const int flowIndex = static_cast<int>(flow);
        auto& flowControls = m_sessionControls[flowIndex];
        for (auto& [instanceId, control] : controls) {
            if (!flowControls.contains(instanceId) && control &&
                SUCCEEDED(control->RegisterAudioSessionNotification(this))) {
                flowControls[instanceId] = control;
            }
        }
        for (auto it = flowControls.begin(); it != flowControls.end();) {
            if (!controls.contains(it->first)) {
                if (it->second) {
                    it->second->UnregisterAudioSessionNotification(this);
                }
                it = flowControls.erase(it);
            } else {
                ++it;
            }
        }
        m_sessionVolumes[flowIndex] = std::move(volumes);
        return sessions;
    }

    void ReleaseSessionControls() {
        for (auto& flowControls : m_sessionControls) {
            for (auto& [instanceId, control] : flowControls) {
                if (control) {
                    control->UnregisterAudioSessionNotification(this);
                }
            }
            flowControls.clear();
        }
        for (auto& volumes : m_sessionVolumes) {
            volumes.clear();
        }
    }

    ISimpleAudioVolume* FindSessionVolume(const std::wstring& instanceId) const {
        for (const auto& volumes : m_sessionVolumes) {
            const auto it = volumes.find(instanceId);
            if (it != volumes.end() && it->second) {
                return it->second.Get();
            }
        }
        return nullptr;
    }

    bool SetSessionVolume(const std::wstring& instanceId, double volume) {
        ISimpleAudioVolume* sessionVolume = FindSessionVolume(instanceId);
        if (sessionVolume == nullptr) {
            return false;
        }
        return SUCCEEDED(sessionVolume->SetMasterVolume(static_cast<float>(ClampUnit(volume)), EventContext()));
    }

    bool SetSessionMuted(const std::wstring& instanceId, bool muted) {
        ISimpleAudioVolume* sessionVolume = FindSessionVolume(instanceId);
        if (sessionVolume == nullptr) {
            return false;
        }
        return SUCCEEDED(sessionVolume->SetMute(muted ? TRUE : FALSE, EventContext()));
    }

    bool RoutingAvailable() const {
        return m_policyFactory != nullptr;
    }

    bool GetPersistedRoute(uint32_t pid, Flow flow, std::wstring& policyDeviceId) const {
        policyDeviceId.clear();
        if (!m_policyFactory || m_windowsDeleteString == nullptr || m_windowsGetStringRawBuffer == nullptr) {
            return false;
        }
        HSTRING value = nullptr;
        const HRESULT hr = m_policyFactory->GetPersistedDefaultAudioEndpoint(
            pid, static_cast<int>(flow), kRoleMultimedia, &value);
        if (FAILED(hr)) {
            return false;
        }
        if (value != nullptr) {
            UINT32 length = 0;
            const PCWSTR raw = m_windowsGetStringRawBuffer(value, &length);
            if (raw != nullptr && length > 0) {
                policyDeviceId.assign(raw, length);
            }
            m_windowsDeleteString(value);
        }
        return true;
    }

    bool SetPersistedRoute(uint32_t pid, Flow flow, const std::wstring& policyDeviceId) {
        if (!m_policyFactory) {
            return false;
        }
        HSTRING value = nullptr;
        if (!policyDeviceId.empty()) {
            if (m_windowsCreateString == nullptr || m_windowsDeleteString == nullptr) {
                return false;
            }
            const HRESULT createResult = m_windowsCreateString(
                policyDeviceId.c_str(), static_cast<UINT32>(policyDeviceId.size()), &value);
            if (FAILED(createResult) || value == nullptr) {
                return false;
            }
        }
        const HRESULT consoleResult = m_policyFactory->SetPersistedDefaultAudioEndpoint(
            pid, static_cast<int>(flow), kRoleConsole, value);
        const HRESULT multimediaResult = m_policyFactory->SetPersistedDefaultAudioEndpoint(
            pid, static_cast<int>(flow), kRoleMultimedia, value);
        if (value != nullptr) {
            m_windowsDeleteString(value);
        }
        return SUCCEEDED(consoleResult) || SUCCEEDED(multimediaResult);
    }

    void RefreshEndpointRegistrations() {
        if (!m_enumerator) {
            return;
        }
        for (const Flow flow : {Flow::Render, Flow::Capture}) {
            ComPtr<IMMDeviceCollection> collection;
            if (FAILED(m_enumerator->EnumAudioEndpoints(ToDataFlow(flow), DEVICE_STATE_ACTIVE,
                                                        collection.GetAddressOf())) ||
                !collection) {
                continue;
            }
            UINT count = 0;
            collection->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                ComPtr<IMMDevice> device;
                if (FAILED(collection->Item(i, device.GetAddressOf())) || !device) {
                    continue;
                }
                const std::wstring key =
                    (flow == Flow::Render ? L"render:" : L"capture:") + ReadDeviceId(device.Get());
                if (m_registeredEndpoints.contains(key)) {
                    continue;
                }
                ComPtr<IAudioSessionManager2> manager;
                if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                            reinterpret_cast<void**>(manager.GetAddressOf()))) ||
                    !manager) {
                    continue;
                }
                if (SUCCEEDED(manager->RegisterSessionNotification(this))) {
                    // Windows discards new-session notifications for a manager until its session
                    // enumerator has been queried at least once.
                    ComPtr<IAudioSessionEnumerator> sessionEnumerator;
                    int initialCount = 0;
                    if (SUCCEEDED(manager->GetSessionEnumerator(sessionEnumerator.GetAddressOf())) && sessionEnumerator) {
                        sessionEnumerator->GetCount(&initialCount);
                    }
                    m_registeredEndpoints.insert(key);
                    m_registeredManagers.push_back(manager);
                }
            }
        }
    }
};

AudioService::AudioService() : m_impl(std::make_unique<Impl>()) {}

AudioService::~AudioService() {
    if (m_impl) {
        m_impl->Shutdown();
    }
}

bool AudioService::Initialize() {
    return m_impl->Initialize();
}

void AudioService::Shutdown() {
    m_impl->Shutdown();
}

bool AudioService::IsInitialized() const {
    return m_impl->m_initialized;
}

void AudioService::SetChangeCallback(std::function<void()> callback) {
    m_impl->SetChangeCallback(std::move(callback));
}

std::vector<AudioDevice> AudioService::GetDevices(Flow flow) const {
    return m_impl->GetDevices(flow);
}

std::wstring AudioService::GetDefaultDeviceId(Flow flow) const {
    return m_impl->GetDefaultDeviceId(flow);
}

bool AudioService::SetDefaultDevice(Flow flow, const std::wstring& deviceId) {
    (void)flow;  // The policy endpoint is the same for every flow; roles cover all uses.
    return m_impl->SetDefaultDevice(deviceId);
}

bool AudioService::GetMasterVolume(double& volume, bool& muted) const {
    return m_impl->GetMasterVolume(volume, muted);
}

bool AudioService::SetMasterVolume(double volume) {
    return m_impl->SetMasterVolume(volume);
}

bool AudioService::SetMasterMuted(bool muted) {
    return m_impl->SetMasterMuted(muted);
}

bool AudioService::GetInputVolume(double& volume, bool& muted) const {
    return m_impl->GetInputVolume(volume, muted);
}

bool AudioService::SetInputVolume(double volume) {
    return m_impl->SetInputVolume(volume);
}

bool AudioService::SetInputMuted(bool muted) {
    return m_impl->SetInputMuted(muted);
}

std::vector<AudioSession> AudioService::GetSessions(Flow flow) const {
    return m_impl->GetSessions(flow);
}

bool AudioService::SetSessionVolume(const std::wstring& instanceId, double volume) {
    return m_impl->SetSessionVolume(instanceId, volume);
}

bool AudioService::SetSessionMuted(const std::wstring& instanceId, bool muted) {
    return m_impl->SetSessionMuted(instanceId, muted);
}

bool AudioService::RoutingAvailable() const {
    return m_impl->RoutingAvailable();
}

bool AudioService::GetPersistedRoute(uint32_t pid, Flow flow, std::wstring& policyDeviceId) const {
    return m_impl->GetPersistedRoute(pid, flow, policyDeviceId);
}

bool AudioService::SetPersistedRoute(uint32_t pid, Flow flow, const std::wstring& policyDeviceId) {
    return m_impl->SetPersistedRoute(pid, flow, policyDeviceId);
}

void AudioService::RefreshEndpointRegistrations() {
    m_impl->RefreshEndpointRegistrations();
}

}  // namespace volroute
