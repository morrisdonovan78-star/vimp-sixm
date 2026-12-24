// SIX M: one world for everyone (npcsync.h, trafficsync.h), the decisions that need no game: oneworld_test.exe.
//
// Every game makes cars and people round its own player. What it makes it shares, and every other game near shows it.
// Two games on the same map fill the same parking spaces and benches, so where players meet there were two of each.
// The rule: the first game to share something on a spot keeps it, and every other game takes its own away from there.
// Two that shared the same spot at the same moment: the lower id's stays. Nothing changes hands by area, so nothing
// swaps in front of a player who drives, and each spot has one car on every screen, with 2 players or 100.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace oneworld {

constexpr float kSameCarM = 1.6f;     // centre to centre: cars parked side by side stand 2.3 m apart or more
constexpr float kSamePersonM = 0.7f;
constexpr float kSameZ = 2.0f;        // another floor of a car park is another place

inline bool samePlace(const float a[3], const float b[3], float metres) {
    const float dx = a[0] - b[0], dy = a[1] - b[1];
    return dx * dx + dy * dy <= metres * metres && std::fabs(a[2] - b[2]) <= kSameZ;
}

// Ours and another player's on one spot: does theirs stay (and ours go)? claimed: ours is shared too.
inline bool theirsStays(bool claimed, int me, int owner) { return !claimed || owner < me; }

// How much of its usual number of moving cars and people our game makes: all of it alone, half with another sharing
// player beside us, a hundredth among a hundred. Others count fully within kNearM and not at all past kFarM.
constexpr float kNearM = 60.0f, kFarM = 300.0f;
inline float weight(float dist) { return std::clamp((kFarM - dist) / (kFarM - kNearM), 0.0f, 1.0f); }
template <typename Players> float makeShare(const float mine[3], const Players& others) {
    float sum = 1.0f;
    for (const auto& p : others) {
        const float dx = p.pos[0] - mine[0], dy = p.pos[1] - mine[1], dz = p.pos[2] - mine[2];
        sum += weight(std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    return 1.0f / sum;
}

// A copy that cannot follow its car: something stands in its way here and not there. It was pushed on with up to 12 m/s
// until it was 15 m off, which lifted it off the ground and threw whatever stood there. After kStuckMs this far behind
// it is no longer pushed: it waits, and is put at its car's place as soon as that place is free here.
constexpr float kStuckM = 2.5f;
constexpr uint64_t kStuckMs = 350;
// A friend's car far away: past some 146 m the game puts a car's physics to sleep and no velocity moves it, so it stood
// 0.6 s and was thrown 12 m on, again and again (24-12-2026). One that does not go is taken along its path every frame,
// until we are nearer than where that began.
struct Glide {
    static constexpr float kNear = 60.0f, kBack = 12.0f, kEase = 0.3f, kSleeps = 143.0f;
    bool on = false;
    int held = 0;
    float from = 0, off[3] = {};
    // away: from us; speed: its driver's; moved: how far it went here since the last frame; at: where it is from its pose.
    bool step(float away, float speed, float moved, float dt, const float at[3]) {
        if (on) {
            for (int i = 0; i < 2; ++i) off[i] *= std::max(0.0f, 1.0f - dt / kEase);
            if (away < kNear || away < from - kBack) on = false, held = 0;
            return on;
        }
        if (away < kNear || speed < 1.5f || dt <= 0.0f) {
            held = 0;
            return false;
        }
        held = moved < 0.15f * speed * dt ? held + 1 : 0;
        if (held < 2 && away < kSleeps) return false;
        on = true;
        from = away;
        for (int i = 0; i < 3; ++i) off[i] = at[i];
        off[2] = std::clamp(off[2], -1.0f, 1.0f);
        return true;
    }
};

struct Stuck {
    uint64_t since = 0;
    bool step(float behind, float speed, uint64_t now) {
        if (behind <= kStuckM + 0.12f * speed) {  // a fast car trails its pose by more
            since = 0;
            return false;
        }
        if (!since) since = now;
        return now - since >= kStuckMs;
    }
};

// Did we leave this place to another player: far from us, and near them. The two distances keep one that is nobody's
// (at the edge of both, taken away by each game as it gets it) from going back and forth between two games.
constexpr float kLeftM = 100.0f, kStaysM = 75.0f;
template <typename Players> bool leftBehind(const float at[3], const float mine[3], const Players& players) {
    auto within = [&](const float p[3], float m) {
        const float dx = at[0] - p[0], dy = at[1] - p[1], dz = at[2] - p[2];
        return dx * dx + dy * dy + dz * dz <= m * m;
    };
    if (within(mine, kLeftM)) return false;
    for (const auto& p : players)
        if (within(p.pos, kStaysM)) return true;
    return false;
}

// One another game handed to us stays in our world for good unless it goes as the game's own do: the game never took
// one away itself, and they piled up round us (23-12-2026: 30 people round the player became 106 in four minutes, 40 ms
// a frame became 49; 158 in the first real session). It may go when nobody can see it: not on our screen and not near
// us, and far from every other player, whose screen we do not know. The caller asks only while there are plenty.
constexpr float kUnseenM = 20.0f, kUnseenOthersM = 100.0f;
constexpr uint64_t kUnseenMs = 3000;  // unseen this long, so a turn of the camera does not take it
constexpr int kPlentyPeople = 40, kPlentyCars = 70;  // within 150 m of us; up to here nothing goes
template <typename Players> bool unseen(const float at[3], const float mine[3], const Players& players, bool onScreen) {
    auto within = [&](const float p[3], float m) {
        const float dx = at[0] - p[0], dy = at[1] - p[1], dz = at[2] - p[2];
        return dx * dx + dy * dy + dz * dz <= m * m;
    };
    if (onScreen || within(mine, kUnseenM)) return false;
    for (const auto& p : players)
        if (within(p.pos, kUnseenOthersM)) return false;
    return true;
}

// A shared car's kind now (1 driven: sent 10 times a second, 2 parked: once a second). It was decided once, when the
// car was first seen: most traffic has no driver yet then, and moved on the others' screens once a second.
constexpr uint8_t kDriven = 1, kParked = 2;
constexpr float kMovedM = 0.25f;          // in one scan (500 ms)
constexpr uint64_t kSettleMs = 10000;     // without a driver and still this long: parked
inline uint8_t kindNow(uint8_t was, bool driver, float movedM, uint64_t stillMs) {
    if (driver || movedM > kMovedM) return kDriven;
    return was == kDriven && stillMs < kSettleMs ? kDriven : kParked;
}

// Would a copy made at `at` appear right in front of us while we drive (vel: ours, m/s)?
inline bool popsInFront(const float me[3], const float vel[3], const float at[3]) {
    const float speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1]);
    if (speed < 8.0f) return false;
    const float dx = at[0] - me[0], dy = at[1] - me[1], dist = std::sqrt(dx * dx + dy * dy);
    if (dist > std::clamp(speed * 2.0f, 25.0f, 70.0f)) return false;
    return dist < 1.0f || (dx * vel[0] + dy * vel[1]) / (dist * speed) > 0.6f;
}
constexpr uint64_t kInFrontMaxMs = 4000;  // held back at most this long (one we follow is always in front)

}  // namespace oneworld
