// SIX M: doors (W7). Every game has the same doors at the same places, and each opened only its own. Now the game of the
// player who moves a door tells how far it stands open (KIND_OBJ_MOVED with the flag DOOR: its place on the map, and the
// ratio, -1..1, in the turn's x), and the others set theirs with the game's own door call, which swings it there.
// The server keeps the last word for those who come later, as with loose objects (looseobj.h). vimp.log: "doors:" lines.
// The game's set and get do not speak of the same thing: get gives how far the door stands open and to which side of
// the wall; set opens it away from our own player. So what we set is turned by the side we stand on (awayFrom), and
// read back: the other way round, it is turned once more. A door our game keeps shut (locked) stays as it is and is not
// told: that would shut it in the game that opened it.
// A door is told when it is 0.04 or more off what was last said or set here, by the player nearest to it.
#pragma once

namespace doors {

using loosemath::Moved;
using loosemath::Q;
using loosemath::V;

constexpr uint64_t kDoorOf = 0x00D31BCE46639701ull, kIsId = 0xFE4F0AC3A113154Bull,
                   kRatio = 0x568293CB26F4DBBCull, kSetRatio = 0xD86113579EC79365ull;
constexpr float kNearM = 30.0f, kTellM = 6.0f, kStir = 0.04f;
constexpr uint64_t kScanMs = 500, kReadMs = 100, kRestMs = 700, kSwingMs = 1500, kEaseMs = 130;

struct Door {
    uint32_t model = 0;
    V home;
    Entity ref;
    uint64_t id = 0;
    float ratio = 0, said = 0;  // as it stands; as last told or set
    uint32_t scan = 0;
    uint64_t movedAt = 0, setAt = 0;
    float from = 0, to = 0;  // the swing another game told: set every frame, over kEaseMs
    uint64_t easeAt = 0;     // 0: none
    float turned = 1;        // -1: awayFrom has it the wrong way round for this door (read back)
    bool ours = false, settled = true, checked = true;
    bool letIn = false;      // opened by another player: not locked here while we are near
    uint64_t letAt = 0;
};
struct Theirs {
    uint32_t model = 0;
    V home;
    float ratio = 0;
    uintptr_t on = 0;
    bool fresh = true;
};
std::unordered_map<uintptr_t, Door> g_doors;
std::unordered_set<uint32_t> g_isDoor;  // models seen to be doors
std::vector<Theirs> g_theirs;
uint64_t g_scanAt = 0, g_readAt = 0;
uint32_t g_scan = 0, g_said = 0;
bool g_broken = false;

void reset() {
    g_doors.clear();
    g_theirs.clear();
}

// What _IS_PROP_A_DOOR (0xB462B7D1CCF5FD3E, game+0x5DAD5C0) reads, from the object's own address: asking by reference
// took a slot of the game's reference pool (1850) for every new kind of thing within 30 m, and in a full room that ends
// the game (+0xD3BBEF). The part number at +0x9C, of the kind doors are, and with a door's part in the table.
bool isDoor(uintptr_t obj) {
    uint32_t part = 0, row = 0;
    if (!readU32(obj + 0x9C, part) || (part & 0x3E0000) != 0x80000) return false;
    const uintptr_t game = reinterpret_cast<uintptr_t>(getGameBase());
    uint64_t rows = 0, kinds = 0, kind = 0;
    uint16_t at = 0xFFFF;
    if (!readU32(game + 0xABBE024, row) || !readU64(game + 0xABBE030, rows) || !readBytes(rows + 2ull * ((part & 0x1FFFF) * row + 5), &at, 2) || at == 0xFFFF) return false;
    return readU64(game + 0xABBE040, kinds) && readU64(kinds + 0x50, kind) && kind;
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

// The state a story script gave a door, by name (0: none; 25-12-2026, read from the exe; the names here are ours).
constexpr uint64_t kLockState = 0xC4502554656C40E2ull, kSetLockA = 0x1DE879FD25AF2169ull, kSetLockB = 0x0D3F1ADC72DBF7CBull;
int guardedLock(uint64_t id) {
    __try { return vh::invoke<int>(kLockState, id); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
bool guardedSetLock(uint64_t id, int state, uint64_t native = kSetLockA) {
    __try { return vh::invoke<void>(native, id, state), true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// looseobj leaves doors alone.
bool isDoorModel(uint32_t model) {
    return g_isDoor.count(model) != 0;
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
    for (uintptr_t p : poolEntries(4)) {
        V v;
        Q q;
        if (!population::entityPos(p, v.x, v.y, v.z) || loosemath::dist(v, at) > kNearM) continue;
        const uint32_t model = objsync::modelAt(p);
        if (!model) continue;
        auto it = g_doors.find(p);
        if (it != g_doors.end() && it->second.model == model) {
            it->second.scan = g_scan;
            continue;
        }
        if (!isDoor(p)) continue;  // asked anew every time: a door gets its part a little later than it appears
        g_isDoor.insert(model);
        if (!looseobj::poseOf(p, v, q) || !newcars::refsFree(pending::kCopySpare, "a door")) continue;
        Door d;
        if (!clearworld::refOf(p, d.ref)) continue;
        if (!guardedId(d.ref, d.id)) { g_broken = true; return; }
        if (!d.id || !guardedRatio(d.id, d.ratio)) continue;
        d.model = model;
        d.home = v;
        d.said = d.ratio;
        d.scan = g_scan;
        if (g_said++ < 40) logf("doors: 0x%08X at %.2f %.2f %.2f (id %llX, open %.2f, lock %d)", model, v.x, v.y, v.z, d.id, d.ratio, guardedLock(d.id));
        g_doors[p] = d;
    }
    for (auto it = g_doors.begin(); it != g_doors.end();) it = it->second.scan == g_scan ? std::next(it) : g_doors.erase(it);
}

// +1 or -1: what set must be given for get to read what we want, by the side of the door's leaf we stand on.
float awayFrom(uintptr_t p, const V& at) {
    V v;
    Q q;
    if (!looseobj::poseOf(p, v, q)) return 1;
    const float yaw = 2 * std::atan2(q.z, q.w);
    return (at.x - v.x) * -std::sin(yaw) + (at.y - v.y) * std::cos(yaw) < 0 ? 1.0f : -1.0f;
}

// The swings other games told, every frame.
void ease(Ped me, uint64_t now) {
    V at;
    bool here = false;
    for (auto& [p, d] : g_doors) {
        if (!d.easeAt) continue;
        if (!here) {
            const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
            at = V{c.x, c.y, c.z};
            here = true;
        }
        const float f = std::fmin(1.0f, static_cast<float>(now - d.easeAt) / kEaseMs);
        if (!guardedSet(d.id, (d.from + (d.to - d.from) * f) * awayFrom(p, at) * d.turned)) { g_broken = true; break; }
        if (f >= 1) d.easeAt = 0;
    }
    if (g_broken) logf("doors: off: a door call failed (guarded)");
}

void step(Ped me, uint64_t now) {
    if (!looseobj::g_active || g_broken || g_myId < 0 || population::g.posAt < 0) return;
    ease(me, now);
    if (g_broken || now - g_readAt < kReadMs) return;
    g_readAt = now;
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const V at{c.x, c.y, c.z};
    if (now - g_scanAt >= kScanMs) {
        g_scanAt = now;
        scan(at);
    }
    static int tried = 0;
    static uint64_t triedAt = 0;
    const bool act = g_cfg.doorTry != tried, look = !act && triedAt && now - triedAt >= 600;
    if (act || look) for (auto& [p, d] : g_doors) {
        if (loosemath::dist(d.home, at) > 6) continue;
        const int before = guardedLock(d.id);
        static const uint32_t kTry[10] = {0, 0x9B8C987Du, 0xC4009C4Au, 0x5D6E285Au, 0x14EED74Bu, 0x47B47811u, 0, 0, 0, 0};
        if (act && g_cfg.doorTry >= 20) guardedSetLock(d.id, static_cast<int>(kTry[g_cfg.doorTry % 10]), kSetLockB);
        if (act && g_cfg.doorTry == 19) d.letIn = true, d.from = d.ratio, d.to = 0.9f, d.easeAt = now;
        logf("dev: door %llX at %.1f m: %s %d, state %08X then %08X, open %.2f", d.id, loosemath::dist(d.home, at), act ? "try" : "600 ms after", g_cfg.doorTry, before, guardedLock(d.id), d.ratio);
    }
    if (act) tried = g_cfg.doorTry, triedAt = now;
    if (look) triedAt = 0;
    for (auto& [p, d] : g_doors) {
        const float was = d.ratio;
        if (!guardedRatio(d.id, d.ratio)) { g_broken = true; break; }
        if (!std::isfinite(d.ratio)) { d.ratio = was; continue; }
        if (std::fabs(d.ratio - was) > 0.005f) d.movedAt = now;
        bool set = false;
        for (auto& t : g_theirs) {
            if (t.model != d.model || loosemath::dist(t.home, d.home) >= loosemath::kSameHomeM) continue;
            if (!t.fresh && t.on == p) continue;  // (else: our game made it anew)
            if (std::fabs(t.ratio) >= kStir) d.letIn = true;
            d.from = d.ratio;
            d.to = t.ratio;
            d.easeAt = now;
            d.settled = d.checked = false;
            if (g_said++ < 80) logf("doors: 0x%08X at %.1f %.1f: %.2f open in another game, here too (it was %.2f)", d.model, d.home.x, d.home.y, t.ratio, d.ratio);
            t.fresh = false;
            t.on = p;
            d.said = t.ratio;
            d.setAt = now;
            d.ours = false;
            set = true;
        }
        if (d.letIn && now - d.letAt >= 500) {  // the story's scripts may lock it again
            d.letAt = now;
            // A state some of the story's doors have pulls them shut again (25-12-2026: 14EED74B, from 0.92 open to 0 in 5 s).
            const int state = guardedLock(d.id);
            if (state && state != -1 && guardedSetLock(d.id, 0, kSetLockB) && g_said++ < 120)
                logf("doors: 0x%08X at %.1f %.1f: our story's own state %08X taken off, a friend opened it", d.model, d.home.x, d.home.y, state);
        }
        if (!set && !d.checked && !d.easeAt && now - d.setAt > kEaseMs + kReadMs) {
            d.checked = true;
            if (std::fabs(d.to) > 0.1f && std::fabs(d.ratio + d.to) < 0.5f * std::fabs(d.to)) {  // it went the other way
                d.turned = -d.turned;
                d.from = d.ratio;
                d.easeAt = now;
            }
        }
        if (g_broken || set || now - d.setAt < kSwingMs) continue;  // it is still swinging where we sent it
        if (!d.settled) d.said = d.ratio;  // what our game made of it is not news
        d.settled = true;
        if (!d.ours && (std::fabs(d.ratio - d.said) < kStir || loosemath::dist(d.home, at) > kTellM || looseobj::othersNearer(d.home, at))) continue;
        if (!d.ours && g_said++ < 80) logf("doors: 0x%08X at %.1f %.1f: moved here (%.2f), told", d.model, d.home.x, d.home.y, d.ratio);
        const bool rest = now - d.movedAt > kRestMs;
        if (rest || std::fabs(d.ratio - d.said) >= kStir) tell(d, rest);
        d.ours = !rest;
    }
    if (g_broken) logf("doors: off: a door call failed (guarded)");
}

}  // namespace doors
