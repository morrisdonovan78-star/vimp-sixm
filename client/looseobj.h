// SIX M: loose objects knocked over (W6, X7): cones, bins, boxes, chairs. Every game has them at the same places, and
// each knocked over its own. Now the game of the player nearest to an object tells where it goes (KIND_OBJ_MOVED,
// loosemath.h, ten times a second and once more when it lies still), the server keeps where it lies for those who come
// later, and the others put theirs there. If that player's game says nothing (we shot it, theirs did not see it), the
// game that saw it move tells.
// Pool balls are a game two people play: whoever hits first tells of the whole table until it lies still, however near the
// other stands (loosemath::stirred), and a fresh rack stays a fresh rack.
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
constexpr uint64_t kBallTellMs = 66;     // pool balls: 16 of them, 15 times a second
constexpr float kTableM = 4.0f, kAtTableM = 40.0f, kSawM = 25.0f;

struct Obj {  // one of our game's
    uint32_t model = 0;
    V home, last;
    Q lastRot;
    V place;  // where it should lie: home, or where somebody knocked it to
    Q placeRot;
    uint32_t scan = 0;      // the last scan that saw it
    int still = 0;           // scans it stood still at home (kStill: it is one to watch)
    uint64_t madeAt = 0;    // when we first saw it
    uint64_t movedAt = 0, toldAt = 0, placedAt = 0, strangeAt = 0;
    bool ours = false, ignore = false, strange = false;  // strange: moved here, another player is nearer
    Entity ref;
    bool haveRef = false;
    float jumpM = 0;  // how far off it was when it first stirred, until that is looked at (loosemath::lyingThere)
    bool swapped = false;  // another object by now: made anew at the next scan
    bool racked = false;  // a ball our game made anew at its place while we stood by: a new game
};
struct Theirs {  // what another game told
    Moved to;
    V from;
    Q fromRot;
    uint64_t at = 0, checkAt = 0;
    uintptr_t on = 0;  // ours that it was last put on
    bool done = false;
    bool over = false;  // no longer so: forget it
    uint32_t missed = 0;  // the scan that did not have it: not looked for again before the next one
};
std::unordered_map<uintptr_t, Obj> g_objs;
std::vector<Theirs> g_theirs;
loosemath::Index g_index;  // g_objs by model and home, made anew at each scan (nothing else adds, removes or re-homes one)
bool g_active = false, g_broken = false;
uint64_t g_scanAt = 0;
uintptr_t g_cue = 0;  // the cue the pool script slides over the table, and when it was last here (cuesync.h)
uint64_t g_cueAt = 0;
float g_cueM = 0;  // from us: a second one lies by the table, ours is the nearer
uint32_t g_scan = 0, g_said = 0, g_told = 0, g_put = 0, g_swapped = 0, g_lying = 0;
std::vector<loosemath::Table> g_tables;
struct Seen {
    uint32_t model;
    V home;
    uint64_t at;
};
std::vector<Seen> g_ballSeen;  // balls we stood by, and when last

loosemath::Table& tableAt(const V& home) {
    for (auto& t : g_tables)
        if (loosemath::dist(t.at, home) < kTableM) return t;
    if (g_tables.size() >= 32) g_tables.erase(g_tables.begin());
    g_tables.push_back({home});
    return g_tables.back();
}
Seen* ballSeen(uint32_t model, const V& home) {
    for (auto& s : g_ballSeen)
        if (s.model == model && loosemath::dist(s.home, home) < loosemath::kSameHomeM) return &s;
    return nullptr;
}
// A table has each ball once: the one another game told of is ours of that number, wherever it was pushed since ours was made.
void ballHome(Obj& o) {
    if (!loosemath::isBall(o.model)) return;
    for (auto& t : g_theirs)
        if (t.to.model == o.model && loosemath::dist(t.to.home, o.home) < kTableM) o.home = t.to.home;
}
// Is another player at this table? By what their game tells, not by their copy here (it may not be made yet).
bool othersAt(const V& p) {
    for (auto& [id, rm] : g_remotes) {
        if (rm.kind != ENTITY_PLAYER || rm.samples.empty()) continue;
        const auto& c = rm.samples.back().second.pos;
        if (loosemath::dist(p, {c[0], c[1], c[2]}) < kAtTableM) return true;
    }
    return false;
}

