#pragma once

#include <guiddef.h>

namespace volroute {

// Audio notifications carry the event context passed to the setter. Each AudioService
// instance generates its own context so changes it makes itself can be told apart from
// changes made by other applications or Windows.
inline bool IsOwnAudioEventContext(const GUID* eventContext, const GUID& ownContext) noexcept {
    return eventContext != nullptr && IsEqualGUID(*eventContext, ownContext) != 0;
}

}  // namespace volroute
