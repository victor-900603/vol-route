#pragma once

#include <windows.h>
#include <inspectable.h>
#include <mmdeviceapi.h>
#include <objbase.h>
#include <winstring.h>

namespace volroute {

// CLSID of the undocumented policy configuration object (Windows 7+).
inline constexpr GUID kClsidPolicyConfig = {
    0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};

// Windows.Media.Internal.AudioPolicyConfig activation factory. The class is activated
// through RoGetActivationFactory; the interface carries 19 reserved methods between
// IInspectable and the three routing methods used here.
MIDL_INTERFACE("ab3d4648-e242-459f-b02f-541c70306324")
IAudioPolicyConfigFactory : public IInspectable {
public:
    virtual HRESULT STDMETHODCALLTYPE Reserved06() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved07() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved08() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved09() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved10() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved11() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved12() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved13() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved14() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved15() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved16() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved17() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved18() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved19() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved20() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved21() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved22() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved23() = 0;
    virtual HRESULT STDMETHODCALLTYPE Reserved24() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPersistedDefaultAudioEndpoint(
        UINT processId, int flow, int role, HSTRING deviceId) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPersistedDefaultAudioEndpoint(
        UINT processId, int flow, int role, HSTRING* deviceId) = 0;
    virtual HRESULT STDMETHODCALLTYPE ClearAllPersistedApplicationDefaultEndpoints() = 0;
};

// Undocumented policy configuration interface used to switch the system default endpoint.
// SetDefaultEndpoint occupies vtable slot 13 (after the ten methods declared before it).
MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8")
IPolicyConfig : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR deviceId, void** format) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR deviceId, int defaultFormat, void** format) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR deviceId) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR deviceId, void* endpointFormat, void* mixFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(
        PCWSTR deviceId, int defaultPeriod, void* defaultPeriodMs, void* minimumPeriodMs) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR deviceId, void* periodMs) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR deviceId, void* mode) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR deviceId, void* mode) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(
        PCWSTR deviceId, const PROPERTYKEY& key, PROPVARIANT* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(
        PCWSTR deviceId, const PROPERTYKEY& key, PROPVARIANT* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR deviceId, ERole role) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR deviceId, int visible) = 0;
};

}  // namespace volroute
