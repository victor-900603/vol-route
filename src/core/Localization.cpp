#include "core/Localization.h"

#include <windows.h>

#include "core/VolumeCurve.h"

namespace volroute {

namespace {

enum class UiLangId : uint16_t {
    ZhTw = 0x0404,
    En = 0x0409,
};

struct StringEntry {
    Str id;
    const wchar_t* zhTw;
    const wchar_t* en;
};

constexpr StringEntry kStrings[] = {
#define VOLROUTE_STR_ENTRY(name, zhTw, en) {Str::name, zhTw, en},
#include "core/StringTable.inc"
#undef VOLROUTE_STR_ENTRY
};

bool IsTraditionalChinese(uint16_t langId) {
    // LANG_CHINESE with TAIWAN, HONG KONG or MACAU sublanguage.
    const uint16_t primary = langId & 0x03FF;
    const uint16_t sub = langId >> 10;
    return primary == 0x04 && (sub == 0x01 || sub == 0x03 || sub == 0x05);
}

}  // namespace

ResolvedLanguage ResolveLanguage(Language preference, uint16_t userUiLangId) {
    switch (preference) {
        case Language::ZhTw:
            return ResolvedLanguage::ZhTw;
        case Language::En:
            return ResolvedLanguage::En;
        case Language::System:
        default:
            return IsTraditionalChinese(userUiLangId) ? ResolvedLanguage::ZhTw : ResolvedLanguage::En;
    }
}

ResolvedLanguage CurrentLanguage(Language preference) {
    return ResolveLanguage(preference, static_cast<uint16_t>(GetUserDefaultUILanguage()));
}

const wchar_t* Translate(Str id, ResolvedLanguage language) {
    for (const StringEntry& entry : kStrings) {
        if (entry.id == id) {
            return language == ResolvedLanguage::ZhTw ? entry.zhTw : entry.en;
        }
    }
    return L"";
}

std::wstring FormatMasterVolumeTooltip(int percent, bool muted, ResolvedLanguage language) {
    if (IsMasterMuted(percent, muted)) {
        return Translate(Str::MutedTooltip, language);
    }
    return std::wstring(Translate(Str::MasterVolumeTooltipPrefix, language)) + std::to_wstring(percent) + L"%";
}

std::wstring FormatChipLabel(Str prefix, const std::wstring& deviceName, ResolvedLanguage language) {
    return std::wstring(Translate(prefix, language)) + deviceName;
}

}  // namespace volroute