bool isDoor(uint32_t model);         // doors.h
bool doorMoved(const Moved& m);

void reset() {
    g_objs.clear();
    g_index.clear();
    g_theirs.clear();
    g_tables.clear();
    g_ballSeen.clear();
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
    if (!readBytes(base - 0x40, f, sizeof f)) return false;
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
    if (loosemath::isBall(m.model)) tableAt(m.home).theirs = now;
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
    t->missed = 0;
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
    if (loosemath::isBall(m.model)) tableAt(m.home).ours = now;
    sendBlob(loosemath::KIND_OBJ_MOVED, loosemath::write(m));
    // what was said of it before is over; how it lies is kept, for when our game makes it anew at its old place
    g_theirs.erase(std::remove_if(g_theirs.begin(), g_theirs.end(), [&](const Theirs& t) {
        return t.to.model == m.model && loosemath::dist(t.to.home, m.home) < loosemath::kSameHomeM;
    }), g_theirs.end());
    Theirs t;
    t.to = m;
    t.from = p;
    t.fromRot = m.rot;
    t.at = now;
    t.on = ptr;
    t.done = true;
    t.checkAt = now + 3000;
    if (g_theirs.size() < 2048) g_theirs.push_back(t);
    if (!(flags & loosemath::REST)) return;  // (we may leave before it lies still: where it was last is kept above)
    o.place = p;
    o.placeRot = m.rot;
}

