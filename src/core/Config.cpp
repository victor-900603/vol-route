#include "core/Config.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <utility>

#include <nlohmann/json.hpp>

#include "core/Text.h"

namespace volroute {

namespace {

using json = nlohmann::json;

constexpr int kConfigVersion = 1;

const char* LanguageToString(Language language) {
    switch (language) {
        case Language::ZhTw:
            return "zh-TW";
        case Language::En:
            return "en";
        case Language::System:
        default:
            return "system";
    }
}

Language LanguageFromString(const std::string& value) {
    if (value == "zh-TW") {
        return Language::ZhTw;
    }
    if (value == "en") {
        return Language::En;
    }
    return Language::System;
}

ThemePreference ThemeFromInt(int value) {
    switch (value) {
        case 1:
            return ThemePreference::Light;
        case 2:
            return ThemePreference::Dark;
        default:
            return ThemePreference::System;
    }
}

}  // namespace

std::wstring MakeAppKey(std::wstring_view exePath) {
    return ToLowerInvariant(exePath);
}

ConfigStore::ConfigStore(std::filesystem::path filePath) : m_path(std::move(filePath)) {}

bool ConfigStore::Load() {
    std::ifstream stream(m_path, std::ios::binary);
    if (!stream) {
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();

    Settings settings;
    std::map<std::wstring, AppRule> rules;
    if (!Deserialize(buffer.str(), settings, rules)) {
        return false;
    }
    m_settings = settings;
    m_rules = std::move(rules);
    return true;
}

bool ConfigStore::Save() const {
    std::error_code ec;
    const std::filesystem::path parent = m_path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return false;
        }
    }

    const std::string payload = Serialize(m_settings, m_rules);
    std::filesystem::path tempPath = m_path;
    tempPath += L".tmp";

    {
        std::ofstream stream(tempPath, std::ios::binary | std::ios::trunc);
        if (!stream) {
            return false;
        }
        stream.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        stream.flush();
        if (!stream) {
            stream.close();
            DeleteFileW(tempPath.c_str());
            return false;
        }
    }

    if (!MoveFileExW(tempPath.c_str(), m_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tempPath.c_str());
        return false;
    }
    return true;
}

std::string ConfigStore::Serialize(const Settings& settings, const std::map<std::wstring, AppRule>& rules) {
    json root = json::object();
    root["version"] = kConfigVersion;

    json settingsJson = json::object();
    settingsJson["language"] = LanguageToString(settings.language);
    settingsJson["wheelEnabled"] = settings.wheelEnabled;
    settingsJson["wheelStepPercent"] = std::clamp(settings.wheelStepPercent, 1, 20);
    settingsJson["theme"] = static_cast<int>(settings.theme);
    root["settings"] = std::move(settingsJson);

    json appsJson = json::object();
    for (const auto& [key, rule] : rules) {
        if (rule.Empty()) {
            continue;
        }
        json ruleJson = json::object();
        if (rule.volume.has_value()) {
            ruleJson["volume"] = std::clamp(*rule.volume, 0.0, 1.0);
        }
        if (rule.muted.has_value()) {
            ruleJson["muted"] = *rule.muted;
        }
        if (!rule.outputDeviceId.empty()) {
            ruleJson["outputDeviceId"] = WideToUtf8(rule.outputDeviceId);
        }
        if (!rule.inputDeviceId.empty()) {
            ruleJson["inputDeviceId"] = WideToUtf8(rule.inputDeviceId);
        }
        appsJson[WideToUtf8(key)] = std::move(ruleJson);
    }
    root["apps"] = std::move(appsJson);
    return root.dump(2) + "\n";
}

bool ConfigStore::Deserialize(std::string_view jsonText, Settings& settings, std::map<std::wstring, AppRule>& rules) {
    const json root = json::parse(jsonText.begin(), jsonText.end(), nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return false;
    }

    Settings parsedSettings;
    const auto settingsIt = root.find("settings");
    if (settingsIt != root.end()) {
        if (!settingsIt->is_object()) {
            return false;
        }
        const json& settingsJson = *settingsIt;
        if (const auto it = settingsJson.find("language"); it != settingsJson.end()) {
            if (!it->is_string()) {
                return false;
            }
            parsedSettings.language = LanguageFromString(it->get<std::string>());
        }
        if (const auto it = settingsJson.find("wheelEnabled"); it != settingsJson.end()) {
            if (!it->is_boolean()) {
                return false;
            }
            parsedSettings.wheelEnabled = it->get<bool>();
        }
        if (const auto it = settingsJson.find("wheelStepPercent"); it != settingsJson.end()) {
            if (!it->is_number_integer()) {
                return false;
            }
            parsedSettings.wheelStepPercent = std::clamp(it->get<int>(), 1, 20);
        }
        if (const auto it = settingsJson.find("theme"); it != settingsJson.end()) {
            if (!it->is_number_integer()) {
                return false;
            }
            parsedSettings.theme = ThemeFromInt(it->get<int>());
        }
    }

    std::map<std::wstring, AppRule> parsedRules;
    const auto appsIt = root.find("apps");
    if (appsIt != root.end()) {
        if (!appsIt->is_object()) {
            return false;
        }
        for (const auto& [key, value] : appsIt->items()) {
            if (!value.is_object()) {
                return false;
            }
            AppRule rule;
            const auto volumeIt = value.find("volume");
            if (volumeIt != value.end()) {
                if (!volumeIt->is_number()) {
                    return false;
                }
                const double volume = volumeIt->get<double>();
                if (!std::isfinite(volume)) {
                    return false;
                }
                rule.volume = std::clamp(volume, 0.0, 1.0);
            }
            const auto mutedIt = value.find("muted");
            if (mutedIt != value.end()) {
                if (!mutedIt->is_boolean()) {
                    return false;
                }
                rule.muted = mutedIt->get<bool>();
            }
            for (const auto& [field, target] :
                 {std::pair<const char*, std::wstring*>("outputDeviceId", &rule.outputDeviceId),
                  std::pair<const char*, std::wstring*>("inputDeviceId", &rule.inputDeviceId)}) {
                const auto it = value.find(field);
                if (it == value.end()) {
                    continue;
                }
                if (!it->is_string()) {
                    return false;
                }
                *target = Utf8ToWide(it->get<std::string>());
            }
            if (rule.Empty()) {
                continue;
            }
            parsedRules[MakeAppKey(Utf8ToWide(key))] = std::move(rule);
        }
    }

    settings = std::move(parsedSettings);
    rules = std::move(parsedRules);
    return true;
}

std::optional<AppRule> ConfigStore::FindRule(const std::wstring& key) const {
    const auto it = m_rules.find(key);
    if (it == m_rules.end()) {
        return std::nullopt;
    }
    return it->second;
}

void ConfigStore::SetRule(const std::wstring& key, const AppRule& rule) {
    if (rule.Empty()) {
        m_rules.erase(key);
        return;
    }
    m_rules[key] = rule;
}

}  // namespace volroute
