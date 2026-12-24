// simclock.h: poses stamped at the physics' moment, against the clock's.
#include <algorithm>
#include <cstdio>
#include <vector>

#include "simclock.h"

static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

struct Lcg { uint32_t s = 7; double operator()() { s = s * 1664525u + 1013904223u; return s / 4294967296.0; } };

int main() {
    // A car at 38 m/s, frames of 25..60 ms, our pass up to 12 ms into each: the speed between two stamped poses.
    simclock::Clock c;
    Lcg r;
    double frameStart = 1000000, simT = frameStart, x = 0, worstSim = 0, worstWall = 0;
    double px = 0, pt = 0, pw = 0;
    for (int i = 0; i < 2000; ++i) {
        const double step = 25 + 35 * r();
        frameStart += step + (r() - 0.5) * 6;  // the step is the time the frame before took, not this one's
        simT += step;
        x += 0.038 * step;  // m per ms
        if (std::fabs(frameStart - simT) > 20) frameStart = simT;
        const uint64_t now = static_cast<uint64_t>(frameStart + 12 * r());
        c.pass(now, step, 1);
        const double t = static_cast<double>(c.at(now)), w = static_cast<double>(now);
        if (i > 200) {
            worstSim = std::max(worstSim, std::fabs((x - px) / (t - pt) * 1000 - 38));
            worstWall = std::max(worstWall, std::fabs((x - px) / (w - pw) * 1000 - 38));
        }
        CHECK(t > pt);
        CHECK(std::fabs(t - w) < 45);
        px = x, pt = t, pw = w;
    }
    std::printf("worst speed error: %.1f m/s stamped with the clock, %.1f m/s with the physics' moment\n", worstWall, worstSim);
    CHECK(worstWall > 8);
    CHECK(worstSim < 2.6);

    // A long stop is followed at once; frames we missed count by the time that passed.
    c.pass(static_cast<uint64_t>(c.wall) + 4000, 50, 1);
    CHECK(c.snaps == 1);
    CHECK(c.at(static_cast<uint64_t>(c.wall)) == static_cast<uint64_t>(c.wall));
    const double before = c.t;
    c.pass(static_cast<uint64_t>(c.wall) + 80, 40, 2);
    CHECK(std::fabs(c.t - before - 80) < 0.01);
    // No step to be had: the clock itself.
    c.pass(static_cast<uint64_t>(c.wall) + 40, 0, 1);
    CHECK(std::fabs(c.t - before - 120) < 0.01);
    simclock::Clock none;
    CHECK(none.at(777) == 777);
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