void step(Ped me, uint64_t now) {
    if (!g_active || g_broken || g_myId < 0 || population::g.posAt < 0) return;
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const V at{c.x, c.y, c.z};
    if (now - g_scanAt >= kScanMs) {
        const uint64_t since = now - g_scanAt;
        g_scanAt = now;
        ++g_scan;
        for (uintptr_t p : poolEntries(4)) {
            V v;
            Q q;
            if (!population::entityPos(p, v.x, v.y, v.z) || loosemath::dist(v, at) > kNearM || !poseOf(p, v, q)) continue;
            auto it = g_objs.find(p);
            if (it != g_objs.end() && it->second.scan + 1 != g_scan) {  // it was away: another object may be there now
                g_objs.erase(it);
                it = g_objs.end();
            }
            // Another object in the memory of one that is gone since the last scan: not that one, moved.
            if (it != g_objs.end() && (it->second.swapped || loosemath::dist(v, it->second.last) > 0.5f) &&
                (it->second.swapped || loosemath::anotherOne(it->second.last, v, since) || objsync::modelAt(p) != it->second.model)) {
                if (g_swapped++ < 40) logf("loose: 0x%08X of %.1f %.1f %.1f is gone, another one is there now", it->second.model, it->second.home.x, it->second.home.y, it->second.home.z);
                g_objs.erase(it);
                it = g_objs.end();
            }
            if (it == g_objs.end()) {
                const uint32_t model = objsync::modelAt(p);
                if (!model || isDoor(model)) continue;
                Obj o;
                o.model = model;
                o.ignore = model == cuemath::kCueObject || model == cuemath::kCueInHand || model == workoutmath::kBar || model == workoutmath::kBarSeen;
                o.home = o.last = v;
                o.madeAt = now;
                for (auto& t : g_theirs)  // the game makes a new object where an old one was in its memory: it is not put yet
                    if (t.on == p) t.on = 0;
                o.lastRot = q;
                o.scan = g_scan;
                if (loosemath::isBall(model)) {
                    const Seen* s = ballSeen(model, v);
                    o.racked = s && now - s->at < 2500;
                    ballHome(o);
                }
                for (auto& t : g_theirs)  // we were away and it still lies where it was knocked to
                    if (t.done && t.to.model == model && loosemath::liesThere(t.to, v)) {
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
            if (const float m = loosemath::dist(v, at); o.model == cuemath::kCueObject && (now != g_cueAt || m < g_cueM)) g_cue = p, g_cueAt = now, g_cueM = m;
            if (o.still >= 5 && loosemath::isBall(o.model) && loosemath::dist(v, at) < kSawM) {
                if (Seen* s = ballSeen(o.model, o.home)) s->at = now;
                else if (g_ballSeen.size() < 512) g_ballSeen.push_back({o.model, o.home, now});
            }
            const bool stirs = loosemath::dist(v, o.last) > kStillM || loosemath::angle(q, o.lastRot) > kStillRad;
            o.lastRot = q;
            if (o.still < 5) {  // not known to stand here yet
                if (stirs) o.still = 0, o.home = v, ballHome(o);
                else ++o.still;
                o.last = o.place = v;
                o.placeRot = q;
                continue;
            }
            if (isDoor(o.model)) {
                o.ignore = true;
                continue;
            }
            if (stirs && !o.movedAt && !o.ours) o.jumpM = loosemath::dist(v, o.last);
            if (stirs) o.movedAt = now;
            o.last = v;
        }
        for (auto it = g_objs.begin(); it != g_objs.end();) it = it->second.scan == g_scan ? std::next(it) : g_objs.erase(it);
        g_index.clear();
        for (auto& [p, o] : g_objs) g_index.add(o.model, o.home, p);
    }
    // Theirs: put ours there.
    std::vector<uintptr_t> anew;  // balls back in the rack: the others are to put theirs there too
    for (auto& t : g_theirs) {
        if ((t.done && now < t.checkAt) || t.missed == g_scan) continue;
        if (loosemath::dist(t.to.pos, at) > kNearM && loosemath::dist(t.to.home, at) > kNearM) continue;
        const uintptr_t p = g_index.find(t.to.model, t.to.home);
        if (!p) {
            t.missed = g_scan;
            continue;
        }
        Obj& o = g_objs[p];
        if (o.swapped) {
            t.missed = g_scan;
            continue;
        }
        if (o.ours && now - o.toldAt < 1000) continue;
        // A rack our game set up anew: nobody else is at the table, or it did so with us standing there.
        if (t.on != p && loosemath::isBall(o.model) && (t.done || (t.to.flags & loosemath::REST)) &&
            loosemath::dist(o.last, o.home) < 0.02f && (o.racked || !othersAt(o.home))) {
            if (!o.racked && now - o.madeAt < 4000) continue;  // just come: who is here is not told yet
            if (g_said++ < 400) logf("loose: ball 0x%08X of %.1f %.1f %.1f: a new rack, stays", o.model, o.home.x, o.home.y, o.home.z);
            t.over = true;
            if (o.racked && othersAt(o.home)) anew.push_back(p);
            o.racked = false;
            continue;
        }
        const float f = std::fmin(1.0f, (now - t.at) / static_cast<float>(kGlideMs));
        if (t.done) {
            t.checkAt = now + 1000;
            if (t.on == p) continue;  // (else: our game made it anew, at its old place)
        }
        if (!refFor(p, o)) continue;
        if (t.on != p) {
            if (g_said++ < 400)
                logf("loose: 0x%08X of %.1f %.1f %.1f: moved in another game, now %.1f %.1f %.1f: here too", o.model, o.home.x, o.home.y,
                     o.home.z, t.to.pos.x, t.to.pos.y, t.to.pos.z);
            t.on = p;
            if (!t.done && loosemath::dist(o.last, t.to.pos) < 6.0f) {
                t.from = o.last;
                t.fromRot = o.lastRot;
            }
        }
        // As long as balls are being put down they push others by the way: those are to go back, not to be told.
        if (loosemath::isBall(o.model)) tableAt(o.home).theirs = now;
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
    g_theirs.erase(std::remove_if(g_theirs.begin(), g_theirs.end(), [](const Theirs& t) { return t.over; }), g_theirs.end());
    for (uintptr_t p : anew) {
        Obj& o = g_objs[p];
        tell(p, o, o.last, o.lastRot, loosemath::REST, now);
    }
    // Ours: tell of what moves.
    size_t moving = 0;
    for (auto& [p, o] : g_objs) {
        if (!o.movedAt || o.ignore || o.swapped) continue;
        V v;
        Q q;
        if (!poseOf(p, v, q)) continue;
        if (loosemath::dist(v, at) > kNearM) continue;  // we left: the ground under it is gone here, and it falls
        const bool ball = loosemath::isBall(o.model);
        if (!o.ours && ball) {
            const auto what = loosemath::stirred(tableAt(o.home), now);
            if (what == loosemath::Ball::Wait) continue;
            if (what == loosemath::Ball::Back) {
                if (loosemath::dist(v, o.place) > 0.004f && refFor(p, o) && !guardedPut(o.ref, o.place, loosemath::toEuler(o.placeRot))) g_broken = true;
                o.last = o.place;
                o.lastRot = o.placeRot;
                o.movedAt = 0;
                continue;
            }
        }
        if (!o.ours) {
            if (!ball && now - o.placedAt < kSettleMs && loosemath::dist(v, o.place) < kSettleM) {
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
            if (const float jump = o.jumpM; jump > 0) {
                o.jumpM = 0;
                const Vector3 s = vh::invoke<Vector3>(0x27306B56B7FA2D4E, o.ref, 0);
                const float speed = loosemath::dist({s.x, s.y, s.z}, {});
                if (!ball && loosemath::lyingThere(jump, speed)) {
                    o.swapped = true;
                    if (g_lying++ < 80) logf("loose: 0x%08X of %.1f %.1f %.1f: %.1f m off and lying still at once: another one", o.model, o.home.x, o.home.y, o.home.z, jump);
                    continue;
                }
            }
            if (!ball && othersNearer(v, at)) {
                if (!o.strange) o.strange = true, o.strangeAt = now;
                if (now - o.strangeAt < kStrangeMs) continue;
            }
            o.strange = false;
            o.ours = true;
            if (g_said++ < 400) logf("loose: 0x%08X of %.2f %.2f %.2f: knocked over here, told", o.model, o.home.x, o.home.y, o.home.z);
        }
        if (now - o.movedAt > kRestMs) {
            tell(p, o, v, q, loosemath::REST, now);
            o.ours = false;
            o.movedAt = 0;
            continue;
        }
        if (ball ? now - o.toldAt < kBallTellMs : ++moving > kMostMoving || now - o.toldAt < kTellMs) continue;
        tell(p, o, v, q, 0, now);
    }
    if (g_broken) logf("loose: off: a call failed (guarded)");
}

// Dev (vimp-dev.txt: fling <m/s>): throws up to six things that stand within 12 m, to see that each is told.
void fling(const V& at, float speed) {
    int n = 0;
    for (auto& [p, o] : g_objs) {
        constexpr uint32_t k[] = {0xF98C23B0, 0x8F98CDCB, 0xB63DACB8, 0x6A7AC865, 0xA23F7FB0, 0x2DB94A48, 0xF0F85A9E, 0x2CCDA88C, 0x33BCC519};
        if (std::find(std::begin(k), std::end(k), o.model) == std::end(k)) continue;
        if (n >= 6 || o.still < 5 || o.ignore || o.movedAt || loosemath::dist(o.last, at) > 12.0f || !refFor(p, o) || ENTITY::IS_ENTITY_ATTACHED(o.ref)) continue;
        ENTITY::SET_ENTITY_VELOCITY(o.ref, vec(-speed, speed * 0.6f, speed * 0.6f));
        logf("loose: thrown for a test: 0x%08X of %.2f %.2f %.2f", o.model, o.home.x, o.home.y, o.home.z);
        ++n;
    }
}

}  // namespace looseobj
