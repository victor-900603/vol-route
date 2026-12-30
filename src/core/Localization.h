#pragma once

#include <cstdint>
#include <string>

namespace volroute {

enum class Language {
    System = 0,
    ZhTw = 1,
    En = 2,
};

// Resolved languages; System is never returned by ResolveLanguage.
enum class ResolvedLanguage {
    ZhTw = 0,
    En = 1,
};

enum class Str {
#define VOLROUTE_STR_ENTRY(name, zhTw, en) name,
#include "core/StringTable.inc"
#undef VOLROUTE_STR_ENTRY
};

// Maps a language preference plus the Windows user UI language id to the language used
// for display. Traditional Chinese locales (zh-TW, zh-HK, zh-MO) map to ZhTw; all other
// languages map to English.
ResolvedLanguage ResolveLanguage(Language preference, uint16_t userUiLangId);
ResolvedLanguage CurrentLanguage(Language preference);

const wchar_t* Translate(Str id, ResolvedLanguage language);

// "VolRoute - 主音量 40%" / "VolRoute - Master volume 40%"
std::wstring FormatMasterVolumeTooltip(int percent, bool muted, ResolvedLanguage language);

// "輸出：<device>" / "Output: <device>"
std::wstring FormatChipLabel(Str prefix, const std::wstring& deviceName, ResolvedLanguage language);

}  // namespace volroute
