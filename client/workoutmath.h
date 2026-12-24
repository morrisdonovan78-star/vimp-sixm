// SIX M: training at a gym, seen by the others (workout.h), with no game: oneworld_test.exe.
// The bench press, the pull-up bar and the dip bars. Each has its own clips; the lifting itself is ONE clip (work_ped)
// that the player moves to and fro with the triggers, and the game does not tell which point of it is shown. How far the
// arms are bent does: kArm is the hand's distance from the shoulder at 0, 0.2 ... 1 of that clip, measured in the game.
#pragma once
#include <cmath>
#include <cstdint>
#include <iterator>
#include <vector>

namespace workoutmath {

constexpr uint8_t NODE_WORKOUT = 29;  // on a player: u8 kind (0: none), u8 clip, u8 how far it is played, i8 lift in cm
constexpr uint8_t kWork = 0;          // the clip that is moved to and fro: the first of each kind
enum Part : uint8_t { WORK, START, MID, END };
struct Clip { uint32_t name; Part part; };
struct Kind { uint32_t dict; const Clip* clips; int count; float arm[6], body[6]; };

constexpr Clip kBench[] = {{0xB31B37DE, WORK}, {0xC812E121, START}, {0x51217D0C, MID}, {0xD1A6D1B8, MID}, {0x5AFF2209, MID},
                           {0xA23D038E, MID}, {0xFA2C1F5C, MID}, {0x4A1478C1, END}, {0x54E9C6D3, END}, {0xDB39E589, END},
                           {0x6419ACD2, END}, {0x10B1340D, END}};
constexpr Clip kPull[] = {{0xB31B37DE, WORK}, {0x62E15C1B, START}, {0xF6F9BF50, START}, {0x3AE14989, START}, {0x5F42E855, START},
                          {0x430B4A26, START}, {0x54E9C6D3, END}, {0x6350414B, END}, {0x51DE2D04, END}, {0x5B37D22B, END},
                          {0x6D1F00B5, END}, {0x1594EEEC, END}, {0x56A8B957, END}, {0x5FA9653F, END}, {0x9492E62D, END},
                          {0xDABACD20, END}, {0xDEBB83ED, END}};
constexpr Clip kDips[] = {{0xB31B37DE, WORK}, {0xD0B0AC9C, START}, {0x62E15C1B, START}, {0xEE1D9FF5, START}, {0xC8F5CCBF, START},
                          {0xDBA827E6, MID}, {0x54E9C6D3, END}, {0x06A571C7, END}, {0x4BEC816D, END}, {0xC02AC4E1, END},
                          {0xD2062056, END}, {0xDABACD20, END}, {0xDEBB83ED, END}};
// body: the hips over the root, metres, at the same points.
constexpr Kind kKinds[] = {
    {0xA315A05F, kBench, static_cast<int>(std::size(kBench)), {0.300f, 0.330f, 0.409f, 0.493f, 0.562f, 0.588f}, {-0.43f, -0.43f, -0.45f, -0.45f, -0.43f, -0.44f}},
    {0x48EA8961, kPull, static_cast<int>(std::size(kPull)), {0.587f, 0.561f, 0.464f, 0.373f, 0.262f, 0.194f}, {0.31f, 0.40f, 0.52f, 0.64f, 0.80f, 0.90f}},
    {0xE923B468, kDips, static_cast<int>(std::size(kDips)), {0.352f, 0.379f, 0.436f, 0.509f, 0.568f, 0.589f}, {0.02f, 0.07f, 0.15f, 0.24f, 0.32f, 0.35f}},
};
constexpr int kKindCount = static_cast<int>(std::size(kKinds));
inline const Kind* kind(int k) { return k >= 1 && k <= kKindCount ? &kKinds[k - 1] : nullptr; }

// Which point of the lifting clip has arms this long.
inline float phaseOf(const Kind& k, float arm) {
    const bool up = k.arm[5] > k.arm[0];
    if (up ? arm <= k.arm[0] : arm >= k.arm[0]) return 0;
    for (int i = 0; i < 5; ++i) {
        const float a = k.arm[i], b = k.arm[i + 1];
        if (up ? arm <= b : arm >= b) return (i + (arm - a) / (b - a)) / 5.0f;
    }
    return 1;
}
inline float bodyAt(const Kind& k, float phase) {
    const float x = std::fmin(4.999f, std::fmax(0.0f, phase * 5.0f));
    const int i = static_cast<int>(x);
    return k.body[i] + (k.body[i + 1] - k.body[i]) * (x - i);
}

// The bar of a bench: it lies in the hands from when they lift it off its rack until they put it back.
constexpr uint32_t kBar = 0x3488E6CF, kBarSeen = 0xA9B6ADE9;
constexpr float kOverWrist = 0.08f, kPastWrist = 0.045f;  // the bar above the wrists, and towards his head
inline bool barInHands(uint8_t kind, uint8_t clip) { return kind == 1 && (clip == kWork || clip == 3 || clip == 4 || clip == 5); }

struct Body { float arm = 0, leg = 0, hand = 0, hips = 0; };  // hand - shoulder, foot - hips; hand over hips, hips over root
inline bool stands(const Body& b) { return b.leg > 0.93f && b.arm > 0.48f && b.hand < -0.03f && std::fabs(b.hips - 0.04f) < 0.08f; }

struct Shown {
    uint8_t kind = 0, clip = 0;
    float phase = 0, lift = 0;
    bool operator==(const Shown& o) const { return kind == o.kind && clip == o.clip && std::fabs(phase - o.phase) < 0.006f && std::fabs(lift - o.lift) < 0.015f; }
};

// What our player does, from the clip the game says it plays (kind 0: none of ours) and how its body is.
struct Own {
    Shown at;
    bool leaving = false;
    uint64_t seenAt = 0, standsAt = 0;
    Shown step(int k, int clip, float phase, const Body& b, uint64_t now) {
        const Kind* kd = kind(k);
        if (kd && clip >= 0 && clip < kd->count) {
            const Part part = kd->clips[clip].part;
            if (at.kind != k && part == END) return at = {};  // somebody else's end, or one we saw nothing of
            leaving = part == END;
            seenAt = now, standsAt = 0;
            if (part != WORK) return at = {static_cast<uint8_t>(k), static_cast<uint8_t>(clip), phase, 0};
            at.kind = static_cast<uint8_t>(k);
        }
        if (!at.kind) return at;
        kd = kind(at.kind);
        if (leaving && now - seenAt > 250) return *this = {}, at;
        if (stands(b)) {
            if (!standsAt) standsAt = now;
            if (now - standsAt > 1200) return *this = {}, at;
        } else standsAt = 0;
        if (leaving || b.leg > 0.9f) {  // between two clips, hands on the bars: the last one's end
            if (at.clip != kWork) at.phase = 1;
            return at;
        }
        const float ph = phaseOf(*kd, b.arm);
        return at = {at.kind, kWork, ph, std::fmin(0.6f, std::fmax(-0.6f, b.hips - bodyAt(*kd, ph)))};
    }
};

inline std::vector<uint8_t> write(const Shown& s) {
    if (!s.kind) return {0};
    return {s.kind, s.clip, static_cast<uint8_t>(std::lround(std::fmin(1.0f, std::fmax(0.0f, s.phase)) * 255.0f)),
            static_cast<uint8_t>(static_cast<int8_t>(std::lround(std::fmin(1.2f, std::fmax(-1.2f, s.lift)) * 100.0f)))};
}
inline bool read(const std::vector<uint8_t>& d, Shown& s) {
    if (d.empty()) return false;
    s = {};
    if (d[0] == 0) return true;
    const Kind* k = kind(d[0]);
    if (!k || d.size() < 4 || d[1] >= k->count) return false;
    s = {d[0], d[1], d[2] / 255.0f, static_cast<int8_t>(d[3]) / 100.0f};
    return true;
}
struct Sent {
    Shown last;
    uint64_t at = 0;
    bool due(const Shown& s, uint64_t now) const {
        return s.kind != last.kind || s.clip != last.clip ? true : s.kind && !(s == last) && now - at >= 50;
    }
};

// The copy's clip, played to and fro so that it is where its player's is: `len` seconds long.
constexpr float kCatchS = 0.12f, kMostRate = 4.0f;
// Once it lies still a small difference is let be: chasing each one makes the arms tremble.
constexpr float kThere = 0.025f, kStir = 0.06f;
inline float rateTo(float want, float at, float len, float rateNow) {
    const float e = want - at;
    if (std::fabs(e) < (rateNow == 0 ? kStir : kThere)) return 0;
    return std::fmin(kMostRate, std::fmax(-kMostRate, e / kCatchS * len));
}

}  // namespace workoutmath
