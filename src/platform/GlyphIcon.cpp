#include "platform/GlyphIcon.h"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <string>

namespace volroute {

namespace {

int CALLBACK FontEnumProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lParam) {
    *reinterpret_cast<bool*>(lParam) = true;
    return 0;
}

bool FontFamilyExists(const wchar_t* family) {
    HDC dc = GetDC(nullptr);
    LOGFONTW filter{};
    filter.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(filter.lfFaceName, family);
    bool found = false;
    EnumFontFamiliesExW(dc, &filter, FontEnumProc, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, dc);
    return found;
}

}  // namespace

const wchar_t* GlyphFontFamily() {
    static const std::wstring family = [] {
        for (const wchar_t* candidate : {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}) {
            if (FontFamilyExists(candidate)) {
                return std::wstring(candidate);
            }
        }
        return std::wstring(L"Segoe MDL2 Assets");
    }();
    return family.c_str();
}

HICON RenderGlyphIcon(wchar_t glyph, int sizePx, COLORREF color) {
    if (sizePx <= 0) {
        return nullptr;
    }
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (dc == nullptr) {
        return nullptr;
    }

    BITMAPINFO bitmapInfo{};
    bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth = sizePx;
    bitmapInfo.bmiHeader.biHeight = -sizePx;  // top-down
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib == nullptr || bits == nullptr) {
        if (dib != nullptr) {
            DeleteObject(dib);
        }
        DeleteDC(dc);
        return nullptr;
    }
    HGDIOBJ oldBitmap = SelectObject(dc, dib);
    std::memset(bits, 0, static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx) * 4);

    // White glyph on black: the intensity becomes the alpha channel of the coloured icon.
    LOGFONTW fontInfo{};
    fontInfo.lfHeight = -sizePx;
    fontInfo.lfWeight = FW_NORMAL;
    fontInfo.lfCharSet = DEFAULT_CHARSET;
    fontInfo.lfOutPrecision = OUT_TT_PRECIS;
    fontInfo.lfQuality = ANTIALIASED_QUALITY;
    wcscpy_s(fontInfo.lfFaceName, GlyphFontFamily());
    HFONT font = CreateFontIndirectW(&fontInfo);
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    const wchar_t text[2] = {glyph, L'\0'};
    RECT rect{0, 0, sizePx, sizePx};
    DrawTextW(dc, text, 1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();

    const int red = static_cast<int>(GetRValue(color));
    const int green = static_cast<int>(GetGValue(color));
    const int blue = static_cast<int>(GetBValue(color));
    BYTE* pixels = static_cast<BYTE*>(bits);
    const int pixelCount = sizePx * sizePx;
    for (int i = 0; i < pixelCount; ++i) {
        BYTE* pixel = pixels + i * 4;  // BGRA
        const int intensity = std::max({static_cast<int>(pixel[0]), static_cast<int>(pixel[1]),
                                        static_cast<int>(pixel[2])});
        pixel[0] = static_cast<BYTE>(blue * intensity / 255);
        pixel[1] = static_cast<BYTE>(green * intensity / 255);
        pixel[2] = static_cast<BYTE>(red * intensity / 255);
        pixel[3] = static_cast<BYTE>(intensity);
    }

    SelectObject(dc, oldFont);
    DeleteObject(font);
    SelectObject(dc, oldBitmap);
    DeleteDC(dc);

    HBITMAP mask = CreateBitmap(sizePx, sizePx, 1, 1, nullptr);
    ICONINFO iconInfo{};
    iconInfo.fIcon = TRUE;
    iconInfo.hbmColor = dib;
    iconInfo.hbmMask = mask;
    HICON icon = CreateIconIndirect(&iconInfo);
    if (mask != nullptr) {
        DeleteObject(mask);
    }
    DeleteObject(dib);
    return icon;
}

}  // namespace volroute
