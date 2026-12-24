// SIX M: the angles of another player's car while we ride in it, with no game: oneworld_test.exe.
//
// A copy's heading was only written when it was more than 2 degrees off its driver's car, and writing it laid the car
// flat; its pitch came on and off at 0.04 rad. From outside that hardly shows. From the passenger's seat the camera
// sits on the car: in a bend the view turned in steps of 2 degrees and nodded at each. Here the three angles follow the
// driver's car every frame: turning at its rate, and what is still off taken up over about a tenth of a second.
#pragma once
#include <algorithm>
#include <cmath>

namespace ride {

struct Angles {
    float a[3] = {};  // pitch, roll, heading (rad)
    bool have = false;
};

constexpr float kFollow = 10.0f;  // of what is off, a second
constexpr float kJump = 0.6f;     // rad: more is the car being put somewhere, followed at once

inline void step(Angles& s, const float want[3], float yawRate, float dt) {
    dt = std::clamp(dt, 0.0f, 0.1f);
    if (!std::isfinite(yawRate) || std::fabs(yawRate) > 3.0f) yawRate = 0.0f;
    const float k = 1.0f - std::exp(-kFollow * dt);
    for (int i = 0; i < 3; ++i) {
        if (!s.have) {
            s.a[i] = want[i];
            continue;
        }
        const float at = s.a[i] + (i == 2 ? yawRate * dt : 0.0f);
        const float off = std::remainder(want[i] - at, 6.2831853f);
        s.a[i] = std::remainder(std::fabs(off) > kJump ? want[i] : at + off * k, 6.2831853f);
    }
    s.have = true;
}

// What to turn at (rad/s) to follow a heading that turns at `yawRate`, `off` rad away: the car keeps its springs and its
// wheels, which writing its angles takes from it (24-12-2026: every frame, it sat 0.20 m too low on wheels that stood).
constexpr float kTurnPull = 8.0f;  // of what is off, a second
constexpr float kTurnMax = 4.0f;

inline float turn(float off, float yawRate) {
    if (!std::isfinite(yawRate) || std::fabs(yawRate) > 3.0f) yawRate = 0.0f;
    return std::clamp(yawRate + std::remainder(off, 6.2831853f) * kTurnPull, -kTurnMax, kTurnMax);
}

}  // namespace ride
