#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "core/Localization.h"

namespace volroute {

// Per-application preferences keyed by the lowercased executable path.
struct AppRule {
    std::optional<double> volume;  // 0.0 - 1.0 (WASAPI scalar)
    std::optional<bool> muted;
    std::wstring outputDeviceId;  // Core Audio endpoint id, empty = follow system default
    std::wstring inputDeviceId;   // Core Audio endpoint id, empty = follow system default

    bool Empty() const {
        return !volume.has_value() && !muted.has_value() && outputDeviceId.empty() && inputDeviceId.empty();
    }
};

enum class ThemePreference : int {
    System = 0,
    Light = 1,
    Dark = 2,
};

struct Settings {
    Language language = Language::System;
    bool wheelEnabled = true;
    int wheelStepPercent = 2;
    ThemePreference theme = ThemePreference::System;
};

// Canonical rule key for an executable path (case-insensitive on Windows).
std::wstring MakeAppKey(std::wstring_view exePath);

class ConfigStore {
public:
    explicit ConfigStore(std::filesystem::path filePath);

    // Reads the file into this store. Returns false when the file is missing or invalid;
    // in that case the store keeps its defaults (or previous contents).
    bool Load();

    // Writes to a temporary file next to the target and replaces the target atomically.
    bool Save() const;

    static std::string Serialize(const Settings& settings, const std::map<std::wstring, AppRule>& rules);
    static bool Deserialize(std::string_view json, Settings& settings, std::map<std::wstring, AppRule>& rules);

    const std::filesystem::path& Path() const { return m_path; }
    Settings& GetSettings() { return m_settings; }
    const Settings& GetSettings() const { return m_settings; }
    const std::map<std::wstring, AppRule>& GetRules() const { return m_rules; }

    std::optional<AppRule> FindRule(const std::wstring& key) const;
    // Stores the rule, or removes the entry when the rule has no fields set.
    void SetRule(const std::wstring& key, const AppRule& rule);

private:
    std::filesystem::path m_path;
    Settings m_settings;
    std::map<std::wstring, AppRule> m_rules;
};

}  // namespace volroute
