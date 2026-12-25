// SIX M: the people and cars the game's scripts make (a mission's cast, its cars, the police a script sends) are shared too.
//
// They were left out, so a friend beside us saw a mission's cutscene and then none of its people (25-12-2026). They stay
// their maker's for good: never deleted for being on another's spot, never handed to another player's game, where the
// script that waits for them does not run. The server hands on what is 100 m from its owner, so they are shared up to
// kReachM. "Made by a script" is also what the game says of the copies the mod makes: those are remembered here.
// scripted_sync=0 in vimp.ini: as before. Included inside vimp.cpp's namespace, before npcsync.h.
#pragma once

namespace scripted {

constexpr float kReachM = 90.0f, kKeepM = 95.0f;  // from us: taken up to the first, kept up to the second
constexpr uint64_t kSettleMs = 1500;              // seen that long before it counts: a copy in the making is not a script's
constexpr float kSameM = 3.0f;                    // the same one in both games (each story has its own shopkeeper)

struct Seen { uint64_t since = 0, last = 0; };
std::unordered_map<uintptr_t, Entity> g_copies;   // every entity that was a copy here, while it is the same entity
std::unordered_map<uintptr_t, Seen> g_seen;
std::unordered_map<uintptr_t, Entity> g_made;     // what our scripts made and we shared: still theirs when it comes back to us
int g_people = 0, g_cars = 0, g_same = 0;

bool on() { return g_cfg.scriptedSync; }
float d2(const float a[3], const float b[3]) {
    return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
}
bool within(const float at[3], const float me[3], float m) { return d2(at, me) <= m * m; }

void remember() {
    for (auto it = g_copies.begin(); it != g_copies.end();)
        it = resolveEntity(&it->second) == it->first ? std::next(it) : g_copies.erase(it);
    for (auto it = g_made.begin(); it != g_made.end();)
        it = resolveEntity(&it->second) == it->first ? std::next(it) : g_made.erase(it);
    for (auto& [id, rm] : g_remotes)
        if (rm.spawned && rm.ped.valid())
            if (uintptr_t p = resolveEntity(&rm.ped)) g_copies[p] = rm.ped;
}
bool made(uintptr_t ptr, Entity ref) {
    auto it = g_made.find(ptr);
    return it != g_made.end() && it->second == ref;
}
// A script's, and long enough here. ref: what the pool's pointer is now.
bool is(uintptr_t ptr, uint64_t now) {
    if (!on() || g_copies.count(ptr)) return false;
    Seen& s = g_seen[ptr];
    if (!s.since || now - s.last > 6000) s.since = now;
    s.last = now;
    if (g_seen.size() > 2000)
        for (auto it = g_seen.begin(); it != g_seen.end();) it = now - it->second.last > 10000 ? g_seen.erase(it) : std::next(it);
    return now - s.since >= kSettleMs;
}

}  // namespace scripted
