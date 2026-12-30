#pragma once

#include <windows.h>

namespace volroute {

// Renders a single glyph from the system icon font (Segoe Fluent Icons, falling back to
// Segoe MDL2 Assets) into a 32-bit alpha icon. The caller owns the returned HICON.
HICON RenderGlyphIcon(wchar_t glyph, int sizePx, COLORREF color);

// Renders the VolRoute tray badge: a rounded square with three equalizer bars, crossed out
// while muted. It deliberately differs from the Windows speaker icon to avoid confusion.
// The caller owns the returned HICON.
HICON RenderTrayStatusIcon(bool muted, int sizePx, COLORREF color);

// Name of the icon font available on this system.
const wchar_t* GlyphFontFamily();

}  // namespace volroute
