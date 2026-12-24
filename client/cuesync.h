// SIX M: the others see a pool shot. The pool script leans our character over the table with an animation only our own
// ped gets, and slides a cue of its own; on another screen we stood upright while the balls ran apart. Now our game says
// what the script does (cuemath.h: leans, draws the cue back and how far, strikes) and our copy there plays the
// game's own lean, draws back and strikes, and stands up with the game's own animation. The cue in a copy's hand turns
// with the wrist, so for the stroke that one is hidden and the script's own (the same cue, its model) slides along its line, as it does there.
// Included by vimp.cpp inside its namespace, after gearsync.h and looseobj.h. Log lines start "cue:".
#pragma once

namespace cuesync {

constexpr Hash kLeanDict = 0xADDA54DD, kLeanClip = 0x21E3983D;  // aim_fwd_0: from standing to over the table
constexpr Hash kUpDict = 0x1B02D53C, kUpClip = 0x13331D02;      // outro_fwd_0: back up
constexpr uint64_t kLeanMs = 1000;                              // how long that takes
constexpr uint32_t kStageWord = 2074232398;                     // our ped's word the script writes the stage in
constexpr int kAtTableFlag = 539;                               // set by the script during a match, up to some 5 m from the table

struct Theirs {
    cuemath::Stage stage = cuemath::NONE;
    float draw = 0;
    cuemath::Arm arm;
    bool down = false, haveHand = false;
    uint64_t downAt = 0, playedAt = 0, checkAt = 0, stepAt = 0;
    uint32_t ped = 0;
    float hand[3] = {};       // where the cue hand is, before the arm moves it
    loosemath::V cue, along;  // and where the cue lies, and which way it points
    loosemath::Q turned;
    bool haveCue = false, sliding = false;
    int ticket = 0;  // the cue that slides: asked for, or made
    Entity slider{};
};
std::map<uint16_t, Theirs> g_theirs;
cuemath::Draw g_draw;
cuemath::Sent g_sent;
cuemath::Stage g_ours = cuemath::NONE;
uint32_t g_shots = 0, g_seen = 0, g_again = 0;

uint32_t wordOf(Ped p, uint32_t key) {
    __try { return vh::invoke<uint32_t>(0x67070F9848E46E4Cull, p, key); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool atTable(Ped p) {
    __try { return vh::invoke<BOOL>(0x376D4AEC811ACEE7ull, p, kAtTableFlag) != 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
float leanedFor(Ped p) {  // how much of the lean is played, 0 to 1
    __try { return vh::invoke<float>(0x61D7758C9D8ADFC7ull, p, kLeanDict, kLeanClip); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
bool playing(Ped p, Hash dict, Hash clip) { return gearsync::playingAnim(p, dict, clip) != 0; }
void play(Ped p, Hash dict, Hash clip, float phase, bool hold) {
    alignas(16) static uint8_t b[gear::kPointBlock];
    gear::pointParams(b, dict, clip);
    const float one = 1.0f, blend = 0.25f;
    const uint32_t whole = 0;
    const uint64_t flags = hold ? 2 : 0, none = 0;
    std::memcpy(b + 0x10, &phase, 4), std::memcpy(b + 0x14, &one, 4), std::memcpy(b + 0x1C, &whole, 4);
    std::memcpy(b + 0x20, &blend, 4), std::memcpy(b + 0x24, &blend, 4);
    std::memcpy(b + 0x38, &flags, 8), std::memcpy(b + 0x40, &none, 8), std::memcpy(b + 0x48, &none, 8);
    gearsync::playScripted(p, b);
}
const int g_handName = static_cast<int>(gear::joaat("SKEL_R_Hand"));
bool handOf(Ped p, float out[3]) {
    __try {
        const int bone = vh::invoke<int>(0x3893EDB145357016ull, p, g_handName);
        if (bone < 0) return false;
        const Vector3 v = vh::invoke<Vector3>(0xCB97E35A7D305AF1ull, p, bone);
        out[0] = v.x, out[1] = v.y, out[2] = v.z;
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void show(Entity e, bool yes) {
    __try { ENTITY::SET_ENTITY_VISIBLE(e, yes ? TRUE : FALSE); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
void slideEnds(Remote* rm, Theirs& t) {
    if (t.sliding && t.slider.valid() && ENTITY::DOES_ENTITY_EXIST(t.slider)) show(t.slider, false);
    Entity held{};
    if (t.sliding && rm && gearsync::weaponObject(rm->ped, held) && held.valid() && ENTITY::DOES_ENTITY_EXIST(held)) show(held, true);
    deleteProp(t.slider);
    t.slider = Entity{};
    t.sliding = t.haveCue = false;
}
// Where the cue in the copy's hand lies while it leans, and the one that will slide in its place.
void cueLies(Remote& rm, Theirs& t, float fx, float fy) {
    Entity held{};
    if (t.sliding || !gearsync::weaponObject(rm.ped, held) || !held.valid() || !ENTITY::DOES_ENTITY_EXIST(held)) return;
    const uintptr_t e = resolveEntity(&held);
    loosemath::V at;
    loosemath::Q q;
    if (!e || !looseobj::poseOf(e, at, q)) return;
    float best = 0.7f;  // the cue points the way its player leans: the axis of its model that does
    t.haveCue = false;
    for (const loosemath::V& axis : {loosemath::V{1, 0, 0}, loosemath::V{0, 1, 0}, loosemath::V{0, 0, 1}}) {
        const loosemath::V w = loosemath::turn(q, axis);
        const float c = w.x * fx + w.y * fy;
        if (std::fabs(c) <= best) continue;
        best = std::fabs(c);
        const float s = c < 0 ? -1.0f : 1.0f;
        t.along = {w.x * s, w.y * s, w.z * s};
        t.haveCue = true;
    }
    t.cue = at;
    t.turned = q;
    if (!t.slider.valid() && !t.ticket) {
        const float there[3] = {at.x, at.y, at.z};  // in the room it will be seen in: it is lit by the room it was made in
        t.ticket = askStandIn(cuemath::kCueModel, there);
    }
}
void slide(Remote& rm, Theirs& t, float back) {
    Entity held{};
    if (!t.haveCue || !t.slider.valid() || !ENTITY::DOES_ENTITY_EXIST(t.slider) || !gearsync::weaponObject(rm.ped, held) || !held.valid()) return;
    const loosemath::V r = loosemath::toEuler(t.turned);
    looseobj::guardedPut(t.slider, {t.cue.x - t.along.x * back, t.cue.y - t.along.y * back, t.cue.z - t.along.z * back}, r);
    show(held, false);
    if (!t.sliding) t.sliding = true, show(t.slider, true);
}

void reach(Remote& rm, const Theirs& t, float a) {
    if (t.haveHand && t.haveCue) gearsync::armAt(rm.ped, t.hand[0] - t.along.x * a, t.hand[1] - t.along.y * a, t.hand[2] - t.along.z * a);
}

// Before our WEAPON node is made: whether our aiming is a pool shot (then it is not told as aiming at somebody).
bool ours(Ped me, uint32_t weapon, bool aiming, uint64_t now) {
    cuemath::Stage s = cuemath::NONE;
    float from = g_draw.rest, x, y, z;
    if (aiming && weapon == cuemath::kCue && atTable(me) && looseobj::g_cue && now - looseobj::g_cueAt < 3000 &&
        population::entityPos(looseobj::g_cue, x, y, z)) {
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        from = std::hypot(x - c.x, y - c.y);
        if (from < cuemath::kReachM) s = cuemath::stageOf(true, true, weapon, wordOf(me, kStageWord), g_ours);
    }
    const float draw = g_draw.step(s, from);
    if (g_ours != s && ++g_shots <= 40) {
        const char* what[] = {"are done", "lean over the table", "draw the cue back", "strike"};
        logf("cue: we %s (the cue %.2f m from us, drawn %.2f)", what[s], from, draw);
    }
    g_ours = s;
    if (g_cfg.carProbe && s != cuemath::NONE) {  // tests
        static uint64_t said = 0;
        if (now - said >= 90) said = now, logf("cue: stage %d, %.3f m from us, drawn %.3f", s, from, draw);
    }
    if (g_myId >= 0 && g_sent.due(s, draw, now)) {
        pushNode(static_cast<uint16_t>(g_myId), cuemath::NODE_CUE, cuemath::write(s, draw));
        g_sent = {s, draw, now};
    }
    return s != cuemath::NONE;
}

void onNode(uint16_t from, const std::vector<uint8_t>& d) {
    cuemath::Stage s;
    float draw;
    if (!cuemath::read(d, s, draw)) return;
    Theirs& t = g_theirs[from];
    if (s == cuemath::STRIKES && t.stage != s && ++g_seen <= 5) logf("cue: player %u strikes", from);
    t.stage = s;
    t.draw = draw;
}

void step(uint64_t now) {
    for (auto it = g_theirs.begin(); it != g_theirs.end();) {
        auto r = g_remotes.find(it->first);
        if (r == g_remotes.end()) {
            slideEnds(nullptr, it->second);
            it = g_theirs.erase(it);
            continue;
        }
        const uint16_t id = it->first;
        Remote& rm = r->second;
        Theirs& t = (it++)->second;
        if (rm.kind != ENTITY_PLAYER || !rm.spawned || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) {
            if (t.down) slideEnds(nullptr, t);
            t.down = false;
            continue;
        }
        const uint32_t ped = pedId(rm.ped);
        if (ped != t.ped) t.ped = ped, t.down = false;
        const float dt = t.stepAt ? static_cast<float>(now - t.stepAt) / 1000.0f : 0.0f;
        t.stepAt = now;
        if (t.ticket) {
            Entity made{};
            if (const int st = scriptPropResult(t.ticket, &made)) {
                t.ticket = 0;
                if (st > 0 && t.down) t.slider = made, show(made, false);
                else if (st > 0) deleteProp(made);
            }
        }
        const bool want = t.stage != cuemath::NONE && !rm.dead && !rm.vehNet;
        if (!want) {
            if (t.down && t.sliding && !rm.dead && !rm.vehNet && std::fabs(t.arm.at) > 0.01f) {  // the cue back first, then up
                const float a = t.arm.step(cuemath::LEANS, 0, dt);
                slide(rm, t, a);
                reach(rm, t, a);
                continue;
            }
            if (t.down) {
                t.down = false;
                slideEnds(&rm, t);
                gearsync::stopAnim(rm.ped, kLeanDict, kLeanClip);
                if (!rm.dead && !rm.vehNet && gearsync::dictLoaded(kUpDict)) play(rm.ped, kUpDict, kUpClip, 0.0f, false);
            }
            continue;
        }
        if (!t.down) {
            gearsync::requestDict(kLeanDict);
            gearsync::requestDict(kUpDict);
            if (!gearsync::dictLoaded(kLeanDict)) continue;
            play(rm.ped, kLeanDict, kLeanClip, 0.0f, true);
            t.down = true, t.haveHand = false, t.arm = {}, t.downAt = t.playedAt = now, t.checkAt = now + 200;
            continue;
        }
        if (now >= t.checkAt) {  // something else took the body (a stand order, a step): over the table again, not from standing
            t.checkAt = now + 100;
            if (!playing(rm.ped, kLeanDict, kLeanClip)) {
                play(rm.ped, kLeanDict, kLeanClip, now - t.downAt < kLeanMs ? 0.0f : 0.98f, true);
                t.playedAt = now, t.checkAt = now + 200;
                if (++g_again <= 5) logf("cue: player %u's copy leans again (%u)", id, g_again);
            }
        }
        const bool lies = leanedFor(rm.ped) >= 0.97f && now - t.playedAt >= 400;  // all the way down, blended in
        if (!t.haveCue && !lies) continue;
        const float a = t.haveCue ? t.arm.step(t.stage, t.draw, dt) : 0.0f;
        const float h = ENTITY::GET_ENTITY_HEADING(rm.ped), fx = -std::sin(h), fy = std::cos(h);
        if (!t.sliding && std::fabs(a) < 0.002f) {
            if (!lies) continue;
            t.haveHand = handOf(rm.ped, t.hand);
            cueLies(rm, t, fx, fy);
            continue;
        }
        slide(rm, t, a);
        reach(rm, t, a);
    }
}

void hello() {
    for (auto& [id, t] : g_theirs) slideEnds(nullptr, t);
    g_theirs.clear();
    g_sent = {};
}

}  // namespace cuesync
