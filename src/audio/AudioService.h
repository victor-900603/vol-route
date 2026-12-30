#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/AudioFlow.h"

namespace volroute {

struct AudioDevice {
    std::wstring id;    // Core Audio endpoint id (IMMDevice::GetId)
    std::wstring name;  // Friendly name for display
};

struct AudioSession {
    std::wstring instanceId;
    std::wstring endpointId;  // Endpoint that currently hosts the session
    uint32_t pid = 0;
    Flow flow = Flow::Render;
    bool active = false;
    double volume = 1.0;
    bool muted = false;
};

// Thin wrapper around Core Audio plus the undocumented routing interfaces.
// All methods must be called from the thread that created the service (MTA).
// Change callbacks are raised from arbitrary COM threads and must only signal the UI.
class AudioService {
public:
    AudioService();
    ~AudioService();

    AudioService(const AudioService&) = delete;
    AudioService& operator=(const AudioService&) = delete;

    bool Initialize();
    void Shutdown();
    bool IsInitialized() const;

    void SetChangeCallback(std::function<void()> callback);

    std::vector<AudioDevice> GetDevices(Flow flow) const;
    std::wstring GetDefaultDeviceId(Flow flow) const;
    bool SetDefaultDevice(Flow flow, const std::wstring& deviceId);

    bool GetMasterVolume(double& volume, bool& muted) const;
    bool SetMasterVolume(double volume);
    bool SetMasterMuted(bool muted);

    // Volume and mute of the default capture endpoint (the microphone level).
    bool GetInputVolume(double& volume, bool& muted) const;
    bool SetInputVolume(double volume);
    bool SetInputMuted(bool muted);

    // Enumerates sessions on every active endpoint of the flow. The returned instance
    // ids can be passed to SetSessionVolume / SetSessionMuted until the next call.
    std::vector<AudioSession> GetSessions(Flow flow) const;
    bool SetSessionVolume(const std::wstring& instanceId, double volume);
    bool SetSessionMuted(const std::wstring& instanceId, bool muted);

    bool RoutingAvailable() const;
    // Policy identifiers use the packed form (see DeviceIdCodec). An empty identifier
    // returned with true means the process follows the system default.
    bool GetPersistedRoute(uint32_t pid, Flow flow, std::wstring& policyDeviceId) const;
    bool SetPersistedRoute(uint32_t pid, Flow flow, const std::wstring& policyDeviceId);

    // Registers session creation notifications on active endpoints that are not yet tracked.
    void RefreshEndpointRegistrations();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}  // namespace volroute
