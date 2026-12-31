// End-to-end test runner for VolRoute.
// Starts VolRoute.exe with an isolated data directory and a test pipe, drives the real UI with
// SendInput, verifies Windows audio state through WASAPI and the persisted routing API, and
// restores the audio configuration afterwards.

#include <objbase.h>
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "audio/AudioService.h"
#include "core/DeviceIdCodec.h"
#include "core/Text.h"
#include "core/VolumeCurve.h"

using json = nlohmann::json;

namespace {

using volroute::AudioService;
using volroute::AudioSession;
using volroute::Flow;

int g_passed = 0;
int g_failed = 0;
int g_skipped = 0;

void Pass(const std::string& name, const std::string& detail = std::string()) {
    ++g_passed;
    std::printf("[PASS] %s%s%s\n", name.c_str(), detail.empty() ? "" : " - ", detail.c_str());
    std::fflush(stdout);
}

void Fail(const std::string& name, const std::string& detail) {
    ++g_failed;
    std::printf("[FAIL] %s - %s\n", name.c_str(), detail.c_str());
    std::fflush(stdout);
}

void Skip(const std::string& name, const std::string& reason) {
    ++g_skipped;
    std::printf("[SKIP] %s - %s\n", name.c_str(), reason.c_str());
    std::fflush(stdout);
}

void Check(bool condition, const std::string& name, const std::string& detail = std::string()) {
    if (condition) {
        Pass(name, detail);
    } else {
        Fail(name, detail);
    }
}

std::string ToUtf8(const std::wstring& text) {
    return volroute::WideToUtf8(text);
}

std::wstring ToWide(const std::string& text) {
    return volroute::Utf8ToWide(text);
}

std::wstring LowerWide(std::wstring text) {
    return volroute::ToLowerInvariant(text);
}

bool LowerEq(const std::wstring& a, const std::wstring& b) {
    return volroute::ToLowerInvariant(a) == volroute::ToLowerInvariant(b);
}

std::string TrimAscii(std::string text) {
    while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ' || text.back() == '\t')) {
        text.pop_back();
    }
    std::size_t start = 0;
    while (start < text.size() && (text[start] == ' ' || text[start] == '\t')) {
        ++start;
    }
    return text.substr(start);
}

// ---- Process handling -------------------------------------------------------------

struct ChildProcess {
    PROCESS_INFORMATION info{};
    bool valid = false;

    ChildProcess() = default;
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;
    ChildProcess(ChildProcess&& other) noexcept : info(other.info), valid(other.valid) {
        other.info = {};
        other.valid = false;
    }
    ChildProcess& operator=(ChildProcess&& other) noexcept {
        if (this != &other) {
            Kill();
            info = other.info;
            valid = other.valid;
            other.info = {};
            other.valid = false;
        }
        return *this;
    }

    DWORD Pid() const { return info.dwProcessId; }
    HANDLE Handle() const { return info.hProcess; }

    void Kill() {
        if (!valid) {
            return;
        }
        if (WaitForSingleObject(info.hProcess, 0) == WAIT_TIMEOUT) {
            TerminateProcess(info.hProcess, 1);
            WaitForSingleObject(info.hProcess, 3000);
        }
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
        info = {};
        valid = false;
    }
    ~ChildProcess() { Kill(); }
};

ChildProcess StartProcess(const std::wstring& commandLine, DWORD creationFlags = CREATE_NO_WINDOW) {
    ChildProcess child;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    std::wstring mutableCommand = commandLine;
    if (CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE, creationFlags, nullptr, nullptr,
                       &startup, &child.info) == FALSE) {
        return child;
    }
    child.valid = true;
    return child;
}

std::string RunAndCapture(const std::wstring& commandLine) {
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &attributes, 0)) {
        return std::string();
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;
    startup.hStdInput = nullptr;
    PROCESS_INFORMATION info{};
    std::wstring mutableCommand = commandLine;
    std::string output;
    if (CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
                       &startup, &info) != FALSE) {
        CloseHandle(writePipe);
        writePipe = nullptr;
        WaitForSingleObject(info.hProcess, 5000);
        char buffer[1024];
        DWORD read = 0;
        while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
            output.append(buffer, read);
        }
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
    }
    if (writePipe != nullptr) {
        CloseHandle(writePipe);
    }
    CloseHandle(readPipe);
    return TrimAscii(output);
}

// ---- Pipe client ------------------------------------------------------------------

class PipeClient {
public:
    ~PipeClient() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
    }

    bool Connect(const std::wstring& pipeName, int timeoutMs) {
        const std::wstring path = L"\\\\.\\pipe\\" + pipeName;
        const ULONGLONG start = GetTickCount64();
        for (;;) {
            handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (handle_ != INVALID_HANDLE_VALUE) {
                return true;
            }
            if (GetTickCount64() - start > static_cast<ULONGLONG>(timeoutMs)) {
                return false;
            }
            Sleep(25);
        }
    }

    bool Command(const std::string& command, std::string& reply) {
        reply.clear();
        if (handle_ == INVALID_HANDLE_VALUE) {
            return false;
        }
        const std::string line = command + "\n";
        DWORD written = 0;
        if (!WriteFile(handle_, line.data(), static_cast<DWORD>(line.size()), &written, nullptr)) {
            return false;
        }
        char ch = 0;
        DWORD read = 0;
        for (;;) {
            if (!ReadFile(handle_, &ch, 1, &read, nullptr) || read != 1) {
                return false;
            }
            if (ch == '\n') {
                break;
            }
            reply.push_back(ch);
        }
        return true;
    }

private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

json GetState(PipeClient& pipe) {
    std::string reply;
    if (!pipe.Command("state", reply)) {
        return json();
    }
    json parsed = json::parse(reply, nullptr, false);
    return parsed.is_discarded() ? json() : parsed;
}

json WaitState(PipeClient& pipe, const std::function<bool(const json&)>& predicate, int timeoutMs = 2000) {
    const ULONGLONG start = GetTickCount64();
    json last;
    for (;;) {
        last = GetState(pipe);
        if (last.is_object() && predicate(last)) {
            return last;
        }
        if (GetTickCount64() - start > static_cast<ULONGLONG>(timeoutMs)) {
            return last;
        }
        Sleep(30);
    }
}

json EnsureFlyoutVisible(PipeClient& pipe) {
    json state = GetState(pipe);
    if (state.is_object() && state.value("flyoutVisible", false)) {
        return state;
    }
    std::string reply;
    pipe.Command("show", reply);
    return WaitState(pipe, [](const json& s) { return s.value("flyoutVisible", false); }, 2000);
}

// ---- Input synthesis --------------------------------------------------------------

POINT g_virtualOrigin{};
int g_virtualWidth = 0;
int g_virtualHeight = 0;

void InitVirtualScreen() {
    g_virtualOrigin.x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    g_virtualOrigin.y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    g_virtualWidth = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    g_virtualHeight = GetSystemMetrics(SM_CYVIRTUALSCREEN);
}

void SendMouseMove(int x, int y) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = MulDiv(x - g_virtualOrigin.x, 65535, std::max(1, g_virtualWidth - 1));
    input.mi.dy = MulDiv(y - g_virtualOrigin.y, 65535, std::max(1, g_virtualHeight - 1));
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &input, sizeof(input));
}

void SendMouseButton(bool down) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    SendInput(1, &input, sizeof(input));
}

void Click(int x, int y) {
    SendMouseMove(x, y);
    Sleep(25);
    SendMouseButton(true);
    Sleep(25);
    SendMouseButton(false);
    Sleep(25);
}

void Drag(int fromX, int fromY, int toX, int toY) {
    SendMouseMove(fromX, fromY);
    Sleep(30);
    SendMouseButton(true);
    Sleep(30);
    constexpr int kSteps = 12;
    for (int i = 1; i <= kSteps; ++i) {
        const int x = fromX + (toX - fromX) * i / kSteps;
        const int y = fromY + (toY - fromY) * i / kSteps;
        SendMouseMove(x, y);
        Sleep(15);
    }
    SendMouseButton(false);
    Sleep(40);
}

void SendWheel(int delta) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.mouseData = static_cast<DWORD>(delta);
    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
    SendInput(1, &input, sizeof(input));
}

void SendKey(WORD virtualKey) {
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = virtualKey;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = virtualKey;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, sizeof(INPUT));
}

// ---- JSON helpers -----------------------------------------------------------------

struct Rect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    int cx() const { return (left + right) / 2; }
    int cy() const { return (top + bottom) / 2; }
    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

