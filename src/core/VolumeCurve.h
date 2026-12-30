#pragma once

namespace volroute {

constexpr int kMinVolumePercent = 0;
constexpr int kMaxVolumePercent = 100;
constexpr int kWheelDelta = 120;
constexpr int kMinWheelStepPercent = 1;
constexpr int kMaxWheelStepPercent = 20;

int ClampVolumePercent(int percent);

// The Windows volume sliders map position linearly to the WASAPI amplitude scalar.
float VolumePercentToScalar(int percent);
int VolumeScalarToPercent(float scalar);

// Windows presents 0% volume as muted even when the endpoint mute flag is clear.
inline bool IsMasterMuted(int percent, bool muted) noexcept {
    return muted || percent <= kMinVolumePercent;
}

// Converts accumulated mouse wheel deltas into whole volume steps. High resolution
// wheels and precision touchpads report deltas smaller than WHEEL_DELTA, so the
// remainder is kept until it adds up to a full notch.
class WheelVolumeStepper {
public:
    int Apply(int currentPercent, int wheelDelta, int stepPercent);
    void Reset();
    int Remainder() const { return m_remainder; }

private:
    int m_remainder = 0;
};

}  // namespace volroute
