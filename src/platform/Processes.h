#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace volroute {

struct ProcessEntry {
    uint32_t pid = 0;
    std::wstring exePath;
};

// Full image path of a process, or an empty string when it cannot be opened.
std::wstring QueryProcessImagePath(uint32_t pid);

// All processes whose image path could be resolved (toolhelp snapshot).
std::vector<ProcessEntry> SnapshotProcesses();

// FileDescription from the executable's version resource, or empty when absent.
std::wstring QueryFileDescription(const std::wstring& exePath);

// Lowercased executable paths that Windows records as having used the microphone.
std::set<std::wstring> ReadRecentMicrophoneApps();

}  // namespace volroute
