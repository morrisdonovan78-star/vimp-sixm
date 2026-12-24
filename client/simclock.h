#pragma once
// The moment the game's physics is at, on our clock (ms). A frame moves everything by the game's own step (its
// GET_FRAME_TIME: the time the frame before took, evened out), not by the time that passed until our pass ran. Measured
// 2026-12-23, a car at 38 m/s, 103 frames at 25 fps: every one moved it by exactly the steps, while the clock read up to
// 14 ms more or less: poses stamped with the clock were half a metre off their moment, and the others saw it shake.
// So the poses are stamped, and the others drawn, at this clock: it goes on by the step, and is drawn to the real one
// so slowly (kPull) that no speed shows it. Pure, no game: simclock_test.
#include <cmath>
#include <cstdint>

namespace simclock {
constexpr double kPull = 0.02;    // ms per ms: at most 2% of the speed
constexpr double kSnapMs = 100;   // further off than this (a loading screen, a pause): the real one at once

struct Clock {
    double t = 0;       // ms, nowMs()'s scale
    double wall = 0;    // the pass it was read in
    bool have = false;
    uint32_t snaps = 0;

    // Once a pass. stepMs: the game's step of this frame. frames: how many it drew since the last pass (1; more: we
    // missed some, whose steps we do not know, and the time that passed stands for them).
    void pass(uint64_t now, double stepMs, int frames) {
        const double w = static_cast<double>(now), gone = w - wall;
        wall = w;
        const bool usable = std::isfinite(stepMs) && stepMs > 0.5 && stepMs < 200 && gone >= 0;
        if (!have || !usable) {
            if (!have || std::fabs(w - t) > kSnapMs) t = w;
            else t += gone;
            have = true;
            return;
        }
        t += frames <= 1 ? stepMs : stepMs + std::fmax(gone - stepMs, 0.0);
        const double off = w - t, most = gone * kPull;
        if (std::fabs(off) > kSnapMs) {
            t = w;
            ++snaps;
        } else {
            t += off > most ? most : off < -most ? -most : off;
        }
    }

    // `now` (this pass's, or a little later in it) as the physics' moment.
    uint64_t at(uint64_t now) const {
        if (!have) return now;
        const double v = static_cast<double>(now) + (t - wall);
        return v > 0 ? static_cast<uint64_t>(std::llround(v)) : 0;
    }
};
}  // namespace simclock
