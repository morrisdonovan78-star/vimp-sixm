// SIX M: loose objects knocked over (W6, X7): cones, bins, boxes, chairs. Every game has them at the same places, and
// each knocked over its own. Now the game of the player nearest to an object tells where it goes (KIND_OBJ_MOVED,
// loosemath.h, ten times a second and once more when it lies still), the server keeps where it lies for those who come
// later, and the others put theirs there. If that player's game says nothing (we shot it, theirs did not see it), the
// game that saw it move tells.
// Only objects that stood still at their place first, and hang on nothing. vimp.log: "loose:" lines.
#pragma once

namespace looseobj {

using loosemath::Moved;
using loosemath::Q;
using loosemath::V;

constexpr uint8_t OBJECTS_MOVED = 2;  // HELLO_OBJECTS flags, both ways: KIND_OBJ_MOVED is understood
constexpr float kNearM = 60.0f, kKnockedM = 0.12f, kKnockedRad = 0.2f, kStillM = 0.01f, kStillRad = 0.02f;
constexpr uint64_t kScanMs = 200, kTellMs = 100, kRestMs = 500, kGlideMs = 120, kStrangeMs = 1000, kSettleMs = 2500, kLostMs = 1500;
constexpr float kSettleM = 0.6f;  // one put down here may settle this far off without it being told back
constexpr size_t kMostMoving = 12;

struct Obj {  // one of our game's
    uint32_t model = 0;
    V home, last;
    Q lastRot;
    V place;  // where it should lie: home, or where somebody knocked it to
    Q placeRot;
    uint32_t scan = 0;      // the last scan that saw it
    int still = 0;           // scans it stood still at home (kStill: it is one to watch)
    uint64_t movedAt = 0, toldAt = 0, placedAt = 0, strangeAt = 0;
    bool ours = false, ignore = false, strange = false;  // strange: moved here, another player is nearer
    Entity ref;
    bool haveRef = false;
};
struct Theirs {  // what another game told
    Moved to;
    V from;
    Q fromRot;
    uint64_t at = 0, checkAt = 0;
    uintptr_t on = 0;  // ours that it was last put on
    bool done = false;
};
std::unordered_map<uintptr_t, Obj> g_objs;
std::vector<Theirs> g_theirs;
bool g_active = false, g_broken = false;
uint64_t g_scanAt = 0;
uint32_t g_scan = 0, g_said = 0, g_told = 0, g_put = 0;

bool isDoor(uint32_t model);         // doors.h
bool doorMoved(const Moved& m);

void reset() {
    g_objs.clear();
    g_theirs.clear();
    g_active = false;
}

// Where it is and how it is turned, from its own matrix (no reference needed). population's place of an entity is the
// middle of its box; before it: where it is within its part of the world (parts lie a multiple of 32 m apart), and
// before that where its three axes point (1.0.2.1). False: not such a thing.
bool poseOf(uintptr_t e, V& p, Q& q) {
    uintptr_t base = e;
    if (population::g_posPtr >= 0) {
        uint64_t b = 0;
        if (!readU64(e + population::g_posPtr, b) || !plausiblePtr(b)) return false;
        base = b;
    }
    base += population::g.posAt;
    float f[16 + 3];
    for (int k = 0; k < 19; ++k)
        if (!readF32(base - 0x40 + 4 * k, f[k])) return false;
    const float m[3][3] = {{f[0], f[1], f[2]}, {f[4], f[5], f[6]}, {f[8], f[9], f[10]}};
    float w[3];
    for (int k = 0; k < 3; ++k) {
        w[k] = f[12 + k] + std::round((f[16 + k] - f[12 + k]) / 32.0f) * 32.0f;
        if (!std::isfinite(w[k]) || std::fabs(w[k] - f[16 + k]) > 15.0f) return false;
    }
    p = {w[0], w[1], w[2]};
    return loosemath::fromRows(m, q);
}
bool guardedPut(Entity e, const V& p, const V& r) {
    __try {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, vec(p.x, p.y, p.z), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_ROTATION(e, vec(r.x, r.y, r.z), 2, TRUE);
        ENTITY::SET_ENTITY_VELOCITY(e, vec(0, 0, 0));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool refFor(uintptr_t p, Obj& o) {
    if (o.haveRef) return ENTITY::DOES_ENTITY_EXIST(o.ref) != 0;
    if (!newcars::refsFree(pending::kCopySpare, "a loose object") || !clearworld::refOf(p, o.ref)) return false;
    return o.haveRef = true;
}

void hello(const std::vector<uint8_t>& b) {
    g_active = !b.empty() && (b[0] & OBJECTS_MOVED);
    if (g_active) logf("loose: the server shares loose objects that are knocked about");
}
bool onBlob(const std::vector<uint8_t>& b, uint64_t now) {
    Moved m;
    if (!loosemath::read(b, m) || doorMoved(m)) return true;
    Theirs* t = nullptr;
    for (auto& e : g_theirs)
        if (e.to.model == m.model && loosemath::dist(e.to.home, m.home) < loosemath::kSameHomeM) t = &e;
    if (!t) {
        if (g_theirs.size() >= 2048) g_theirs.erase(g_theirs.begin());
        g_theirs.emplace_back();
        t = &g_theirs.back();
        t->from = m.pos;
        t->fromRot = m.rot;
        t->on = 0;
    } else {
        const float f = std::fmin(1.0f, (now - t->at) / static_cast<float>(kGlideMs));
        t->from = loosemath::mix(t->from, t->to.pos, f);
        t->fromRot = loosemath::mix(t->fromRot, t->to.rot, f);
    }
    t->to = m;
    t->at = now;
    t->done = false;
    return true;
}

// Is another player nearer to it than ours?
bool othersNearer(const V& p, const V& me) {
    const float mine = loosemath::dist(p, me);
    for (auto& [id, rm] : g_remotes) {
        if (rm.kind != ENTITY_PLAYER || !rm.spawned || !rm.ped.valid() || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) continue;
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        const float d = loosemath::dist(p, {c.x, c.y, c.z});
        if (d < mine - 0.01f || (std::fabs(d - mine) <= 0.01f && id < static_cast<uint16_t>(g_myId))) return true;
    }
    return false;
}

void tell(uintptr_t ptr, Obj& o, const V& p, const Q& q, uint8_t flags, uint64_t now) {
    Moved m;
    m.model = o.model;
    m.home = o.home;
    m.pos = p;
    m.rot = q;
    m.flags = flags;
    o.toldAt = now;
    ++g_told;
    sendBlob(loosemath::KIND_OBJ_MOVED, loosemath::write(m));
    // what was said of it before is over; how it lies is kept, for when our game makes it anew at its old place
    g_theirs.erase(std::remove_if(g_theirs.begin(), g_theirs.end(), [&](const Theirs& t) {
        return t.to.model == m.model && loosemath::dist(t.to.home, m.home) < loosemath::kSameHomeM;
    }), g_theirs.end());
    if (!(flags & loosemath::REST)) return;
    Theirs t;
    t.to = m;
    t.from = p;
    t.fromRot = m.rot;
    t.at = now;
    t.on = ptr;
    t.done = true;
    t.checkAt = now + 3000;
    if (g_theirs.size() < 2048) g_theirs.push_back(t);
    o.place = p;
    o.placeRot = m.rot;
}

void step(Ped me, uint64_t now) {
    if (!g_active || g_broken || g_myId < 0 || population::g.posAt < 0) return;
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const V at{c.x, c.y, c.z};
    if (now - g_scanAt >= kScanMs) {
        g_scanAt = now;
        ++g_scan;
        for (uintptr_t p : poolEntries(4, 8192)) {
            V v;
            Q q;
            if (!population::entityPos(p, v.x, v.y, v.z) || loosemath::dist(v, at) > kNearM || !poseOf(p, v, q)) continue;
            auto it = g_objs.find(p);
            if (it != g_objs.end() && it->second.scan + 1 != g_scan) {  // it was away: another object may be there now
                g_objs.erase(it);
                it = g_objs.end();
            }
            if (it == g_objs.end()) {
                const uint32_t model = objsync::modelAt(p);
                if (!model || isDoor(model)) continue;
                Obj o;
                o.model = model;
                o.home = o.last = v;
                o.lastRot = q;
                o.scan = g_scan;
                for (auto& t : g_theirs)  // we were away and it still lies where it was knocked to
                    if (t.done && t.to.model == model && loosemath::dist(t.to.pos, v) < 0.3f) {
                        o.home = t.to.home;
                        o.place = v;
                        o.placeRot = q;
                        o.still = 5;
                        t.on = p;
                        break;
                    }
                g_objs.emplace(p, o);
                continue;
            }
            Obj& o = it->second;
            o.scan = g_scan;
            const bool stirs = loosemath::dist(v, o.last) > kStillM || loosemath::angle(q, o.lastRot) > kStillRad;
            o.lastRot = q;
            if (o.still < 5) {  // not known to stand here yet
                if (stirs) o.still = 0, o.home = v;
                else ++o.still;
                o.last = o.place = v;
                o.placeRot = q;
                continue;
            }
            if (isDoor(o.model)) {
                o.ignore = true;
                continue;
            }
            if (stirs) o.movedAt = now;
            o.last = v;
        }
        for (auto it = g_objs.begin(); it != g_objs.end();) it = it->second.scan == g_scan ? std::next(it) : g_objs.erase(it);
    }
    // Theirs: put ours there.
    for (auto& t : g_theirs) {
        if (t.done && now < t.checkAt) continue;
        if (loosemath::dist(t.to.pos, at) > kNearM && loosemath::dist(t.to.home, at) > kNearM) continue;
        uintptr_t p = 0;
        for (auto& [q, o] : g_objs)
            if (o.model == t.to.model && loosemath::dist(o.home, t.to.home) < loosemath::kSameHomeM) p = q;
        if (!p) continue;
        Obj& o = g_objs[p];
        if (o.ours && now - o.toldAt < 1000) continue;
        const float f = std::fmin(1.0f, (now - t.at) / static_cast<float>(kGlideMs));
        if (t.done) {
            t.checkAt = now + 1000;
            if (t.on == p) continue;  // (else: our game made it anew, at its old place)
        }
        if (!refFor(p, o)) continue;
        if (t.on != p) {
            if (g_said++ < 60)
                logf("loose: 0x%08X of %.1f %.1f %.1f: moved in another game, now %.1f %.1f %.1f: here too", o.model, o.home.x, o.home.y,
                     o.home.z, t.to.pos.x, t.to.pos.y, t.to.pos.z);
            t.on = p;
            if (!t.done && loosemath::dist(o.last, t.to.pos) < 6.0f) {
                t.from = o.last;
                t.fromRot = o.lastRot;
            }
        }
        const V pos = loosemath::mix(t.from, t.to.pos, f);
        if (!guardedPut(o.ref, pos, loosemath::toEuler(loosemath::mix(t.fromRot, t.to.rot, f)))) g_broken = true;
        ++g_put;
        o.last = pos;
        o.lastRot = loosemath::mix(t.fromRot, t.to.rot, f);
        o.movedAt = 0;
        o.placedAt = now;
        o.ours = o.strange = false;
        if (f >= 1.0f && ((t.to.flags & loosemath::REST) || now - t.at > kLostMs)) {  // (lost: its player is gone)
            t.done = true;
            t.checkAt = now + 1000;
            o.place = t.to.pos;
            o.placeRot = t.to.rot;
        }
    }
    // Ours: tell of what moves.
    size_t moving = 0;
    for (auto& [p, o] : g_objs) {
        if (!o.movedAt || o.ignore) continue;
        V v;
        Q q;
        if (!poseOf(p, v, q)) continue;
        if (!o.ours) {
            if (now - o.placedAt < kSettleMs && loosemath::dist(v, o.place) < kSettleM) {
                o.place = v;
                o.placeRot = q;
                continue;
            }
            if (loosemath::dist(v, o.place) < kKnockedM && loosemath::angle(q, o.placeRot) < kKnockedRad) continue;
            if (!refFor(p, o)) continue;
            if (ENTITY::IS_ENTITY_ATTACHED(o.ref)) {
                o.ignore = true;
                continue;
            }
            if (othersNearer(v, at)) {
                if (!o.strange) o.strange = true, o.strangeAt = now;
                if (now - o.strangeAt < kStrangeMs) continue;
            }
            o.strange = false;
            o.ours = true;
            if (g_said++ < 60) logf("loose: 0x%08X of %.2f %.2f %.2f: knocked over here, told", o.model, o.home.x, o.home.y, o.home.z);
        }
        if (now - o.movedAt > kRestMs) {
            tell(p, o, v, q, loosemath::REST, now);
            o.ours = false;
            o.movedAt = 0;
            continue;
        }
        if (++moving > kMostMoving || now - o.toldAt < kTellMs) continue;
        tell(p, o, v, q, 0, now);
    }
    if (g_broken) logf("loose: off: a call failed (guarded)");
}

}  // namespace looseobj
