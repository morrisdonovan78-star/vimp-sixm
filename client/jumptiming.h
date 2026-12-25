// SIX M: when a standing copy's jump is prepared, given again or given up (jump way 23), without the game: jumptiming_test.
//
// A standing ped needs three passes to jump: put in the walk motion state, given the jump, and its animation begins. The
// second try came a fixed 120 ms after the start and cleared the ped's tasks first. At 23 frames a second the order itself
// went at ~130 ms: every try was cleared one pass after it was given, twice, and the third began 0.3 s late, when its
// player was on the way down (25-12-2026: 0.18 m risen where the player rose 0.6, 7 of 11 jumps wrong). A try is now
// counted from its own order, in time and in passes, and the first begins early enough to be up with its player.
#pragma once
#include <algorithm>
#include <cstdint>

namespace jumptiming {

constexpr uint64_t kTryMs = 150;   // an order is given this long to show the animation
constexpr int kTryPasses = 5;      // ... and this many passes
constexpr uint64_t kFollowMs = 400;  // no animation this long after the start: the height is followed instead
constexpr int kLeadPasses = 3;
constexpr double kLeadMostMs = 130;  // the event is known this early at best (the copies' delay)

// How long a pass takes here, evenly.
struct Pace {
    uint64_t last = 0;
    double ms = 16.7;
    void step(uint64_t now) {
        if (now == last) return;
        if (last && now > last && now - last < 250) ms += (static_cast<double>(now - last) - ms) * 0.1;
        last = now;
    }
};

inline int leadMs(double passMs) { return static_cast<int>(std::clamp(passMs * kLeadPasses, 0.0, kLeadMostMs)); }

// orderAt: when the last order went (0: none yet); passes: how many since.
inline bool triedEnough(uint64_t now, uint64_t orderAt, int passes) {
    return orderAt && now - orderAt >= kTryMs && passes >= kTryPasses;
}
inline bool again(uint64_t now, uint64_t orderAt, int passes, int retries) { return retries < 2 && triedEnough(now, orderAt, passes); }
inline bool follow(uint64_t now, uint64_t startAt, uint64_t orderAt, int passes) {
    return now - startAt >= kFollowMs && triedEnough(now, orderAt, passes);
}

}  // namespace jumptiming
