// fightslide.h without the game.
#include <cstdio>

#include "fightslide.h"

static int failed = 0;
#define CHECK(x) do { const bool ok = (x); std::printf("%s %s\n", ok ? "ok  " : "FAIL", #x); if (!ok) ++failed; } while (0)

static float after(float off, float passMs, float ms, float* most = nullptr) {
    float at[2] = {0, 0}, to[2] = {off, 0};
    for (float t = 0; t < ms; t += passMs) {
        float n[2];
        if (!fightslide::step(at, to, nullptr, passMs, n)) break;
        if (most) *most = std::max(*most, (n[0] - at[0]) / passMs * 1000.0f);
        at[0] = n[0], at[1] = n[1];
    }
    return off - at[0];
}

int main() {
    for (float pass : {7.f, 16.f, 43.f}) {
        float most = 0;
        const float left = after(2.0f, pass, 700, &most);
        std::printf("     2 m off, %.0f ms a pass: %.2f m left after 0.7 s, at most %.1f m/s\n", pass, left, most);
        CHECK(left < 0.2f && left > -0.01f);
        CHECK(most < 5.01f);
    }
    float n[2];
    const float a[2] = {0, 0}, near_[2] = {0.1f, 0}, far_[2] = {9, 0}, to[2] = {1, 0}, him[2] = {0.6f, 0};
    CHECK(!fightslide::step(a, near_, nullptr, 16, n));
    CHECK(!fightslide::step(a, far_, nullptr, 16, n));
    CHECK(!fightslide::step(a, to, him, 43, n));      // through the one it fights: no
    const float in[2] = {0.3f, 0}, away[2] = {-1, 0};
    CHECK(fightslide::step(in, away, him, 43, n));    // out of them: yes
    std::printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed ? 1 : 0;
}
