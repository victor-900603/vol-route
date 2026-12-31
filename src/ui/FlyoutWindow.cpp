#include "ui/FlyoutWindow.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "core/Localization.h"
#include "core/VolumeCurve.h"
#include "platform/GlyphIcon.h"
#include "ui/DrawUtil.h"
#include "ui/Layout.h"

using Microsoft::WRL::ComPtr;

namespace volroute {

namespace {

constexpr wchar_t kFlyoutClass[] = L"VolRoute.Flyout";
constexpr wchar_t kPopupClass[] = L"VolRoute.FlyoutPopup";
constexpr wchar_t kBodyFamily[] = L"Segoe UI";
constexpr wchar_t kGlyphVolume = 0xE767;
constexpr wchar_t kGlyphMute = 0xE74F;
constexpr wchar_t kGlyphMic = 0xE720;
constexpr wchar_t kGlyphChevron = 0xE70D;
constexpr wchar_t kGlyphCheck = 0xE73E;
constexpr float kPopupGapDip = 4.0f;
constexpr float kPopupMaxVisibleDip = 468.0f;
constexpr float kScrollStepDip = 48.0f;
constexpr float kPopupScrollWheelDip = 68.0f;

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
    ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(factory->CreateEllipsisTrimmingSign(format.Get(), &ellipsis))) {
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        format->SetTrimming(&trimming, ellipsis.Get());
    }
    out = format;
    return S_OK;
}

}  // namespace

struct FlyoutWindow::Impl {
    enum class Target {
        None,
        OutputSelector,
        MasterMute,
        MasterSlider,
        InputSelector,
        InputMute,
        InputSlider,
        RowMute,
        RowSlider,
        OutputChip,
        InputChip,
    };

    struct Hit {
        Target target = Target::None;
        std::size_t index = 0;

        bool operator==(const Hit& other) const { return target == other.target && index == other.index; }
        bool operator!=(const Hit& other) const { return !(*this == other); }
    };

    HINSTANCE instance = nullptr;
    IUiHost* host = nullptr;
    HWND hwnd = nullptr;
    HWND popupHwnd = nullptr;
    float scale = 1.0f;

    UiModel model;
    ThemeColors colors;
    FlyoutLayout layoutLayout;
    float scrollOffset = 0.0f;

    ComPtr<ID2D1Factory> d2dFactory;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IWICImagingFactory> wicFactory;
    ComPtr<ID2D1HwndRenderTarget> renderTarget;
    ComPtr<ID2D1HwndRenderTarget> popupTarget;
    bool formatsReady = false;

    ComPtr<IDWriteTextFormat> bodyLeft;
    ComPtr<IDWriteTextFormat> bodyBoldLeft;
    ComPtr<IDWriteTextFormat> bodyRight;
    ComPtr<IDWriteTextFormat> smallLeft;
    ComPtr<IDWriteTextFormat> smallBoldLeft;
    ComPtr<IDWriteTextFormat> smallRight;
    ComPtr<IDWriteTextFormat> chipText;
    ComPtr<IDWriteTextFormat> emptyCenter;
    ComPtr<IDWriteTextFormat> centerBold;
    ComPtr<IDWriteTextFormat> glyphCenter;
    ComPtr<IDWriteTextFormat> glyphSmallCenter;
    ComPtr<IDWriteTextFormat> glyphTinyCenter;

    std::map<std::wstring, ComPtr<ID2D1Bitmap>> iconCache;

    Hit hover;
    Hit drag;

    std::vector<PopupItem> popupItems;
    int popupHover = -1;
    std::wstring popupAppKey;
    Flow popupFlow = Flow::Render;
    RECT popupAnchorPx{};
    bool popupVisible = false;
    float popupWidthDip = 0.0f;
    float popupViewportHeight = 0.0f;
    float popupContentHeight = 0.0f;
    float popupMaxScroll = 0.0f;
    float popupScroll = 0.0f;
    RECT popupWindowRect{};

    static Impl* FromWindow(HWND window) {
        return reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    }

