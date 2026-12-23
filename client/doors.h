// SIX M: doors (W7). Every game has the same doors at the same places, and each opened only its own. Now the game of the
// player who moves a door tells how far it stands open (KIND_OBJ_MOVED with the flag DOOR: its place on the map, and the
// ratio, -1..1, in the turn's x), and the others set theirs with the game's own door call, which swings it there.
// The server keeps the last word for those who come later, as with loose objects (looseobj.h). vimp.log: "doors:" lines.
// A door is told when it is 0.04 or more off what was last said or set here, by the player nearest to it.
#pragma once

namespace doors {

using loosemath::Moved;
using loosemath::Q;
using loosemath::V;

constexpr uint64_t kIsDoor = 0xB462B7D1CCF5FD3Eull, kDoorOf = 0x00D31BCE46639701ull, kIsId = 0xFE4F0AC3A113154Bull,
                   kRatio = 0x568293CB26F4DBBCull, kSetRatio = 0xD86113579EC79365ull;
constexpr float kNearM = 30.0f, kTellM = 6.0f, kStir = 0.04f;
constexpr uint64_t kScanMs = 500, kReadMs = 100, kRestMs = 700, kSwingMs = 1500;

struct Door {
    uint32_t model = 0;
    V home;
    Entity ref;
    uint64_t id = 0;
    float ratio = 0, said = 0;  // as it stands; as last told or set
    uint32_t scan = 0;
    uint64_t movedAt = 0, setAt = 0;
    bool ours = false;
};
struct Theirs {
    uint32_t model = 0;
    V home;
    float ratio = 0;
    uintptr_t on = 0;
    bool fresh = true;
};
std::unordered_map<uintptr_t, Door> g_doors;
std::unordered_map<uint32_t, bool> g_isDoor;  // by model
std::vector<Theirs> g_theirs;
uint64_t g_scanAt = 0, g_readAt = 0;
uint32_t g_scan = 0, g_said = 0;
bool g_broken = false;

void reset() {
    g_doors.clear();
    g_theirs.clear();
}

bool guardedIsDoor(Entity e, bool& yes) {
    __try { return yes = vh::invoke<BOOL>(kIsDoor, e) != 0, true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedId(Entity e, uint64_t& id) {
    __try { return id = vh::invoke<uint64_t>(kDoorOf, e), true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedRatio(uint64_t id, float& r) {
    __try { return r = vh::invoke<float>(kRatio, id), true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedSet(uint64_t id, float r) {
    __try { return vh::invoke<void>(kSetRatio, id, r, TRUE, 0), true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// looseobj leaves doors alone.
bool isDoorModel(uint32_t model) {
    auto it = g_isDoor.find(model);
    return it != g_isDoor.end() && it->second;
}

bool onMoved(const Moved& m) {
    if (!(m.flags & loosemath::DOOR)) return false;
    for (auto& t : g_theirs)
        if (t.model == m.model && loosemath::dist(t.home, m.home) < loosemath::kSameHomeM) {
            t.ratio = m.rot.x;
            t.fresh = true;
            return true;
        }
    if (g_theirs.size() >= 1024) g_theirs.erase(g_theirs.begin());
    Theirs t;
    t.model = m.model;
    t.home = m.home;
    t.ratio = m.rot.x;
    g_theirs.push_back(t);
    return true;
}

}  // namespace doors
namespace looseobj {
bool isDoor(uint32_t model) { return doors::isDoorModel(model); }
bool doorMoved(const Moved& m) { return doors::onMoved(m); }
}  // namespace looseobj
namespace doors {

void tell(Door& d, bool rest) {
    Moved m;
    m.model = d.model;
    m.home = m.pos = d.home;
    m.rot = Q{std::fmax(-1.0f, std::fmin(1.0f, d.ratio)), 0, 0, 0};
    m.flags = static_cast<uint8_t>(loosemath::DOOR | (rest ? loosemath::REST : 0));
    sendBlob(loosemath::KIND_OBJ_MOVED, loosemath::write(m));
    d.said = d.ratio;
    g_theirs.erase(std::remove_if(g_theirs.begin(), g_theirs.end(), [&](const Theirs& t) {
        return t.model == d.model && loosemath::dist(t.home, d.home) < loosemath::kSameHomeM;
    }), g_theirs.end());
}

void scan(const V& at) {
    ++g_scan;
    int asked = 0;
    for (uintptr_t p : poolEntries(4, 8192)) {
        V v;
        Q q;
        if (!population::entityPos(p, v.x, v.y, v.z) || loosemath::dist(v, at) > kNearM) continue;
        const uint32_t model = objsync::modelAt(p);
        if (!model) continue;
        auto known = g_isDoor.find(model);
        if (known != g_isDoor.end() && !known->second) continue;
        auto it = g_doors.find(p);
        if (it != g_doors.end() && it->second.model == model) {
            it->second.scan = g_scan;
            continue;
        }
        if (asked >= 12 || !looseobj::poseOf(p, v, q) || !newcars::refsFree(pending::kCopySpare, "a door")) continue;
        Door d;
        if (!clearworld::refOf(p, d.ref)) continue;
        ++asked;
        if (known == g_isDoor.end()) {
            bool yes = false;
            if (!guardedIsDoor(d.ref, yes)) { g_broken = true; return; }
            g_isDoor[model] = yes;
            if (!yes) continue;
        }
        if (!guardedId(d.ref, d.id)) { g_broken = true; return; }
        if (!d.id || !guardedRatio(d.id, d.ratio)) continue;
        d.model = model;
        d.home = v;
        d.said = d.ratio;
        d.scan = g_scan;
        if (g_said++ < 40) logf("doors: 0x%08X at %.2f %.2f %.2f (id %llX, open %.2f)", model, v.x, v.y, v.z, d.id, d.ratio);
        g_doors[p] = d;
    }
    for (auto it = g_doors.begin(); it != g_doors.end();) it = it->second.scan == g_scan ? std::next(it) : g_doors.erase(it);
}

void step(Ped me, uint64_t now) {
    if (!looseobj::g_active || g_broken || g_myId < 0 || population::g.posAt < 0) return;
    if (now - g_readAt < kReadMs) return;
    g_readAt = now;
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const V at{c.x, c.y, c.z};
    if (now - g_scanAt >= kScanMs) {
        g_scanAt = now;
        scan(at);
    }
    for (auto& [p, d] : g_doors) {
        const float was = d.ratio;
        if (!guardedRatio(d.id, d.ratio)) { g_broken = true; break; }
        if (!std::isfinite(d.ratio)) { d.ratio = was; continue; }
        if (std::fabs(d.ratio - was) > 0.005f) d.movedAt = now;
        bool set = false;
        for (auto& t : g_theirs) {
            if (t.model != d.model || loosemath::dist(t.home, d.home) >= loosemath::kSameHomeM) continue;
            if (!t.fresh && t.on == p) continue;  // (else: our game made it anew)
            if (!guardedSet(d.id, t.ratio)) { g_broken = true; break; }
            if (g_said++ < 80) logf("doors: 0x%08X at %.1f %.1f: %.2f open in another game, here too (it was %.2f)", d.model, d.home.x, d.home.y, t.ratio, d.ratio);
            t.fresh = false;
            t.on = p;
            d.said = t.ratio;
            d.setAt = now;
            d.ours = false;
            set = true;
        }
        if (g_broken || set || now - d.setAt < kSwingMs) continue;  // it is still swinging where we sent it
        if (!d.ours && (std::fabs(d.ratio - d.said) < kStir || loosemath::dist(d.home, at) > kTellM || looseobj::othersNearer(d.home, at))) continue;
        if (!d.ours && g_said++ < 80) logf("doors: 0x%08X at %.1f %.1f: moved here (%.2f), told", d.model, d.home.x, d.home.y, d.ratio);
        const bool rest = now - d.movedAt > kRestMs;
        if (rest || std::fabs(d.ratio - d.said) >= kStir) tell(d, rest);
        d.ours = !rest;
    }
    if (g_broken) logf("doors: off: a door call failed (guarded)");
}

}  // namespace doors
