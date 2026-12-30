#include "platform/Processes.h"

#include <windows.h>

#include <tlhelp32.h>

#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include "core/Text.h"

namespace volroute {

std::wstring QueryProcessImagePath(uint32_t pid) {
    if (pid == 0) {
        return {};
    }
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        return {};
    }
    std::wstring buffer(32768, L'\0');
    DWORD size = static_cast<DWORD>(buffer.size());
    std::wstring result;
    if (QueryFullProcessImageNameW(process, 0, buffer.data(), &size) != FALSE) {
        result.assign(buffer.data(), size);
    }
    CloseHandle(process);
    return result;
}

std::vector<ProcessEntry> SnapshotProcesses() {
    std::vector<ProcessEntry> entries;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return entries;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry) != FALSE) {
        do {
            if (entry.th32ProcessID == 0) {
                continue;
            }
            std::wstring path = QueryProcessImagePath(entry.th32ProcessID);
            if (!path.empty()) {
                entries.push_back(ProcessEntry{entry.th32ProcessID, std::move(path)});
            }
        } while (Process32NextW(snapshot, &entry) != FALSE);
    }
    CloseHandle(snapshot);
    return entries;
}

std::wstring QueryFileDescription(const std::wstring& exePath) {
    if (exePath.empty()) {
        return {};
    }
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(exePath.c_str(), &ignored);
    if (size == 0) {
        return {};
    }
    std::vector<BYTE> data(size);
    if (GetFileVersionInfoW(exePath.c_str(), 0, size, data.data()) == FALSE) {
        return {};
    }
    struct Translation {
        WORD language;
        WORD codePage;
    };
    Translation* translations = nullptr;
    UINT translationBytes = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translations),
                       &translationBytes) == FALSE ||
        translations == nullptr || translationBytes < sizeof(Translation)) {
        return {};
    }
    const size_t count = translationBytes / sizeof(Translation);
    for (size_t i = 0; i < count; ++i) {
        wchar_t query[96];
        swprintf_s(query, L"\\StringFileInfo\\%04x%04x\\FileDescription", translations[i].language,
                   translations[i].codePage);
        wchar_t* description = nullptr;
        UINT descriptionChars = 0;
        if (VerQueryValueW(data.data(), query, reinterpret_cast<void**>(&description), &descriptionChars) == FALSE ||
            description == nullptr || descriptionChars == 0) {
            continue;
        }
        std::wstring text = Trim(std::wstring_view(description, descriptionChars));
        if (!text.empty()) {
            return text;
        }
    }
    return {};
}

std::set<std::wstring> ReadRecentMicrophoneApps() {
    std::set<std::wstring> result;
    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore"
                      L"\\microphone\\NonPackaged",
                      0, KEY_READ, &root) != ERROR_SUCCESS ||
        root == nullptr) {
        return result;
    }
    for (DWORD index = 0;; ++index) {
        wchar_t name[1024];
        DWORD nameLength = static_cast<DWORD>(std::size(name));
        const LSTATUS status = RegEnumKeyExW(root, index, name, &nameLength, nullptr, nullptr, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (status != ERROR_SUCCESS) {
            continue;
        }
        std::wstring path(name, nameLength);
        for (wchar_t& character : path) {
            if (character == L'#') {
                character = L'\\';
            }
        }
        if (!path.empty()) {
            result.insert(ToLowerInvariant(path));
        }
    }
    RegCloseKey(root);
    return result;
}

}  // namespace volroute
