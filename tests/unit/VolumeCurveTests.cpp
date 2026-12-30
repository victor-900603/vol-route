#include "core/VolumeCurve.h"

#include <gtest/gtest.h>

using namespace volroute;

TEST(VolumeCurve, PercentToScalarIsLinear) {
    EXPECT_FLOAT_EQ(VolumePercentToScalar(0), 0.0f);
    EXPECT_FLOAT_EQ(VolumePercentToScalar(30), 0.30f);
    EXPECT_FLOAT_EQ(VolumePercentToScalar(50), 0.50f);
    EXPECT_FLOAT_EQ(VolumePercentToScalar(100), 1.0f);
}

TEST(VolumeCurve, PercentIsClamped) {
    EXPECT_FLOAT_EQ(VolumePercentToScalar(-10), 0.0f);
    EXPECT_FLOAT_EQ(VolumePercentToScalar(150), 1.0f);
    EXPECT_EQ(ClampVolumePercent(-1), 0);
    EXPECT_EQ(ClampVolumePercent(101), 100);
    EXPECT_EQ(ClampVolumePercent(42), 42);
}

TEST(VolumeCurve, ScalarRoundsToNearestPercent) {
    EXPECT_EQ(VolumeScalarToPercent(0.0f), 0);
    EXPECT_EQ(VolumeScalarToPercent(0.304f), 30);
    EXPECT_EQ(VolumeScalarToPercent(0.305f), 31);
    EXPECT_EQ(VolumeScalarToPercent(0.999f), 100);
    EXPECT_EQ(VolumeScalarToPercent(-0.5f), 0);
    EXPECT_EQ(VolumeScalarToPercent(1.5f), 100);
}

TEST(VolumeCurve, ZeroPercentCountsAsMuted) {
    EXPECT_TRUE(IsMasterMuted(0, false));
    EXPECT_TRUE(IsMasterMuted(0, true));
    EXPECT_TRUE(IsMasterMuted(30, true));
    EXPECT_FALSE(IsMasterMuted(30, false));
    EXPECT_FALSE(IsMasterMuted(100, false));
}

TEST(WheelStepper, SingleNotchMovesOneStep) {
    WheelVolumeStepper stepper;
    EXPECT_EQ(stepper.Apply(40, 120, 2), 42);
    EXPECT_EQ(stepper.Apply(42, -120, 2), 40);
    EXPECT_EQ(stepper.Remainder(), 0);
}

TEST(WheelStepper, MultipleNotchesScaleLinearly) {
    WheelVolumeStepper stepper;
    EXPECT_EQ(stepper.Apply(40, 240, 2), 44);
    EXPECT_EQ(stepper.Apply(44, -360, 2), 38);
}

TEST(WheelStepper, ClampsAtBounds) {
    WheelVolumeStepper stepper;
    EXPECT_EQ(stepper.Apply(99, 120, 2), 100);
    EXPECT_EQ(stepper.Apply(1, -120, 2), 0);
    EXPECT_EQ(stepper.Apply(0, -120, 2), 0);
}

TEST(WheelStepper, AccumulatesHighResolutionDeltas) {
    WheelVolumeStepper stepper;
    EXPECT_EQ(stepper.Apply(50, 60, 2), 50);
    EXPECT_EQ(stepper.Remainder(), 60);
    EXPECT_EQ(stepper.Apply(50, 60, 2), 52);
    EXPECT_EQ(stepper.Remainder(), 0);
}

TEST(WheelStepper, AccumulatesNegativeDeltas) {
    WheelVolumeStepper stepper;
    EXPECT_EQ(stepper.Apply(50, -90, 2), 50);
    EXPECT_EQ(stepper.Remainder(), -90);
    EXPECT_EQ(stepper.Apply(50, -30, 2), 48);
    EXPECT_EQ(stepper.Remainder(), 0);
}

TEST(WheelStepper, StepIsClampedToSupportedRange) {
    WheelVolumeStepper stepper;
    EXPECT_EQ(stepper.Apply(50, 120, 0), 51);
    EXPECT_EQ(stepper.Apply(50, 120, 100), 70);
    stepper.Reset();
    EXPECT_EQ(stepper.Remainder(), 0);
}
