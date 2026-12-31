#pragma once

#include <windows.h>

#include <cstddef>
#include <string>
#include <vector>

#include "core/AudioFlow.h"
#include "ui/UiModel.h"

namespace volroute {

// Layout values are device-independent pixels (dip). The window multiplies them by the
// system scale factor; the Direct2D render target uses the same DPI for drawing.
struct RectF {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
    bool Contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
};

namespace layout {

inline constexpr float kWidth = 420.0f;
inline constexpr float kPadding = 16.0f;
inline constexpr float kCaptionHeight = 16.0f;
inline constexpr float kCaptionGap = 4.0f;
inline constexpr float kSelectorHeight = 34.0f;
inline constexpr float kSectionGap = 10.0f;
inline constexpr float kMasterHeight = 36.0f;
inline constexpr float kSelectorWidth = 180.0f;
inline constexpr float kDividerHeight = 26.0f;
inline constexpr float kRowGap = 6.0f;
// Every row reserves a routing strip below the volume slider: the output device chip is always
// available, and the input device chip is added when the application uses an input device.
inline constexpr float kRowHeight = 104.0f;
inline constexpr float kMaxListHeight = 420.0f;
inline constexpr float kEmptyListHeight = 64.0f;
inline constexpr float kBottomPadding = 12.0f;

// Selector popup (dip).
inline constexpr float kPopupPadding = 6.0f;
inline constexpr float kPopupItemHeight = 34.0f;
inline constexpr float kPopupMinWidth = 240.0f;

}  // namespace layout

struct RowLayout {
    std::size_t index = 0;
    RectF card;
    RectF icon;
    RectF name;
    RectF percent;
    RectF mute;
    RectF slider;       // hit / drag area
    RectF sliderTrack;  // horizontal span mapped to 0..100 %
    RectF outputChip;   // always present
    RectF inputChip;    // only present when hasInput is true
    bool hasInput = false;
};

struct FlyoutLayout {
    float width = layout::kWidth;
    float height = 0.0f;

    RectF outputCaption;
    RectF outputSelector;
    RectF masterMute;
    RectF masterSlider;        // hit / drag area
    RectF masterSliderTrack;   // horizontal span mapped to 0..100 %
    RectF masterPercent;
    RectF inputCaption;
    RectF inputSelector;
    RectF inputMute;
    RectF inputSlider;        // hit / drag area
    RectF inputSliderTrack;   // horizontal span mapped to 0..100 %
    RectF inputPercent;
    RectF dividerLabel;

    float listTop = 0.0f;
    float listViewportHeight = 0.0f;
    float contentHeight = 0.0f;  // total height of all rows including gaps
    float maxScroll = 0.0f;
    float scrollOffset = 0.0f;

    std::vector<RowLayout> rows;

    bool InList(float x, float y) const {
        return x >= 0.0f && x < width && y >= listTop && y < listTop + listViewportHeight;
    }
};

FlyoutLayout ComputeFlyoutLayout(const UiModel& model, float scrollOffset);

float ClampScrollOffset(float offset, float contentHeight, float viewportHeight);

// Converts a horizontal position inside a track rect to 0..100.
int SliderPercentFromX(float x, const RectF& track);

// Horizontal centre of the thumb for the given percentage.
float SliderThumbX(int percent, const RectF& track);

// Places the flyout in the bottom-right corner of the monitor work area above the taskbar,
// clamped so the whole panel stays inside the work area.
POINT ComputeFlyoutPosition(const RECT& workArea, int widthPx, int heightPx);

enum class WheelAction {
    None,
    MasterVolume,
    InputVolume,
    AppVolume,
    ScrollList,
};

struct WheelTarget {
    WheelAction action = WheelAction::None;
    std::size_t appIndex = 0;
};

// Chooses what a mouse wheel notch does inside the flyout: only the master, input and
// application sliders adjust volume, a scrollable application list scrolls, and every other
// position is ignored.
WheelTarget ResolveWheelTarget(const FlyoutLayout& layout, float x, float y);

struct PopupItem {
    std::wstring id;  // endpoint id; empty means "follow system default"
    std::wstring label;
    bool checked = false;
    bool enabled = true;
};

// Items for a device dropdown. appKey empty selects the system default device; a non-empty
// key selects the stored route of that application (with a leading "follow default" item).
std::vector<PopupItem> BuildDevicePopupItems(const UiModel& model, Flow flow, const std::wstring& appKey);

}  // namespace volroute
