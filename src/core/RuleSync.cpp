#include "core/RuleSync.h"

#include <cmath>
#include <utility>

#include "core/DeviceIdCodec.h"
#include "core/Text.h"

namespace volroute {

namespace {

bool VolumeDiffers(double a, double b) {
    return std::fabs(a - b) > kVolumeSyncEpsilon;
}

}  // namespace

RuleSyncResult ReconcileSessionState(const VolumeMuteState& observed, const VolumeMuteState& actual,
                                     const AppRule& rule) {
    RuleSyncResult result;
    result.rule = rule;
    result.observed = actual;

    if (VolumeDiffers(observed.volume, actual.volume)) {
        if (!result.rule.volume.has_value() || VolumeDiffers(*result.rule.volume, actual.volume)) {
            result.rule.volume = actual.volume;
            result.changed = true;
        }
    }
    if (observed.muted != actual.muted) {
        if (!result.rule.muted.has_value() || *result.rule.muted != actual.muted) {
            result.rule.muted = actual.muted;
            result.changed = true;
        }
    }
    return result;
}

bool ReconcilePersistedRoute(Flow flow, const std::wstring& persistedPolicyId, AppRule& rule) {
    const std::wstring unpacked = UnpackPolicyDeviceId(persistedPolicyId);
    std::wstring& field = (flow == Flow::Render) ? rule.outputDeviceId : rule.inputDeviceId;
    if (ToLowerInvariant(field) == ToLowerInvariant(unpacked)) {
        return false;
    }
    field = unpacked;
    return true;
}

}  // namespace volroute
