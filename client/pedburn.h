// SIX M: a player on fire is seen on fire (W2). Ours: NODE_ACTIVITY's flags say so (kBurning, pedactivity.h). Every
// other game shows flames on its copy of us: one fire of its own that is moved with the copy, frame by frame.
// The copy itself never catches fire: the game kills any person but its own player within half a second of that
// (2026-12-23: START_ENTITY_FIRE at every strength, and a fire at their feet, whatever their health), and a dead copy
// is made anew, seen as somebody else. So it is proof against fire (combatsync.h), and fires burn a player in their
// own game only. vimp.log: "burn:" lines.
#pragma once

namespace pedburn {

constexpr uint64_t kIsOn = 0x31DA83C1E4283C8Eull;    // IS_ENTITY_ON_FIRE(entity)
constexpr uint64_t kLight = 0xFBAFC777947C9E81ull;   // START_SCRIPT_FIRE (firesync.h) -> its id
// The game's list of fires (firesync.h), and in an entry: a script fire's id, and the seconds it has left.
constexpr uintptr_t kPool = 0xAB83ED0;
constexpr size_t kEntry = 0x250, kFlag = 0x124, kPos = 0x20, kId = 0x110, kLeft = 0x190;
constexpr float kSeconds = 60.0f, kFeet = 0.95f;  // lit any higher it has no flames

struct Flame {
    int id = 0;
    uint64_t askedAt = 0;
    bool said = false;
};
std::unordered_map<uint16_t, Flame> g_flames;
std::vector<std::pair<int, uint64_t>> g_dying;  // put out: they go on in the list for a moment
bool g_broken = false;
uint64_t g_at = 0;
uint32_t g_said = 0;

int guardedOn(Ped p) {
    __try {
        return vh::invoke<BOOL>(kIsOn, p) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// Lights one; `id`: the number its entry has (what the call gives is another one), the newest at that place. 0: none.
bool guardedLight(uintptr_t base, const Vector3& at, int& id) {
    __try {
        vh::invoke<int>(kLight, at, kSeconds, 0ull, 20.0f, 0);
        id = 0;
        uint8_t* entries = *reinterpret_cast<uint8_t* const*>(base + kPool);
        const uint32_t* used = *reinterpret_cast<uint32_t* const*>(base + kPool + 8);
        const uint64_t n = *reinterpret_cast<const uint64_t*>(base + kPool + 0x20);
        if (!entries || !used || n > 4096) return true;
        for (uint32_t i = 0; i < n; ++i) {
            uint8_t* e = entries + i * kEntry;
            if (!(used[i / 32] >> (i % 32) & 1) || !(e[kFlag] & 1)) continue;
            const float* p = reinterpret_cast<const float*>(e + kPos);
            const int has = *reinterpret_cast<int*>(e + kId);
            if (std::fabs(p[0] - at.x) < 0.3f && std::fabs(p[1] - at.y) < 0.3f && std::fabs(p[2] - at.z) < 2.0f && has > id) id = has;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The script fire `id` goes to `at`, or (nullptr) out. 0: it is not there any more. -1: a fault.
int guardedMove(uintptr_t base, int id, const float* at) {
    __try {
        uint8_t* entries = *reinterpret_cast<uint8_t* const*>(base + kPool);
        const uint32_t* used = *reinterpret_cast<uint32_t* const*>(base + kPool + 8);
        const uint64_t n = *reinterpret_cast<const uint64_t*>(base + kPool + 0x20);
        if (!n) return 0;
        if (!entries || !used || n > 4096) return -1;
        for (uint32_t i = 0; i < n; ++i) {
            uint8_t* e = entries + i * kEntry;
            if (!(used[i / 32] >> (i % 32) & 1) || !(e[kFlag] & 1) || *reinterpret_cast<int*>(e + kId) != id) continue;
            if (at) std::memcpy(e + kPos, at, 12);
            else *reinterpret_cast<float*>(e + kLeft) = 0.01f;
            return 1;
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
bool isFlame(uint32_t id) {  // firesync.h: not a fire on the ground
    for (auto& [_, f] : g_flames)
        if (f.id > 0 && static_cast<uint32_t>(f.id) == id) return true;
    for (auto& [i, _] : g_dying)
        if (static_cast<uint32_t>(i) == id) return true;
    return false;
}

void step(Ped me, uint64_t now) {
    if (g_broken) return;
    const uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    if (now - g_at >= 150) {
        g_at = now;
        g_dying.erase(std::remove_if(g_dying.begin(), g_dying.end(), [now](auto& d) { return now - d.second > 5000; }), g_dying.end());
        const int mine = guardedOn(me);
        pedactivity::g.burning = mine == 1;
        if (mine < 0) g_broken = true;
        for (auto& [id, rm] : g_remotes)
            if (rm.kind == ENTITY_PLAYER && pedactivity::burning(id)) g_flames.try_emplace(id);
    }
    for (auto it = g_flames.begin(); it != g_flames.end() && !g_broken;) {
        auto& [id, f] = *it;
        auto r = g_remotes.find(id);
        const bool there = r != g_remotes.end() && r->second.spawned && r->second.ped.valid() && ENTITY::DOES_ENTITY_EXIST(r->second.ped);
        if (!there || !pedactivity::burning(id)) {
            if (f.id > 0) {
                if (guardedMove(base, f.id, nullptr) < 0) g_broken = true;
                g_dying.push_back({f.id, now});
            }
            if (f.said) logf("burn: player %u is no longer on fire", id);
            it = g_flames.erase(it);
            continue;
        }
        Vector3 c = ENTITY::GET_ENTITY_COORDS(r->second.ped, FALSE);
        const float at[3] = {c.x, c.y, c.z - kFeet};
        const int moved = f.id > 0 ? guardedMove(base, f.id, at) : 0;
        if (moved < 0) g_broken = true;
        if (!moved && now - f.askedAt > 500) {
            f.askedAt = now;
            if (!guardedLight(base, vec(at[0], at[1], at[2]), f.id)) g_broken = true;
            if (!f.said && g_said++ < 40) {
                f.said = true;
                logf("burn: player %u (%s) is on fire: flames on the copy (fire %d)", id, r->second.name.c_str(), f.id);
            }
        }
        ++it;
    }
    if (g_broken) logf("burn: off: a call failed (guarded)");
}

}  // namespace pedburn
