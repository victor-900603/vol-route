#include "ui/Layout.h"

#include <algorithm>
#include <cmath>

#include "core/Localization.h"
#include "core/Text.h"
#include "core/VolumeCurve.h"

namespace volroute {

FlyoutLayout ComputeFlyoutLayout(const UiModel& model, float scrollOffset) {
    using namespace layout;

    FlyoutLayout result;
    result.width = kWidth;
    const float left = kPadding;
    const float right = kWidth - kPadding;
    float y = 10.0f;

    // Each device section keeps its dropdown and volume controls on one line:
    // [selector] [mute] [slider] [percent].
    const float selectorRight = left + kSelectorWidth;
    const float muteLeft = selectorRight + 8.0f;
    const float sliderLeft = muteLeft + 38.0f;
    const auto placeRow = [&](RectF& selector, RectF& mute, RectF& slider, RectF& track, RectF& percent,
                              float rowTop) {
        selector = {left, rowTop + 1.0f, selectorRight, rowTop + 1.0f + kSelectorHeight};
        mute = {muteLeft, rowTop + 1.0f, muteLeft + 34.0f, rowTop + 35.0f};
        slider = {sliderLeft - 6.0f, rowTop, right, rowTop + kMasterHeight};
        track = {sliderLeft + 4.0f, rowTop + 10.0f, right - 48.0f, rowTop + 26.0f};
        percent = {right - 44.0f, rowTop, right, rowTop + kMasterHeight};
    };

    result.outputCaption = {left, y, right, y + kCaptionHeight};
    y += kCaptionHeight + kCaptionGap;
    placeRow(result.outputSelector, result.masterMute, result.masterSlider, result.masterSliderTrack,
             result.masterPercent, y);
    y += kMasterHeight + kSectionGap;

    result.inputCaption = {left, y, right, y + kCaptionHeight};
    y += kCaptionHeight + kCaptionGap;
    placeRow(result.inputSelector, result.inputMute, result.inputSlider, result.inputSliderTrack,
             result.inputPercent, y);
    y += kMasterHeight + 12.0f;

    result.dividerLabel = {left, y, right, y + kDividerHeight};
    y += kDividerHeight;
    result.listTop = y;

    float contentHeight = 0.0f;
    std::vector<float> rowTops;
    rowTops.reserve(model.apps.size());
    for (std::size_t i = 0; i < model.apps.size(); ++i) {
        if (i > 0) {
            contentHeight += kRowGap;
        }
        rowTops.push_back(contentHeight);
        contentHeight += kRowHeight;
    }
    result.contentHeight = contentHeight;
    result.listViewportHeight =
        model.apps.empty() ? kEmptyListHeight : std::min(contentHeight, kMaxListHeight);
    result.maxScroll = std::max(0.0f, contentHeight - result.listViewportHeight);
    result.scrollOffset = ClampScrollOffset(scrollOffset, contentHeight, result.listViewportHeight);
    result.height = result.listTop + result.listViewportHeight + kBottomPadding;

    result.rows.reserve(model.apps.size());
    for (std::size_t i = 0; i < model.apps.size(); ++i) {
        RowLayout row;
        row.index = i;
        row.hasInput = model.apps[i].showInput;
        const float top = result.listTop + rowTops[i] - result.scrollOffset;
        row.card = {left, top, right, top + kRowHeight};
        row.icon = {left + 12.0f, top + 8.0f, left + 40.0f, top + 36.0f};
        row.name = {left + 48.0f, top + 6.0f, right - 126.0f, top + 40.0f};
        row.percent = {right - 122.0f, top + 6.0f, right - 46.0f, top + 40.0f};
        row.mute = {right - 42.0f, top + 7.0f, right - 8.0f, top + 41.0f};
        row.slider = {left + 44.0f, top + 42.0f, right - 10.0f, top + 70.0f};
        row.sliderTrack = {left + 48.0f, top + 50.0f, right - 12.0f, top + 62.0f};
        const float chipsTop = top + 72.0f;
        const float chipsBottom = chipsTop + 26.0f;
        const float chipsLeft = left + 48.0f;
        const float chipsRight = right - 12.0f;
        const float gap = 6.0f;
        if (row.hasInput) {
            const float chipWidth = (chipsRight - chipsLeft - gap) * 0.5f;
            row.outputChip = {chipsLeft, chipsTop, chipsLeft + chipWidth, chipsBottom};
            row.inputChip = {chipsLeft + chipWidth + gap, chipsTop, chipsRight, chipsBottom};
        } else {
            row.outputChip = {chipsLeft, chipsTop, chipsRight, chipsBottom};
        }
        result.rows.push_back(row);
    }
    return result;
}

float ClampScrollOffset(float offset, float contentHeight, float viewportHeight) {
    const float maxScroll = std::max(0.0f, contentHeight - viewportHeight);
    if (!(offset > 0.0f)) {
        return 0.0f;
    }
    return offset > maxScroll ? maxScroll : offset;
}

int SliderPercentFromX(float x, const RectF& track) {
    if (!(track.Width() > 0.0f)) {
        return 0;
    }
    const float fraction = (x - track.left) / track.Width();
    if (!(fraction > 0.0f)) {
        return 0;
    }
    if (fraction >= 1.0f) {
        return 100;
    }
    return ClampVolumePercent(static_cast<int>(std::lround(fraction * 100.0f)));
}

float SliderThumbX(int percent, const RectF& track) {
    return track.left + track.Width() * (static_cast<float>(ClampVolumePercent(percent)) / 100.0f);
}

POINT ComputeFlyoutPosition(const RECT& workArea, int widthPx, int heightPx) {
    constexpr int margin = 8;
    // Always dock to the work-area corner so the panel does not drift sideways when the tray
    // icon moves between the visible notification area and the overflow flyout.
    int x = workArea.right - widthPx - margin;
    int y = workArea.bottom - heightPx - margin;
    const int minX = workArea.left + margin;
    const int maxX = workArea.right - widthPx - margin;
    if (x > maxX) {
        x = maxX;
    }
    if (x < minX) {
        x = minX;
    }
    const int minY = workArea.top + margin;
    const int maxY = workArea.bottom - heightPx - margin;
    if (y > maxY) {
        y = maxY;
    }
    if (y < minY) {
        y = minY;
    }
    return POINT{x, y};
}

WheelTarget ResolveWheelTarget(const FlyoutLayout& layout, float x, float y) {
    if (layout.masterSlider.Contains(x, y)) {
        return WheelTarget{WheelAction::MasterVolume, 0};
    }
    if (layout.inputSlider.Contains(x, y)) {
        return WheelTarget{WheelAction::InputVolume, 0};
    }
    if (layout.InList(x, y)) {
        for (const RowLayout& row : layout.rows) {
            if (row.slider.Contains(x, y)) {
                return WheelTarget{WheelAction::AppVolume, row.index};
            }
        }
        if (layout.maxScroll > 0.0f) {
            return WheelTarget{WheelAction::ScrollList, 0};
        }
    }
    return WheelTarget{};
}

std::vector<PopupItem> BuildDevicePopupItems(const UiModel& model, Flow flow, const std::wstring& appKey) {
    std::vector<PopupItem> items;
    const std::vector<DeviceItem>& devices = flow == Flow::Render ? model.outputDevices : model.inputDevices;

    if (appKey.empty()) {
        items.reserve(devices.size());
        for (const DeviceItem& device : devices) {
            items.push_back(PopupItem{device.id, device.name, device.isDefault, true});
        }
        return items;
    }

    std::wstring current;
    for (const AppRow& row : model.apps) {
        if (row.key == appKey) {
            current = flow == Flow::Render ? row.outputDeviceId : row.inputDeviceId;
            break;
        }
    }

    items.push_back(PopupItem{std::wstring(), Translate(Str::FollowSystemDefault, model.language), current.empty(),
                              true});
    bool currentFound = false;
    for (const DeviceItem& device : devices) {
        const bool checked = !current.empty() && ToLowerInvariant(device.id) == ToLowerInvariant(current);
        currentFound = currentFound || checked;
        items.push_back(PopupItem{device.id, device.name, checked, true});
    }
    if (!current.empty() && !currentFound) {
        items.push_back(PopupItem{current, Translate(Str::DeviceUnavailable, model.language), true, false});
    }
    return items;
}

}  // namespace volroute
