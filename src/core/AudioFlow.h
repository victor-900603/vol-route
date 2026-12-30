#pragma once

namespace volroute {

// Mirrors EDataFlow values used by Core Audio (render = playback, capture = recording).
enum class Flow : int {
    Render = 0,
    Capture = 1,
};

}  // namespace volroute
