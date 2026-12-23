// gait_test: the gait from the buttons and the speed, and a running copy's order horizon (gait.h), no game.
#include "gait.h"

#include <cstdio>

static int g_checks = 0, g_failed = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL: %s\n", what);
    }
}

int main() {
    using namespace gait;
    check(fromInput(RUN, 5.4f, false, true) == SPRINT, "5.4 m/s said run (the staging log): a sprint");
    check(fromInput(RUN, 3.9f, true, true) == SPRINT, "sprint held at 3.9 m/s: a sprint");
    check(fromInput(RUN, 3.9f, false, true) == RUN, "3.9 m/s without the button: a run");
    check(fromInput(WALK, 1.5f, true, true) == WALK, "sprint held but walking pace: a walk");
    check(fromInput(WALK, 3.0f, false, true) == RUN, "said walk at 3 m/s: a run");
    check(fromInput(SPRINT, 2.0f, false, true) == SPRINT, "never lowered");
    check(fromInput(STILL, 0.2f, true, true) == STILL, "standing: as said");
    check(fromInput(RUN, 5.4f, true, false) == RUN, "input_gait=0: as the game said");
    check(horizon(5.5f, true) > 16.0f && horizon(5.5f, true) < 17.0f, "a sprint looks 16.5 m ahead");
    check(horizon(1.4f, true) == kMinHorizonM, "a walk still looks 8 m ahead");
    check(horizon(5.5f, false) == 11.0f, "run_horizon=0: 2 s ahead, as before");
    check(renewWhenLeft(16.5f, true) > 6.5f && renewWhenLeft(16.5f, true) < 6.7f, "renewed with 40 % left");
    check(renewWhenLeft(16.5f, false) == 4.0f, "run_horizon=0: 4 m left, as before");
    {
        // A sprint at 5.5 m/s: how often a new order goes (along the way, from one renewal to the next).
        float h = horizon(5.5f, true), used = h - renewWhenLeft(h, true);
        float s = used / 5.5f;
        check(s > 1.7f, "a sprint renews its order every ~1.8 s, not every ~1.3 s");
        float h0 = horizon(5.5f, false), s0 = (h0 - renewWhenLeft(h0, false)) / 5.5f;
        check(s > s0, "less often than before");
    }
    check(pace(2.5f, SPRINT) == 3.0f, "a sprint's copy gets a sprint's pace");
    check(pace(2.5f, RUN) == 2.5f, "a run's pace as read from the speed");
    check(pace(1.2f, SPRINT, 2.0f) == 1.2f, "braking from a sprint: no longer a sprint's pace");
    {
        float m = 0, b = 0;
        check(stopsIn(5.3f, 4.0f, 0.2f, m, b) && std::fabs(b - 6.5f) < 0.01f && std::fabs(m - 16.0f / 13.0f) < 0.01f, "brakes at 6.5 m/s2 from 4 m/s: 1.23 m on");
        check(!stopsIn(4.0f, 3.9f, 0.2f, m, b), "a little slower is no stop");
        check(!stopsIn(1.4f, 4.0f, 0.2f, m, b) && !stopsIn(4.0f, 1.0f, 0.0f, m, b), "faster, or no time between: no stop");
        check(stopsIn(6.4f, 5.7f, 0.2f, m, b) && m <= kBrakeMostM, "never farther than 4 m on");
        check(speedToStopIn(-1.0f, 6.0f) == 0.0f && std::fabs(speedToStopIn(3.0f, 6.0f) - 6.0f) < 0.01f, "the speed to still stop in 3 m");
        Bias learn;
        for (int i = 0; i < 600; ++i) learn.step(RUN, 4.0f, 5.0f, 1.0f / 60.0f, 0.25f);
        check(learn.of[RUN] == -kMostBias && learn.of[WALK] == 0.0f, "too fast: learned slower, for that gait only, never past the most");
        check(learn.step(RUN, 4.0f, 5.0f, 0.016f, 0.0f) == 0.0f, "pace_learn 0: off");
    }
    std::printf("gait_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
