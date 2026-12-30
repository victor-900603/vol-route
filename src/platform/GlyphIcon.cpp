#include "platform/GlyphIcon.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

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

HICON CreateIconFromIntensity(const BYTE* intensity, int sizePx, COLORREF color) {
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
    DeleteDC(dc);
    if (dib == nullptr || bits == nullptr) {
        if (dib != nullptr) {
            DeleteObject(dib);
        }
        return nullptr;
    }

    const int red = static_cast<int>(GetRValue(color));
    const int green = static_cast<int>(GetGValue(color));
    const int blue = static_cast<int>(GetBValue(color));
    BYTE* pixels = static_cast<BYTE*>(bits);
    const int pixelCount = sizePx * sizePx;
    for (int i = 0; i < pixelCount; ++i) {
        BYTE* pixel = pixels + i * 4;  // BGRA, premultiplied
        const int alpha = static_cast<int>(intensity[i]);
        pixel[0] = static_cast<BYTE>(blue * alpha / 255);
        pixel[1] = static_cast<BYTE>(green * alpha / 255);
        pixel[2] = static_cast<BYTE>(red * alpha / 255);
        pixel[3] = static_cast<BYTE>(alpha);
    }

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

struct BitmapCanvas {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ oldBitmap = nullptr;
    void* bits = nullptr;

    explicit BitmapCanvas(int sizePx) {
        HDC screen = GetDC(nullptr);
        dc = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        if (dc == nullptr) {
            return;
        }
        BITMAPINFO bitmapInfo{};
        bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmapInfo.bmiHeader.biWidth = sizePx;
        bitmapInfo.bmiHeader.biHeight = -sizePx;  // top-down
        bitmapInfo.bmiHeader.biPlanes = 1;
        bitmapInfo.bmiHeader.biBitCount = 32;
        bitmapInfo.bmiHeader.biCompression = BI_RGB;
        bitmap = CreateDIBSection(dc, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bitmap != nullptr) {
            oldBitmap = SelectObject(dc, bitmap);
        }
    }

    ~BitmapCanvas() {
        if (dc != nullptr && oldBitmap != nullptr) {
            SelectObject(dc, oldBitmap);
        }
        if (bitmap != nullptr) {
            DeleteObject(bitmap);
        }
        if (dc != nullptr) {
            DeleteDC(dc);
        }
    }

    bool Valid() const { return dc != nullptr && bitmap != nullptr && bits != nullptr; }

    std::vector<BYTE> Intensities(int sizePx) const {
        GdiFlush();
        std::vector<BYTE> result(static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx));
        const BYTE* pixels = static_cast<const BYTE*>(bits);
        for (size_t i = 0; i < result.size(); ++i) {
            const BYTE* pixel = pixels + i * 4;
            result[i] = std::max({pixel[0], pixel[1], pixel[2]});
        }
        return result;
    }
};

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
    BitmapCanvas canvas(sizePx);
    if (!canvas.Valid()) {
        return nullptr;
    }
    std::memset(canvas.bits, 0, static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx) * 4);

    // White glyph on black: the intensity becomes the alpha channel of the coloured icon.
    LOGFONTW fontInfo{};
    fontInfo.lfHeight = -sizePx;
    fontInfo.lfWeight = FW_NORMAL;
    fontInfo.lfCharSet = DEFAULT_CHARSET;
    fontInfo.lfOutPrecision = OUT_TT_PRECIS;
    fontInfo.lfQuality = ANTIALIASED_QUALITY;
    wcscpy_s(fontInfo.lfFaceName, GlyphFontFamily());
    HFONT font = CreateFontIndirectW(&fontInfo);
    HGDIOBJ oldFont = SelectObject(canvas.dc, font);
    SetBkMode(canvas.dc, TRANSPARENT);
    SetTextColor(canvas.dc, RGB(255, 255, 255));
    const wchar_t text[2] = {glyph, L'\0'};
    RECT rect{0, 0, sizePx, sizePx};
    DrawTextW(canvas.dc, text, 1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(canvas.dc, oldFont);
    DeleteObject(font);

    const std::vector<BYTE> intensity = canvas.Intensities(sizePx);
    return CreateIconFromIntensity(intensity.data(), sizePx, color);
}

