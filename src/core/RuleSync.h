#pragma once

#include <string>

#include "core/AudioFlow.h"
#include "core/Config.h"

namespace volroute {

struct VolumeMuteState {
    double volume = 1.0;
    bool muted = false;
};

struct RuleSyncResult {
    bool changed = false;
    AppRule rule;
    VolumeMuteState observed;
};

// Volume changes smaller than this are treated as rounding noise from Core Audio.
inline constexpr double kVolumeSyncEpsilon = 0.0005;

// Reconciles a session that VolRoute has already seen with its current state. A change
// relative to the observed baseline is attributed to an external change (Windows mixer,
// media keys) and the rule adopts the new value. VolRoute's own mutations update the rule
// immediately, so a later reconciliation only refreshes the baseline.
RuleSyncResult ReconcileSessionState(const VolumeMuteState& observed, const VolumeMuteState& actual,
                                     const AppRule& rule);

// Reconciles a persisted endpoint read from Windows with the rule. When the system route
// differs from the rule, the rule takes the system value. Returns true when the rule changed.
bool ReconcilePersistedRoute(Flow flow, const std::wstring& persistedPolicyId, AppRule& rule);

}  // namespace volroute