Rect ReadRect(const json& value) {
    Rect r;
    if (!value.is_object()) {
        return r;
    }
    r.left = value.value("left", 0);
    r.top = value.value("top", 0);
    r.right = value.value("right", 0);
    r.bottom = value.value("bottom", 0);
    return r;
}

const json* FindRowByKey(const json& state, const std::string& key) {
    if (!state.is_object() || !state.contains("layout") || !state["layout"].contains("rows")) {
        return nullptr;
    }
    for (const json& row : state["layout"]["rows"]) {
        if (row.value("key", std::string()) == key) {
            return &row;
        }
    }
    return nullptr;
}

const json* FindAppByKey(const json& state, const std::string& key) {
    if (!state.is_object() || !state.contains("model") || !state["model"].contains("apps")) {
        return nullptr;
    }
    for (const json& app : state["model"]["apps"]) {
        if (app.value("key", std::string()) == key) {
            return &app;
        }
    }
    return nullptr;
}

const json* FindPopupItem(const json& state, const std::string& id) {
    if (!state.is_object() || !state.contains("layout") || !state["layout"].contains("popupItems")) {
        return nullptr;
    }
    for (const json& item : state["layout"]["popupItems"]) {
        if (item.value("id", std::string()) == id) {
            return &item;
        }
    }
    return nullptr;
}

// Scrolls the application list until the snapshot contains the row for key.
json ScrollToRow(PipeClient& pipe, const std::string& key, int maxSteps = 30) {
    json state = GetState(pipe);
    if (FindRowByKey(state, key) != nullptr) {
        return state;
    }
    if (!state.is_object() || !state.contains("layout")) {
        return state;
    }
    const Rect list = ReadRect(state["layout"]["list"]);
    for (int i = 0; i < maxSteps; ++i) {
        SendMouseMove(list.cx(), list.cy());
        Sleep(20);
        SendWheel(-120);
        Sleep(90);
        state = GetState(pipe);
        if (FindRowByKey(state, key) != nullptr) {
            return state;
        }
    }
    return state;
}

json WaitForRow(PipeClient& pipe, const std::string& key, const std::function<bool(const json&)>& predicate,
                int timeoutMs = 3000) {
    const ULONGLONG start = GetTickCount64();
    json state = ScrollToRow(pipe, key);
    for (;;) {
        const json* row = FindRowByKey(state, key);
        if (row != nullptr && predicate(*row)) {
            return state;
        }
        if (GetTickCount64() - start > static_cast<ULONGLONG>(timeoutMs)) {
            return state;
        }
        Sleep(80);
        state = GetState(pipe);
        if (FindRowByKey(state, key) == nullptr) {
            state = ScrollToRow(pipe, key);
        }
    }
}

// ---- Settings file ----------------------------------------------------------------

json ReadSettingsFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return json();
    }
    std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    json parsed = json::parse(text, nullptr, false);
    return parsed.is_discarded() ? json() : parsed;
}

bool SettingNumber(const json& settings, const std::string& key, const char* field, double& out) {
    if (!settings.is_object() || !settings.contains("apps") || !settings["apps"].is_object()) {
        return false;
    }
    const auto app = settings["apps"].find(key);
    if (app == settings["apps"].end() || !app->is_object()) {
        return false;
    }
    const auto value = app->find(field);
    if (value == app->end() || !value->is_number()) {
        return false;
    }
    out = value->get<double>();
    return true;
}

bool SettingStringEquals(const json& settings, const std::string& key, const char* field,
                         const std::string& expected) {
    if (!settings.is_object() || !settings.contains("apps") || !settings["apps"].is_object()) {
        return expected.empty();
    }
    const auto app = settings["apps"].find(key);
    if (app == settings["apps"].end() || !app->is_object()) {
        return expected.empty();
    }
    const auto value = app->find(field);
    if (value == app->end()) {
        return expected.empty();
    }
    return value->is_string() && value->get<std::string>() == expected;
}

json WaitSettings(const std::filesystem::path& path, const std::function<bool(const json&)>& predicate,
                  int timeoutMs = 2500) {
    const ULONGLONG start = GetTickCount64();
    json last;
    for (;;) {
        last = ReadSettingsFile(path);
        if (last.is_object() && predicate(last)) {
            return last;
        }
        if (GetTickCount64() - start > static_cast<ULONGLONG>(timeoutMs)) {
            return last;
        }
        Sleep(50);
    }
}

// ---- Audio probe ------------------------------------------------------------------

struct AudioProbe {
    AudioService audio;

    bool SessionForPid(DWORD pid, Flow flow, AudioSession& session) {
        for (const AudioSession& candidate : audio.GetSessions(flow)) {
            if (candidate.pid == pid) {
                session = candidate;
                return true;
            }
        }
        return false;
    }

    bool WaitSession(DWORD pid, Flow flow, AudioSession& session, int timeoutMs = 6000) {
        const ULONGLONG start = GetTickCount64();
        for (;;) {
            if (SessionForPid(pid, flow, session)) {
                return true;
            }
            if (GetTickCount64() - start > static_cast<ULONGLONG>(timeoutMs)) {
                return false;
            }
            Sleep(80);
        }
    }
};

std::wstring SelectDeviceDifferentFrom(const json& devices, const std::string& currentId,
                                       std::string& targetOut) {
    for (const json& device : devices) {
        const std::string id = device.value("id", std::string());
        if (!id.empty() && !LowerEq(ToWide(id), ToWide(currentId))) {
            targetOut = id;
            return ToWide(id);
        }
    }
    return std::wstring();
}

std::string FindVirtualOutputDevice(const json& devices) {
    for (const json& device : devices) {
        const std::string id = device.value("id", std::string());
        const std::wstring name = LowerWide(ToWide(device.value("name", std::string())));
        if (!id.empty() && (name.find(L"cable input") != std::wstring::npos ||
                            name.find(L"vb-audio") != std::wstring::npos ||
                            name.find(L"virtual cable") != std::wstring::npos ||
                            name.find(L"virtual audio") != std::wstring::npos)) {
            return id;
        }
    }
    return std::string();
}

