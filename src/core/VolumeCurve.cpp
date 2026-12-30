#include "core/VolumeCurve.h"

#include <algorithm>
#include <cmath>

namespace volroute {

int ClampVolumePercent(int percent) {
    return std::clamp(percent, kMinVolumePercent, kMaxVolumePercent);
}

float VolumePercentToScalar(int percent) {
    return static_cast<float>(ClampVolumePercent(percent)) / 100.0f;
}

int VolumeScalarToPercent(float scalar) {
    if (!(scalar > 0.0f)) {
        return kMinVolumePercent;
    }
    const long rounded = std::lround(static_cast<double>(scalar) * 100.0);
    return ClampVolumePercent(static_cast<int>(rounded));
}

int WheelVolumeStepper::Apply(int currentPercent, int wheelDelta, int stepPercent) {
    const int step = std::clamp(stepPercent, kMinWheelStepPercent, kMaxWheelStepPercent);
    m_remainder += wheelDelta;
    const int notches = m_remainder / kWheelDelta;
    m_remainder -= notches * kWheelDelta;
    return ClampVolumePercent(currentPercent + notches * step);
}

void WheelVolumeStepper::Reset() {
    m_remainder = 0;
}

}  // namespace volroute
