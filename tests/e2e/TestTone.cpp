// Audio helper for the end-to-end tests. Modes:
//   play                     plays a quiet 440 Hz tone so the process owns an active render session
//   play-gated <gateFile>    writes <gateFile>.ready, waits for <gateFile> to appear, then plays
//   idle                     stays alive without touching any audio device
//   capture                  opens the default capture device so the process owns a capture session
//   print-default render     prints the persisted default render endpoint of this process (policy form)
//   print-default capture    prints the persisted default capture endpoint of this process (policy form)
// The tool is intentionally independent of VolRoute's audio layer so routing results can be
// verified from the Windows API side.

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdio>
#include <string>

#include "audio/RawAudioInterfaces.h"

using Microsoft::WRL::ComPtr;

namespace {

template <typename T>
void** OutPtr(ComPtr<T>& pointer) {
    return reinterpret_cast<void**>(pointer.GetAddressOf());
}

using RoGetActivationFactoryFn = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
using WindowsCreateStringFn = HRESULT(WINAPI*)(const wchar_t*, UINT32, HSTRING*);
using WindowsDeleteStringFn = HRESULT(WINAPI*)(HSTRING);
using WindowsGetStringRawBufferFn = PCWSTR(WINAPI*)(HSTRING, UINT32*);

std::string ToUtf8(const std::wstring& text) {
    if (text.empty()) {
        return std::string();
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0,
                                           nullptr, nullptr);
    if (length <= 0) {
        return std::string();
    }
    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr,
                        nullptr);
    return result;
}

int PrintDefault(bool capture) {
    HMODULE combase = GetModuleHandleW(L"combase.dll");
    if (combase == nullptr) {
        std::printf("\n");
        return 1;
    }
    auto roGetActivationFactory =
        reinterpret_cast<RoGetActivationFactoryFn>(reinterpret_cast<void*>(GetProcAddress(combase, "RoGetActivationFactory")));
    auto windowsCreateString =
        reinterpret_cast<WindowsCreateStringFn>(reinterpret_cast<void*>(GetProcAddress(combase, "WindowsCreateString")));
    auto windowsDeleteString =
        reinterpret_cast<WindowsDeleteStringFn>(reinterpret_cast<void*>(GetProcAddress(combase, "WindowsDeleteString")));
    auto windowsGetStringRawBuffer = reinterpret_cast<WindowsGetStringRawBufferFn>(
        reinterpret_cast<void*>(GetProcAddress(combase, "WindowsGetStringRawBuffer")));
    if (roGetActivationFactory == nullptr || windowsCreateString == nullptr || windowsDeleteString == nullptr ||
        windowsGetStringRawBuffer == nullptr) {
        std::printf("\n");
        return 1;
    }
    const wchar_t* className = L"Windows.Media.Internal.AudioPolicyConfig";
    HSTRING classId = nullptr;
    if (FAILED(windowsCreateString(className, static_cast<UINT32>(wcslen(className)), &classId))) {
        std::printf("\n");
        return 1;
    }
    volroute::IAudioPolicyConfigFactory* factory = nullptr;
    const HRESULT factoryResult =
        roGetActivationFactory(classId, __uuidof(volroute::IAudioPolicyConfigFactory), reinterpret_cast<void**>(&factory));
    windowsDeleteString(classId);
    if (FAILED(factoryResult) || factory == nullptr) {
        std::printf("\n");
        return 1;
    }
    HSTRING value = nullptr;
    const HRESULT getResult = factory->GetPersistedDefaultAudioEndpoint(
        GetCurrentProcessId(), capture ? 1 : 0, 1, &value);
    std::wstring output;
    if (SUCCEEDED(getResult) && value != nullptr) {
        UINT32 length = 0;
        const PCWSTR raw = windowsGetStringRawBuffer(value, &length);
        if (raw != nullptr && length > 0) {
            output.assign(raw, length);
        }
        windowsDeleteString(value);
    }
    factory->Release();
    const std::string utf8 = ToUtf8(output);
    std::printf("%s\n", utf8.c_str());
    std::fflush(stdout);
    return 0;
}