HICON RenderTrayStatusIcon(bool muted, int sizePx, COLORREF color) {
    if (sizePx <= 0) {
        return nullptr;
    }
    constexpr float kLogicalSize = 20.0f;
    constexpr int kSupersample = 4;
    const int canvasSize = sizePx * kSupersample;
    BitmapCanvas canvas(canvasSize);
    if (!canvas.Valid()) {
        return nullptr;
    }
    std::memset(canvas.bits, 0, static_cast<size_t>(canvasSize) * static_cast<size_t>(canvasSize) * 4);

    // Draw in a 20-unit logical grid so the badge stays crisp at every tray icon size.
    const auto unit = [&](float value) { return static_cast<int>(std::lround(value * canvasSize / kLogicalSize)); };

    HBRUSH whiteBrush = CreateSolidBrush(RGB(255, 255, 255));
    HBRUSH blackBrush = CreateSolidBrush(RGB(0, 0, 0));
    HPEN whitePen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    HPEN blackPen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));

    HGDIOBJ oldBrush = SelectObject(canvas.dc, whiteBrush);
    HGDIOBJ oldPen = SelectObject(canvas.dc, whitePen);
    RoundRect(canvas.dc, unit(1.0f), unit(1.0f), unit(19.0f), unit(19.0f), unit(8.0f), unit(8.0f));

    // Cut three equalizer bars out of the badge.
    SelectObject(canvas.dc, blackBrush);
    SelectObject(canvas.dc, blackPen);
    struct Bar {
        float centerX;
        float height;
    };
    constexpr Bar kBars[] = {{6.0f, 5.4f}, {10.0f, 8.8f}, {14.0f, 6.4f}};
    constexpr float kBarWidth = 2.4f;
    constexpr float kBarBottom = 14.6f;
    for (const Bar& bar : kBars) {
        const float left = bar.centerX - kBarWidth * 0.5f;
        const float top = kBarBottom - bar.height;
        RoundRect(canvas.dc, unit(left), unit(top), unit(left + kBarWidth), unit(kBarBottom),
                  unit(kBarWidth), unit(kBarWidth));
    }

    if (muted) {
        const int slashWidth = std::max(1, unit(2.6f));
        HPEN slashPen = CreatePen(PS_SOLID, slashWidth, RGB(0, 0, 0));
        SelectObject(canvas.dc, slashPen);
        MoveToEx(canvas.dc, unit(2.5f), unit(2.5f), nullptr);
        LineTo(canvas.dc, unit(17.5f), unit(17.5f));
        SelectObject(canvas.dc, oldPen);
        DeleteObject(slashPen);
    } else {
        SelectObject(canvas.dc, oldPen);
    }
    SelectObject(canvas.dc, oldBrush);
    DeleteObject(blackPen);
    DeleteObject(whitePen);
    DeleteObject(blackBrush);
    DeleteObject(whiteBrush);

    const std::vector<BYTE> highResolution = canvas.Intensities(canvasSize);
    std::vector<BYTE> intensity(static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx), 0);
    for (int y = 0; y < sizePx; ++y) {
        for (int x = 0; x < sizePx; ++x) {
            int sum = 0;
            for (int dy = 0; dy < kSupersample; ++dy) {
                const int row = y * kSupersample + dy;
                for (int dx = 0; dx < kSupersample; ++dx) {
                    sum += highResolution[static_cast<size_t>(row) * static_cast<size_t>(canvasSize) +
                                           static_cast<size_t>(x * kSupersample + dx)];
                }
            }
            intensity[static_cast<size_t>(y) * static_cast<size_t>(sizePx) + static_cast<size_t>(x)] =
                static_cast<BYTE>((sum + (kSupersample * kSupersample) / 2) / (kSupersample * kSupersample));
        }
    }
    return CreateIconFromIntensity(intensity.data(), sizePx, color);
}

}  // namespace volroute
