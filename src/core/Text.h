#pragma once

#include <string>
#include <string_view>

namespace volroute {

std::wstring Utf8ToWide(std::string_view text);
std::string WideToUtf8(std::wstring_view text);

// Locale-independent lowercase conversion used for comparing file paths.
std::wstring ToLowerInvariant(std::wstring_view text);

std::wstring Trim(std::wstring_view text);
std::wstring FileNameFromPath(std::wstring_view path);
std::wstring FileStemFromPath(std::wstring_view path);

}  // namespace volroute
