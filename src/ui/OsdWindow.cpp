#include "ui/OsdWindow.h"

#include <d2d1.h>
#include <dwrite.h>
#include <shellscalingapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "core/VolumeCurve.h"
#include "platform/GlyphIcon.h"
#include "ui/DrawUtil.h"
#include "ui/Layout.h"

using Microsoft::WRL::ComPtr;

namespace volroute {

namespace {

constexpr wchar_t kOsdClass[] = L"VolRoute.Osd";
constexpr wchar_t kFamily[] = L"Segoe UI";
constexpr wchar_t kGlyphVolume = 0xE767;
constexpr wchar_t kGlyphMute = 0xE74F;
constexpr wchar_t kGlyphMic = 0xE720;
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kHideDelayMs = 1500;
constexpr float kWidthDip = 220.0f;
constexpr float kHeightDip = 68.0f;
constexpr float kMarginDip = 16.0f;

HRESULT CreateFormat(IDWriteFactory* factory, const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight,
                     DWRITE_TEXT_ALIGNMENT alignment, ComPtr<IDWriteTextFormat>& out) {
    if (factory == nullptr) {
        return E_FAIL;
    }
    ComPtr<IDWriteTextFormat> format;
    HRESULT hr = factory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                           size, L"", &format);
    if (FAILED(hr)) {
        return hr;
    }
    format->SetTextAlignment(alignment);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    out = format;
    return S_OK;
}

}  // namespace

struct OsdWindow::Impl {
    HINSTANCE instance = nullptr;
    HWND hwnd = nullptr;
    float scale = 1.0f;
    ThemeColors colors;
    int percent = 100;
    bool muted = false;
    OsdChannel channel = OsdChannel::Output;

    ComPtr<ID2D1Factory> d2dFactory;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<IDWriteTextFormat> glyphFormat;
    ComPtr<IDWriteTextFormat> percentFormat;
    bool formatsReady = false;

    static Impl* FromWindow(HWND window) {
        return reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    }

