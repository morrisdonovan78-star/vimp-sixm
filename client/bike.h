// SIX M: a friend's motorcycle or bicycle (VI-MP b9ee9131, 9abdc405, 6e5e1592, e2c19065: its interp.h). Written every
// frame, the driver's tilt fought its springs and its rider: in a bend the copy shook 17 to 19 times a second, by up to
// 19 degrees, and its rider fell off (24-12-2026, a Sanchez circling at 8 m/s). It is eased into its lean instead, with
// some slack for its springs, and turned by a push where that does.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include "interp.h"

namespace interp {

constexpr float kMinTurnRate = 0.05f; // rad/s: ignore small fluctuations on a straight when correcting a copy

// GET_ENTITY_HEADING is the angle of (cos(z) cos(pitch),
// sin(z) cos(roll) + cos(z) sin(pitch) sin(roll)) on recorded vehicles.
// Invert it for the Z angle of SET_ENTITY_ROTATION (order 2). Keep the
// nearest turn and fade back to heading before either cosine vanishes.
inline float bikeYaw(float heading, float pitch, float roll) {
    if (!(std::fabs(pitch) < 1.25f && std::fabs(roll) < 1.25f)) return heading;
    const float tilt = std::max(std::fabs(pitch), std::fabs(roll));
    if (tilt == 0.0f) return heading;
    const float h = std::cos(heading);
    const float x = h * std::cos(roll);
    const float y = std::sin(heading) * std::cos(pitch) - h * std::sin(pitch) * std::sin(roll);
    const float weight = std::min(1.0f, (1.25f - tilt) * 4.0f);
    return heading + weight * std::remainder(std::atan2(y, x) - heading, kTwoPi);
}

// Give fresh poses the full assist. Fade it over the second half of the
// prediction window. On the wheels, allow one more correction width for
// the suspension to settle instead of switching on a small change in gap.
inline float bikeAssist(int ageMs, int predictMs, float gap, bool wheels) {
    const int end = std::min(predictMs, 300);
    if (ageMs < 0 || ageMs >= end) return 0.f;
    const float age = std::min(1.f, 2.f * (end - ageMs) / end);
    if (gap < 1.2f) return age;
    return wheels ? std::min(age, std::max(0.f, 2.f - gap / 1.2f)) : 0.f;
}

inline float bikeBlend(float local, float target, float weight) {
    if (weight >= 1.f) return target;
    return local + weight * (target - local);
}

// Leave room for the rider to balance the bike. The suspension on a banked
// copy can settle several degrees short of the driver's lean. Close only the
// excess and limit the change from the previous frame, even on a reversal.
inline float bikeLean(float roll, float previous, float target, uint64_t frameMs, float assist = 1.f,
                      float maxRate = 0.0035f) {
    if (!frameMs || frameMs > 100 || !(std::fabs(previous) < 1.05f)) return roll;
    const float slack = 0.06f + 0.08f * std::fabs(target);
    const float gap = target - roll;
    if (std::fabs(gap) <= slack) return roll;
    const float aim = target - std::copysign(slack, gap);
    // Fade the step from the previous bank. Scaling the correction from
    // the current reading instead can undo that bank on every rebound.
    const float step = std::min(frameMs * maxRate, 0.16f) * assist;
    const float next = previous + std::clamp(aim - previous, -step, step);
    // Never undo progress the bike made on its own.
    return std::clamp(next, std::min(roll, aim), std::max(roll, aim));
}

inline float bikeTiltRate(float rate) {
    return 0.0016f + 0.0007f * std::min(2.0f, std::fabs(rate));
}

inline bool bikeCompressed(float dz, float rollError, float yawError) {
    return dz > 0.035f && std::fabs(rollError) < 0.26f && std::fabs(std::remainder(yawError, kTwoPi)) < 0.07f;
}

// The bank for this frame. With its suspension compressed a bike is not leaned further, but the bank it has is held:
// let go, it fell 4 degrees towards upright in one frame, was leaned again in the next, and shook 20 to 35 times a second.
inline float bikeBank(float roll, float previous, float target, uint64_t frameMs, float assist, float maxRate,
                      bool compressed) {
    return bikeLean(roll, previous, target, frameMs, compressed ? 0.f : assist, maxRate);
}

// Its lean where its driver is now, as its place: carried on at the rate it leans, up to 150 ms, eased back to the lean that
// came by 300 ms. Until v37 50 ms, gone by 100: two players 60 ms apart saw each other lean that much late, 19 degrees
// behind in fast left-right bends (25-12-2026).
inline float bikeTilt(float angle, float rate, int ageMs) {
    if (ageMs <= 0 || ageMs >= 300 || !(std::fabs(rate) < 4.0f)) return angle;
    const float extra = std::clamp(rate * std::min(ageMs, 150) * 0.001f, -0.30f, 0.30f);
    return angle + extra * std::min(1.0f, (300 - ageMs) / 150.0f);
}

// Close only the error beyond the suspension's two degrees of travel.
// Follow a lifting front wheel faster than ordinary pitching over a bump.
inline float bikePitch(float pitch, float target, float rate, uint64_t frameMs) {
    const float gap = target - pitch;
    constexpr float slack = 0.035f;
    if (!frameMs || frameMs > 100 || std::fabs(gap) <= slack) return pitch;
    const float step = frameMs * bikeTiltRate(rate);
    return pitch + std::clamp(gap - std::copysign(slack, gap), -step, step);
}

// A kerb can launch only the copy even while the rider is climbing.
// Allow the same spare speed above a climb as above a level road.
inline bool bikeExtraRise(float vz, float targetVz) {
    return vz > std::max(targetVz, 0.f) + 1.5f;
}

inline float bikeRise(float vz, float pitch, float dz, float targetVz) {
    if (pitch <= 0.07f || dz <= 0.025f || targetVz <= 0.5f) return vz;
    return std::max(vz, std::min(2.5f, targetVz + 2.0f * dz));
}

// A bike can report no wheel contact yet stop descending. Its vertical
// speed then accumulates another gravity step each frame. Retain the fall
// actually observed. Leave 1 m/s for suspension travel and uneven frames
// (about one 100 ms step of gravity). Never add downward speed.
inline float bikeFall(float vz, float dz, float dt) {
    if (!(dt > 0.0f && dt <= 0.1f)) return vz;
    return std::max(vz, std::min(dz / dt, 0.0f) - 1.0f);
}

inline bool inBend(float rate) {
    return std::fabs(rate) >= kMinTurnRate && std::fabs(rate) <= kMaxTurnRate;
}

// On bends and under braking close small horizontal gaps in 1/8 s. The 1.6 m/s
// cap meets the normal pull at 80 cm. Fade the extra pull as the pose ages.
// `horizonMs`: how far past its newest pose a car is carried (car_predict_ms). It was 150 ms here, so on a line where
// two players are 200 ms apart the help was never on.
inline float bendPull(float base, float gap, float rate, uint64_t frameMs, int ageMs, bool braking = false,
                      int horizonMs = 300) {
    if (!frameMs || frameMs > 50 || ageMs < 0 || ageMs >= horizonMs) return base;
    if (!(gap >= 0.0f && gap < 0.8f && std::fabs(rate) <= kMaxTurnRate)) return base;
    if (!braking && std::fabs(rate) < kMinTurnRate) return base;
    const float gain = 1.6f / std::max(gap, 0.2f);
    const float weight = std::min(1.0f, (horizonMs - ageMs) / 50.0f);
    return base + weight * std::max(0.0f, gain - base);
}

// Estimate the copy's yaw rate from successive readbacks, excluding rotation writes.
// Zero means it already follows the bend. No value leaves the usual correction in charge.
inline std::optional<float> turnImpulse(float yaw, float previous, float heading, float rate,
                                        uint64_t frameMs, float& filtered, bool bike = false) {
    if (!frameMs || frameMs > 80) {
        filtered = 0.0f;
        return std::nullopt;
    }
    const float dt = static_cast<float>(frameMs) * 0.001f;
    const float actual = std::remainder(yaw - previous, kTwoPi) / dt;
    if (!(std::fabs(actual) < 4.0f)) {
        filtered = 0.0f;
        return std::nullopt;
    }
    filtered += (actual - filtered) * (dt / (dt + 0.022f));
    if (frameMs > (bike ? 70u : 55u) || !inBend(rate)) return std::nullopt;

    // Follow the driver's rate and ease out a small heading error in radians.
    const float error = std::remainder(heading - yaw, kTwoPi);
    // Allow a bike to finish a tighter turn before resorting to a direct write.
    if (!(std::fabs(error) < (bike ? 8.0f : 4.0f) / 57.29578f)) return std::nullopt;
    const float change = 0.55f * (rate - filtered) + 5.6f * error;
    const float impulse = std::clamp(std::min(45.0f * dt, 1.3f) * change, -0.17f, 0.17f);
    return std::fabs(impulse) < 0.0025f ? 0.0f : impulse;
}

// The roll and the turn (rad/s) that keep a copy in its driver's lean and heading against the game, which stands it up
// between frames: about what that takes (kStandUp, measured at 8 m/s: 3.7 rad/s at 33 degrees, 29 ms a frame), what more
// was needed so far (learned from how far off it still is), and a part of that itself.
constexpr float kStandUp = 220.0f;  // rad/s for each rad of lean and second of the frame
struct BikeHold {
    float roll = 0.0f, turn = 0.0f;
    bool over = false;     // it is being leaned over by its angles (bikeBank), not held
    uint64_t farAt = 0;    // held, but far off since
    // Far from its lean (into a bend, out of it) a push hardly moves it: 25 degrees over for a second on the straight after
    // a bend. It is leaned over by its angles then, until the lean given is its driver's; from there it is held.
    bool swings(float want, float now, float given, uint64_t t) {
        const float gap = std::fabs(want - now);
        if (over) {
            // Until it lies there, not only is put there: held before that, it fell back and was leaned over again, in turns.
            if (std::fabs(want - given) < 0.12f && gap < 0.08f + 0.2f * std::fabs(want)) over = false, farAt = 0;
        } else {
            // From where lean() no longer makes up for it: between the two it lay 12 degrees over for a second on a straight.
            if (gap < 0.12f) farAt = 0;
            else if (!farAt) farAt = t;
            if (gap > 0.22f || (farAt && t - farAt > 60)) over = true;
        }
        return over;
    }
    // `springs`: on its wheels, where they stand it up; in the air nothing does.
    float lean(float want, float now, float rate, float dtS, bool springs) {
        dtS = std::max(dtS, 0.004f);
        const float off = std::clamp(want - now, -0.5f, 0.5f);
        // Made up for: the lesser of the lean it has and the one it goes to. All of what it has holds it over for good
        // where its springs push less (it lay at 48 degrees a second after the bend); all of what it goes to throws it past.
        const float lies = want * now <= 0.0f ? 0.0f : std::fabs(want) < std::fabs(now) ? want : now;
        if (std::fabs(off) < 0.12f) roll = std::clamp(roll + off * 0.08f / dtS, -3.0f, 3.0f);
        else roll *= 0.7f;  // it swings over: what the last bend took is let go
        return std::clamp((springs ? lies * kStandUp * std::min(dtS, 0.05f) + roll : 0.0f) + off * 0.4f / dtS + std::clamp(rate, -4.0f, 4.0f), -12.0f, 12.0f);
    }
    float head(float want, float now, float rate, float dtS) {
        dtS = std::max(dtS, 0.004f);
        const float off = std::clamp(std::remainder(want - now, kTwoPi), -0.3f, 0.3f);
        turn = std::clamp(turn + off * 0.06f / dtS, -1.5f, 1.5f);
        return std::clamp((inBend(rate) ? rate : 0.0f) + turn + off * 0.25f / dtS, -4.0f, 4.0f);
    }
};

}  // namespace interp
