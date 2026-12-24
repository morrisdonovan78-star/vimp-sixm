// How fast a player goes, told from its buttons and its speed, and how a running copy is kept going; no game
// (gait_test.exe checks it). The game side is vimp.cpp (stateFlags, keepStraight, drive).
//
// Why (staging, 2026-12-16, 0.3.3-beta.7): a player sprinting at 5.2-5.6 m/s was sent as "run" (IS_PED_SPRINTING
// never said it), so its copy was given a run's pace (blend 2.5) and went 2-3.6 m/s, fell 2-4 m behind and was placed
// ahead every few seconds: "it stops, then a cut, then it is somewhere else". And at that speed the copy's go-straight
// order (8 m ahead, renewed past half way) was renewed every 1-1.5 s, each one restarting its stride.
// - input_gait (1): the sprint button held (INPUT_SPRINT, the joaat of V's name, as INPUT_VEH_EXIT already is) while
//   going over kSprintHeldMps, or going over kSprintMps whatever the buttons say, is a sprint.
// - run_horizon (1): a running copy's go-straight order looks kHorizonS of its speed ahead (at least 8 m) and is
//   renewed once less than kRenewPart of that is left, not at a fixed 4 m: a sprint gets a new order every ~2 s.
// - A sprint's copy is given the sprint pace (blend 3), not one read from the speed.
#pragma once
#include <cmath>
#include <cstdint>

namespace gait {

constexpr uint8_t STILL = 0, WALK = 1, RUN = 2, SPRINT = 3;
constexpr float kSprintMps = 4.8f;      // faster than this on foot is a sprint, whatever the game says
constexpr float kSprintHeldMps = 3.0f;  // with the sprint button held, faster than this is a sprint
constexpr float kRunMps = 2.4f;         // the game said walk but it goes faster than this: a run
constexpr float kHorizonS = 3.0f;
constexpr float kMinHorizonM = 8.0f;
constexpr float kRenewPart = 0.4f;

// The gait to send: what the game said (0-3), raised by the speed and the sprint button (input_gait). Never lowered.
inline uint8_t fromInput(uint8_t said, float speedMps, bool sprintHeld, bool inputGait) {
    if (!inputGait || speedMps < 0.5f) return said;
    uint8_t g = said;
    if (speedMps > kSprintMps || (sprintHeld && speedMps > kSprintHeldMps)) g = SPRINT;
    else if (speedMps > kRunMps && g < RUN) g = RUN;
    return g > said ? g : said;
}

// run_horizon: how far ahead a go-straight order looks at this speed, and how much of it may be left before a new one.
inline float horizon(float speedMps, bool runHorizon) {
    return runHorizon ? std::fmax(kMinHorizonM, kHorizonS * speedMps) : std::fmax(kMinHorizonM, 2.0f * speedMps);
}
inline float renewWhenLeft(float horizonM, bool runHorizon) { return runHorizon ? kRenewPart * horizonM : 4.0f; }

// SIX M: the pace (move blend ratio) that makes a copy go at a speed, measured in build 1.0.2.1 on the player's own model
// (24-12-2026, dev command "pace": eleven copies side by side, the speed each settled at). The guess before gave a copy
// 5.7 m/s for 4.2 and the full sprint, 7.2 m/s, for every player over 4.8: it ran past a player who runs 5.0, 2.6 m past
// where he stopped, and was 7 m behind once he had turned round.
inline float paceOf(float mps) {
    static constexpr float T[][2] = {{0.60f, 1.3f}, {0.80f, 1.6f}, {1.00f, 1.8f}, {1.30f, 2.2f}, {1.60f, 3.1f}, {1.80f, 4.4f},
                                     {2.00f, 5.7f}, {2.20f, 6.1f}, {2.40f, 6.4f}, {2.60f, 6.6f}, {3.00f, 7.2f}};
    if (!(mps > 0.05f)) return 0.0f;
    if (mps <= T[0][1]) return std::fmax(0.3f, T[0][0] * mps / T[0][1]);
    for (int i = 1; i < 11; ++i)
        if (mps <= T[i][1]) return T[i - 1][0] + (T[i][0] - T[i - 1][0]) * (mps - T[i - 1][1]) / (T[i][1] - T[i - 1][1]);
    return 3.0f;
}

// The pace (move blend ratio) for a sprint's copy: at least a sprint's, while its player still goes at one (one that
// brakes from a sprint is sent as a sprint to the end: its copy ran on at full pace, 4-5 m past the spot).
inline float pace(float fromSpeed, uint8_t g, float speedMps = 99.0f) {
    return g == SPRINT && fromSpeed < 3.0f && speedMps > kSprintMps ? 3.0f : fromSpeed;
}

// brake_ahead (SIX M): where a player that is slowing down will stand, from its two newest known speeds (`dtS` apart), so
// that its copy, which needs a second to stop too, is told in time. False: it does not brake.
constexpr float kBrakeMin = 2.5f;     // m/s2: less is a change of pace, not a stop
constexpr float kBrakeMostM = 4.0f;
inline bool stopsIn(float before, float now, float dtS, float& metres, float& brake) {
    if (!(dtS > 0.03f) || !std::isfinite(before) || !std::isfinite(now) || now >= before) return false;
    brake = (before - now) / dtS;
    if (brake < kBrakeMin) return false;
    metres = std::fmin(now * now / (2.0f * brake), kBrakeMostM);
    return true;
}
// The speed from which it still stops in `leftM` at `brake`.
inline float speedToStopIn(float leftM, float brake) { return leftM > 0.0f ? std::sqrt(2.0f * brake * leftM) : 0.0f; }

// pace_learn (SIX M): the blend ratio read from a speed (mbrForSpeed) is a guess: in build 1.0.2.1 1.68 makes a copy run
// 4.1 m/s, not 3.4, so a running copy settled 1.0-1.5 m AHEAD of its player for the whole way and ran 2 m past the
// spot where it stopped (synctest 23-12). Each copy learns what is missing, for each gait: the speed it should make now
// (`want`, m/s, the gap already in it) against the one it makes (`own`). `learn`: blend a second for each m/s off.
constexpr float kMostBias = 0.7f;
struct Bias {
    float of[4] = {};
    float step(uint8_t g, float want, float own, float dtS, float learn) {
        float& b = of[g & 3];
        if (learn > 0.0f && dtS > 0.0f && std::isfinite(want) && std::isfinite(own))
            b = std::fmax(-kMostBias, std::fmin(kMostBias, b + learn * std::fmax(-2.0f, std::fmin(2.0f, want - own)) * std::fmin(dtS, 0.1f)));
        return learn > 0.0f ? b : 0.0f;
    }
};

}  // namespace gait
