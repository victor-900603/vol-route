#include <objbase.h>
#include <windows.h>

#include <string>

#include "app/App.h"
#include "app/AppMessages.h"

namespace {

std::wstring ParsePipeName(const std::wstring& commandLine) {
    const std::wstring token = L"--e2e-pipe=";
    const std::size_t pos = commandLine.find(token);
    if (pos == std::wstring::npos) {
        return std::wstring();
    }
    const std::size_t start = pos + token.size();
    if (start < commandLine.size() && commandLine[start] == L'"') {
        const std::size_t end = commandLine.find(L'"', start + 1);
        return commandLine.substr(start + 1, end == std::wstring::npos ? std::wstring::npos : end - start - 1);
    }
    const std::size_t end = commandLine.find_first_of(L" \t", start);
    return commandLine.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const std::wstring pipeName = ParsePipeName(GetCommandLineW());

    HANDLE singleInstance = CreateMutexW(nullptr, TRUE, L"Local\\VolRoute.SingleInstance");
    if (singleInstance != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        const HWND existing = volroute::App::FindExistingInstance();
        if (existing != nullptr) {
            PostMessageW(existing, volroute::messages::kShowPanel, 0, 0);
        }
        CloseHandle(singleInstance);
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
        return 0;
    }

    int exitCode = 1;
    {
        volroute::App app(instance);
        if (app.Initialize(pipeName)) {
            exitCode = app.Run();
        }
    }
    if (singleInstance != nullptr) {
        CloseHandle(singleInstance);
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return exitCode;
}
