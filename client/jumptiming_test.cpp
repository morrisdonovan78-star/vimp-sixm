// jumptiming.h without the game: a ped that begins its jump some passes after the order, unless its tasks are cleared.
#include <cstdio>

#include "jumptiming.h"

static int failed = 0;
#define CHECK(x, ...)                                         \
    do {                                                      \
        const bool ok = (x);                                  \
        std::printf("%s %s ", ok ? "ok  " : "FAIL", #x);      \
        std::printf(__VA_ARGS__);                             \
        std::printf("\n");                                    \
        if (!ok) ++failed;                                    \
    } while (0)

struct Out { int startMs = -1, orders = 0, cleared = 0; bool followed = false; };

// One standing jump, as vimp.cpp plays it: placed first (50 ms), the walk state, the order a pass later.
// The ped shows its animation `needs` passes after an order. old: the way before.
static Out run(int passMs, int needs, bool old) {
    Out o;
    const uint64_t start = 1000;
    uint64_t forceAt = start + 50, orderAt = 0, given = 0;
    int passes = 0, retries = 0;
    for (uint64_t now = start; now < start + 1000; now += passMs) {
        if (forceAt && now >= forceAt) forceAt = 0, orderAt = now + 1;
        else if (orderAt && now >= orderAt) orderAt = 0, given = now, passes = 0, ++o.orders;
        if (given) {
            if (passes >= needs) return o.startMs = static_cast<int>(now - start), o;
            ++passes;
        }
        if (forceAt || orderAt) continue;
        const bool f = old ? now - start >= 400 : jumptiming::follow(now, start, given, passes);
        if (f) return o.followed = true, o;
        if (old ? retries < 2 && now - start >= 120u * (retries + 1u) : jumptiming::again(now, given, passes, retries)) {
            ++retries;
            if (given) ++o.cleared;
            given = 0;
            orderAt = now + 1;
        }
    }
    return o;
}

int main() {
    const int pass[] = {4, 7, 16, 33, 43, 60};
    for (int ms : pass) {
        const Out was = run(ms, 2, true), is = run(ms, 2, false);
        std::printf("     %2d ms a pass: before %d ms (%d cleared%s), now %d ms (%d cleared)\n", ms, was.startMs, was.cleared,
                    was.followed ? ", no jump" : "", is.startMs, is.cleared);
        CHECK(is.startMs > 0 && is.orders == 1 && is.cleared == 0, "at %d ms a pass", ms);
        CHECK(is.startMs - jumptiming::leadMs(ms) <= 140, "late by %d ms at %d ms a pass", is.startMs - jumptiming::leadMs(ms), ms);
    }
    // godbl (43 ms a pass): both tries cleared at every jump, so the ped needs a pass more than two.
    const Out slow = run(43, 3, true), slowNow = run(43, 3, false);
    CHECK(slowNow.startMs > 0 && slowNow.cleared == 0, "now %d ms, before %d ms", slowNow.startMs, slow.startMs);
    CHECK(slow.cleared == 2, "the old way at 23 frames a second clears both tries, as godbl's log said");
    const Out never = run(16, 1000, false);
    CHECK(never.followed, "a ped that never begins follows the height");
    jumptiming::Pace p;
    for (uint64_t t = 1000; t < 5000; t += 43) p.step(t);
    CHECK(p.ms > 40 && p.ms < 45, "%.1f", p.ms);
    std::printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed ? 1 : 0;
}
