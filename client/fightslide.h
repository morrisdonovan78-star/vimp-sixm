// SIX M: how far a fighting copy is moved to its player's place in one pass, without the game: fightslide_test.
//
// A blow carries the copy its own way (a lunge, a step), and nothing took it back: in a real fight it stood 0.9 to 2.7 m
// from its player for 5 s, and the blows that landed came from somebody who struck the air (25-12-2026).
#pragma once
#include <algorithm>
#include <cmath>

namespace fightslide {

constexpr float kLeaveM = 0.12f;    // this near is on its place
constexpr float kFarM = 6.0f;       // further is not a slide's to put right (the leash, a teleport)
constexpr float kSoonS = 0.15f;     // most of the way is gone in this time
constexpr float kFastMs = 5.0f;     // but no faster than this
constexpr float kBodyM = 0.55f;     // never into the one it fights

// from: the copy, to: its player's place, other: the one it fights (or null). false: leave it.
inline bool step(const float from[2], const float to[2], const float* other, float passMs, float out[2]) {
    const float dx = to[0] - from[0], dy = to[1] - from[1], off = std::hypot(dx, dy);
    if (!(off > kLeaveM) || off > kFarM) return false;
    const float dt = std::clamp(passMs, 1.0f, 100.0f) / 1000.0f;
    const float go = std::min(off * (1.0f - std::exp(-dt / kSoonS)), kFastMs * dt);
    out[0] = from[0] + dx / off * go;
    out[1] = from[1] + dy / off * go;
    if (other) {
        const float was = std::hypot(from[0] - other[0], from[1] - other[1]), is = std::hypot(out[0] - other[0], out[1] - other[1]);
        if (is < kBodyM && is < was) return false;
    }
    return true;
}

}  // namespace fightslide