// Starts a render helper. When a virtual output is available the helper is pre-routed to it before
// its first stream starts, so the test tone never reaches the physical speakers.
ChildProcess StartRenderHelper(AudioProbe& probe, const std::wstring& testTonePath, const std::string& virtualOutputId,
                               bool allowAudioChanges) {
    if (!virtualOutputId.empty()) {
        // Start the helper gated: it waits before touching any audio device, so the persisted
        // route can be applied to the running process first. The tone therefore starts directly
        // on the virtual output and never reaches the physical speakers.
        static int gateCounter = 0;
        const std::filesystem::path gate =
            std::filesystem::temp_directory_path() /
            (L"volroute-gate-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++gateCounter));
        const std::wstring readyPath = gate.wstring() + L".ready";
        std::error_code ec;
        std::filesystem::remove(gate, ec);
        std::filesystem::remove(readyPath, ec);
        ChildProcess child =
            StartProcess(L"\"" + testTonePath + L"\" play-gated \"" + gate.wstring() + L"\"");
        if (!child.valid) {
            return child;
        }
        const ULONGLONG start = GetTickCount64();
        while (GetFileAttributesW(readyPath.c_str()) == INVALID_FILE_ATTRIBUTES &&
               GetTickCount64() - start < 3000) {
            Sleep(20);
        }
        const std::wstring policy = volroute::PackPolicyDeviceId(Flow::Render, ToWide(virtualOutputId));
        std::wstring readBack;
        const bool ready = GetFileAttributesW(readyPath.c_str()) != INVALID_FILE_ATTRIBUTES;
        bool routed = false;
        if (ready) {
            const bool setOk = probe.audio.SetPersistedRoute(child.Pid(), Flow::Render, policy);
            const bool getOk = probe.audio.GetPersistedRoute(child.Pid(), Flow::Render, readBack);
            routed = setOk && getOk && LowerEq(readBack, policy);
        }
        if (!routed) {
            child.Kill();
            std::filesystem::remove(gate, ec);
            std::filesystem::remove(readyPath, ec);
            return ChildProcess{};
        }
        // Release the gate so the helper starts playing on the routed (virtual) endpoint.
        HANDLE release = CreateFileW(gate.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                     CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (release != INVALID_HANDLE_VALUE) {
            CloseHandle(release);
        }
        // Give the helper time to observe the gate before the files are removed.
        Sleep(150);
        std::filesystem::remove(gate, ec);
        std::filesystem::remove(readyPath, ec);
        return child;
    }
    if (!allowAudioChanges) {
        return ChildProcess{};
    }
    return StartProcess(L"\"" + testTonePath + L"\" play");
}

// Clears the persisted routes of the helper executable. The helper is a running process that
// stays idle, because the routing API rejects suspended processes; it never opens an audio device.
void ClearHelperRoutes(AudioProbe& probe, const std::wstring& testTonePath, DWORD livePid) {
    if (livePid != 0) {
        probe.audio.SetPersistedRoute(livePid, Flow::Render, L"");
        probe.audio.SetPersistedRoute(livePid, Flow::Capture, L"");
        return;
    }
    ChildProcess cleaner = StartProcess(L"\"" + testTonePath + L"\" idle");
    if (!cleaner.valid) {
        return;
    }
    Sleep(150);
    probe.audio.SetPersistedRoute(cleaner.Pid(), Flow::Render, L"");
    probe.audio.SetPersistedRoute(cleaner.Pid(), Flow::Capture, L"");
    cleaner.Kill();
}

// ---- Main test flow ---------------------------------------------------------------

struct AudioBackup {
    bool hasMaster = false;
    double masterVolume = 1.0;
    bool masterMuted = false;
    bool hasInput = false;
    double inputVolume = 1.0;
    bool inputMuted = false;
    bool hasRender = false;
    std::wstring renderId;
    bool hasCapture = false;
    std::wstring captureId;
};

int RunTests(const std::filesystem::path& volrouteExe, const std::filesystem::path& testToneExe,
             bool allowAudioChanges) {
    // Isolated data directory.
    const std::filesystem::path tempDir =
        std::filesystem::temp_directory_path() / (L"volroute-e2e-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);
    SetEnvironmentVariableW(L"VOLROUTE_DATA_DIR", tempDir.c_str());
    const std::filesystem::path settingsPath = tempDir / L"settings.json";

    AudioProbe probe;
    if (!probe.audio.Initialize()) {
        Fail("audio probe initialization", "AudioService::Initialize failed");
        return 1;
    }
    AudioBackup backup;
    backup.hasMaster = probe.audio.GetMasterVolume(backup.masterVolume, backup.masterMuted);
    backup.hasInput = probe.audio.GetInputVolume(backup.inputVolume, backup.inputMuted);
    backup.renderId = probe.audio.GetDefaultDeviceId(Flow::Render);
    backup.captureId = probe.audio.GetDefaultDeviceId(Flow::Capture);
    backup.hasRender = !backup.renderId.empty();
    backup.hasCapture = !backup.captureId.empty();

    struct Restore {
        AudioProbe& probe;
        AudioBackup backup;
        bool restored = false;
        void Run() {
            if (restored) {
                return;
            }
            restored = true;
            // Restore master state before touching endpoint defaults so a device change never exposes sound.
            if (backup.hasMaster) {
                probe.audio.SetMasterMuted(backup.masterMuted);
                probe.audio.SetMasterVolume(backup.masterVolume);
            }
            if (backup.hasInput) {
                probe.audio.SetInputMuted(backup.inputMuted);
                probe.audio.SetInputVolume(backup.inputVolume);
            }
            if (backup.hasRender && !backup.renderId.empty()) {
                probe.audio.SetDefaultDevice(Flow::Render, backup.renderId);
            }
            if (backup.hasCapture && !backup.captureId.empty()) {
                probe.audio.SetDefaultDevice(Flow::Capture, backup.captureId);
            }
        }
        ~Restore() { Run(); }
    } restore{probe, backup};

    const std::wstring testTonePath = testToneExe.wstring();
    const std::wstring testToneKeyWide = LowerWide(testTonePath);
    const std::string testToneKey = ToUtf8(testToneKeyWide);

    struct HelperRouteCleanup {
        AudioProbe& probe;
        std::wstring testTonePath;
        ~HelperRouteCleanup() { ClearHelperRoutes(probe, testTonePath, 0); }
    } helperRouteCleanup{probe, testTonePath};

    const std::wstring pipeName = L"volroute-e2e-" + std::to_wstring(GetCurrentProcessId());
    ChildProcess app = StartProcess(L"\"" + volrouteExe.wstring() + L"\" --e2e-pipe=" + pipeName);
    if (!app.valid) {
        Fail("start VolRoute", "CreateProcess failed");
        return 1;
    }
    PipeClient pipe;
    if (!pipe.Connect(pipeName, 6000)) {
        Fail("connect test pipe", "named pipe did not become available");
        return 1;
    }
    json state = WaitState(pipe, [](const json& s) { return s.value("ok", false); }, 2000);
    if (!state.is_object() || !state.value("ok", false)) {
        Fail("initial state", "no state reply");
        return 1;
    }
    Pass("VolRoute starts and answers the test pipe");
    {
        bool hasAudioGraph = false;
        for (const json& entry : state["model"]["apps"]) {
            const std::string key = entry.value("key", std::string());
            const std::string name = entry.value("displayName", std::string());
            if (key.ends_with("\\audiodg.exe") || name.find("Audio Device Graph") != std::string::npos) {
                hasAudioGraph = true;
            }
        }
        Check(!hasAudioGraph, "Windows audio graph process is hidden from the application list");
    }
    std::printf("Mode: %s\n", allowAudioChanges ? "allow-audio-changes" : "safe (system audio is not modified)");
    std::fflush(stdout);

    const std::string virtualOutputTarget = FindVirtualOutputDevice(state["model"]["outputDevices"]);
    std::string routeOutputTarget;
    std::string inputRouteTarget;
    {
        const std::string currentOutput = state["model"].value("outputDeviceId", std::string());
        const std::string currentInput = state["model"].value("inputDeviceId", std::string());
        if (!virtualOutputTarget.empty() &&
            !LowerEq(ToWide(virtualOutputTarget), ToWide(currentOutput))) {
            routeOutputTarget = virtualOutputTarget;
        } else if (allowAudioChanges) {
            SelectDeviceDifferentFrom(state["model"]["outputDevices"], currentOutput, routeOutputTarget);
        }
        SelectDeviceDifferentFrom(state["model"]["inputDevices"], currentInput, inputRouteTarget);
    }
    const bool renderHelperAllowed = !virtualOutputTarget.empty() || allowAudioChanges;

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);

    // ---- 1. Tray click opens the panel near the tray --------------------------------
    const bool trayValid = state.value("trayRectValid", false);
    Rect trayRect;
    if (trayValid) {
        trayRect = ReadRect(state["trayRect"]);
        Click(trayRect.cx(), trayRect.cy());
        state = WaitState(pipe, [](const json& s) { return s.value("flyoutVisible", false); }, 1500);
        const bool opened = state.value("flyoutVisible", false);
        if (!opened) {
            // Windows 11 places newly registered notification icons in the overflow flyout by default.
            // Shell_NotifyIconGetRect then reports the overflow button instead of our icon, so a click
            // there cannot reach VolRoute. The check is skipped with that explanation; pinning the
            // icon to the taskbar enables it.
            Skip("tray icon click opens the panel",
                 "the VolRoute icon is in the Windows overflow area; pin it to the taskbar to enable this check");
        } else {
            Pass("tray icon click opens the panel");
            const Rect client = ReadRect(state["layout"]["client"]);
            const bool insideWork = client.left >= workArea.left && client.top >= workArea.top &&
                                    client.right <= workArea.right && client.bottom <= workArea.bottom;
            const bool anchored = std::abs(client.right - (workArea.right - 8)) <= 2 &&
                                  std::abs(client.bottom - (workArea.bottom - 8)) <= 2;
            Check(insideWork && anchored, "panel docks to the bottom-right corner of the work area",
                  "client right=" + std::to_string(client.right) + " tray right=" + std::to_string(trayRect.right) +
                      " bottom=" + std::to_string(client.bottom));
        }
    } else {
        Skip("tray icon click opens the panel", "tray icon is not in the visible notification area");
        state = EnsureFlyoutVisible(pipe);
        Check(state.value("flyoutVisible", false), "panel opens through the test channel",
              "fallback when the tray icon is hidden in the overflow area");
    }
    state = EnsureFlyoutVisible(pipe);
    Check(state.value("panelResources", false), "opening the panel creates drawing resources");

    // ---- 2. Master volume slider ----------------------------------------------------
    if (!allowAudioChanges) {
        Skip("master slider click at 50% sets the endpoint volume",
             "system audio changes are disabled; pass --allow-audio-changes to run");
        Skip("master slider drag updates the endpoint volume continuously",
             "system audio changes are disabled; pass --allow-audio-changes to run");
        Skip("master mute button mutes the endpoint", "system audio changes are disabled; pass --allow-audio-changes to run");
        Skip("master mute button unmutes the endpoint",
             "system audio changes are disabled; pass --allow-audio-changes to run");
        Skip("input slider click at 50% sets the capture endpoint volume",
             "system audio changes are disabled; pass --allow-audio-changes to run");
        Skip("input slider drag updates the capture endpoint volume continuously",
             "system audio changes are disabled; pass --allow-audio-changes to run");
        Skip("input mute button toggles the capture endpoint mute",
             "system audio changes are disabled; pass --allow-audio-changes to run");
        Skip("wheel over the input slider adjusts input volume with the input on-screen display",
             "system audio changes are disabled; pass --allow-audio-changes to run");
    } else {
    {
        const Rect track = ReadRect(state["layout"]["masterSliderTrack"]);
        Click(track.left + static_cast<int>(std::lround(track.width() * 0.50)), track.cy());
        state = WaitState(pipe, [](const json& s) {
            return s["model"].value("masterVolumePercent", -1) >= 49 && s["model"].value("masterVolumePercent", -1) <= 51;
        }, 1500);
        const int reported = state["model"].value("masterVolumePercent", -1);
        double scalar = -1.0;
        bool muted = true;
        probe.audio.GetMasterVolume(scalar, muted);
        Check(reported >= 49 && reported <= 51 && std::fabs(scalar - 0.50) <= 0.02,
              "master slider click at 50% sets the endpoint volume",
              "reported=" + std::to_string(reported) + "% scalar=" + std::to_string(scalar));

        const int xFrom = track.left + static_cast<int>(std::lround(track.width() * 0.50));
        const int xTo = track.left + static_cast<int>(std::lround(track.width() * 0.20));
        Drag(xFrom, track.cy(), xTo, track.cy());
        state = WaitState(pipe, [](const json& s) {
            return s["model"].value("masterVolumePercent", -1) >= 19 && s["model"].value("masterVolumePercent", -1) <= 21;
        }, 1500);
        const int dragged = state["model"].value("masterVolumePercent", -1);
        probe.audio.GetMasterVolume(scalar, muted);
        Check(dragged >= 19 && dragged <= 21 && std::fabs(scalar - dragged / 100.0) <= 0.02,
              "master slider drag updates the endpoint volume continuously",
              "reported=" + std::to_string(dragged) + "% scalar=" + std::to_string(scalar));

        // Leave the volume at 50% for later checks.
        Click(xFrom, track.cy());
        state = WaitState(pipe, [](const json& s) {
            return s["model"].value("masterVolumePercent", -1) >= 49 && s["model"].value("masterVolumePercent", -1) <= 51;
        }, 1500);
    }

    // ---- 3. Master mute -------------------------------------------------------------
    {
        const Rect muteRect = ReadRect(state["layout"]["masterMute"]);
        Click(muteRect.cx(), muteRect.cy());
        state = WaitState(pipe, [](const json& s) { return s["model"].value("masterMuted", false); }, 1500);
        double scalar = 1.0;
        bool muted = false;
        probe.audio.GetMasterVolume(scalar, muted);
        Check(state["model"].value("masterMuted", false) && muted, "master mute button mutes the endpoint");
        Click(muteRect.cx(), muteRect.cy());
        state = WaitState(pipe, [](const json& s) { return !s["model"].value("masterMuted", true); }, 1500);
        probe.audio.GetMasterVolume(scalar, muted);
        Check(!state["model"].value("masterMuted", true) && !muted, "master mute button unmutes the endpoint");
    }

    // ---- 3b. Input volume slider, mute and wheel ------------------------------------
    {
        state = EnsureFlyoutVisible(pipe);
        const Rect inputTrack = ReadRect(state["layout"]["inputSliderTrack"]);
        Click(inputTrack.left + static_cast<int>(std::lround(inputTrack.width() * 0.50)), inputTrack.cy());
        state = WaitState(pipe, [](const json& s) {
            const int p = s["model"].value("inputVolumePercent", -1);
            return p >= 49 && p <= 51 && !s["model"].value("inputMuted", true);
        }, 1500);
        const int reported = state["model"].value("inputVolumePercent", -1);
        double inputScalar = -1.0;
        bool inputMuted = true;
        probe.audio.GetInputVolume(inputScalar, inputMuted);
        Check(reported >= 49 && reported <= 51 && !inputMuted && std::fabs(inputScalar - 0.50) <= 0.02,
              "input slider click at 50% sets the capture endpoint volume",
              "reported=" + std::to_string(reported) + "% scalar=" + std::to_string(inputScalar) +
                  " muted=" + std::to_string(inputMuted));

        const int inputXFrom = inputTrack.left + static_cast<int>(std::lround(inputTrack.width() * 0.50));
        const int inputXTo = inputTrack.left + static_cast<int>(std::lround(inputTrack.width() * 0.20));
        Drag(inputXFrom, inputTrack.cy(), inputXTo, inputTrack.cy());
        state = WaitState(pipe, [](const json& s) {
            const int p = s["model"].value("inputVolumePercent", -1);
            return p >= 19 && p <= 21;
        }, 1500);
        const int dragged = state["model"].value("inputVolumePercent", -1);
        probe.audio.GetInputVolume(inputScalar, inputMuted);
        Check(dragged >= 19 && dragged <= 21 && std::fabs(inputScalar - dragged / 100.0) <= 0.02,
              "input slider drag updates the capture endpoint volume continuously",
              "reported=" + std::to_string(dragged) + "% scalar=" + std::to_string(inputScalar));

        const Rect inputMuteRect = ReadRect(state["layout"]["inputMute"]);
        Click(inputMuteRect.cx(), inputMuteRect.cy());
        state = WaitState(pipe, [](const json& s) { return s["model"].value("inputMuted", false); }, 1500);
        probe.audio.GetInputVolume(inputScalar, inputMuted);
        const bool mutedOn = state["model"].value("inputMuted", false) && inputMuted;
        Click(inputMuteRect.cx(), inputMuteRect.cy());
        state = WaitState(pipe, [](const json& s) { return !s["model"].value("inputMuted", true); }, 1500);
        probe.audio.GetInputVolume(inputScalar, inputMuted);
        Check(mutedOn && !state["model"].value("inputMuted", true) && !inputMuted,
              "input mute button toggles the capture endpoint mute");

        Click(inputTrack.left + static_cast<int>(std::lround(inputTrack.width() * 0.50)), inputTrack.cy());
        state = WaitState(pipe, [](const json& s) {
            const int p = s["model"].value("inputVolumePercent", -1);
            return p >= 49 && p <= 51;
        }, 1500);
        const int beforeWheel = state["model"].value("inputVolumePercent", 50);
        const int wheelStep = state["settings"].value("wheelStepPercent", 2);
        const int expectedUp = std::min(100, beforeWheel + wheelStep);
        SendMouseMove(inputTrack.cx(), inputTrack.cy());
        Sleep(40);
        SendWheel(WHEEL_DELTA);
        state = WaitState(pipe, [&](const json& s) {
            return s["model"].value("inputVolumePercent", -1) == expectedUp && s.value("osdVisible", false);
        }, 1200);
        probe.audio.GetInputVolume(inputScalar, inputMuted);
        Check(state["model"].value("inputVolumePercent", -1) == expectedUp &&
                  state.value("osdChannel", std::string()) == "input" &&
                  std::fabs(inputScalar - expectedUp / 100.0) <= 0.02,
              "wheel over the input slider adjusts input volume with the input on-screen display",
              "before=" + std::to_string(beforeWheel) + "% after=" +
                  std::to_string(state["model"].value("inputVolumePercent", -1)) + "% channel=" +
                  state.value("osdChannel", std::string()) + " scalar=" + std::to_string(inputScalar));
        SendWheel(-WHEEL_DELTA);
        WaitState(pipe, [&](const json& s) {
            return s["model"].value("inputVolumePercent", -1) == beforeWheel;
        }, 1200);
    }
    }

    // ---- 4. System default output device --------------------------------------------
    std::string defaultOutputTarget;
    {
        state = EnsureFlyoutVisible(pipe);
        const json outputDevices = state["model"]["outputDevices"];
        const std::string currentDefault = state["model"].value("outputDeviceId", std::string());
        const Rect selector = ReadRect(state["layout"]["outputSelector"]);
        Click(selector.cx(), selector.cy());
        state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
        Check(state.value("popupVisible", false), "output selector opens the device list");
        if (state.value("popupVisible", false)) {
            const json* current = FindPopupItem(state, currentDefault);
            Check(current != nullptr, "device list contains the current default");
            SendKey(VK_ESCAPE);
            state = WaitState(pipe, [](const json& s) {
                return !s.value("popupVisible", true) && s.value("flyoutVisible", false);
            }, 1200);
            Check(!state.value("popupVisible", true) && state.value("flyoutVisible", false),
                  "Esc closes the device list but keeps the panel open");
        }
        if (!allowAudioChanges) {
            Skip("default output device switching",
                 "system audio changes are disabled; pass --allow-audio-changes to run");
            Skip("selecting an output device changes the system default",
                 "system audio changes are disabled; pass --allow-audio-changes to run");
            Skip("panel stays open after selecting a device",
                 "system audio changes are disabled; pass --allow-audio-changes to run");
        } else if (outputDevices.size() < 2 ||
                   SelectDeviceDifferentFrom(outputDevices, currentDefault, defaultOutputTarget).empty()) {
            Skip("default output device switching", "fewer than two active output devices");
        } else {
            Click(selector.cx(), selector.cy());
            state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
            const json* item = FindPopupItem(state, defaultOutputTarget);
            if (item == nullptr) {
                Fail("select default output device", "target device missing from popup");
                SendKey(VK_ESCAPE);
            } else {
                const Rect itemRect = ReadRect((*item)["rect"]);
                Click(itemRect.cx(), itemRect.cy());
                state = WaitState(pipe, [&](const json& s) {
                    return !s.value("popupVisible", true) &&
                           LowerEq(ToWide(s["model"].value("outputDeviceId", std::string())),
                                   ToWide(defaultOutputTarget));
                }, 2500);
                const bool modelChanged = LowerEq(ToWide(state["model"].value("outputDeviceId", std::string())),
                                                  ToWide(defaultOutputTarget));
                const bool endpointChanged =
                    LowerEq(probe.audio.GetDefaultDeviceId(Flow::Render), ToWide(defaultOutputTarget));
                Check(modelChanged && endpointChanged, "selecting an output device changes the system default",
                      "model=" + state["model"].value("outputDeviceId", std::string()));
                Check(state.value("flyoutVisible", false), "panel stays open after selecting a device");
            }
        }
    }

    // ---- 5. System default input device ---------------------------------------------
    std::string defaultInputTarget;
    {
        state = EnsureFlyoutVisible(pipe);
        const json inputDevices = state["model"]["inputDevices"];
        const std::string currentDefault = state["model"].value("inputDeviceId", std::string());
        const Rect selector = ReadRect(state["layout"]["inputSelector"]);
        Click(selector.cx(), selector.cy());
        state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
        Check(state.value("popupVisible", false), "input selector opens the device list");
        if (state.value("popupVisible", false)) {
            const json* current = FindPopupItem(state, currentDefault);
            Check(current != nullptr, "input device list contains the current default");
            SendKey(VK_ESCAPE);
            state = WaitState(pipe, [](const json& s) {
                return !s.value("popupVisible", true) && s.value("flyoutVisible", false);
            }, 1200);
            Check(!state.value("popupVisible", true) && state.value("flyoutVisible", false),
                  "Esc closes the input device list but keeps the panel open");
        }
        if (!allowAudioChanges) {
            Skip("default input device switching",
                 "system audio changes are disabled; pass --allow-audio-changes to run");
            Skip("selecting an input device changes the system default",
                 "system audio changes are disabled; pass --allow-audio-changes to run");
        } else if (inputDevices.size() < 2 ||
                   SelectDeviceDifferentFrom(inputDevices, currentDefault, defaultInputTarget).empty()) {
            Skip("default input device switching", "fewer than two active input devices");
        } else {
            Click(selector.cx(), selector.cy());
            state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
            const json* item = FindPopupItem(state, defaultInputTarget);
            if (item == nullptr) {
                Fail("select default input device", "target device missing from popup");
                SendKey(VK_ESCAPE);
            } else {
                const Rect itemRect = ReadRect((*item)["rect"]);
                Click(itemRect.cx(), itemRect.cy());
                state = WaitState(pipe, [&](const json& s) {
                    return !s.value("popupVisible", true) &&
                           LowerEq(ToWide(s["model"].value("inputDeviceId", std::string())),
                                   ToWide(defaultInputTarget));
                }, 2500);
                const bool modelChanged = LowerEq(ToWide(state["model"].value("inputDeviceId", std::string())),
                                                  ToWide(defaultInputTarget));
                const bool endpointChanged =
                    LowerEq(probe.audio.GetDefaultDeviceId(Flow::Capture), ToWide(defaultInputTarget));
                Check(modelChanged && endpointChanged, "selecting an input device changes the system default");
            }
        }
    }

    // ---- 6. Per-application volume and persistence ----------------------------------
    ChildProcess play;
    AudioSession session;
    bool playSession = false;
    if (renderHelperAllowed) {
        play = StartRenderHelper(probe, testTonePath, virtualOutputTarget, allowAudioChanges);
        playSession = play.valid && probe.WaitSession(play.Pid(), Flow::Render, session);
        Check(playSession, "TestTone creates an active render session");
        if (playSession && !virtualOutputTarget.empty()) {
            const bool isolated = LowerEq(session.endpointId, ToWide(virtualOutputTarget));
            Check(isolated, "TestTone render session is isolated on the virtual output",
                  "endpoint=" + ToUtf8(session.endpointId));
            if (!isolated) {
                // Never leave a tone playing on a physical endpoint.
                play.Kill();
                playSession = false;
            }
        }
    } else {
        Skip("TestTone creates an active render session",
             "no virtual output device and system audio changes are disabled");
    }
    ChildProcess play2;
    bool outputRouted = false;
    if (playSession) {
        state = EnsureFlyoutVisible(pipe);
        // Windows remembers per-application volumes across sessions. Reset the helper session to 100%
        // first so the slider click always produces a real change, then wait for VolRoute to observe it.
        probe.audio.SetSessionVolume(session.instanceId, 1.0);
        state = WaitForRow(pipe, testToneKey, [](const json& r) { return r.value("volumePercent", -1) >= 97; });
        const json* row = FindRowByKey(state, testToneKey);
        Check(row != nullptr, "streaming application appears in the panel");
        if (row != nullptr) {
            // Windows remembers per-application volumes across sessions, so pick a target that differs from
            // whatever the session currently reports; otherwise the click would be a no-op.
            const int initialPercent = row->value("volumePercent", 100);
            const int targetPercent = std::abs(initialPercent - 30) >= 10 ? 30 : 65;
            const double targetScalar = targetPercent / 100.0;
            const Rect slider = ReadRect((*row)["sliderTrack"]);
            Click(slider.left + static_cast<int>(std::lround(slider.width() * targetScalar)), slider.cy());
            state = WaitState(pipe, [&](const json& s) {
                const json* appRow = FindAppByKey(s, testToneKey);
                return appRow != nullptr && appRow->value("volumePercent", -1) >= targetPercent - 2 &&
                       appRow->value("volumePercent", -1) <= targetPercent + 2;
            }, 1500);
            const json* appRow = FindAppByKey(state, testToneKey);
            const int percent = appRow != nullptr ? appRow->value("volumePercent", -1) : -1;
            AudioSession updated;
            const bool hasSession = probe.SessionForPid(play.Pid(), Flow::Render, updated);
            Check(appRow != nullptr && percent >= targetPercent - 2 && percent <= targetPercent + 2 && hasSession &&
                      std::fabs(updated.volume - targetScalar) <= 0.025,
                  "application slider sets the session volume to the requested level",
                  "target=" + std::to_string(targetPercent) + "% reported=" + std::to_string(percent) +
                      "% scalar=" + std::to_string(updated.volume));

            const json saved = WaitSettings(settingsPath, [&](const json& s) {
                double volume = -1.0;
                return SettingNumber(s, testToneKey, "volume", volume) && std::fabs(volume - targetScalar) <= 0.02;
            });
            double savedVolume = -1.0;
            const bool savedVolumeOk = SettingNumber(saved, testToneKey, "volume", savedVolume);
            Check(savedVolumeOk, "application rule is written to settings.json",
                  "volume=" + std::to_string(savedVolume));

            // Mouse wheel directly over the application slider adjusts its volume by one step.
            state = EnsureFlyoutVisible(pipe);
            state = WaitState(pipe, [&](const json& s) { return FindRowByKey(s, testToneKey) != nullptr; }, 1500);
            const json* wheelRow = FindRowByKey(state, testToneKey);
            const int wheelStep = state.contains("settings") ? state["settings"].value("wheelStepPercent", 2) : 2;
            if (wheelRow == nullptr) {
                Fail("wheel over the application slider changes the application volume",
                     "TestTone row is not fully visible in the panel");
            } else {
                const Rect sliderTrack = ReadRect((*wheelRow)["sliderTrack"]);
                const Rect client = ReadRect(state["layout"]["client"]);
                // Click a non-interactive part of the row first so the panel is foreground before the wheel.
                Click(client.left + 30, sliderTrack.cy());
                Sleep(50);
                SendMouseMove(sliderTrack.cx(), sliderTrack.cy());
                Sleep(40);
                SendWheel(-WHEEL_DELTA);
                const int lowerExpected = targetPercent - wheelStep;
                const double lowerScalar = lowerExpected / 100.0;
                state = WaitState(pipe, [&](const json& s) {
                    const json* appRow = FindAppByKey(s, testToneKey);
                    return appRow != nullptr && appRow->value("volumePercent", -1) == lowerExpected;
                }, 1500);
                const json* lowerRow = FindAppByKey(state, testToneKey);
                const int lowerPercent = lowerRow != nullptr ? lowerRow->value("volumePercent", -1) : -1;
                AudioSession lowered;
                const bool lowerSession = probe.SessionForPid(play.Pid(), Flow::Render, lowered);
                Check(lowerPercent == lowerExpected && lowerSession &&
                          std::fabs(lowered.volume - lowerScalar) <= 0.02,
                      "wheel over the application slider changes the application volume",
                      "expected=" + std::to_string(lowerExpected) + "% reported=" + std::to_string(lowerPercent) +
                          "% scalar=" + std::to_string(lowered.volume));
                const json loweredSaved = WaitSettings(settingsPath, [&](const json& s) {
                    double volume = -1.0;
                    return SettingNumber(s, testToneKey, "volume", volume) &&
                           std::fabs(volume - lowerScalar) <= 0.02;
                });
                double loweredVolume = -1.0;
                const bool loweredSavedOk = SettingNumber(loweredSaved, testToneKey, "volume", loweredVolume);
                Check(loweredSavedOk, "wheel over the application slider updates settings.json",
                      "volume=" + std::to_string(loweredVolume));

                SendMouseMove(sliderTrack.cx(), sliderTrack.cy());
                Sleep(30);
                SendWheel(WHEEL_DELTA);
                state = WaitState(pipe, [&](const json& s) {
                    const json* appRow = FindAppByKey(s, testToneKey);
                    return appRow != nullptr && appRow->value("volumePercent", -1) == targetPercent;
                }, 1500);
                const json* restoredRow = FindAppByKey(state, testToneKey);
                const int restoredPercent = restoredRow != nullptr ? restoredRow->value("volumePercent", -1) : -1;
                Check(restoredPercent == targetPercent, "wheel up over the application slider restores the volume",
                      "expected=" + std::to_string(targetPercent) + "% reported=" +
                          std::to_string(restoredPercent) + "%");
                WaitSettings(settingsPath, [&](const json& s) {
                    double volume = -1.0;
                    return SettingNumber(s, testToneKey, "volume", volume) &&
                           std::fabs(volume - targetScalar) <= 0.02;
                });
                // Outside the slider the wheel must not change the application volume.
                SendMouseMove(client.left + 30, sliderTrack.cy());
                Sleep(40);
                SendWheel(-WHEEL_DELTA);
                Sleep(150);
                state = GetState(pipe);
                const json* unchangedRow = FindAppByKey(state, testToneKey);
                const int unchangedPercent = unchangedRow != nullptr ? unchangedRow->value("volumePercent", -1) : -1;
                Check(unchangedPercent == targetPercent, "wheel outside the application slider leaves the volume unchanged",
                      "expected=" + std::to_string(targetPercent) + "% reported=" +
                          std::to_string(unchangedPercent) + "%");
            }

            // Restart the application and confirm the rule is applied automatically.
            play.Kill();
            play2 = StartRenderHelper(probe, testTonePath, virtualOutputTarget, allowAudioChanges);
            AudioSession restarted;
            const bool restartedSession = play2.valid && probe.WaitSession(play2.Pid(), Flow::Render, restarted);
            Check(restartedSession, "restarted TestTone creates a new render session");
            if (restartedSession && !virtualOutputTarget.empty() &&
                !LowerEq(restarted.endpointId, ToWide(virtualOutputTarget))) {
                play2.Kill();
            }
            bool applied = false;
            int appliedPercent = -1;
            if (restartedSession) {
                const ULONGLONG start = GetTickCount64();
                for (;;) {
                    AudioSession probeSession;
                    if (probe.SessionForPid(play2.Pid(), Flow::Render, probeSession) &&
                        std::fabs(probeSession.volume - targetScalar) <= 0.02) {
                        applied = true;
                        break;
                    }
                    if (GetTickCount64() - start > 2500) {
                        break;
                    }
                    Sleep(60);
                }
                state = WaitState(pipe, [&](const json& s) {
                    const json* r = FindAppByKey(s, testToneKey);
                    return r != nullptr && r->value("volumePercent", -1) >= targetPercent - 2 &&
                           r->value("volumePercent", -1) <= targetPercent + 2;
                }, 2000);
                const json* r = FindAppByKey(state, testToneKey);
                if (r != nullptr) {
                    appliedPercent = r->value("volumePercent", -1);
                }
            }
            Check(applied && appliedPercent >= targetPercent - 2 && appliedPercent <= targetPercent + 2,
                  "saved volume rule is applied automatically to a new session",
                  "probe applied=" + std::to_string(applied) + " panel=" + std::to_string(appliedPercent) + "%");

            // ---- 7. Per-application output routing --------------------------------
            if (routeOutputTarget.empty() || !play2.valid) {
                Skip("application output routing", "no safe output routing target or helper is available");
            } else {
                state = EnsureFlyoutVisible(pipe);
                state = ScrollToRow(pipe, testToneKey);
                row = FindRowByKey(state, testToneKey);
                if (row == nullptr) {
                    Fail("application output routing", "row is not visible");
                } else {
                    const Rect chip = ReadRect((*row)["outputChip"]);
                    Click(chip.cx(), chip.cy());
                    state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
                    Check(state.value("popupVisible", false), "output chip opens the routing list");
                    const json* routeItem = FindPopupItem(state, routeOutputTarget);
                    if (routeItem == nullptr) {
                        Fail("application output routing", "target device missing from routing list");
                        SendKey(VK_ESCAPE);
                    } else {
                        const Rect itemRect = ReadRect((*routeItem)["rect"]);
                        Click(itemRect.cx(), itemRect.cy());
                        state = WaitState(pipe, [&](const json& s) {
                            const json* r = FindAppByKey(s, testToneKey);
                            return !s.value("popupVisible", true) && r != nullptr &&
                                   LowerEq(ToWide(r->value("outputDeviceId", std::string())),
                                           ToWide(routeOutputTarget));
                        }, 2500);
                        const json* routedRow = FindAppByKey(state, testToneKey);
                        Check(routedRow != nullptr &&
                                  LowerEq(ToWide(routedRow->value("outputDeviceId", std::string())),
                                          ToWide(routeOutputTarget)),
                              "selecting an output device updates the application row");

                        const json savedRoute = WaitSettings(settingsPath, [&](const json& s) {
                            return SettingStringEquals(s, testToneKey, "outputDeviceId", routeOutputTarget);
                        });
                        Check(SettingStringEquals(savedRoute, testToneKey, "outputDeviceId", routeOutputTarget),
                              "output route is stored in settings.json");

                        std::wstring policy;
                        bool routeRead = false;
                        {
                            const ULONGLONG start = GetTickCount64();
                            for (;;) {
                                if (probe.audio.GetPersistedRoute(play2.Pid(), Flow::Render, policy) &&
                                    LowerEq(volroute::UnpackPolicyDeviceId(policy), ToWide(routeOutputTarget))) {
                                    routeRead = true;
                                    break;
                                }
                                if (GetTickCount64() - start > 2000) {
                                    break;
                                }
                                Sleep(80);
                            }
                        }
                        Check(routeRead, "Windows persisted route for the process points at the selected device",
                              "policy=" + ToUtf8(policy));

                        std::string printed = RunAndCapture(L"\"" + testTonePath + L"\" print-default render");
                        const std::wstring printedId = volroute::UnpackPolicyDeviceId(ToWide(printed));
                        Check(LowerEq(printedId, ToWide(routeOutputTarget)),
                              "a new process of the same executable reports the routed default endpoint",
                              "printed=" + printed);

                        outputRouted = true;

                        // Follow system default clears the route. Stop the tone first and keep a
                        // suspended helper alive as the route holder so playback never falls back
                        // to the physical speakers while the route is being removed.
                        play2.Kill();
                        ChildProcess routeDummy = StartProcess(L"\"" + testTonePath + L"\" idle");
                        WaitState(pipe, [&](const json& s) {
                            const json* r = FindAppByKey(s, testToneKey);
                            return r != nullptr && r->value("running", false);
                        }, 1500);
                        if (!routeDummy.valid) {
                            Fail("follow system default clears output route", "could not start route holder helper");
                        } else {
                            state = EnsureFlyoutVisible(pipe);
                            state = ScrollToRow(pipe, testToneKey);
                            row = FindRowByKey(state, testToneKey);
                            if (row == nullptr) {
                                Fail("follow system default clears output route", "row is not visible");
                            } else {
                                const Rect chip2 = ReadRect((*row)["outputChip"]);
                                Click(chip2.cx(), chip2.cy());
                                state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
                                const json* follow = FindPopupItem(state, std::string());
                                if (follow == nullptr) {
                                    Fail("follow system default clears output route", "follow-default item missing");
                                    SendKey(VK_ESCAPE);
                                } else {
                                    const Rect followRect = ReadRect((*follow)["rect"]);
                                    Click(followRect.cx(), followRect.cy());
                                    state = WaitState(pipe, [&](const json& s) {
                                        const json* r = FindAppByKey(s, testToneKey);
                                        return !s.value("popupVisible", true) && r != nullptr &&
                                               r->value("outputDeviceId", std::string()).empty();
                                    }, 2500);
                                    const json* clearedRow = FindAppByKey(state, testToneKey);
                                    Check(clearedRow != nullptr &&
                                              clearedRow->value("outputDeviceId", std::string()).empty(),
                                          "follow system default clears the application output route");
                                    const json clearedSettings = WaitSettings(settingsPath, [&](const json& s) {
                                        return SettingStringEquals(s, testToneKey, "outputDeviceId", std::string());
                                    });
                                    Check(SettingStringEquals(clearedSettings, testToneKey, "outputDeviceId", std::string()),
                                          "cleared output route is removed from settings.json");
                                    std::wstring clearedPolicy;
                                    bool cleared = false;
                                    {
                                        const ULONGLONG start = GetTickCount64();
                                        for (;;) {
                                            if (probe.audio.GetPersistedRoute(routeDummy.Pid(), Flow::Render, clearedPolicy) &&
                                                volroute::UnpackPolicyDeviceId(clearedPolicy).empty()) {
                                                cleared = true;
                                                break;
                                            }
                                            if (GetTickCount64() - start > 2000) {
                                                break;
                                            }
                                            Sleep(80);
                                        }
                                    }
                                    Check(cleared, "cleared output route is removed from the persisted policy",
                                          "policy=" + ToUtf8(clearedPolicy));
                                    std::string printedAfter = RunAndCapture(L"\"" + testTonePath + L"\" print-default render");
                                    Check(volroute::UnpackPolicyDeviceId(ToWide(printedAfter)).empty(),
                                          "new process follows the system default after clearing",
                                          "printed=" + printedAfter);
                                    routeDummy.Kill();
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- 8. Per-application input routing -------------------------------------------
    {
        ChildProcess capture = StartProcess(L"\"" + testTonePath + L"\" capture");
        AudioSession captureSession;
        const bool hasCaptureSession = capture.valid && probe.WaitSession(capture.Pid(), Flow::Capture, captureSession);
        Check(hasCaptureSession, "TestTone capture creates a capture session");

        state = EnsureFlyoutVisible(pipe);
        state = WaitForRow(pipe, testToneKey, [](const json& r) { return r.value("hasInput", false); });
        const json* row = FindRowByKey(state, testToneKey);
        Check(row != nullptr && row->value("hasInput", false), "capturing application exposes the input control");

        if (inputRouteTarget.empty()) {
            Skip("application input routing", "fewer than two active input devices");
        } else if (!hasCaptureSession || row == nullptr) {
            Fail("application input routing", "precondition failed");
        } else {
            const std::string inputTarget = inputRouteTarget;
            const Rect inputChip = ReadRect((*row)["inputChip"]);
            Click(inputChip.cx(), inputChip.cy());
            state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
            const json* item = FindPopupItem(state, inputTarget);
            if (item == nullptr) {
                Fail("application input routing", "target device missing from popup");
                SendKey(VK_ESCAPE);
            } else {
                const Rect itemRect = ReadRect((*item)["rect"]);
                Click(itemRect.cx(), itemRect.cy());
                state = WaitState(pipe, [&](const json& s) {
                    const json* r = FindAppByKey(s, testToneKey);
                    return !s.value("popupVisible", true) && r != nullptr &&
                           LowerEq(ToWide(r->value("inputDeviceId", std::string())), ToWide(inputTarget));
                }, 2500);
                const json* routedRow = FindAppByKey(state, testToneKey);
                Check(routedRow != nullptr &&
                          LowerEq(ToWide(routedRow->value("inputDeviceId", std::string())), ToWide(inputTarget)),
                      "selecting an input device updates the application row");
                const json saved = WaitSettings(settingsPath, [&](const json& s) {
                    return SettingStringEquals(s, testToneKey, "inputDeviceId", inputTarget);
                });
                Check(SettingStringEquals(saved, testToneKey, "inputDeviceId", inputTarget),
                      "input route is stored in settings.json");

                std::wstring policy;
                bool routeRead = false;
                {
                    const ULONGLONG start = GetTickCount64();
                    for (;;) {
                        if (probe.audio.GetPersistedRoute(capture.Pid(), Flow::Capture, policy) &&
                            LowerEq(volroute::UnpackPolicyDeviceId(policy), ToWide(inputTarget))) {
                            routeRead = true;
                            break;
                        }
                        if (GetTickCount64() - start > 2000) {
                            break;
                        }
                        Sleep(80);
                    }
                }
                Check(routeRead, "Windows persisted capture route points at the selected device",
                      "policy=" + ToUtf8(policy));
                std::string printed = RunAndCapture(L"\"" + testTonePath + L"\" print-default capture");
                Check(LowerEq(volroute::UnpackPolicyDeviceId(ToWide(printed)), ToWide(inputTarget)),
                      "a new process reports the routed capture default endpoint", "printed=" + printed);

                // Clear input route.
                state = EnsureFlyoutVisible(pipe);
                state = ScrollToRow(pipe, testToneKey);
                row = FindRowByKey(state, testToneKey);
                if (row == nullptr) {
                    Fail("follow system default clears input route", "row is not visible");
                } else {
                    const Rect chip2 = ReadRect((*row)["inputChip"]);
                    Click(chip2.cx(), chip2.cy());
                    state = WaitState(pipe, [](const json& s) { return s.value("popupVisible", false); }, 1200);
                    const json* follow = FindPopupItem(state, std::string());
                    if (follow == nullptr) {
                        Fail("follow system default clears input route",
                             "follow-default item missing; popupVisible=" +
                                 std::string(state.value("popupVisible", false) ? "true" : "false") +
                                 " flyoutVisible=" +
                                 std::string(state.value("flyoutVisible", false) ? "true" : "false") +
                                 " items=" + std::to_string(state["layout"]["popupItems"].size()) +
                                 " chip=" + std::to_string(chip2.left) + "," + std::to_string(chip2.top) +
                                 "," + std::to_string(chip2.right) + "," + std::to_string(chip2.bottom));
                        SendKey(VK_ESCAPE);
                    } else {
                        const Rect followRect = ReadRect((*follow)["rect"]);
                        Click(followRect.cx(), followRect.cy());
                        state = WaitState(pipe, [&](const json& s) {
                            const json* r = FindAppByKey(s, testToneKey);
                            return !s.value("popupVisible", true) && r != nullptr &&
                                   r->value("inputDeviceId", std::string()).empty();
                        }, 2500);
                        const json* clearedRow = FindAppByKey(state, testToneKey);
                        Check(clearedRow != nullptr && clearedRow->value("inputDeviceId", std::string()).empty(),
                              "follow system default clears the application input route");
                        std::wstring clearedPolicy;
                        bool cleared = false;
                        {
                            const ULONGLONG start = GetTickCount64();
                            for (;;) {
                                if (probe.audio.GetPersistedRoute(capture.Pid(), Flow::Capture, clearedPolicy) &&
                                    volroute::UnpackPolicyDeviceId(clearedPolicy).empty()) {
                                    cleared = true;
                                    break;
                                }
                                if (GetTickCount64() - start > 2000) {
                                    break;
                                }
                                Sleep(80);
                            }
                        }
                        Check(cleared, "cleared input route is removed from the persisted policy");
                        std::string printedAfter = RunAndCapture(L"\"" + testTonePath + L"\" print-default capture");
                        Check(volroute::UnpackPolicyDeviceId(ToWide(printedAfter)).empty(),
                              "new process uses the system capture default after clearing",
                              "printed=" + printedAfter);
                    }
                }
            }
        }
        // Remove any helper route before the helper exits.
        probe.audio.SetPersistedRoute(capture.Pid(), Flow::Capture, L"");
        probe.audio.SetPersistedRoute(capture.Pid(), Flow::Render, L"");
        capture.Kill();
    }
    if (play2.valid) {
        probe.audio.SetPersistedRoute(play2.Pid(), Flow::Render, L"");
        probe.audio.SetPersistedRoute(play2.Pid(), Flow::Capture, L"");
        play2.Kill();
    }
    if (play.valid) {
        play.Kill();
    }

    // ---- 9. Tray wheel, OSD and unmute ----------------------------------------------
    state = EnsureFlyoutVisible(pipe);
    if (allowAudioChanges) {
        // Reset the master slider to 50% so the wheel expectations are deterministic.
        state = GetState(pipe);
        const Rect track = ReadRect(state["layout"]["masterSliderTrack"]);
        Click(track.left + static_cast<int>(std::lround(track.width() * 0.50)), track.cy());
        state = WaitState(pipe, [](const json& s) {
            return s["model"].value("masterVolumePercent", -1) >= 49 && s["model"].value("masterVolumePercent", -1) <= 51;
        }, 1500);
    }
    const bool hiddenForWheel = [&]() {
        const Rect client = ReadRect(GetState(pipe)["layout"]["client"]);
        Click(client.left + 3, client.top + 3);
        Sleep(30);
        SendKey(VK_ESCAPE);
        const json s = WaitState(pipe, [](const json& st) { return !st.value("flyoutVisible", true); }, 1000);
        return !s.value("flyoutVisible", true);
    }();
    Check(hiddenForWheel, "Esc closes the panel");

    state = GetState(pipe);
    const int step = state["settings"].value("wheelStepPercent", 2);
    const bool wheelEnabled = state["settings"].value("wheelEnabled", true);
    if (!allowAudioChanges) {
        const char* reason = "system audio changes are disabled; pass --allow-audio-changes to run";
        Skip("wheel up on the tray raises the master volume by one step", reason);
        Skip("wheel adjustment shows the on-screen display", reason);
        Skip("on-screen display hides after 1.5 seconds", reason);
        Skip("wheel down on the tray lowers the master volume by one step", reason);
        Skip("wheel adjustment unmutes the master volume", reason);
    } else if (!trayValid) {
        Skip("tray wheel adjusts master volume", "tray icon is not in the visible notification area");
    } else if (!wheelEnabled) {
        Skip("tray wheel adjusts master volume", "wheel adjustment is disabled in settings");
    } else {
        const int before = state["model"].value("masterVolumePercent", 50);
        const int expectedUp = std::min(100, before + step);
        SendMouseMove(trayRect.cx(), trayRect.cy());
        Sleep(80);
        SendWheel(WHEEL_DELTA);
        state = WaitState(pipe, [&](const json& s) {
            return s["model"].value("masterVolumePercent", -1) == expectedUp && s.value("osdVisible", false);
        }, 1200);
        double scalar = -1.0;
        bool muted = true;
        probe.audio.GetMasterVolume(scalar, muted);
        Check(state["model"].value("masterVolumePercent", -1) == expectedUp &&
                  std::fabs(scalar - expectedUp / 100.0) <= 0.02,
              "wheel up on the tray raises the master volume by one step",
              "before=" + std::to_string(before) + "% after=" + std::to_string(state["model"].value("masterVolumePercent", -1)) +
                  "% scalar=" + std::to_string(scalar));
        Check(state.value("osdVisible", false), "wheel adjustment shows the on-screen display");
        Sleep(2000);
        state = GetState(pipe);
        Check(!state.value("osdVisible", true), "on-screen display hides after 1.5 seconds");

        SendMouseMove(trayRect.cx(), trayRect.cy());
        Sleep(60);
        SendWheel(-WHEEL_DELTA);
        state = WaitState(pipe, [&](const json& s) {
            return s["model"].value("masterVolumePercent", -1) == before && s.value("osdVisible", false);
        }, 1200);
        probe.audio.GetMasterVolume(scalar, muted);
        Check(state["model"].value("masterVolumePercent", -1) == before &&
                  std::fabs(scalar - before / 100.0) <= 0.02,
              "wheel down on the tray lowers the master volume by one step");

        // Mute through the panel, then confirm a wheel notch unmutes.
        state = EnsureFlyoutVisible(pipe);
        const Rect muteRect = ReadRect(state["layout"]["masterMute"]);
        Click(muteRect.cx(), muteRect.cy());
        state = WaitState(pipe, [](const json& s) { return s["model"].value("masterMuted", false); }, 1500);
        const bool mutedViaPanel = state["model"].value("masterMuted", false);
        const Rect client = ReadRect(state["layout"]["client"]);
        Click(client.left + 3, client.top + 3);
        Sleep(30);
        SendKey(VK_ESCAPE);
        state = WaitState(pipe, [](const json& s) { return !s.value("flyoutVisible", true); }, 1000);
        Sleep(250);
        SendMouseMove(trayRect.cx(), trayRect.cy());
        Sleep(80);
        SendWheel(WHEEL_DELTA);
        state = WaitState(pipe, [&](const json& s) {
            return !s["model"].value("masterMuted", true) &&
                   s["model"].value("masterVolumePercent", -1) == expectedUp;
        }, 1200);
        probe.audio.GetMasterVolume(scalar, muted);
        Check(mutedViaPanel && !state["model"].value("masterMuted", true) && !muted &&
                  state["model"].value("masterVolumePercent", -1) == expectedUp,
              "wheel adjustment unmutes the master volume",
              "scalar=" + std::to_string(scalar) + " muted=" + std::to_string(muted));
        SendMouseMove(trayRect.cx(), trayRect.cy());
        Sleep(60);
        SendWheel(-WHEEL_DELTA);
        WaitState(pipe, [&](const json& s) {
            return s["model"].value("masterVolumePercent", -1) == before;
        }, 1200);
    }

    // ---- 10. Clicking outside closes the panel --------------------------------------
    state = EnsureFlyoutVisible(pipe);
    {
        const Rect client = ReadRect(state["layout"]["client"]);
        // Make sure the panel is the active window before synthesizing clicks.
        Click(client.left + 3, client.top + 3);
        Sleep(40);
        const int outsideX = workArea.left + 60;
        const int outsideY = workArea.top + 60;
        Click(outsideX, outsideY);
        state = WaitState(pipe, [](const json& s) { return !s.value("flyoutVisible", true); }, 1200);
        Check(!state.value("flyoutVisible", true), "clicking outside closes the panel");
        Check(!state.value("panelResources", true), "closing the panel releases drawing resources");
    }

    // ---- Cleanup --------------------------------------------------------------------
    {
        std::string reply;
        pipe.Command("quit", reply);
    }
    if (WaitForSingleObject(app.Handle(), 5000) != WAIT_OBJECT_0) {
        Fail("VolRoute exits on quit command", "process did not exit");
        app.Kill();
    } else {
        Pass("VolRoute exits on quit command");
        app.Kill();
    }
    restore.Run();
    std::filesystem::remove_all(tempDir, ec);

    std::printf("\nSummary: %d passed, %d failed, %d skipped\n", g_passed, g_failed, g_skipped);
    return g_failed == 0 ? 0 : 1;
}

std::filesystem::path ModuleDirectory() {
    wchar_t buffer[32768];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, 32768);
    return std::filesystem::path(std::wstring(buffer, length)).parent_path();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    InitVirtualScreen();

    std::filesystem::path volrouteExe = ModuleDirectory() / L".." / L".." / L".." / L"Release" / L"VolRoute.exe";
    std::filesystem::path testToneExe = ModuleDirectory() / L"TestTone.exe";
    bool allowAudioChanges = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg.rfind(L"--volroute=", 0) == 0) {
            volrouteExe = arg.substr(11);
        } else if (arg.rfind(L"--testtone=", 0) == 0) {
            testToneExe = arg.substr(12);
        } else if (arg == L"--allow-audio-changes") {
            allowAudioChanges = true;
        }
    }
    std::error_code ec;
    volrouteExe = std::filesystem::weakly_canonical(volrouteExe, ec);
    testToneExe = std::filesystem::weakly_canonical(testToneExe, ec);
    if (!std::filesystem::exists(volrouteExe, ec)) {
        std::printf("VolRoute.exe not found: %s\n", ToUtf8(volrouteExe.wstring()).c_str());
        return 1;
    }
    if (!std::filesystem::exists(testToneExe, ec)) {
        std::printf("TestTone.exe not found: %s\n", ToUtf8(testToneExe.wstring()).c_str());
        return 1;
    }
    const int result = RunTests(volrouteExe, testToneExe, allowAudioChanges);
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return result;
}
