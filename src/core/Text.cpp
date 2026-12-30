#include "core/Text.h"

#include <windows.h>

#include <cwctype>

namespace volroute {

std::wstring Utf8ToWide(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    return result;
}

std::string WideToUtf8(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr, nullptr);
    return result;
}

std::wstring ToLowerInvariant(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    std::wstring result(text);
    LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, result.data(), static_cast<int>(result.size()),
                  result.data(), static_cast<int>(result.size()), nullptr, nullptr, 0);
    return result;
}

std::wstring Trim(std::wstring_view text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::iswspace(text[begin]) != 0) {
        ++begin;
    }
    while (end > begin && std::iswspace(text[end - 1]) != 0) {
        --end;
    }
    return std::wstring(text.substr(begin, end - begin));
}

std::wstring FileNameFromPath(std::wstring_view path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring_view::npos ? std::wstring(path) : std::wstring(path.substr(pos + 1));
}

std::wstring FileStemFromPath(std::wstring_view path) {
    std::wstring name = FileNameFromPath(path);
    const size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0) {
        name.resize(dot);
    }
    return name;
}

}  // namespace volroute