    bool EnsureClasses() {
        if (instance == nullptr) {
            return false;
        }
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = FlyoutWndProc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kFlyoutClass;
        if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
        WNDCLASSEXW popup{};
        popup.cbSize = sizeof(popup);
        popup.style = CS_DROPSHADOW;
        popup.lpfnWndProc = PopupWndProc;
        popup.hInstance = instance;
        popup.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        popup.lpszClassName = kPopupClass;
        if (RegisterClassExW(&popup) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
        return true;
    }

    bool CreateWindowAndPopup() {
        if (!EnsureClasses()) {
            return false;
        }
        hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kFlyoutClass, L"VolRoute", WS_POPUP, 0, 0, 10, 10,
                               nullptr, nullptr, instance, this);
        if (hwnd == nullptr) {
            return false;
        }
        EnableRoundedCorners(hwnd);
        popupHwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kPopupClass, L"", WS_POPUP, 0,
                                    0, 10, 10, hwnd, nullptr, instance, this);
        if (popupHwnd != nullptr) {
            EnableRoundedCorners(popupHwnd);
        }
        return true;
    }

    HRESULT EnsureBaseResources() {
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
        if (wicFactory == nullptr) {
            const HRESULT hr =
                CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wicFactory));
            if (FAILED(hr)) {
                wicFactory.Reset();
            }
        }
        if (!formatsReady) {
            const wchar_t* glyphFamily = GlyphFontFamily();
            IDWriteFactory* factory = dwrite.Get();
            HRESULT hr = S_OK;
#define VOLROUTE_CREATE_FORMAT(target, family, size, weight, align)                                         \
    hr = CreateFormat(factory, (family), (size), (weight), (align), (target));                              \
    if (FAILED(hr)) {                                                                                       \
        return hr;                                                                                          \
    }
            VOLROUTE_CREATE_FORMAT(bodyLeft, kBodyFamily, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
            VOLROUTE_CREATE_FORMAT(bodyBoldLeft, kBodyFamily, 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
            VOLROUTE_CREATE_FORMAT(bodyRight, kBodyFamily, 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
            VOLROUTE_CREATE_FORMAT(smallLeft, kBodyFamily, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
            VOLROUTE_CREATE_FORMAT(smallBoldLeft, kBodyFamily, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING);
            VOLROUTE_CREATE_FORMAT(smallRight, kBodyFamily, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING);
            VOLROUTE_CREATE_FORMAT(chipText, kBodyFamily, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING);
            VOLROUTE_CREATE_FORMAT(emptyCenter, kBodyFamily, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
            VOLROUTE_CREATE_FORMAT(centerBold, kBodyFamily, 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
            VOLROUTE_CREATE_FORMAT(glyphCenter, glyphFamily, 15.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
            VOLROUTE_CREATE_FORMAT(glyphSmallCenter, glyphFamily, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
            VOLROUTE_CREATE_FORMAT(glyphTinyCenter, glyphFamily, 10.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
#undef VOLROUTE_CREATE_FORMAT
            formatsReady = true;
        }
        return S_OK;
    }

    HRESULT EnsureRenderTarget() {
        const HRESULT base = EnsureBaseResources();
        if (FAILED(base) || hwnd == nullptr) {
            return FAILED(base) ? base : E_FAIL;
        }
        if (renderTarget == nullptr) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const D2D1_SIZE_U size =
                D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
                            static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
            const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f * scale, 96.0f * scale);
            const HRESULT hr = d2dFactory->CreateHwndRenderTarget(
                props, D2D1::HwndRenderTargetProperties(hwnd, size, D2D1_PRESENT_OPTIONS_NONE), &renderTarget);
            if (FAILED(hr)) {
                renderTarget.Reset();
                return hr;
            }
        }
        return S_OK;
    }

    HRESULT EnsurePopupTarget() {
        const HRESULT base = EnsureBaseResources();
        if (FAILED(base) || popupHwnd == nullptr) {
            return FAILED(base) ? base : E_FAIL;
        }
        if (popupTarget == nullptr) {
            RECT rc{};
            GetClientRect(popupHwnd, &rc);
            const D2D1_SIZE_U size =
                D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
                            static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
            const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f * scale, 96.0f * scale);
            const HRESULT hr = d2dFactory->CreateHwndRenderTarget(
                props, D2D1::HwndRenderTargetProperties(popupHwnd, size, D2D1_PRESENT_OPTIONS_NONE), &popupTarget);
            if (FAILED(hr)) {
                popupTarget.Reset();
                return hr;
            }
        }
        return S_OK;
    }

    void DiscardDeviceResources() {
        renderTarget.Reset();
        popupTarget.Reset();
        iconCache.clear();
    }

    void SyncTargetSize(ID2D1HwndRenderTarget* target, HWND window) {
        if (target == nullptr) {
            return;
        }
        RECT rc{};
        GetClientRect(window, &rc);
        const D2D1_SIZE_U wanted =
            D2D1::SizeU(static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
                        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
        const D2D1_SIZE_U current = target->GetPixelSize();
        if (current.width != wanted.width || current.height != wanted.height) {
            target->Resize(wanted);
        }
    }

    void RecomputeLayout() {
        layoutLayout = ComputeFlyoutLayout(model, scrollOffset);
        scrollOffset = layoutLayout.scrollOffset;
    }

    RECT ToScreenPx(const RectF& r) const {
        RECT out{};
        if (hwnd == nullptr) {
            return out;
        }
        POINT origin{0, 0};
        ClientToScreen(hwnd, &origin);
        out.left = origin.x + static_cast<LONG>(std::lround(r.left * scale));
        out.top = origin.y + static_cast<LONG>(std::lround(r.top * scale));
        out.right = origin.x + static_cast<LONG>(std::lround(r.right * scale));
        out.bottom = origin.y + static_cast<LONG>(std::lround(r.bottom * scale));
        return out;
    }

    // ---- Drawing ---------------------------------------------------------------------

    void DrawSelector(ID2D1RenderTarget* target, const RectF& rect, wchar_t glyph, const std::wstring& label,
                      bool enabled, bool hovered) {
        const D2D1_COLOR_F background = hovered && enabled ? colors.controlHover : colors.controlBackground;
        DrawPill(target, rect, background, colors.border);
        const D2D1_COLOR_F glyphColor = enabled ? colors.accent : colors.textSecondary;
        const RectF glyphRect{rect.left + 8.0f, rect.top, rect.left + 34.0f, rect.bottom};
        DrawGlyph(target, glyphCenter.Get(), glyph, glyphRect, MakeBrush(target, glyphColor).Get());
        const RectF textRect{rect.left + 40.0f, rect.top, rect.right - 32.0f, rect.bottom};
        DrawLabel(target, bodyLeft.Get(), label, textRect,
                  MakeBrush(target, enabled ? colors.text : colors.textSecondary).Get());
        const RectF chevronRect{rect.right - 32.0f, rect.top, rect.right - 8.0f, rect.bottom};
        DrawGlyph(target, glyphTinyCenter.Get(), kGlyphChevron, chevronRect, MakeBrush(target, colors.textSecondary).Get());
    }

    void DrawChip(ID2D1RenderTarget* target, const RectF& rect, wchar_t glyph, const std::wstring& label, bool enabled,
                  bool hovered) {
        const D2D1_COLOR_F background = hovered && enabled ? colors.controlHover : colors.controlBackground;
        DrawPill(target, rect, WithAlpha(background, enabled ? 1.0f : 0.6f), colors.border);
        const RectF glyphRect{rect.left + 6.0f, rect.top, rect.left + 24.0f, rect.bottom};
        DrawGlyph(target, glyphTinyCenter.Get(), glyph, glyphRect,
                  MakeBrush(target, enabled ? colors.accent : colors.textSecondary).Get());
        const RectF textRect{rect.left + 26.0f, rect.top, rect.right - 4.0f, rect.bottom};
        DrawLabel(target, chipText.Get(), label, textRect,
                  MakeBrush(target, enabled ? colors.text : colors.textSecondary).Get());
    }

    ComPtr<ID2D1Bitmap> GetAppIcon(const std::wstring& key, const std::wstring& exePath) {
        if (key.empty()) {
            return nullptr;
        }
        const auto found = iconCache.find(key);
        if (found != iconCache.end()) {
            return found->second;
        }
        ComPtr<ID2D1Bitmap> bitmap;
        if (!exePath.empty() && wicFactory != nullptr && renderTarget != nullptr) {
            SHFILEINFOW info{};
            if (SHGetFileInfoW(exePath.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON) != 0 &&
                info.hIcon != nullptr) {
                ComPtr<IWICBitmap> wicBitmap;
                if (SUCCEEDED(wicFactory->CreateBitmapFromHICON(info.hIcon, &wicBitmap)) && wicBitmap != nullptr) {
                    renderTarget->CreateBitmapFromWicBitmap(wicBitmap.Get(), nullptr, &bitmap);
                }
                DestroyIcon(info.hIcon);
            }
        }
        if (bitmap != nullptr) {
            iconCache[key] = bitmap;
        }
        return bitmap;
    }

    void DrawRow(ID2D1RenderTarget* target, const RowLayout& rowLayout, const AppRow& app) {
        const Hit rowHover = hover;
        const bool hoverInRow = rowHover.index == rowLayout.index && rowHover.target != Target::None &&
                                rowHover.target != Target::OutputSelector && rowHover.target != Target::MasterMute &&
                                rowHover.target != Target::MasterSlider && rowHover.target != Target::InputSelector;
        const D2D1_RECT_F cardRect =
            D2D1::RectF(rowLayout.card.left, rowLayout.card.top, rowLayout.card.right, rowLayout.card.bottom);
        target->FillRoundedRectangle(D2D1::RoundedRect(cardRect, 8.0f, 8.0f),
                                     MakeBrush(target, hoverInRow ? colors.cardHover : colors.cardBackground).Get());

        const ComPtr<ID2D1Bitmap> icon = GetAppIcon(app.key, app.exePath);
        if (icon != nullptr) {
            const D2D1_RECT_F dest = D2D1::RectF(rowLayout.icon.left, rowLayout.icon.top, rowLayout.icon.right,
                                                 rowLayout.icon.bottom);
            target->DrawBitmap(icon.Get(), &dest);
        } else {
            const D2D1_RECT_F tile = D2D1::RectF(rowLayout.icon.left, rowLayout.icon.top, rowLayout.icon.right,
                                                 rowLayout.icon.bottom);
            target->FillRoundedRectangle(D2D1::RoundedRect(tile, 6.0f, 6.0f), MakeBrush(target, colors.iconTile).Get());
            std::wstring initial = app.displayName.empty() ? std::wstring(L"?") : app.displayName.substr(0, 1);
            DrawLabel(target, centerBold.Get(), initial, rowLayout.icon, MakeBrush(target, colors.text).Get());
        }

        DrawLabel(target, bodyLeft.Get(), app.displayName, rowLayout.name, MakeBrush(target, colors.text).Get());
        const std::wstring percentText = std::to_wstring(app.volumePercent) + L"%";
        DrawLabel(target, smallRight.Get(), percentText, rowLayout.percent,
                  MakeBrush(target, colors.textSecondary).Get());

        const bool muteHover = rowHover.target == Target::RowMute && rowHover.index == rowLayout.index;
        if (muteHover) {
            const D2D1_RECT_F hb =
                D2D1::RectF(rowLayout.mute.left, rowLayout.mute.top, rowLayout.mute.right, rowLayout.mute.bottom);
            target->FillRoundedRectangle(D2D1::RoundedRect(hb, 8.0f, 8.0f), MakeBrush(target, colors.controlHover).Get());
        }
        DrawGlyph(target, glyphCenter.Get(), app.muted ? kGlyphMute : kGlyphVolume, rowLayout.mute,
                  MakeBrush(target, app.muted ? colors.mutedAccent : colors.textSecondary).Get());

        DrawSliderBar(target, rowLayout.sliderTrack, app.volumePercent, colors.track,
                      app.muted ? colors.textSecondary : colors.accent, colors.thumb);

        const bool routingEnabled = model.routingAvailable;
        const bool outputHover = rowHover.target == Target::OutputChip && rowHover.index == rowLayout.index;
        const std::wstring outputLabel =
            app.outputDeviceId.empty()
                ? FormatChipLabel(Str::OutputPrefix, Translate(Str::FollowSystemDefault, model.language),
                                  model.language)
                : FormatChipLabel(Str::OutputPrefix,
                                  app.outputMissing ? Translate(Str::DeviceUnavailable, model.language)
                                                    : app.outputDeviceName,
                                  model.language);
        DrawChip(target, rowLayout.outputChip, static_cast<wchar_t>(kGlyphVolume), outputLabel,
                 routingEnabled && !app.outputMissing, outputHover);

        if (rowLayout.hasInput) {
            const bool inputHover = rowHover.target == Target::InputChip && rowHover.index == rowLayout.index;
            const std::wstring inputLabel =
                app.inputDeviceId.empty()
                    ? FormatChipLabel(Str::InputPrefix, Translate(Str::FollowSystemDefault, model.language),
                                      model.language)
                    : FormatChipLabel(Str::InputPrefix,
                                      app.inputMissing ? Translate(Str::DeviceUnavailable, model.language)
                                                       : app.inputDeviceName,
                                      model.language);
            DrawChip(target, rowLayout.inputChip, static_cast<wchar_t>(kGlyphMic), inputLabel,
                     routingEnabled && !app.inputMissing, inputHover);
        }
    }

    void DrawFlyoutContent(ID2D1RenderTarget* target) {
        target->Clear(colors.windowBackground);

        // Output device selector.
        DrawLabel(target, smallBoldLeft.Get(), Translate(Str::OutputDevice, model.language), layoutLayout.outputCaption,
                  MakeBrush(target, colors.textSecondary).Get());
        const std::wstring outputLabel =
            model.outputDeviceId.empty() ? Translate(Str::NoOutputDevices, model.language) : model.outputDeviceName;
        DrawSelector(target, layoutLayout.outputSelector, static_cast<wchar_t>(kGlyphVolume), outputLabel,
                     !model.outputDevices.empty(),
                     hover.target == Target::OutputSelector);

        // Master volume row.
        const bool masterMuteHovered = hover.target == Target::MasterMute;
        if (masterMuteHovered) {
            const D2D1_RECT_F mb = D2D1::RectF(layoutLayout.masterMute.left, layoutLayout.masterMute.top,
                                               layoutLayout.masterMute.right, layoutLayout.masterMute.bottom);
            target->FillRoundedRectangle(D2D1::RoundedRect(mb, 8.0f, 8.0f), MakeBrush(target, colors.controlHover).Get());
        }
        const bool masterMuted = IsMasterMuted(model.masterVolumePercent, model.masterMuted);
        DrawGlyph(target, glyphCenter.Get(), masterMuted ? kGlyphMute : kGlyphVolume, layoutLayout.masterMute,
                  MakeBrush(target, masterMuted ? colors.mutedAccent : colors.text).Get());
        DrawSliderBar(target, layoutLayout.masterSliderTrack, model.masterVolumePercent, colors.track,
                      masterMuted ? colors.textSecondary : colors.accent, colors.thumb);
        DrawLabel(target, bodyRight.Get(), std::to_wstring(model.masterVolumePercent) + L"%",
                  layoutLayout.masterPercent, MakeBrush(target, colors.text).Get());

        // Input device selector.
        DrawLabel(target, smallBoldLeft.Get(), Translate(Str::InputDevice, model.language), layoutLayout.inputCaption,
                  MakeBrush(target, colors.textSecondary).Get());
        const std::wstring inputLabel =
            model.inputDeviceId.empty() ? Translate(Str::NoInputDevices, model.language) : model.inputDeviceName;
        DrawSelector(target, layoutLayout.inputSelector, static_cast<wchar_t>(kGlyphMic), inputLabel,
                     !model.inputDevices.empty(), hover.target == Target::InputSelector);

        // Input volume row.
        if (hover.target == Target::InputMute) {
            const D2D1_RECT_F mb = D2D1::RectF(layoutLayout.inputMute.left, layoutLayout.inputMute.top,
                                               layoutLayout.inputMute.right, layoutLayout.inputMute.bottom);
            target->FillRoundedRectangle(D2D1::RoundedRect(mb, 8.0f, 8.0f), MakeBrush(target, colors.controlHover).Get());
        }
        const bool inputMuted = IsMasterMuted(model.inputVolumePercent, model.inputMuted);
        DrawGlyph(target, glyphCenter.Get(), inputMuted ? kGlyphMute : static_cast<wchar_t>(kGlyphMic),
                  layoutLayout.inputMute, MakeBrush(target, inputMuted ? colors.mutedAccent : colors.text).Get());
        DrawSliderBar(target, layoutLayout.inputSliderTrack, model.inputVolumePercent, colors.track,
                      inputMuted ? colors.textSecondary : colors.accent, colors.thumb);
        DrawLabel(target, bodyRight.Get(), std::to_wstring(model.inputVolumePercent) + L"%",
                  layoutLayout.inputPercent, MakeBrush(target, colors.text).Get());

        // Applications header and list.
        DrawLabel(target, smallBoldLeft.Get(), Translate(Str::Applications, model.language), layoutLayout.dividerLabel,
                  MakeBrush(target, colors.textSecondary).Get());
        const float listBottom = layoutLayout.listTop + layoutLayout.listViewportHeight;
        target->PushAxisAlignedClip(D2D1::RectF(0.0f, layoutLayout.listTop, layoutLayout.width, listBottom),
                                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (model.apps.empty()) {
            const RectF emptyRect{0.0f, layoutLayout.listTop, layoutLayout.width, listBottom};
            DrawLabel(target, emptyCenter.Get(), Translate(Str::NoApps, model.language), emptyRect,
                      MakeBrush(target, colors.textSecondary).Get());
        } else {
            for (const RowLayout& rowLayout : layoutLayout.rows) {
                if (rowLayout.card.bottom < layoutLayout.listTop || rowLayout.card.top > listBottom) {
                    continue;
                }
                if (rowLayout.index >= model.apps.size()) {
                    continue;
                }
                DrawRow(target, rowLayout, model.apps[rowLayout.index]);
            }
        }
        target->PopAxisAlignedClip();

        if (layoutLayout.maxScroll > 0.0f) {
            const float trackX = layoutLayout.width - 7.0f;
            const float trackTop = layoutLayout.listTop + 2.0f;
            const float trackBottom = listBottom - 2.0f;
            const float trackHeight = trackBottom - trackTop;
            const float thumbHeight =
                std::max(24.0f, trackHeight * layoutLayout.listViewportHeight / layoutLayout.contentHeight);
            const float thumbTop = trackTop + (layoutLayout.maxScroll > 0.0f
                                                   ? (layoutLayout.scrollOffset / layoutLayout.maxScroll) *
                                                         (trackHeight - thumbHeight)
                                                   : 0.0f);
            const D2D1_RECT_F thumbRect = D2D1::RectF(trackX, thumbTop, trackX + 3.0f, thumbTop + thumbHeight);
            target->FillRoundedRectangle(D2D1::RoundedRect(thumbRect, 1.5f, 1.5f),
                                         MakeBrush(target, colors.border).Get());
        }
    }

    void Paint() {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        if (IsWindowVisible(hwnd) == FALSE) {
            EndPaint(hwnd, &ps);
            return;
        }
        if (SUCCEEDED(EnsureRenderTarget()) && renderTarget != nullptr) {
            SyncTargetSize(renderTarget.Get(), hwnd);
            renderTarget->BeginDraw();
            renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
            DrawFlyoutContent(renderTarget.Get());
            const HRESULT hr = renderTarget->EndDraw();
            if (hr == D2DERR_RECREATE_TARGET) {
                DiscardDeviceResources();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        EndPaint(hwnd, &ps);
    }

    void PaintPopup() {
        PAINTSTRUCT ps{};
        BeginPaint(popupHwnd, &ps);
        if (IsWindowVisible(popupHwnd) == FALSE) {
            EndPaint(popupHwnd, &ps);
            return;
        }
        if (SUCCEEDED(EnsurePopupTarget()) && popupTarget != nullptr) {
            SyncTargetSize(popupTarget.Get(), popupHwnd);
            ID2D1HwndRenderTarget* target = popupTarget.Get();
            target->BeginDraw();
            target->SetTransform(D2D1::Matrix3x2F::Identity());
            target->Clear(colors.popupBackground);

            const float viewportBottom = layout::kPopupPadding + popupViewportHeight;
            target->PushAxisAlignedClip(
                D2D1::RectF(0.0f, layout::kPopupPadding, popupWidthDip, viewportBottom),
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            for (std::size_t i = 0; i < popupItems.size(); ++i) {
                const PopupItem& item = popupItems[i];
                const float top = layout::kPopupPadding + static_cast<float>(i) * layout::kPopupItemHeight - popupScroll;
                if (top + layout::kPopupItemHeight <= layout::kPopupPadding || top >= viewportBottom) {
                    continue;
                }
                const RectF itemRect{layout::kPopupPadding, top, popupWidthDip - layout::kPopupPadding,
                                     top + layout::kPopupItemHeight};
                if (static_cast<int>(i) == popupHover && item.enabled) {
                    const D2D1_RECT_F r =
                        D2D1::RectF(itemRect.left, itemRect.top, itemRect.right, itemRect.bottom);
                    target->FillRoundedRectangle(D2D1::RoundedRect(r, 6.0f, 6.0f),
                                                 MakeBrush(target, colors.popupHover).Get());
                }
                if (item.checked) {
                    const RectF checkRect{itemRect.left + 8.0f, itemRect.top, itemRect.left + 30.0f, itemRect.bottom};
                    DrawGlyph(target, glyphSmallCenter.Get(), static_cast<wchar_t>(kGlyphCheck), checkRect,
                              MakeBrush(target, colors.accent).Get());
                }
                const RectF textRect{itemRect.left + 36.0f, itemRect.top, itemRect.right - 8.0f, itemRect.bottom};
                DrawLabel(target, bodyLeft.Get(), item.label, textRect,
                          MakeBrush(target, item.enabled ? colors.text : colors.textSecondary).Get());
            }
            target->PopAxisAlignedClip();

            const D2D1_RECT_F frame = D2D1::RectF(0.5f, 0.5f, popupWidthDip - 0.5f,
                                                  layout::kPopupPadding * 2.0f + popupViewportHeight - 0.5f);
            target->DrawRoundedRectangle(D2D1::RoundedRect(frame, 8.0f, 8.0f), MakeBrush(target, colors.border).Get(),
                                         1.0f);

            if (popupMaxScroll > 0.0f) {
                const float trackX = popupWidthDip - 7.0f;
                const float trackTop = layout::kPopupPadding + 2.0f;
                const float trackBottom = viewportBottom - 2.0f;
                const float trackHeight = trackBottom - trackTop;
                const float thumbHeight = std::max(24.0f, trackHeight * popupViewportHeight / popupContentHeight);
                const float thumbTop =
                    trackTop + (popupScroll / popupMaxScroll) * (trackHeight - thumbHeight);
                const D2D1_RECT_F thumbRect = D2D1::RectF(trackX, thumbTop, trackX + 3.0f, thumbTop + thumbHeight);
                target->FillRoundedRectangle(D2D1::RoundedRect(thumbRect, 1.5f, 1.5f),
                                             MakeBrush(target, colors.border).Get());
            }

            const HRESULT hr = target->EndDraw();
            if (hr == D2DERR_RECREATE_TARGET) {
                DiscardDeviceResources();
                InvalidateRect(popupHwnd, nullptr, FALSE);
            }
        }
        EndPaint(popupHwnd, &ps);
    }

    // ---- Hit testing and interaction -------------------------------------------------

    Hit HitTest(float x, float y) const {
        if (layoutLayout.outputSelector.Contains(x, y)) {
            return Hit{Target::OutputSelector, 0};
        }
        if (layoutLayout.masterMute.Contains(x, y)) {
            return Hit{Target::MasterMute, 0};
        }
        if (layoutLayout.masterSlider.Contains(x, y)) {
            return Hit{Target::MasterSlider, 0};
        }
        if (layoutLayout.inputSelector.Contains(x, y)) {
            return Hit{Target::InputSelector, 0};
        }
        if (layoutLayout.inputMute.Contains(x, y)) {
            return Hit{Target::InputMute, 0};
        }
        if (layoutLayout.inputSlider.Contains(x, y)) {
            return Hit{Target::InputSlider, 0};
        }
        if (!layoutLayout.InList(x, y)) {
            return Hit{};
        }
        for (const RowLayout& rowLayout : layoutLayout.rows) {
            if (!rowLayout.card.Contains(x, y)) {
                continue;
            }
            if (rowLayout.mute.Contains(x, y)) {
                return Hit{Target::RowMute, rowLayout.index};
            }
            if (rowLayout.slider.Contains(x, y)) {
                return Hit{Target::RowSlider, rowLayout.index};
            }
            if (rowLayout.outputChip.Contains(x, y)) {
                return Hit{Target::OutputChip, rowLayout.index};
            }
            if (rowLayout.hasInput && rowLayout.inputChip.Contains(x, y)) {
                return Hit{Target::InputChip, rowLayout.index};
            }
            return Hit{};
        }
        return Hit{};
    }

    void UpdateMasterFromX(float x) {
        const int percent = SliderPercentFromX(x, layoutLayout.masterSliderTrack);
        if (percent != model.masterVolumePercent) {
            model.masterVolumePercent = percent;
            if (host != nullptr) {
                host->OnMasterVolumeChanged(percent);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void UpdateInputFromX(float x) {
        const int percent = SliderPercentFromX(x, layoutLayout.inputSliderTrack);
        if (percent != model.inputVolumePercent) {
            model.inputVolumePercent = percent;
            if (host != nullptr) {
                host->OnInputVolumeChanged(percent);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void UpdateRowFromX(const RowLayout& rowLayout, float x) {
        if (rowLayout.index >= model.apps.size()) {
            return;
        }
        const int percent = SliderPercentFromX(x, rowLayout.sliderTrack);
        AppRow& app = model.apps[rowLayout.index];
        if (percent != app.volumePercent) {
            app.volumePercent = percent;
            const std::wstring key = app.key;
            if (host != nullptr) {
                host->OnAppVolumeChanged(key, percent);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void OnMouseMove(int px, int py) {
        if (popupVisible) {
            return;
        }
        const float x = static_cast<float>(px) / scale;
        const float y = static_cast<float>(py) / scale;
        if (drag.target == Target::MasterSlider) {
            UpdateMasterFromX(x);
            return;
        }
        if (drag.target == Target::InputSlider) {
            UpdateInputFromX(x);
            return;
        }
        if (drag.target == Target::RowSlider) {
            if (drag.index < layoutLayout.rows.size()) {
                UpdateRowFromX(layoutLayout.rows[drag.index], x);
            }
            return;
        }
        const Hit hit = HitTest(x, y);
        if (hit != hover) {
            hover = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void OnLeftButtonDown(int px, int py) {
        SetFocus(hwnd);
        if (popupVisible) {
            ClosePopup();
            return;
        }
        const float x = static_cast<float>(px) / scale;
        const float y = static_cast<float>(py) / scale;
        const Hit hit = HitTest(x, y);
        switch (hit.target) {
            case Target::OutputSelector:
                if (!model.outputDevices.empty()) {
                    OpenPopup(Flow::Render, std::wstring(), layoutLayout.outputSelector);
                }
                break;
            case Target::InputSelector:
                if (!model.inputDevices.empty()) {
                    OpenPopup(Flow::Capture, std::wstring(), layoutLayout.inputSelector);
                }
                break;
            case Target::MasterMute:
                if (host != nullptr) {
                    host->OnMasterMuteToggled();
                }
                break;
            case Target::MasterSlider:
                drag = hit;
                SetCapture(hwnd);
                UpdateMasterFromX(x);
                break;
            case Target::InputMute:
                if (host != nullptr) {
                    host->OnInputMuteToggled();
                }
                break;
            case Target::InputSlider:
                drag = hit;
                SetCapture(hwnd);
                UpdateInputFromX(x);
                break;
            case Target::RowMute:
                if (hit.index < model.apps.size() && host != nullptr) {
                    host->OnAppMuteToggled(model.apps[hit.index].key);
                }
                break;
            case Target::RowSlider:
                if (hit.index < layoutLayout.rows.size()) {
                    drag = hit;
                    SetCapture(hwnd);
                    UpdateRowFromX(layoutLayout.rows[hit.index], x);
                }
                break;
            case Target::OutputChip:
                if (model.routingAvailable && hit.index < model.apps.size() &&
                    hit.index < layoutLayout.rows.size() && layoutLayout.rows[hit.index].hasInput) {
                    OpenPopup(Flow::Render, model.apps[hit.index].key, layoutLayout.rows[hit.index].outputChip);
                }
                break;
            case Target::InputChip:
                if (model.routingAvailable && hit.index < model.apps.size() &&
                    hit.index < layoutLayout.rows.size() && layoutLayout.rows[hit.index].hasInput) {
                    OpenPopup(Flow::Capture, model.apps[hit.index].key, layoutLayout.rows[hit.index].inputChip);
                }
                break;
            case Target::None:
            default:
                break;
        }
    }

    void OnLeftButtonUp() {
        if (drag.target != Target::None) {
            drag = Hit{};
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
        }
    }

    void OnMouseWheel(int delta, int screenX, int screenY) {
        if (popupVisible || delta == 0) {
            return;
        }
        POINT point{screenX, screenY};
        ScreenToClient(hwnd, &point);
        const float x = static_cast<float>(point.x) / scale;
        const float y = static_cast<float>(point.y) / scale;
        const WheelTarget target = ResolveWheelTarget(layoutLayout, x, y);
        if (target.action == WheelAction::AppVolume) {
            if (host != nullptr && target.appIndex < model.apps.size()) {
                host->OnAppVolumeWheel(model.apps[target.appIndex].key, delta);
            }
            return;
        }
        if (target.action == WheelAction::MasterVolume) {
            if (host != nullptr) {
                host->OnMasterWheel(delta);
            }
            return;
        }
        if (target.action == WheelAction::InputVolume) {
            if (host != nullptr) {
                host->OnInputVolumeWheel(delta);
            }
            return;
        }
        if (target.action != WheelAction::ScrollList) {
            return;
        }
        const float steps = static_cast<float>(delta) / static_cast<float>(WHEEL_DELTA);
        const float next =
            ClampScrollOffset(scrollOffset - steps * kScrollStepDip, layoutLayout.contentHeight,
                              layoutLayout.listViewportHeight);
        if (next != scrollOffset) {
            scrollOffset = next;
            RecomputeLayout();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    // ---- Popup -----------------------------------------------------------------------

    POINT ClientOrigin() const {
        POINT origin{0, 0};
        if (hwnd != nullptr) {
            ClientToScreen(hwnd, &origin);
        }
        return origin;
    }

    void EnsurePopupSize() {
        if (popupHwnd == nullptr) {
            return;
        }
        const int widthPx = static_cast<int>(std::lround(popupWidthDip * scale));
        const int heightPx = static_cast<int>(std::lround((popupViewportHeight + layout::kPopupPadding * 2.0f) * scale));
        SetWindowPos(popupHwnd, nullptr, 0, 0, widthPx, heightPx, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void UpdatePopupLayout() {
        popupContentHeight = static_cast<float>(popupItems.size()) * layout::kPopupItemHeight;
        popupViewportHeight = std::min(popupContentHeight, popupMaxViewportHeightDip);
        popupMaxScroll = std::max(0.0f, popupContentHeight - popupViewportHeight);
        popupScroll = ClampScrollOffset(popupScroll, popupContentHeight, popupViewportHeight);
        EnsurePopupSize();
    }

    void OpenPopup(Flow flow, const std::wstring& appKey, const RectF& anchorDip) {
        if (popupHwnd == nullptr || hwnd == nullptr) {
            return;
        }
        popupItems = BuildDevicePopupItems(model, flow, appKey);
        if (popupItems.empty()) {
            return;
        }
        popupFlow = flow;
        popupAppKey = appKey;
        popupHover = -1;
        popupWidthDip = std::max(anchorDip.Width(), layout::kPopupMinWidth);

        const POINT origin = ClientOrigin();
        popupAnchorPx.left = origin.x + static_cast<LONG>(std::lround(anchorDip.left * scale));
        popupAnchorPx.top = origin.y + static_cast<LONG>(std::lround(anchorDip.top * scale));
        popupAnchorPx.right = origin.x + static_cast<LONG>(std::lround(anchorDip.right * scale));
        popupAnchorPx.bottom = origin.y + static_cast<LONG>(std::lround(anchorDip.bottom * scale));

        HMONITOR monitor = MonitorFromRect(&popupAnchorPx, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT workArea{};
        if (GetMonitorInfoW(monitor, &mi)) {
            workArea = mi.rcWork;
        } else {
            workArea = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        }
        const float workHeightDip = static_cast<float>(workArea.bottom - workArea.top) / scale;
        popupMaxViewportHeightDip =
            std::max(layout::kPopupItemHeight, std::min(kPopupMaxVisibleDip, workHeightDip - 64.0f));

        // Scroll so the checked item is visible from the start.
        int checkedIndex = -1;
        for (std::size_t i = 0; i < popupItems.size(); ++i) {
            if (popupItems[i].checked) {
                checkedIndex = static_cast<int>(i);
                break;
            }
        }
        popupScroll = 0.0f;
        UpdatePopupLayout();
        if (checkedIndex >= 0) {
            const float itemTop = static_cast<float>(checkedIndex) * layout::kPopupItemHeight;
            const float itemBottom = itemTop + layout::kPopupItemHeight;
            if (itemBottom > popupViewportHeight) {
                popupScroll = ClampScrollOffset(itemBottom - popupViewportHeight, popupContentHeight,
                                                popupViewportHeight);
            }
        }

        const int widthPx = static_cast<int>(std::lround(popupWidthDip * scale));
        const int heightPx =
            static_cast<int>(std::lround((popupViewportHeight + layout::kPopupPadding * 2.0f) * scale));
        const int margin = static_cast<int>(std::lround(8.0f * scale));
        const int gap = static_cast<int>(std::lround(kPopupGapDip * scale));

        int x = popupAnchorPx.left;
        const int maxX = workArea.right - widthPx - margin;
        const int minX = workArea.left + margin;
        x = std::clamp(x, minX, std::max(minX, maxX));

        int y = popupAnchorPx.bottom + gap;
        if (y + heightPx > workArea.bottom - margin) {
            y = popupAnchorPx.top - gap - heightPx;
        }
        const int minY = workArea.top + margin;
        const int maxY = workArea.bottom - heightPx - margin;
        y = std::clamp(y, minY, std::max(minY, maxY));

        SetWindowPos(popupHwnd, HWND_TOPMOST, x, y, widthPx, heightPx, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        popupVisible = true;
        InvalidateRect(popupHwnd, nullptr, FALSE);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void ClosePopup() {
        if (!popupVisible) {
            return;
        }
        popupVisible = false;
        popupHover = -1;
        if (popupHwnd != nullptr) {
            ShowWindow(popupHwnd, SW_HIDE);
        }
        if (hwnd != nullptr) {
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void SelectPopupItem(int index) {
        if (index < 0 || index >= static_cast<int>(popupItems.size())) {
            return;
        }
        const PopupItem item = popupItems[index];
        if (!item.enabled) {
            return;
        }
        const Flow flow = popupFlow;
        const std::wstring appKey = popupAppKey;
        ClosePopup();
        if (host != nullptr) {
            if (appKey.empty()) {
                host->OnDefaultDeviceSelected(flow, item.id);
            } else {
                host->OnAppRouteSelected(appKey, flow, item.id);
            }
        }
        if (hwnd != nullptr && IsWindowVisible(hwnd) != FALSE) {
            SetForegroundWindow(hwnd);
        }
    }

    void PopupMouseMove(int py) {
        const float y = static_cast<float>(py) / scale + popupScroll - layout::kPopupPadding;
        int hovered = -1;
        if (y >= 0.0f) {
            const int index = static_cast<int>(std::floor(y / layout::kPopupItemHeight));
            if (index >= 0 && index < static_cast<int>(popupItems.size())) {
                hovered = index;
            }
        }
        if (hovered != popupHover) {
            popupHover = hovered;
            InvalidateRect(popupHwnd, nullptr, FALSE);
        }
    }

    void PopupLeftButtonDown(int py) {
        const float y = static_cast<float>(py) / scale + popupScroll - layout::kPopupPadding;
        if (y < 0.0f) {
            return;
        }
        const int index = static_cast<int>(std::floor(y / layout::kPopupItemHeight));
        SelectPopupItem(index);
    }

    void PopupMouseWheel(int delta) {
        if (popupMaxScroll <= 0.0f) {
            return;
        }
        const float steps = static_cast<float>(delta) / static_cast<float>(WHEEL_DELTA);
        const float next = ClampScrollOffset(popupScroll - steps * kPopupScrollWheelDip, popupContentHeight,
                                             popupViewportHeight);
        if (next != popupScroll) {
            popupScroll = next;
            InvalidateRect(popupHwnd, nullptr, FALSE);
        }
    }

    // ---- Show / hide -----------------------------------------------------------------

    void Show(const RECT* trayRect) {
        if (hwnd == nullptr) {
            return;
        }
        scale = static_cast<float>(GetDpiForSystem()) / 96.0f;
        RecomputeLayout();
        const int widthPx = static_cast<int>(std::lround(layoutLayout.width * scale));
        const int heightPx = static_cast<int>(std::lround(layoutLayout.height * scale));

        HMONITOR monitor = nullptr;
        if (trayRect != nullptr) {
            monitor = MonitorFromRect(trayRect, MONITOR_DEFAULTTOPRIMARY);
        } else {
            monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        }
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT workArea{};
        if (GetMonitorInfoW(monitor, &mi)) {
            workArea = mi.rcWork;
        } else {
            workArea.left = 0;
            workArea.top = 0;
            workArea.right = GetSystemMetrics(SM_CXSCREEN);
            workArea.bottom = GetSystemMetrics(SM_CYSCREEN);
        }
        const POINT position = ComputeFlyoutPosition(workArea, widthPx, heightPx);
        hover = Hit{};
        drag = Hit{};
        ClosePopup();
        SetWindowPos(hwnd, HWND_TOPMOST, position.x, position.y, widthPx, heightPx, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void Hide(bool notifyHost) {
        if (hwnd == nullptr) {
            return;
        }
        ClosePopup();
        drag = Hit{};
        hover = Hit{};
        if (GetCapture() == hwnd) {
            ReleaseCapture();
        }
        const bool wasVisible = IsWindowVisible(hwnd) != FALSE;
        if (wasVisible) {
            ShowWindow(hwnd, SW_HIDE);
        }
        // Release Direct2D targets and cached application bitmaps while the panel is hidden so
        // the process returns to its low idle footprint after the panel has been opened once.
        DiscardDeviceResources();
        if (wasVisible && notifyHost && host != nullptr) {
            host->OnFlyoutHidden();
        }
    }

    void SetModel(const UiModel& next) {
        model = next;
        if (hwnd == nullptr) {
            return;
        }
        RecomputeLayout();
        if (IsWindowVisible(hwnd) != FALSE) {
            const int widthPx = static_cast<int>(std::lround(layoutLayout.width * scale));
            const int heightPx = static_cast<int>(std::lround(layoutLayout.height * scale));
            RECT rc{};
            GetWindowRect(hwnd, &rc);
            if (rc.right - rc.left != widthPx || rc.bottom - rc.top != heightPx) {
                // Keep the bottom-right corner docked above the taskbar when the list grows or
                // shrinks, so added rows never push controls below the work area.
                const int newLeft = rc.right - widthPx;
                const int newTop = rc.bottom - heightPx;
                SetWindowPos(hwnd, nullptr, newLeft, newTop, widthPx, heightPx,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (popupVisible && popupHwnd != nullptr) {
            InvalidateRect(popupHwnd, nullptr, FALSE);
        }
    }

    void SetMasterVolumeState(int percent, bool muted) {
        if (model.masterVolumePercent == percent && model.masterMuted == muted) {
            return;
        }
        model.masterVolumePercent = percent;
        model.masterMuted = muted;
        if (hwnd != nullptr && IsWindowVisible(hwnd) != FALSE) {
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void SetInputVolumeState(int percent, bool muted) {
        if (model.inputVolumePercent == percent && model.inputMuted == muted) {
            return;
        }
        model.inputVolumePercent = percent;
        model.inputMuted = muted;
        if (hwnd != nullptr && IsWindowVisible(hwnd) != FALSE) {
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    void SetAppVolumeState(const std::wstring& key, int percent) {
        for (AppRow& app : model.apps) {
            if (app.key != key) {
                continue;
            }
            if (app.volumePercent == percent) {
                return;
            }
            app.volumePercent = percent;
            if (hwnd != nullptr && IsWindowVisible(hwnd) != FALSE) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return;
        }
    }

    FlyoutWindow::Snapshot GetSnapshot() const {
        FlyoutWindow::Snapshot snapshot;
        if (hwnd == nullptr) {
            return snapshot;
        }
        snapshot.visible = IsWindowVisible(hwnd) != FALSE;
        snapshot.popupVisible = popupVisible;
        snapshot.scrollOffset = scrollOffset;
        if (snapshot.visible) {
            RECT wr{};
            GetWindowRect(hwnd, &wr);
            snapshot.client = wr;
            snapshot.outputSelector = ToScreenPx(layoutLayout.outputSelector);
            snapshot.masterMute = ToScreenPx(layoutLayout.masterMute);
            snapshot.masterSliderTrack = ToScreenPx(layoutLayout.masterSliderTrack);
            snapshot.inputSelector = ToScreenPx(layoutLayout.inputSelector);
            snapshot.inputMute = ToScreenPx(layoutLayout.inputMute);
            snapshot.inputSliderTrack = ToScreenPx(layoutLayout.inputSliderTrack);
            snapshot.list = ToScreenPx(
                RectF{0.0f, layoutLayout.listTop, layoutLayout.width,
                      layoutLayout.listTop + layoutLayout.listViewportHeight});
            const int listTop = wr.top + static_cast<int>(std::lround(layoutLayout.listTop * scale));
            const int listBottom = wr.top + static_cast<int>(std::lround((layoutLayout.listTop +
                                                                            layoutLayout.listViewportHeight) * scale));
            for (const RowLayout& rowLayout : layoutLayout.rows) {
                if (rowLayout.index >= model.apps.size() || rowLayout.index >= layoutLayout.rows.size()) {
                    continue;
                }
                FlyoutWindow::SnapshotRow row;
                row.key = model.apps[rowLayout.index].key;
                row.hasInput = rowLayout.hasInput;
                row.sliderTrack = ToScreenPx(rowLayout.sliderTrack);
                row.mute = ToScreenPx(rowLayout.mute);
                row.outputChip = ToScreenPx(rowLayout.outputChip);
                row.inputChip = ToScreenPx(rowLayout.inputChip);
                // Only include rows that are fully visible inside the list viewport.
                RECT card = ToScreenPx(rowLayout.card);
                if (card.top >= listTop && card.bottom <= listBottom) {
                    snapshot.rows.push_back(std::move(row));
                }
            }
        }
        if (popupVisible && popupHwnd != nullptr) {
            RECT wr{};
            GetWindowRect(popupHwnd, &wr);
            snapshot.popupVisible = true;
            for (std::size_t i = 0; i < popupItems.size(); ++i) {
                const float top = layout::kPopupPadding + static_cast<float>(i) * layout::kPopupItemHeight - popupScroll;
                RECT item{};
                item.left = wr.left + static_cast<LONG>(std::lround(layout::kPopupPadding * scale));
                item.right = wr.left + static_cast<LONG>(std::lround((popupWidthDip - layout::kPopupPadding) * scale));
                item.top = wr.top + static_cast<LONG>(std::lround(top * scale));
                item.bottom = wr.top + static_cast<LONG>(std::lround((top + layout::kPopupItemHeight) * scale));
                snapshot.popupItemRects.push_back(item);
                snapshot.popupItemIds.push_back(popupItems[i].id);
            }
        }
        return snapshot;
    }

    float popupMaxViewportHeightDip = kPopupMaxVisibleDip;

    // ---- Window procedures -----------------------------------------------------------

    static LRESULT CALLBACK FlyoutWndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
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
            case WM_MOUSEMOVE:
                self->OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                return 0;
            case WM_LBUTTONDOWN:
                self->OnLeftButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                return 0;
            case WM_LBUTTONUP:
                self->OnLeftButtonUp();
                return 0;
            case WM_CAPTURECHANGED:
                self->drag = Hit{};
                return 0;
            case WM_MOUSEWHEEL:
                self->OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam), GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                return 0;
            case WM_KEYDOWN:
                if (wParam == VK_ESCAPE) {
                    if (self->popupVisible) {
                        self->ClosePopup();
                    } else {
                        self->Hide(true);
                    }
                    return 0;
                }
                break;
            case WM_ACTIVATE:
                if (LOWORD(wParam) == WA_INACTIVE) {
                    self->Hide(true);
                }
                return 0;
            case WM_CLOSE:
                self->Hide(true);
                return 0;
            case WM_NCDESTROY:
                self->hwnd = nullptr;
                SetWindowLongPtrW(window, GWLP_USERDATA, 0);
                return 0;
            default:
                break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    static LRESULT CALLBACK PopupWndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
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
            case WM_MOUSEACTIVATE:
                // The popup must never take activation from the flyout, otherwise the flyout receives
                // WM_ACTIVATE(WA_INACTIVE) and hides itself before the selection is handled.
                return MA_NOACTIVATE;
            case WM_PAINT:
                self->PaintPopup();
                return 0;
            case WM_MOUSEMOVE:
                self->PopupMouseMove(GET_Y_LPARAM(lParam));
                return 0;
            case WM_LBUTTONDOWN:
                self->PopupLeftButtonDown(GET_Y_LPARAM(lParam));
                return 0;
            case WM_MOUSEWHEEL:
                self->PopupMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam));
                return 0;
            case WM_NCDESTROY:
                self->popupHwnd = nullptr;
                SetWindowLongPtrW(window, GWLP_USERDATA, 0);
                return 0;
            default:
                break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

FlyoutWindow::FlyoutWindow() : m_impl(std::make_unique<Impl>()) {}
FlyoutWindow::~FlyoutWindow() {
    Destroy();
}

bool FlyoutWindow::Create(HINSTANCE instance, IUiHost* host) {
    if (m_impl == nullptr) {
        return false;
    }
    if (m_impl->hwnd != nullptr) {
        m_impl->host = host;
        return true;
    }
    m_impl->instance = instance;
    m_impl->host = host;
    return m_impl->CreateWindowAndPopup();
}

void FlyoutWindow::Destroy() {
    if (m_impl == nullptr) {
        return;
    }
    if (m_impl->popupHwnd != nullptr) {
        DestroyWindow(m_impl->popupHwnd);
        m_impl->popupHwnd = nullptr;
    }
    if (m_impl->hwnd != nullptr) {
        DestroyWindow(m_impl->hwnd);
        m_impl->hwnd = nullptr;
    }
    m_impl->DiscardDeviceResources();
    m_impl->formatsReady = false;
    m_impl->bodyLeft.Reset();
    m_impl->bodyBoldLeft.Reset();
    m_impl->bodyRight.Reset();
    m_impl->smallLeft.Reset();
    m_impl->smallBoldLeft.Reset();
    m_impl->smallRight.Reset();
    m_impl->chipText.Reset();
    m_impl->emptyCenter.Reset();
    m_impl->centerBold.Reset();
    m_impl->glyphCenter.Reset();
    m_impl->glyphSmallCenter.Reset();
    m_impl->glyphTinyCenter.Reset();
    m_impl->dwrite.Reset();
    m_impl->d2dFactory.Reset();
    m_impl->wicFactory.Reset();
}

HWND FlyoutWindow::Handle() const {
    return m_impl != nullptr ? m_impl->hwnd : nullptr;
}

bool FlyoutWindow::IsVisible() const {
    return m_impl != nullptr && m_impl->hwnd != nullptr && IsWindowVisible(m_impl->hwnd) != FALSE;
}

bool FlyoutWindow::HasDeviceResources() const {
    return m_impl != nullptr &&
           (m_impl->renderTarget != nullptr || m_impl->popupTarget != nullptr || !m_impl->iconCache.empty());
}

void FlyoutWindow::SetTheme(const ThemeColors& colors) {
    if (m_impl == nullptr) {
        return;
    }
    m_impl->colors = colors;
    if (m_impl->hwnd != nullptr) {
        InvalidateRect(m_impl->hwnd, nullptr, FALSE);
    }
    if (m_impl->popupHwnd != nullptr) {
        InvalidateRect(m_impl->popupHwnd, nullptr, FALSE);
    }
}

void FlyoutWindow::SetModel(const UiModel& model) {
    if (m_impl != nullptr) {
        m_impl->SetModel(model);
    }
}

void FlyoutWindow::SetMasterVolumeState(int percent, bool muted) {
    if (m_impl != nullptr) {
        m_impl->SetMasterVolumeState(percent, muted);
    }
}

void FlyoutWindow::SetInputVolumeState(int percent, bool muted) {
    if (m_impl != nullptr) {
        m_impl->SetInputVolumeState(percent, muted);
    }
}

void FlyoutWindow::SetAppVolumeState(const std::wstring& key, int percent) {
    if (m_impl != nullptr) {
        m_impl->SetAppVolumeState(key, percent);
    }
}

void FlyoutWindow::Show(const RECT* trayRect) {
    if (m_impl != nullptr) {
        m_impl->Show(trayRect);
    }
}

void FlyoutWindow::Hide(bool notifyHost) {
    if (m_impl != nullptr) {
        m_impl->Hide(notifyHost);
    }
}

FlyoutWindow::Snapshot FlyoutWindow::GetSnapshot() const {
    if (m_impl == nullptr) {
        return Snapshot{};
    }
    return m_impl->GetSnapshot();
}

}  // namespace volroute
