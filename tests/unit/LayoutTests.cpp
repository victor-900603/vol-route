#include "ui/Layout.h"

#include <gtest/gtest.h>

#include <string>

namespace volroute {
namespace {

AppRow MakeRow(const std::wstring& key, bool showInput = false) {
    AppRow row;
    row.key = key;
    row.exePath = key;
    row.displayName = key;
    row.showInput = showInput;
    return row;
}

UiModel MakeModel(std::size_t appCount, std::size_t inputRows = 0) {
    UiModel model;
    model.language = ResolvedLanguage::En;
    for (std::size_t i = 0; i < appCount; ++i) {
        model.apps.push_back(MakeRow(L"app" + std::to_wstring(i) + L".exe", i < inputRows));
    }
    model.outputDevices = {{L"out-a", L"Speakers", true}, {L"out-b", L"Headset", false}};
    model.inputDevices = {{L"in-a", L"Microphone", true}, {L"in-b", L"USB Mic", false}};
    return model;
}

TEST(LayoutTests, EmptyModelHasCompactList) {
    const UiModel model = MakeModel(0);
    const FlyoutLayout layout = ComputeFlyoutLayout(model, 0.0f);

    EXPECT_FLOAT_EQ(layout.width, layout::kWidth);
    EXPECT_FLOAT_EQ(layout.listViewportHeight, layout::kEmptyListHeight);
    EXPECT_FLOAT_EQ(layout.contentHeight, 0.0f);
    EXPECT_FLOAT_EQ(layout.maxScroll, 0.0f);
    EXPECT_FLOAT_EQ(layout.height, layout.listTop + layout::kEmptyListHeight + layout::kBottomPadding);
    EXPECT_TRUE(layout.rows.empty());
    // Each section places its selector, mute button, slider and percentage on one row.
    EXPECT_FLOAT_EQ(layout.outputSelector.top, layout.masterMute.top);
    EXPECT_LE(layout.outputSelector.right, layout.masterMute.left);
    EXPECT_LE(layout.masterMute.right, layout.masterSliderTrack.left);
    EXPECT_LE(layout.masterSliderTrack.right, layout.masterPercent.left);
    EXPECT_FLOAT_EQ(layout.inputSelector.top, layout.inputMute.top);
    EXPECT_LE(layout.inputSelector.right, layout.inputMute.left);
    EXPECT_LE(layout.inputMute.right, layout.inputSliderTrack.left);
    EXPECT_LE(layout.inputSliderTrack.right, layout.inputPercent.left);
    EXPECT_LT(layout.outputSelector.bottom, layout.inputCaption.top);
    EXPECT_LT(layout.inputSelector.bottom, layout.dividerLabel.top);
    EXPECT_LT(layout.inputSliderTrack.bottom, layout.dividerLabel.top);
    EXPECT_LE(layout.dividerLabel.bottom, layout.listTop + 0.01f);
    EXPECT_GT(layout.outputSelector.Width(), 120.0f);
    EXPECT_GT(layout.masterSliderTrack.Width(), 90.0f);
    EXPECT_GT(layout.inputSliderTrack.Width(), 90.0f);
}

TEST(LayoutTests, RowsHaveOutputChipAlwaysAndInputChipWhenUsed) {
    const UiModel model = MakeModel(2, 1);
    const FlyoutLayout layout = ComputeFlyoutLayout(model, 0.0f);

    ASSERT_EQ(layout.rows.size(), 2u);
    EXPECT_FLOAT_EQ(layout.contentHeight, layout::kRowHeight * 2.0f + layout::kRowGap);

    const RowLayout& first = layout.rows[0];
    EXPECT_TRUE(first.hasInput);
    EXPECT_GT(first.inputChip.Width(), 0.0f);
    EXPECT_FLOAT_EQ(first.outputChip.top, first.inputChip.top);
    EXPECT_LT(first.outputChip.right, first.inputChip.left);

    const RowLayout& second = layout.rows[1];
    EXPECT_FALSE(second.hasInput);
    EXPECT_GT(second.outputChip.Width(), first.outputChip.Width() * 1.5f);
    EXPECT_FLOAT_EQ(second.inputChip.Width(), 0.0f);
    EXPECT_GT(second.outputChip.top, first.card.bottom);
    EXPECT_FLOAT_EQ(second.outputChip.top, first.card.bottom + layout::kRowGap + 72.0f);
}

TEST(LayoutTests, ListIsCappedAndScrollOffsetIsClamped) {
    const UiModel model = MakeModel(8);
    const FlyoutLayout unscrolled = ComputeFlyoutLayout(model, 0.0f);
    EXPECT_GT(unscrolled.contentHeight, layout::kMaxListHeight);
    EXPECT_FLOAT_EQ(unscrolled.listViewportHeight, layout::kMaxListHeight);
    EXPECT_FLOAT_EQ(unscrolled.maxScroll, unscrolled.contentHeight - layout::kMaxListHeight);

    const FlyoutLayout scrolled = ComputeFlyoutLayout(model, 100000.0f);
    EXPECT_FLOAT_EQ(scrolled.scrollOffset, scrolled.maxScroll);
    EXPECT_FLOAT_EQ(scrolled.rows[0].card.top, scrolled.listTop - scrolled.maxScroll);

    const FlyoutLayout negative = ComputeFlyoutLayout(model, -50.0f);
    EXPECT_FLOAT_EQ(negative.scrollOffset, 0.0f);
}

TEST(LayoutTests, InListChecksViewportBounds) {
    const FlyoutLayout layout = ComputeFlyoutLayout(MakeModel(1), 0.0f);
    EXPECT_TRUE(layout.InList(10.0f, layout.listTop));
    EXPECT_TRUE(layout.InList(layout.width - 1.0f, layout.listTop + layout.listViewportHeight - 1.0f));
    EXPECT_FALSE(layout.InList(-1.0f, layout.listTop));
    EXPECT_FALSE(layout.InList(layout.width, layout.listTop));
    EXPECT_FALSE(layout.InList(10.0f, layout.listTop - 0.5f));
    EXPECT_FALSE(layout.InList(10.0f, layout.listTop + layout.listViewportHeight));
}

TEST(LayoutTests, ClampScrollOffsetHandlesEdgeCases) {
    EXPECT_FLOAT_EQ(ClampScrollOffset(0.0f, 100.0f, 40.0f), 0.0f);
    EXPECT_FLOAT_EQ(ClampScrollOffset(30.0f, 100.0f, 40.0f), 30.0f);
    EXPECT_FLOAT_EQ(ClampScrollOffset(90.0f, 100.0f, 40.0f), 60.0f);
    EXPECT_FLOAT_EQ(ClampScrollOffset(10.0f, 20.0f, 40.0f), 0.0f);
    EXPECT_FLOAT_EQ(ClampScrollOffset(-10.0f, 100.0f, 40.0f), 0.0f);
}

TEST(LayoutTests, SliderPercentMapsLinearlyAndClamps) {
    const RectF track{100.0f, 0.0f, 300.0f, 12.0f};
    EXPECT_EQ(SliderPercentFromX(100.0f, track), 0);
    EXPECT_EQ(SliderPercentFromX(300.0f, track), 100);
    EXPECT_EQ(SliderPercentFromX(200.0f, track), 50);
    EXPECT_EQ(SliderPercentFromX(150.0f, track), 25);
    EXPECT_EQ(SliderPercentFromX(0.0f, track), 0);
    EXPECT_EQ(SliderPercentFromX(1000.0f, track), 100);
    EXPECT_EQ(SliderPercentFromX(200.0f, RectF{0.0f, 0.0f, 0.0f, 10.0f}), 0);
}

TEST(LayoutTests, SliderThumbXFollowsPercent) {
    const RectF track{100.0f, 0.0f, 300.0f, 12.0f};
    EXPECT_FLOAT_EQ(SliderThumbX(0, track), 100.0f);
    EXPECT_FLOAT_EQ(SliderThumbX(50, track), 200.0f);
    EXPECT_FLOAT_EQ(SliderThumbX(100, track), 300.0f);
    EXPECT_FLOAT_EQ(SliderThumbX(-20, track), 100.0f);
    EXPECT_FLOAT_EQ(SliderThumbX(150, track), 300.0f);
}

TEST(LayoutTests, FlyoutPositionDocksToBottomRightCornerOfWorkArea) {
    const RECT work{0, 0, 1920, 1040};
    const POINT positioned = ComputeFlyoutPosition(work, 420, 500);
    EXPECT_EQ(positioned.x, 1920 - 420 - 8);
    EXPECT_EQ(positioned.y, 1040 - 500 - 8);

    // A work area offset on another monitor still docks to its own bottom-right corner.
    const RECT secondary{100, 50, 2100, 1090};
    const POINT onSecondary = ComputeFlyoutPosition(secondary, 420, 500);
    EXPECT_EQ(onSecondary.x, 2100 - 420 - 8);
    EXPECT_EQ(onSecondary.y, 1090 - 500 - 8);

    // A work area narrower than the panel is clamped to the left margin.
    const RECT narrow{0, 0, 320, 600};
    const POINT clampedLeft = ComputeFlyoutPosition(narrow, 420, 300);
    EXPECT_EQ(clampedLeft.x, 8);

    // Too tall for the work area: clamped to the top margin.
    const POINT tall = ComputeFlyoutPosition(work, 420, 2000);
    EXPECT_EQ(tall.y, 8);
}

TEST(LayoutTests, WheelOverMasterSliderTargetsMasterVolume) {
    const FlyoutLayout layout = ComputeFlyoutLayout(MakeModel(2), 0.0f);
    const RectF track = layout.masterSlider;
    const WheelTarget target = ResolveWheelTarget(layout, (track.left + track.right) * 0.5f,
                                                  (track.top + track.bottom) * 0.5f);
    EXPECT_EQ(target.action, WheelAction::MasterVolume);
    EXPECT_EQ(ResolveWheelTarget(layout, 5.0f, 5.0f).action, WheelAction::None);
    EXPECT_EQ(ResolveWheelTarget(layout, layout.outputSelector.left + 4.0f, layout.outputSelector.top + 4.0f).action,
              WheelAction::None);
}

TEST(LayoutTests, WheelOverInputSliderTargetsInputVolume) {
    const FlyoutLayout layout = ComputeFlyoutLayout(MakeModel(2), 0.0f);
    const RectF slider = layout.inputSlider;
    const WheelTarget target = ResolveWheelTarget(layout, (slider.left + slider.right) * 0.5f,
                                                  (slider.top + slider.bottom) * 0.5f);
    EXPECT_EQ(target.action, WheelAction::InputVolume);
    const RectF mute = layout.inputMute;
    EXPECT_EQ(ResolveWheelTarget(layout, (mute.left + mute.right) * 0.5f, (mute.top + mute.bottom) * 0.5f).action,
              WheelAction::None);
    const RectF selector = layout.inputSelector;
    EXPECT_EQ(ResolveWheelTarget(layout, (selector.left + selector.right) * 0.5f,
                                 (selector.top + selector.bottom) * 0.5f)
                  .action,
              WheelAction::None);
}

TEST(LayoutTests, WheelOverRowSliderTargetsThatApplication) {
    const FlyoutLayout layout = ComputeFlyoutLayout(MakeModel(2), 0.0f);
    for (std::size_t i = 0; i < layout.rows.size(); ++i) {
        const RowLayout& row = layout.rows[i];
        const RectF slider = row.slider;
        const WheelTarget target = ResolveWheelTarget(layout, (slider.left + slider.right) * 0.5f,
                                                      (slider.top + slider.bottom) * 0.5f);
        EXPECT_EQ(target.action, WheelAction::AppVolume);
        EXPECT_EQ(target.appIndex, i);
    }
}

TEST(LayoutTests, WheelOverScrollableListNonSliderScrolls) {
    const FlyoutLayout layout = ComputeFlyoutLayout(MakeModel(8), 0.0f);
    ASSERT_GT(layout.maxScroll, 0.0f);
    const RowLayout& row = layout.rows[0];
    const float bodyX = row.icon.left + 4.0f;
    const float bodyY = row.icon.top + 4.0f;
    EXPECT_EQ(ResolveWheelTarget(layout, bodyX, bodyY).action, WheelAction::ScrollList);
    const RectF chip = row.outputChip;
    EXPECT_EQ(ResolveWheelTarget(layout, (chip.left + chip.right) * 0.5f, (chip.top + chip.bottom) * 0.5f).action,
              WheelAction::ScrollList);
    const WheelTarget slider = ResolveWheelTarget(
        layout, (row.slider.left + row.slider.right) * 0.5f, (row.slider.top + row.slider.bottom) * 0.5f);
    EXPECT_EQ(slider.action, WheelAction::AppVolume);
    EXPECT_EQ(slider.appIndex, 0u);
}

TEST(LayoutTests, WheelOutsideSlidersNeverAdjustsVolume) {
    const FlyoutLayout layout = ComputeFlyoutLayout(MakeModel(2), 0.0f);
    ASSERT_FLOAT_EQ(layout.maxScroll, 0.0f);
    const RowLayout& row = layout.rows[1];
    EXPECT_EQ(ResolveWheelTarget(layout, row.icon.left + 2.0f, row.icon.top + 2.0f).action, WheelAction::None);
    const RectF mute = row.mute;
    EXPECT_EQ(ResolveWheelTarget(layout, (mute.left + mute.right) * 0.5f, (mute.top + mute.bottom) * 0.5f).action,
              WheelAction::None);
    const RectF outputChip = row.outputChip;
    EXPECT_EQ(ResolveWheelTarget(layout, (outputChip.left + outputChip.right) * 0.5f,
                                 (outputChip.top + outputChip.bottom) * 0.5f)
                  .action,
              WheelAction::None);
    const float gapY = layout.rows[0].card.bottom + layout::kRowGap * 0.5f;
    EXPECT_EQ(ResolveWheelTarget(layout, layout.width * 0.5f, gapY).action, WheelAction::None);

    const FlyoutLayout empty = ComputeFlyoutLayout(MakeModel(0), 0.0f);
    EXPECT_EQ(ResolveWheelTarget(empty, empty.width * 0.5f, empty.listTop + 10.0f).action, WheelAction::None);

    const WheelTarget slider = ResolveWheelTarget(
        layout, (row.slider.left + row.slider.right) * 0.5f, (row.slider.top + row.slider.bottom) * 0.5f);
    EXPECT_EQ(slider.action, WheelAction::AppVolume);
    EXPECT_EQ(slider.appIndex, 1u);
}

TEST(LayoutTests, DevicePopupForSystemDefaultMarksCurrentDevice) {
    const UiModel model = MakeModel(0);
    const auto outputs = BuildDevicePopupItems(model, Flow::Render, L"");
    ASSERT_EQ(outputs.size(), 2u);
    EXPECT_EQ(outputs[0].id, L"out-a");
    EXPECT_TRUE(outputs[0].checked);
    EXPECT_FALSE(outputs[1].checked);
    EXPECT_TRUE(outputs[1].enabled);

    const auto inputs = BuildDevicePopupItems(model, Flow::Capture, L"");
    ASSERT_EQ(inputs.size(), 2u);
    EXPECT_EQ(inputs[0].id, L"in-a");
    EXPECT_TRUE(inputs[0].checked);
}

TEST(LayoutTests, AppPopupStartsWithFollowDefaultAndChecksCurrentRoute) {
    UiModel model = MakeModel(2);
    model.language = ResolvedLanguage::ZhTw;
    model.apps[0].outputDeviceId = L"OUT-B";

    const auto items = BuildDevicePopupItems(model, Flow::Render, model.apps[0].key);
    ASSERT_EQ(items.size(), 3u);
    EXPECT_TRUE(items[0].id.empty());
    EXPECT_EQ(items[0].label, L"跟隨系統預設");
    EXPECT_FALSE(items[0].checked);
    EXPECT_EQ(items[1].id, L"out-a");
    EXPECT_FALSE(items[1].checked);
    EXPECT_EQ(items[2].id, L"out-b");
    EXPECT_TRUE(items[2].checked);
    EXPECT_TRUE(items[2].enabled);
}

TEST(LayoutTests, AppPopupChecksFollowDefaultAndFlagsMissingDevice) {
    UiModel model = MakeModel(1);
    model.apps[0].inputDeviceId = L"in-removed";

    const auto items = BuildDevicePopupItems(model, Flow::Capture, model.apps[0].key);
    ASSERT_EQ(items.size(), 4u);
    EXPECT_TRUE(items[0].id.empty());
    EXPECT_FALSE(items[0].checked);
    EXPECT_FALSE(items[1].checked);
    EXPECT_FALSE(items[2].checked);
    EXPECT_FALSE(items.back().enabled);
    EXPECT_EQ(items.back().id, L"in-removed");
    EXPECT_TRUE(items.back().checked);

    model.apps[0].inputDeviceId.clear();
    const auto follow = BuildDevicePopupItems(model, Flow::Capture, model.apps[0].key);
    ASSERT_EQ(follow.size(), 3u);
    EXPECT_TRUE(follow[0].checked);
    EXPECT_EQ(follow[0].id, L"");
}

}  // namespace
}  // namespace volroute
