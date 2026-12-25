// SIX M: a friend at the gym does on your screen what he does on his: he lies down on the bench, hangs on the pull-up
// bar, or props himself on the dip bars, and every lift goes up and down as far and as fast as his (workoutmath.h).
// The bar of the bench goes where his hands are, here, so the two never come apart. Included by vimp.cpp after cuesync.h.
#pragma once
#include "workoutmath.h"

namespace workout {

using workoutmath::Shown;
struct Aside {  // somebody of our game's own who was at the machine a friend uses
    uintptr_t ptr;
    Entity ref;
    uint64_t since, toldAt;
};
struct Theirs {
    Shown want;
    bool on = false;             // its copy is held at the machine
    uint32_t ped = 0;
    uint8_t kind = 0, clip = 0;  // what its copy plays
    float rate = 0, lift = 0, at = 0;  // at: the point of its clip it is at
    uint64_t steerAt = 0, stepAt = 0, saidAt = 0;
    uint32_t placed = 0, lost = 0, steered = 0;
    std::vector<Entity> bars;    // the bench's bar here, and how it lies on its rack
    looseobj::V rack, barAt, mid;  // mid: from the point that is moved to the middle of the bar that is seen
    looseobj::Q rackRot;
    bool barOut = false;
    uint64_t lookAt = 0, roomAt = 0;
    std::vector<Aside> aside;
};
std::unordered_map<uint16_t, Theirs> g_theirs;
workoutmath::Own g_own;
workoutmath::Sent g_sent;
uint32_t g_sets = 0, g_seen = 0, g_off = 0;

const int kHand = static_cast<int>(gear::joaat("SKEL_R_Hand")), kShoulder = static_cast<int>(gear::joaat("SKEL_R_UpperArm")),
          kHips = static_cast<int>(gear::joaat("SKEL_Pelvis")), kLeftHand = static_cast<int>(gear::joaat("SKEL_L_Hand")), kFoot = static_cast<int>(gear::joaat("SKEL_R_Foot"));

bool bone(Ped p, int name, Vector3& out) {
    __try {
        const int i = vh::invoke<int>(0x3893EDB145357016ull, p, name);
        if (i < 0) return false;
        out = vh::invoke<Vector3>(0xCB97E35A7D305AF1ull, p, i);
        return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
float phaseNow(Ped p, uint32_t dict, uint32_t clip) {
    __try { return vh::invoke<float>(0x61D7758C9D8ADFC7ull, p, static_cast<Hash>(dict), static_cast<Hash>(clip)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool bodyOf(Ped p, workoutmath::Body& b) {
    Vector3 h, s, q, f;
    if (!bone(p, kHand, h) || !bone(p, kShoulder, s) || !bone(p, kHips, q) || !bone(p, kFoot, f)) return false;
    const auto dist = [](const Vector3& a, const Vector3& c) { return std::sqrt((a.x - c.x) * (a.x - c.x) + (a.y - c.y) * (a.y - c.y) + (a.z - c.z) * (a.z - c.z)); };
    b = {dist(h, s), dist(q, f), h.z - q.z, q.z - ENTITY::GET_ENTITY_COORDS(p, FALSE).z};
    return true;
}

// Which of the clips our player plays: while he trains those of his machine, else only the ones a set begins with.
int clipOf(Ped me, int kind, bool starts) {
    const workoutmath::Kind& k = *workoutmath::kind(kind);
    for (int i = 0; i < k.count; ++i)
        if ((!starts || k.clips[i].part == workoutmath::START || k.clips[i].part == workoutmath::MID) && gearsync::playingAnim(me, k.dict, k.clips[i].name) == 1) return i;
    return -1;
}

void ours(Ped me, uint64_t now) {
    static uint64_t next = 0;
    if (!g_cfg.gymSync || now < next || g_myId < 0) return;
    next = now + (g_own.at.kind ? 45 : 150);
    const bool was = g_own.at.kind != 0;
    workoutmath::Body b;
    if (!me.valid() || ENTITY::IS_ENTITY_DEAD(me) || PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) g_own = {};
    else {
        int kind = g_own.at.kind, clip = -1;
        if (kind) clip = clipOf(me, kind, false);
        else for (int k = 1; k <= workoutmath::kKindCount && clip < 0; ++k)
            if ((clip = clipOf(me, k, true)) >= 0) kind = k;
        if ((kind || was) && bodyOf(me, b))
            g_own.step(kind, clip, clip > 0 ? phaseNow(me, workoutmath::kind(kind)->dict, workoutmath::kind(kind)->clips[clip].name) : 0, b, now);
    }
    if (was != (g_own.at.kind != 0) && ++g_sets <= 40) logf("workout: we %s (%d)", was ? "are done" : "begin", was ? g_sent.last.kind : g_own.at.kind);
    if (!g_sent.due(g_own.at, now)) return;
    pushNode(static_cast<uint16_t>(g_myId), workoutmath::NODE_WORKOUT, workoutmath::write(g_own.at));
    g_sent = {g_own.at, now};
}

void onNode(uint16_t from, const std::vector<uint8_t>& d) {
    Shown s;
    if (!g_cfg.gymSync || !workoutmath::read(d, s)) return;
    Theirs& t = g_theirs[from];
    if (s.kind && !t.want.kind && ++g_seen <= 10) logf("workout: player %u begins (%d)", from, s.kind);
    t.want = s;
}

void play(Ped p, uint32_t dict, uint32_t clip, float phase, float rate, float blend) {
    alignas(16) static uint8_t b[gear::kPointBlock];
    gear::pointParams(b, dict, clip);
    const uint32_t whole = 0;
    const uint64_t flags = 2, none = 0;  // it stays at its end
    std::memcpy(b + 0x10, &phase, 4), std::memcpy(b + 0x14, &rate, 4), std::memcpy(b + 0x1C, &whole, 4);
    std::memcpy(b + 0x20, &blend, 4), std::memcpy(b + 0x24, &blend, 4);
    std::memcpy(b + 0x38, &flags, 8), std::memcpy(b + 0x40, &none, 8), std::memcpy(b + 0x48, &none, 8);
    gearsync::playScripted(p, b);
}
void hold(Ped p, bool yes) {
    __try {
        ENTITY::SET_ENTITY_COLLISION(p, yes ? FALSE : TRUE, yes ? FALSE : TRUE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(p, yes ? TRUE : FALSE);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// To our game the machine is free, and it sends passers-by to it: they lay in the friend. They get up and go, and are not
// seen until they are clear of it. (People of another player's game: that game does the same.)
constexpr float kRoomM = 0.95f, kClearM = 1.25f;
void seen(Entity e, bool yes) {
    __try {
        ENTITY::SET_ENTITY_VISIBLE(e, yes ? TRUE : FALSE);
        ENTITY::SET_ENTITY_COLLISION(e, yes ? TRUE : FALSE, yes ? TRUE : FALSE, FALSE);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void sendOff(Entity e, bool atOnce) {
    __try {
        if (atOnce) TASK::CLEAR_PED_TASKS_IMMEDIATELY(e, FALSE, FALSE);
        else TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);
        vh::invoke<void>(0xD8B095E444631F88ull, e, 10.0f, 10);  // TASK_WANDER_STANDARD
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void roomEnds(Theirs& t) {
    for (auto& a : t.aside)
        if (ENTITY::DOES_ENTITY_EXIST(a.ref)) seen(a.ref, true);
    t.aside.clear();
}
void makeRoom(Theirs& t, const float at[3], uint64_t now) {
    if (now < t.roomAt) return;
    t.roomAt = now + 200;
    for (auto it = t.aside.begin(); it != t.aside.end();) {
        if (!ENTITY::DOES_ENTITY_EXIST(it->ref)) {
            it = t.aside.erase(it);
            continue;
        }
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(it->ref, FALSE);
        if (std::hypot(c.x - at[0], c.y - at[1]) > kClearM) {
            seen(it->ref, true);
            it = t.aside.erase(it);
            continue;
        }
        if (now - it->toldAt > 3000) it->toldAt = now, sendOff(it->ref, true);
        ++it;
    }
    std::unordered_set<uintptr_t> players;
    for (auto& [id, rm] : g_remotes)
        if (rm.spawned && rm.ped.valid()) players.insert(resolveEntity(&rm.ped));
    Ped me = PLAYER::PLAYER_PED_ID();
    players.insert(resolveEntity(&me));
    for (uintptr_t p : poolEntries(3)) {
        float x, y, z;
        if (players.count(p) || !population::entityPos(p, x, y, z) || std::hypot(x - at[0], y - at[1]) > kRoomM || std::fabs(z - at[2]) > 1.3f) continue;
        if (std::any_of(t.aside.begin(), t.aside.end(), [&](const Aside& a) { return a.ptr == p; })) continue;
        Entity ref;
        bool mission = false, player = false;
        if (!newcars::refsFree(pending::kCopySpare, "somebody at a machine") || !clearworld::refOf(p, ref)) continue;
        if (!npcsync::guardedMission(ref, mission, player) || mission || player || ENTITY::IS_ENTITY_DEAD(ref)) continue;
        seen(ref, false);
        sendOff(ref, false);
        t.aside.push_back({p, ref, now, now});
        if (++g_off <= 20) logf("workout: a passer-by was where a friend trains: sent off");
    }
}
// A bench has two objects where its bar lies: kBar, which is not drawn, and kBarSeen, which is. The game moves both.
void barEnds(Theirs& t) {
    for (auto& b : t.bars)
        if (t.barOut && ENTITY::DOES_ENTITY_EXIST(b)) looseobj::guardedPut(b, {t.rack.x - t.mid.x, t.rack.y - t.mid.y, t.rack.z - t.mid.z}, loosemath::toEuler(t.rackRot));
    t.bars.clear();
    t.barOut = false;
}
// `dt` seconds passed; `in`: it is in his hands. Out of them it goes back on its rack.
void bar(Ped p, Theirs& t, bool in, float dt, uint64_t now) {
    Vector3 r, l, q;
    if (t.bars.empty()) {
        if (now < t.lookAt || !bone(p, kHand, r)) return;
        t.lookAt = now + 500;
        const looseobj::Obj* seen = nullptr;
        uintptr_t at = 0;
        float best = 1.3f;
        for (auto& [ptr, o] : looseobj::g_objs)
            if (const float d = loosemath::dist(o.last, {r.x, r.y, r.z}); o.model == workoutmath::kBarSeen && d < best && looseobj::refFor(ptr, o)) best = d, seen = &o, at = ptr;
        looseobj::V low;
        if (!seen || !population::entityPos(at, t.rack.x, t.rack.y, t.rack.z) || !looseobj::poseOf(at, low, t.rackRot)) return;
        t.barAt = t.rack, t.mid = {t.rack.x - low.x, t.rack.y - low.y, t.rack.z - low.z};
        if (loosemath::dist(t.mid, {}) > 0.6f) t.mid = {};
        t.bars.push_back(seen->ref);
        if (g_seen <= 10) logf("workout: its bar: %.2f %.2f %.2f, %.2f m from his hand, seen %.2f m above its place", t.rack.x, t.rack.y, t.rack.z, best, t.mid.z);
    }
    if (!in && !t.barOut) return;
    looseobj::V to = t.rack;
    if (in) {
        if (!bone(p, kHand, r) || !bone(p, kLeftHand, l) || !bone(p, kHips, q)) return;
        to = {(r.x + l.x) / 2, (r.y + l.y) / 2, (r.z + l.z) / 2 + workoutmath::kOverWrist};
        const float dx = t.rack.x - q.x, dy = t.rack.y - q.y, n = std::hypot(dx, dy);
        if (n > 0.1f) to.x += dx / n * workoutmath::kPastWrist, to.y += dy / n * workoutmath::kPastWrist;
        if (loosemath::dist(to, t.rack) > 1.2f) return;
    }
    const bool taken = in && t.barOut && loosemath::dist(t.barAt, to) < 0.15f;
    t.barAt = taken ? to : loosemath::mix(t.barAt, to, std::fmin(1.0f, dt * 12.0f));
    t.barOut = in || loosemath::dist(t.barAt, t.rack) > 0.004f;
    if (!t.barOut) t.barAt = t.rack;
    if (static uint64_t said = 0; g_cfg.carProbe && now - said >= 1000) {
        said = now;
        const uintptr_t e = resolveEntity(&t.bars[0]);
        looseobj::V low{}, mid{};
        looseobj::Q z;
        if (e) looseobj::poseOf(e, low, z), population::entityPos(e, mid.x, mid.y, mid.z);
        logf("workout: bar %p exists %d, put at %.2f, its place %.2f, its middle %.2f, seen %d", (void*)e, ENTITY::DOES_ENTITY_EXIST(t.bars[0]), t.barAt.z, low.z, mid.z, ENTITY::IS_ENTITY_VISIBLE(t.bars[0]));
    }
    for (auto& b : t.bars)
        if (!ENTITY::DOES_ENTITY_EXIST(b)) return logf("workout: its bar is gone, looked for again"), barEnds(t);
        else looseobj::guardedPut(b, {t.barAt.x - t.mid.x, t.barAt.y - t.mid.y, t.barAt.z - t.mid.z}, loosemath::toEuler(t.rackRot));
}
void letGo(Remote& rm, Theirs& t) {
    if (!t.on) return;
    t.on = false;
    barEnds(t);
    roomEnds(t);
    if (pedId(rm.ped) == t.ped) {
        if (const workoutmath::Kind* k = workoutmath::kind(t.kind); k && t.clip < k->count) gearsync::stopAnim(rm.ped, k->dict, k->clips[t.clip].name);
        hold(rm.ped, false);
    }
    t.kind = 0;
    rm.follow.lastIssued = 0, rm.follow.lastTask = 0, rm.follow.standing = false, rm.psAt = 0;  // walking orders anew
}

// true: its copy is at a machine, nothing else moves it.
bool drives(uint16_t id, Remote& rm, const Pose& p, uint64_t now) {
    const auto it = g_theirs.find(id);
    if (it == g_theirs.end()) return false;
    Theirs& t = it->second;
    const workoutmath::Kind* k = workoutmath::kind(t.want.kind);
    if (!k || rm.kind != ENTITY_PLAYER || rm.dead || rm.vehNet) return letGo(rm, t), false;
    if (!gearsync::dictLoaded(k->dict)) return gearsync::requestDict(k->dict), t.on;
    const uint32_t ped = pedId(rm.ped), clip = k->clips[t.want.clip].name;
    if (!t.on || t.ped != ped) t.on = true, t.ped = ped, t.kind = 0, t.lift = t.want.lift, t.stepAt = now, hold(rm.ped, true);
    const float dt = std::fmin(0.2f, (now - t.stepAt) / 1000.0f), len = t.clip == workoutmath::kWork ? 0.83f : 1.5f;
    t.stepAt = now;
    t.at = std::fmin(1.0f, std::fmax(0.0f, t.at + t.rate / len * dt));
    makeRoom(t, p.pos, now);
    if (t.want.kind == 1) bar(rm.ped, t, workoutmath::barInHands(t.kind, t.clip), dt, now);
    if (std::fabs(t.want.lift - t.lift) > 0.07f) t.lift = t.want.lift;  // the bars differ in height; a few cm do not matter
    // Only when it is off its place: being placed ends its clip (every frame: 7 of 10 looks found it standing).
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
    const float turn = std::remainder(ENTITY::GET_ENTITY_HEADING(rm.ped) - p.heading, 6.2831853f);
    const bool placed = std::hypot(p.pos[0] - c.x, p.pos[1] - c.y) > 0.05f || std::fabs(p.pos[2] + t.lift - c.z) > 0.05f || std::fabs(turn) > 0.06f;
    if (placed) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2] + t.lift), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        ++t.placed;
        if (t.kind == t.want.kind && t.clip == t.want.clip) play(rm.ped, k->dict, clip, t.at, t.rate, 0.0f);  // being placed ends it
    }
    if (t.kind != t.want.kind || t.clip != t.want.clip) {
        t.kind = t.want.kind, t.clip = t.want.clip, t.rate = 0, t.at = t.want.phase, t.steerAt = now + (t.clip == workoutmath::kWork ? 200 : 60);
        play(rm.ped, k->dict, clip, t.want.phase, 0, 0.2f);
        return true;
    }
    if (now - t.saidAt >= 5000 && g_cfg.carProbe) t.saidAt = now, logf("workout: player %u: placed %u times, its clip lost %u times, steered %u times", id, t.placed, t.lost, t.steered);
    if (now < t.steerAt) return true;
    t.steerAt = now + 90;
    // Just after an order the game says 0 for a while, though the body goes on: how the arms are bent tells it.
    workoutmath::Body b;
    if (t.clip != workoutmath::kWork) {
        if (const float is = phaseNow(rm.ped, k->dict, clip); is > 0) t.at = is;
    } else if (bodyOf(rm.ped, b)) t.at = workoutmath::phaseOf(*k, b.arm);
    if (gearsync::playingAnim(rm.ped, k->dict, clip) == 0) {  // something else took its body
        ++t.lost;
        play(rm.ped, k->dict, clip, t.at = t.want.phase, t.rate = 0, 0.15f);
        t.steerAt = now + 160;
        return true;
    }
    const float rate = workoutmath::rateTo(t.want.phase, t.at, len, t.rate);
    if (rate == t.rate || (rate != 0 && std::fabs(rate - t.rate) < 0.12f)) return true;
    play(rm.ped, k->dict, clip, t.at, t.rate = rate, 0.0f);
    ++t.steered;
    return true;
}

void step() {
    for (auto it = g_theirs.begin(); it != g_theirs.end();) {
        if (g_remotes.count(it->first)) ++it;
        else barEnds(it->second), roomEnds(it->second), it = g_theirs.erase(it);
    }
}
void hello() {
    for (auto& [id, t] : g_theirs)
        if (auto r = g_remotes.find(id); r != g_remotes.end() && r->second.spawned && ENTITY::DOES_ENTITY_EXIST(r->second.ped)) letGo(r->second, t);
        else barEnds(t), roomEnds(t);
    g_theirs.clear();
    g_sent = {};
}

}  // namespace workout
