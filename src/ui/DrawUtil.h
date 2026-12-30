#pragma once

#include <d2d1.h>
#include <dwmapi.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <string>

#include "ui/Layout.h"

namespace volroute {

inline D2D1_COLOR_F WithAlpha(const D2D1_COLOR_F& color, float alpha) {
    D2D1_COLOR_F result = color;
    result.a = alpha;
    return result;
}

inline Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> MakeBrush(ID2D1RenderTarget* target, const D2D1_COLOR_F& color) {
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (target != nullptr) {
        target->CreateSolidColorBrush(color, &brush);
    }
    return brush;
}

inline void DrawLabel(ID2D1RenderTarget* target, IDWriteTextFormat* format, const std::wstring& text,
                      const RectF& rect, ID2D1Brush* brush) {
    if (target == nullptr || format == nullptr || brush == nullptr || text.empty()) {
        return;
    }
    const D2D1_RECT_F r = D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom);
    target->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, r, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP,
                     DWRITE_MEASURING_MODE_NATURAL);
}

inline void DrawGlyph(ID2D1RenderTarget* target, IDWriteTextFormat* glyphFormat, wchar_t glyph, const RectF& rect,
                      ID2D1Brush* brush) {
    const std::wstring text(1, glyph);
    DrawLabel(target, glyphFormat, text, rect, brush);
}

inline void DrawSliderBar(ID2D1RenderTarget* target, const RectF& track, int percent, const D2D1_COLOR_F& trackColor,
                          const D2D1_COLOR_F& fillColor, const D2D1_COLOR_F& thumbColor, float thumbRadius = 7.0f) {
    const float cy = (track.top + track.bottom) * 0.5f;
    const D2D1_RECT_F bar = D2D1::RectF(track.left, cy - 2.0f, track.right, cy + 2.0f);
    target->FillRoundedRectangle(D2D1::RoundedRect(bar, 2.0f, 2.0f), MakeBrush(target, trackColor).Get());

    const float x = SliderThumbX(percent, track);
    if (thumbRadius > 0.0f && x > track.left + 0.5f) {
        const float fillRight = std::max(x, track.left + 4.0f);
        const D2D1_RECT_F fill = D2D1::RectF(track.left, cy - 2.0f, fillRight, cy + 2.0f);
        target->FillRoundedRectangle(D2D1::RoundedRect(fill, 2.0f, 2.0f), MakeBrush(target, fillColor).Get());
    } else if (thumbRadius <= 0.0f) {
        const float fillRight = std::max(x, track.left + 0.0f);
        if (fillRight > track.left + 0.5f) {
            const D2D1_RECT_F fill = D2D1::RectF(track.left, cy - 2.0f, fillRight, cy + 2.0f);
            target->FillRoundedRectangle(D2D1::RoundedRect(fill, 2.0f, 2.0f), MakeBrush(target, fillColor).Get());
        }
    }
    if (thumbRadius > 0.0f) {
        const D2D1_ELLIPSE thumb = D2D1::Ellipse(D2D1::Point2F(x, cy), thumbRadius, thumbRadius);
        target->FillEllipse(thumb, MakeBrush(target, thumbColor).Get());
    }
}

inline void DrawPill(ID2D1RenderTarget* target, const RectF& rect, const D2D1_COLOR_F& fill,
                     const D2D1_COLOR_F& border) {
    const D2D1_RECT_F r = D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom);
    target->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), MakeBrush(target, fill).Get());
    target->DrawRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), MakeBrush(target, border).Get(), 1.0f);
}

inline void EnableRoundedCorners(HWND hwnd) {
    const DWORD preference = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &preference, sizeof(preference));
}

}  // namespace volroute