int PlayTone() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
        return 2;
    }
    ComPtr<IMMDevice> device;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device))) {
        return 2;
    }
    ComPtr<IAudioClient> client;
    if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, OutPtr(client)))) {
        return 2;
    }
    WAVEFORMATEX* mix = nullptr;
    if (FAILED(client->GetMixFormat(&mix)) || mix == nullptr) {
        return 2;
    }
    const HRESULT initResult = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, mix, nullptr);
    if (FAILED(initResult)) {
        CoTaskMemFree(mix);
        return 2;
    }
    UINT32 bufferFrames = 0;
    client->GetBufferSize(&bufferFrames);
    ComPtr<IAudioRenderClient> render;
    if (FAILED(client->GetService(__uuidof(IAudioRenderClient), OutPtr(render)))) {
        CoTaskMemFree(mix);
        return 2;
    }
    client->Start();
    const double frequency = 440.0;
    const double twoPi = 6.283185307179586;
    const double amplitude = 0.02;
    double phase = 0.0;
    const WORD channels = mix->nChannels;
    const DWORD sampleRate = mix->nSamplesPerSec;
    const WORD bits = mix->wBitsPerSample;
    const UINT32 maxChunk = sampleRate / 20;
    std::printf("ready\n");
    std::fflush(stdout);
    for (;;) {
        UINT32 padding = 0;
        if (FAILED(client->GetCurrentPadding(&padding))) {
            break;
        }
        UINT32 available = bufferFrames - padding;
        if (available > 0 && channels > 0) {
            const UINT32 frames = available < maxChunk ? available : maxChunk;
            BYTE* data = nullptr;
            if (SUCCEEDED(render->GetBuffer(frames, &data)) && data != nullptr) {
                if (bits == 32) {
                    auto* samples = reinterpret_cast<float*>(data);
                    for (UINT32 i = 0; i < frames; ++i) {
                        const float value = static_cast<float>(amplitude * std::sin(phase));
                        phase += twoPi * frequency / static_cast<double>(sampleRate);
                        for (WORD ch = 0; ch < channels; ++ch) {
                            samples[i * channels + ch] = value;
                        }
                    }
                } else if (bits == 16) {
                    auto* samples = reinterpret_cast<short*>(data);
                    for (UINT32 i = 0; i < frames; ++i) {
                        const short value = static_cast<short>(amplitude * 32767.0 * std::sin(phase));
                        phase += twoPi * frequency / static_cast<double>(sampleRate);
                        for (WORD ch = 0; ch < channels; ++ch) {
                            samples[i * channels + ch] = value;
                        }
                    }
                }
                render->ReleaseBuffer(frames, 0);
            }
        }
        Sleep(10);
    }
    client->Stop();
    CoTaskMemFree(mix);
    return 0;
}

int CaptureLoop() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
        return 2;
    }
    ComPtr<IMMDevice> device;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device))) {
        return 2;
    }
    ComPtr<IAudioClient> client;
    if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, OutPtr(client)))) {
        return 2;
    }
    WAVEFORMATEX* mix = nullptr;
    if (FAILED(client->GetMixFormat(&mix)) || mix == nullptr) {
        return 2;
    }
    const HRESULT initResult = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, mix, nullptr);
    CoTaskMemFree(mix);
    if (FAILED(initResult)) {
        return 2;
    }
    ComPtr<IAudioCaptureClient> capture;
    if (FAILED(client->GetService(__uuidof(IAudioCaptureClient), OutPtr(capture)))) {
        return 2;
    }
    client->Start();
    std::printf("ready\n");
    std::fflush(stdout);
    for (;;) {
        UINT32 packet = 0;
        while (SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                break;
            }
            capture->ReleaseBuffer(frames);
        }
        Sleep(50);
    }
    client->Stop();
    return 0;
}

// Holds an active capture stream so the process owns an audio session without rendering any
// sound. The routing API rejects processes that have no audio session yet.
struct CaptureKeeper {
    ComPtr<IAudioClient> client;

    bool Start() {
        ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) {
            return false;
        }
        ComPtr<IMMDevice> device;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device))) {
            return false;
        }
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, OutPtr(client)))) {
            return false;
        }
        WAVEFORMATEX* mix = nullptr;
        if (FAILED(client->GetMixFormat(&mix)) || mix == nullptr) {
            return false;
        }
        const HRESULT initResult = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, mix, nullptr);
        CoTaskMemFree(mix);
        if (FAILED(initResult)) {
            client.Reset();
            return false;
        }
        ComPtr<IAudioCaptureClient> capture;
        if (FAILED(client->GetService(__uuidof(IAudioCaptureClient), OutPtr(capture)))) {
            client.Reset();
            return false;
        }
        return SUCCEEDED(client->Start());
    }

    void Stop() {
        if (client) {
            client->Stop();
            client.Reset();
        }
    }
};

bool RunGated(const std::wstring& gatePath) {
    const std::wstring readyPath = gatePath + L".ready";
    HANDLE ready = CreateFileW(readyPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (ready != INVALID_HANDLE_VALUE) {
        CloseHandle(ready);
    }
    const ULONGLONG deadline = GetTickCount64() + 10000;
    while (GetTickCount64() < deadline) {
        if (GetFileAttributesW(gatePath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
        Sleep(20);
    }
    return false;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::printf("usage: TestTone play|play-gated <gate>|idle|capture|print-default render|capture\n");
        return 1;
    }
    const std::wstring mode = argv[1];
    if (mode == L"print-default") {
        const bool capture = argc >= 3 && std::wstring(argv[2]) == L"capture";
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        int result = 1;
        {
            // The routing API needs an active audio session in the queried process.
            CaptureKeeper keeper;
            keeper.Start();
            result = PrintDefault(capture);
            keeper.Stop();
        }
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
        return result;
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int result = 1;
    if (mode == L"play") {
        result = PlayTone();
    } else if (mode == L"play-gated" && argc >= 3) {
        CaptureKeeper keeper;
        const bool active = keeper.Start();
        const bool gated = active && RunGated(argv[2]);
        keeper.Stop();
        result = gated ? PlayTone() : 2;
    } else if (mode == L"idle") {
        CaptureKeeper keeper;
        keeper.Start();
        for (;;) {
            Sleep(1000);
        }
    } else if (mode == L"capture") {
        result = CaptureLoop();
    } else {
        std::printf("unknown mode\n");
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return result;
}