    bool Create() {
        if (instance == nullptr) {
            return false;
        }
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kOsdClass;
        if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
        hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, kOsdClass,
                               L"VolRoute", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, instance, this);
        if (hwnd == nullptr) {
            return false;
        }
        EnableRoundedCorners(hwnd);
        return true;
    }

    HRESULT EnsureResources() {
        if (d2dFactory == nullptr) {
            const HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                                                 reinterpret_cast<void**>(d2dFactory.GetAddressOf()));
            if (FAILED(hr)) {
                return hr;
            }
        }
        if (dwrite == nullptr) {
            const HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                   reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()));
            if (FAILED(hr)) {
                return hr;
            }
        }
        if (!formatsReady) {
            HRESULT hr = CreateFormat(dwrite.Get(), GlyphFontFamily(), 20.0f, DWRITE_FONT_WEIGHT_NORMAL,
                                      DWRITE_TEXT_ALIGNMENT_CENTER, glyphFormat);
            if (FAILED(hr)) {
                return hr;
            }
            hr = CreateFormat(dwrite.Get(), kFamily, 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                              DWRITE_TEXT_ALIGNMENT_TRAILING, percentFormat);
            if (FAILED(hr)) {
                return hr;
            }
            formatsReady = true;
        }
        if (target == nullptr) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
                                                 static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
            const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f * scale, 96.0f * scale);
            const HRESULT hr = d2dFactory->CreateHwndRenderTarget(
                props, D2D1::HwndRenderTargetProperties(hwnd, size, D2D1_PRESENT_OPTIONS_NONE), &target);
            if (FAILED(hr)) {
                target.Reset();
                return hr;
            }
        }
        return S_OK;
    }

    void DiscardTarget() {
        target.Reset();
    }

    void Paint() {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        if (SUCCEEDED(EnsureResources()) && target != nullptr) {
            target->BeginDraw();
            target->SetTransform(D2D1::Matrix3x2F::Identity());
            target->Clear(colors.osdBackground);

            const RectF glyphRect{14.0f, 4.0f, 66.0f, 40.0f};
            const RectF percentRect{70.0f, 4.0f, kWidthDip - 16.0f, 40.0f};
            wchar_t glyph = muted ? kGlyphMute : kGlyphVolume;
            if (channel == OsdChannel::Input) {
                glyph = kGlyphMic;
            }
            DrawGlyph(target.Get(), glyphFormat.Get(), glyph, glyphRect,
                      MakeBrush(target.Get(), muted ? colors.mutedAccent : colors.accent).Get());
            const std::wstring text = std::to_wstring(percent) + L"%";
            DrawLabel(target.Get(), percentFormat.Get(), text, percentRect,
                      MakeBrush(target.Get(), colors.osdText).Get());

            const RectF track{16.0f, 48.0f, kWidthDip - 16.0f, 56.0f};
            DrawSliderBar(target.Get(), track, muted ? 0 : percent, colors.osdTrack,
                          muted ? colors.textSecondary : colors.accent, colors.accent, 0.0f);

            const HRESULT hr = target->EndDraw();
            if (hr == D2DERR_RECREATE_TARGET) {
                DiscardTarget();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        EndPaint(hwnd, &ps);
    }

    void Show(const ThemeColors& nextColors, int nextPercent, bool nextMuted, OsdChannel nextChannel) {
        if (hwnd == nullptr) {
            return;
        }
        colors = nextColors;
        percent = std::clamp(nextPercent, 0, 100);
        muted = IsMasterMuted(percent, nextMuted);
        channel = nextChannel;
        scale = static_cast<float>(GetDpiForSystem()) / 96.0f;
        const int widthPx = static_cast<int>(std::lround(kWidthDip * scale));
        const int heightPx = static_cast<int>(std::lround(kHeightDip * scale));
        const int margin = static_cast<int>(std::lround(kMarginDip * scale));

        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT workArea{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        if (GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            workArea = mi.rcWork;
        }
        const int x = workArea.right - widthPx - margin;
        const int y = workArea.bottom - heightPx - margin;
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, widthPx, heightPx, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        SetTimer(hwnd, kTimerId, kHideDelayMs, nullptr);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void Hide() {
        if (hwnd == nullptr) {
            return;
        }
        KillTimer(hwnd, kTimerId);
        ShowWindow(hwnd, SW_HIDE);
    }

    void OnDestroyed() {
        DiscardTarget();
        target.Reset();
        glyphFormat.Reset();
        percentFormat.Reset();
        dwrite.Reset();
        d2dFactory.Reset();
        formatsReady = false;
        hwnd = nullptr;
    }

    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        Impl* self = FromWindow(window);
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            self = static_cast<Impl*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (self == nullptr) {
            return DefWindowProcW(window, message, wParam, lParam);
        }
        switch (message) {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT:
                self->Paint();
                return 0;
            case WM_TIMER:
                if (wParam == kTimerId) {
                    KillTimer(window, kTimerId);
                    ShowWindow(window, SW_HIDE);
                    return 0;
                }
                break;
            case WM_MOUSEACTIVATE:
                return MA_NOACTIVATE;
            case WM_NCDESTROY:
                self->OnDestroyed();
                SetWindowLongPtrW(window, GWLP_USERDATA, 0);
                return 0;
            default:
                break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

OsdWindow::OsdWindow() : m_impl(std::make_unique<Impl>()) {}
OsdWindow::~OsdWindow() {
    Destroy();
}

bool OsdWindow::Create(HINSTANCE instance) {
    if (m_impl == nullptr) {
        return false;
    }
    if (m_impl->hwnd != nullptr) {
        return true;
    }
    m_impl->instance = instance;
    return m_impl->Create();
}

void OsdWindow::Destroy() {
    if (m_impl != nullptr && m_impl->hwnd != nullptr) {
        DestroyWindow(m_impl->hwnd);
        m_impl->hwnd = nullptr;
        m_impl->OnDestroyed();
    }
}

bool OsdWindow::IsVisible() const {
    return m_impl != nullptr && m_impl->hwnd != nullptr && IsWindowVisible(m_impl->hwnd) != FALSE;
}

OsdChannel OsdWindow::Channel() const {
    return m_impl != nullptr ? m_impl->channel : OsdChannel::Output;
}

void OsdWindow::Show(const ThemeColors& colors, int percent, bool muted, ResolvedLanguage /*language*/,
                     OsdChannel channel) {
    if (m_impl != nullptr) {
        m_impl->Show(colors, percent, muted, channel);
    }
}

void OsdWindow::Hide() {
    if (m_impl != nullptr) {
        m_impl->Hide();
    }
}

}  // namespace volroute
