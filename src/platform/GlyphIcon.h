#pragma once

#include <windows.h>

namespace volroute {

// Renders a single glyph from the system icon font (Segoe Fluent Icons, falling back to
// Segoe MDL2 Assets) into a 32-bit alpha icon. The caller owns the returned HICON.
HICON RenderGlyphIcon(wchar_t glyph, int sizePx, COLORREF color);

// Name of the icon font available on this system.
const wchar_t* GlyphFontFamily();

}  // namespace volroute
