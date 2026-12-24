// SIX M: a pool shot, seen by the others (cuesync.h), with no game: oneworld_test.exe.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace cuemath {

constexpr uint8_t NODE_CUE = 28;  // on a player: u8 stage, i16 how far the cue is drawn back (mm, under 0: past the ball)
constexpr uint32_t kCue = 0x25DCBACC;        // the cue as a weapon in the hand
constexpr uint64_t kCueModel = 0xCFFB5AC427DF0E09ull;  // the cue the pool script slides over the table
constexpr uint32_t kCueObject = static_cast<uint32_t>(kCueModel);
constexpr uint32_t kCueInHand = 0xE1B72292;  // the one in a hand
// The pool script's own names for the stages, on our ped (0x09A5B381 between them: over the table, ready). The strike's
// stays there until the next shot.
constexpr uint32_t kReady = 0x09A5B381, kDraws = 0x14DABFB1, kStrikes = 0x4C802A8F;
constexpr float kFollowM = -0.10f;           // a strike ends this far past where the cue lay
constexpr float kFarM = 0.45f;
constexpr float kReachM = 1.0f;  // the script's cue lies this near to us while we lean (0.7 m), else we point ours at somebody

enum Stage : uint8_t { NONE = 0, LEANS = 1, DRAWS = 2, STRIKES = 3 };

inline Stage stageOf(bool atTable, bool aiming, uint32_t weapon, uint32_t word, Stage was) {
    if (!atTable || !aiming || weapon != kCue) return NONE;
    return word == kDraws ? DRAWS : word == kStrikes && was >= DRAWS ? STRIKES : LEANS;
}

// How far the cue is drawn: against where it lay (from us) before the player drew it.
struct Draw {
    float rest = 0;
    bool have = false;
    float step(Stage s, float cueFromUs) {
        if (s == NONE) return have = false, 0.0f;
        if (s == LEANS || !have) return rest = cueFromUs, have = true, 0.0f;
        return std::fmin(kFarM, std::fmax(-kFarM, rest - cueFromUs));
    }
};

inline std::vector<uint8_t> write(Stage s, float draw) {
    std::vector<uint8_t> d{static_cast<uint8_t>(s)};
    if (s == NONE) return d;
    const int16_t mm = static_cast<int16_t>(std::lround(std::fmin(kFarM, std::fmax(-kFarM, draw)) * 1000.0f));
    d.resize(3);
    std::memcpy(&d[1], &mm, 2);
    return d;
}
inline bool read(const std::vector<uint8_t>& d, Stage& s, float& draw) {
    if (d.empty() || d[0] > STRIKES) return false;
    s = static_cast<Stage>(d[0]);
    draw = 0;
    if (s == NONE) return true;
    if (d.size() < 3) return false;
    int16_t mm;
    std::memcpy(&mm, &d[1], 2);
    draw = std::fmin(kFarM, std::fmax(-kFarM, mm / 1000.0f));
    return true;
}

// When to say it: a new stage at once, the cue's place at most 20 times a second.
struct Sent {
    Stage stage = NONE;
    float draw = 0;
    uint64_t at = 0;
    bool due(Stage s, float d, uint64_t now) const {
        return s != stage || (s != NONE && std::fabs(d - draw) > 0.003f && now - at >= 50);
    }
};

// The copy's cue: drawn smoothly between what is heard; a strike goes through the ball in about a tenth of a second
// however late or rarely it was heard.
struct Arm {
    float at = 0;
    float step(Stage s, float draw, float dt) {
        const float to = s == DRAWS ? draw : s == STRIKES ? kFollowM : 0.0f;
        const float speed = s == STRIKES ? 4.0f : 1.2f;  // m/s
        const float d = to - at, most = speed * std::fmin(dt, 0.1f);
        return at += std::fabs(d) <= most ? d : std::copysign(most, d);
    }
};

}  // namespace cuemath
