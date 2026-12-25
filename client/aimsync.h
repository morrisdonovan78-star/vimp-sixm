// A copy that aims and fires like its player (aim.h decides): while its player aims, or for a moment after a shot,
// the copy raises its weapon at that point with the game's weapon task (standing) or the walk-while-aiming task
// (walking, in place of the walk order, toward the same goal). Its bullets leave the muzzle of the weapon in its hand.
// vimp.ini: aim_sync=1 (default; 0: the copy is only turned to the aim, as before). A standing copy fires its own
// weapon with the weapon task (the game's firing animation, muzzle flash and recoil) instead of our bullet; while it
// does, our ped cannot be damaged by the copies' group here (animsync.h's melee guard), since its player's game
// reports the real hits. Included by vimp.cpp inside its namespace, after
// outfitsync.h; log lines start "aim:".
//
// Ported from gecko-vimp (https://github.com/Geckomacabre/vimp, commit c4a47fe), crates/vimp-asi/src/game.rs
// (`weapon_task`, `ped_aim`, `muzzle`, `copy_bullet`, `fire_shot`) and crates/vimp-asi/src/shoot.rs, GPL-3.0-or-later,
// Copyright (c) the vimp contributors.
// The movement classes and re-order rules of GotTwoApples (https://github.com/TideOPL/GotTwoApples, GPL-3.0-or-later,
// Based on GotTwoApples by TideOPL and contributors), crates/gottwoapples-game/src/ped/state.rs; see aim.h.
// Changed: written in C++ for VI:MP's client; every call is guarded; a walking copy takes the walk-while-aiming task
// with the walk order's own goal and gait, so follow.h keeps deciding where it goes.
#pragma once

namespace aimsync {

constexpr uint64_t kTaskShootWithWeapon = 0xD675188DF7556A17ull;   // (ped, &block)
constexpr uint64_t kGoToWhileAiming = 0xC7A4753FEECEA54Cull;       // TASK_GO_TO_COORD_WHILE_AIMING_AT_COORD
constexpr uint64_t kWeaponEntity = 0x650F4A03C4C6F56Cull;          // GET_CURRENT_PED_WEAPON_ENTITY_INDEX(ped, 0)
constexpr uint64_t kBoneIndexByName = 0x3893EDB145357016ull;       // GET_ENTITY_BONE_INDEX_BY_NAME(entity, hash)
constexpr uint64_t kBonePosition = 0xCB97E35A7D305AF1ull;          // GET_WORLD_POSITION_OF_ENTITY_BONE(entity, index)
constexpr int kGunTask = 0x152;                                    // the gun task's type (GET_IS_TASK_ACTIVE)

int g_on = -1;  // -1 not checked, 0 off, 1 on
bool often(uint32_t n) { return n <= 8 || (n & (n - 1)) == 0; }
bool g_haveWeaponTask = false, g_haveWalkAim = false, g_haveMuzzle = false;
struct Counts { uint32_t stand = 0, walk = 0, ended = 0, fired = 0, failed = 0, muzzleBone = 0, muzzleAhead = 0, muzzleNone = 0, checks = 0, misses = 0, reloads = 0; } g_n;

bool on() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    if (!g_cfg.aimSync) {
        logf("aim: off: aim_sync=0 (an aiming copy is only turned to its player's aim)");
        return false;
    }
    g_haveWeaponTask = nativeExists(kTaskShootWithWeapon) != FALSE;
    g_haveWalkAim = nativeExists(kGoToWhileAiming) != FALSE;
    g_haveMuzzle = nativeExists(kWeaponEntity) != FALSE && nativeExists(kBoneIndexByName) != FALSE && nativeExists(kBonePosition) != FALSE;
    if (!g_haveWeaponTask && !g_haveWalkAim) {
        logf("aim: off: this game has neither the weapon task nor the walk-while-aiming task");
        return false;
    }
    g_on = 1;
    logf("aim: on (aim_sync=1): an aiming copy raises its weapon at its player's aim (weapon task %s, walk-while-aiming "
         "task %s); bullets leave the weapon's muzzle: %s; a standing copy fires its own weapon",
         g_haveWeaponTask ? "found" : "NOT in this game", g_haveWalkAim ? "found" : "NOT in this game",
         g_haveMuzzle ? "yes" : "no (natives not in this game: from the gun hand)");
    return true;
}

// ---- guarded calls ----------------------------------------------------------------------------------------
bool weaponTask(Ped ped, uint32_t mode, const float at[3], int32_t durationMs, uint32_t pattern) {
    if (!g_haveWeaponTask) return false;
    alignas(16) uint8_t block[aim::kBlockSize];
    aim::params(block, mode, at, durationMs, pattern);
    __try {
        vh::invoke<void>(kTaskShootWithWeapon, ped, static_cast<Any>(reinterpret_cast<uintptr_t>(block)));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool steers(Ped p);
// Walks to a thing (an unseen marker ahead of its player, moved every frame) while it aims at a point: 11 cells.
bool walkAimTo(Ped ped, Entity mark, const float at[3], float blend) {
    __try {
        vh::invoke<void>(0x48C6231AFB8FE7CDull, ped, mark, vec(at[0], at[1], at[2]), blend, 0.5f, 0, 16, static_cast<Hash>(0));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool walkAimTask(Ped ped, const float goal[3], const float at[3], float blend) {
    if (!g_haveWalkAim) return false;
    __try {
        // Cells 7 to 10: stop radius 0.5, then 0s (no firing), as ReVIved-MP's runner measured it. The second int is ORed
        // into the task's switches (game+0x44E6030, task +0x280): 16 walks straight there (game+0x4B5CCD4), without it
        // along a planned route, which it stood still for each time the goal had moved.
        vh::invoke<void>(kGoToWhileAiming, ped, vec(goal[0], goal[1], goal[2]), vec(at[0], at[1], at[2]), blend, 0.5f, 0, 0,
                         static_cast<Hash>(0), Entity{});
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool clearTasks(Ped ped) {
    __try {
        TASK::CLEAR_PED_TASKS(ped, FALSE, FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int gunTaskActive(Ped ped) {
    __try {
        return TASK::GET_IS_TASK_ACTIVE(ped, kGunTask) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// Whether a copy reloads: IS_PED_RELOADING (0x739BA6AEDB4EFF39, as polishsync.h reads ours). false: faulted.
bool guardedReloading(Ped ped, bool& out) {
    __try {
        out = vh::invoke<BOOL>(0x739BA6AEDB4EFF39ull, ped) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// 0: no weapon object; 1: `out` is its muzzle bone; 2: `out` is its origin (no muzzle bone). `obj` is the object.
int muzzleRead(Ped ped, float out[3], Entity* obj) {
    __try {
        Entity o = vh::invoke<Entity>(kWeaponEntity, ped, 0);
        if (!o.valid() || !ENTITY::DOES_ENTITY_EXIST(o)) return 0;
        *obj = o;
        int bone = vh::invoke<int>(kBoneIndexByName, o, static_cast<int>(aim::kGunMuzzle));
        if (bone >= 0) {
            Vector3 b = vh::invoke<Vector3>(kBonePosition, o, bone);
            if (std::isfinite(b.x) && std::isfinite(b.y) && std::isfinite(b.z) && (b.x != 0 || b.y != 0 || b.z != 0)) {
                out[0] = b.x; out[1] = b.y; out[2] = b.z;
                return 1;
            }
        }
        Vector3 c = ENTITY::GET_ENTITY_COORDS(o, FALSE);
        out[0] = c.x; out[1] = c.y; out[2] = c.z;
        return 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Where a copy's bullet starts: the muzzle of the weapon in its hand (and that weapon, for the bullet to pass).
// false: no weapon object, or it is not near the copy: the caller keeps its own start.
bool muzzle(Ped ped, const float copy[3], const float to[3], float from[3], Entity& obj) {
    if (!on() || !g_haveMuzzle) return false;
    float at[3] = {};
    Entity o{};
    int how = muzzleRead(ped, at, &o);
    if (how == 2) {
        float origin[3] = {at[0], at[1], at[2]};
        aim::aheadOf(origin, to, 0.3f, at);
    }
    bool closeBy = how && std::isfinite(at[0]) && std::isfinite(at[1]) && std::isfinite(at[2]) &&
                std::fabs(at[0] - copy[0]) < 3.0f && std::fabs(at[1] - copy[1]) < 3.0f && std::fabs(at[2] - copy[2]) < 3.0f;
    if (!closeBy) {
        if (often(++g_n.muzzleNone)) logf("aim: a copy's weapon object was not found: its bullet starts at the gun hand (%u so far)", g_n.muzzleNone);
        return false;
    }
    uint32_t& n = how == 1 ? g_n.muzzleBone : g_n.muzzleAhead;
    if (++n == 1)
        logf("aim: a copy's bullet leaves its weapon %s", how == 1 ? "at the muzzle bone (gun_muzzle)" : "0.3 m ahead of the weapon (no muzzle bone)");
    for (int i = 0; i < 3; ++i) from[i] = at[i];
    obj = o;
    return true;
}

// A shot of the copy's player: the copy keeps its weapon up at it for a moment. true: a standing copy fired its own
// weapon with the weapon task (the game's animation and muzzle flash), so no bullet of ours is needed. Its bullet is
// the game's: our ped is kept from being damaged by the copies' group until a moment after it (the melee guard), and
// if that guard cannot be set the copy does not fire (our harmless bullet is shown instead).
constexpr uint64_t kShotGuardMs = 700;  // the guard lasts this long after the fire task ends
bool shot(uint16_t id, Remote& rm, const float at[3], uint64_t now) {
    if (!on()) return false;
    for (int i = 0; i < 3; ++i) rm.shotAt[i] = at[i];
    rm.shotAtWhen = now;
    // Standing, with a weapon in hand: a walking copy would lose its walk order (it gets our bullet).
    bool standing = rm.aimState.on ? !rm.aimState.walking : rm.follow.standing;
    if (!standing || rm.aimPed != rm.ped || arm::normalize(rm.weapon) == 0 || g_meleeGuard.broken) return false;
    uint64_t until = now + aim::kFireMs + kShotGuardMs;
    if (g_meleeGuard.until < until) g_meleeGuard.until = until;
    meleeGuard(PLAYER::PLAYER_PED_ID(), now);
    if (!g_meleeGuard.on) return false;
    if (!weaponTask(rm.ped, aim::kModeFire, at, aim::kFireMs, aim::kSingleShot)) return false;
    rm.aimState.fired = now;
    if (often(++g_n.fired)) logf("aim: player %u (%s): its copy fires its own weapon with the weapon task (%u so far)", id, rm.name.c_str(), g_n.fired);
    return true;
}

bool guardedThink(Ped p);
// The block a ped's movement is kept in (game+0x4D9F7C0; +0x1540 the wanted way, +0x1550 the wanted blend ratio).
uint64_t motionOf(Ped p) { return pedId(p) ? wsync::call1(0x4D9F7C0, pedId(p)) : 0; }
bool writeStick(uint64_t m, float mbr, const float world[4], const float local[4], const float face[4]) {
    __try {
        // Only what is wanted, as a stick does. The way (+0x1318) and pace (+0x14A0) it has now are the game's: at a full
        // stick turned about it brakes, turns its way and is back at full pace in 0.3 s. Written too, that turn was lost.
        *reinterpret_cast<float*>(m + 0x14D0) = mbr;
        // How fast each of them turns: a player's are 0.5 (a copy's went from 0.08 to 4).
        for (uint32_t at : {0x1514u, 0x1534u, 0x1554u}) *reinterpret_cast<float*>(m + at) = 0.5f;
        std::memcpy(reinterpret_cast<void*>(m + 0x1500), face, 16);
        std::memcpy(reinterpret_cast<void*>(m + 0x1520), world, 16);
        std::memcpy(reinterpret_cast<void*>(m + 0x1540), local, 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Its legs set off and turn about as a player's do. A copy's began a second after its order (it thinks seldom), took another
// second to a walk's pace, and walked round in a curve when its player went back: meanwhile it slid along (25-12-2026).
// A player's are at full pace in 0.2 s and about in 0.3. `speed`: how fast it goes. true: standing, to be made to think.
bool setOff(uint64_t m, float mbr, float rel, float speed, float dt) {
    __try {
        float& way = *reinterpret_cast<float*>(m + 0x1318);
        float& pace = *reinterpret_cast<float*>(m + 0x14A0);
        float& legs = *reinterpret_cast<float*>(m + 0x1490);
        *reinterpret_cast<float*>(m + 0x1690) = rel;
        if (!(pace > 0.01f)) {
            legs = std::fmax(0.0f, legs - dt * 8.0f);
            return true;
        }
        const float off = std::fabs(std::remainder(rel - way, 6.2831853f));
        if (off > 0.6f && pace < 0.3f) way = rel;
        else if (off > 1.8f) {
            pace = std::fmax(0.0f, pace - dt * 10.0f);
            legs = std::fmax(0.0f, legs - dt * 8.0f);
        } else if (off < 0.6f) {
            if (pace < mbr) pace = std::fmin(mbr, pace + dt * 5.0f);
            if (legs < speed) legs = std::fmin(speed, legs + dt * 6.0f);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The speeds of its paces (m/s: setting off, a walk, a jog, a run). An aiming player has slow ones, a copy kept those of
// someone walking about: at its player's 1.4 m/s it was hardly walking, and its feet slid (25-12-2026).
void strafeSpeeds(uint64_t m) {
    static constexpr float kPaces[] = {0.65f, 1.61f, 1.81f, 2.4f}, kTurns[] = {1.47f, 1.94f, 2.81f, 5.52f};
    __try {
        std::memcpy(reinterpret_cast<void*>(m + 0x1424), kPaces, sizeof kPaces);
        std::memcpy(reinterpret_cast<void*>(m + 0x1438), kTurns, sizeof kTurns);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// Moves a person a little without ending its walk. SET_ENTITY_COORDS on a person is the game's plain move (set its matrix,
// game+0x5270110) followed by a reset that stops its legs; this is the plain move alone, under the lock the native takes.
// A place is kept as the metres inside a 32 m tile, with the tile's two numbers in the fourth value.
const GameFn kSetMatrix = {0x5270110, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x44, 0x89, 0xCD, 0x44, 0x89, 0xC3}, "set matrix"};
bool shiftKnown() {
    static const bool known = [] {
        const bool k = carFnsReady() && headMatches(g_carBase, kSetMatrix);
        logf("aim: moving a person without stopping it: %s", k ? "ready" : "not this game's code, off");
        return k;
    }();
    return known;
}
void shiftRaw(uint64_t e, const float* to) {
    if (!scriptLock()) return;
    __try {
        alignas(32) float mt[16];
        std::memcpy(mt, reinterpret_cast<const void*>(e + 0x40), 64);
        const float tx = std::floor(to[0] / 32.0f), ty = std::floor(to[1] / 32.0f);
        const int16_t tile[2] = {static_cast<int16_t>(tx), static_cast<int16_t>(ty)};
        mt[12] = to[0] - tx * 32.0f, mt[13] = to[1] - ty * 32.0f;
        std::memcpy(&mt[15], tile, 4);
        reinterpret_cast<void (*)(uint64_t, float*, bool, bool, bool)>(g_carBase + kSetMatrix.rva)(e, mt, true, true, false);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    scriptUnlock();
}
bool shift(Ped p, float x, float y) {
    const uint64_t e = resolveEntity(&p);
    if (!shiftKnown() || !plausiblePtr(e)) return false;
    const float to[2] = {x, y};
    shiftRaw(e, to);
    return true;
}
// An aiming copy that moves is steered (this game's block found, and not switched off).
bool steers(Ped p) { return g_aimSteer && plausiblePtr(motionOf(p)); }
// The marker an aiming copy walks to: an unseen thing that touches nothing, 12 m ahead of its player. An order to a point
// kept turning the copy back to where that point was (it is refilled every frame), this one is followed as it moves.
bool marker(AimMark& k, const float pose[3]) {
    if (k.thing.valid()) {
        if (ENTITY::DOES_ENTITY_EXIST(k.thing)) return true;
        k.thing = Entity{};
    }
    if (k.ticket > 0) {
        const int st = scriptPropResult(k.ticket, &k.thing);
        if (!st) return false;
        k.ticket = 0;
        if (st < 0) ++k.tries;  // the next model
        if (st > 0) ENTITY::SET_ENTITY_VISIBLE(k.thing, FALSE);
        return st > 0;
    }
    // Any small thing will do: the pool cue, then a basketball, a volleyball, a tennis racket. Not every one loads everywhere.
    static constexpr uint64_t kModels[] = {cuemath::kCueModel, 0x70B94FF95D5EF213ull, 0xFDC1F0FEA0040BD2ull, 0x45B51F114EA5ED55ull};
    if (!k.ticket && k.tries < static_cast<int>(std::size(kModels))) k.ticket = askStandIn(kModels[k.tries], pose);
    return false;
}
void dropMarker(Remote& rm) {
    if (rm.aimMark.thing.valid()) deleteProp(rm.aimMark.thing);
    rm.aimMark.thing = Entity{};
}
// Steers an aiming copy as online games do. It walks by itself, with its player's stick: the way over the ground and a
// player's pace (1 a walk, 2 a run). What is missing to its player's place is closed a little every frame (a fifth of a
// second's worth, 2.5 m/s at most), and it has its player's speed, which the move takes from it: without it its legs
// slowed down at every move. Measured strafing about every 1.5 s: 0.18 m off, 0.36 m at most (released: 3 m, up to 8).
// Returns how fast its legs should play (moverate.h; 0: leave them).
float steer(Remote& rm, const float cur[3], const float pose[3], const float vel[3], uint64_t now) {
    const float dx = pose[0] - cur[0], dy = pose[1] - cur[1], gap = std::hypot(dx, dy);
    const uint64_t m = motionOf(rm.ped);
    if (!plausiblePtr(m) || !rm.aimState.walking) return 0.0f;
    const auto t = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(t - rm.aimShiftAt).count(), 0.0f, 0.05f);
    rm.aimShiftAt = t;
    if (shiftKnown()) {
        if (gap > 0.03f) {
            const float part = gap > 2.0f ? 1.0f : std::fmin(gap * 5.0f, 2.5f) * dt / gap;
            const Vector3 was = vh::invoke<Vector3>(0x27306B56B7FA2D4Eull, rm.ped, 0);  // GET_ENTITY_VELOCITY
            shift(rm.ped, cur[0] + dx * part, cur[1] + dy * part);
            vh::invoke<void>(0x91692E90E3664484ull, rm.ped, vec(vel[0], vel[1], was.z));  // SET_ENTITY_VELOCITY
        }
    } else if (gap > 1.5f) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(pose[0], pose[1], cur[2]), FALSE, FALSE, FALSE, -1.0f);
        rm.aimWalkAt = 0;  // that ended its walk: given again
        return 0.0f;
    }
    // Its player's stick, from the newest speed that came (0.1 s before it is drawn: about what a turn takes to show in it).
    const float* nv = rm.samples.empty() ? vel : rm.samples.back().second.vel;
    const float nsp = std::hypot(nv[0], nv[1]);
    if (nsp > 0.5f) rm.aimFastAt = now, rm.aimDir[0] = nv[0] / nsp, rm.aimDir[1] = nv[1] / nsp;
    // A turn passes through a moment of no speed with the stick held all along: its pace is the most of the last 0.4 s.
    if (nsp >= rm.aimPeak || now - rm.aimPeakAt > 400) rm.aimPeak = nsp, rm.aimPeakAt = now;
    const float mbr = now - rm.aimFastAt >= 150 ? 0.0f : rm.aimPeak > 2.3f ? 2.0f : 1.0f;
    const float way = std::atan2(-rm.aimDir[0], rm.aimDir[1]);
    TASK::SET_PED_DESIRED_MOVE_BLEND_RATIO(rm.ped, mbr);
    if (marker(rm.aimMark, pose)) {
        rm.aimWalkGoal[0] = pose[0] - std::sin(way) * 12.0f, rm.aimWalkGoal[1] = pose[1] + std::cos(way) * 12.0f;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.aimMark.thing, vec(rm.aimWalkGoal[0], rm.aimWalkGoal[1], pose[2]), FALSE, FALSE, FALSE, 0.0f);
    }
    if (mbr > 0) {
        const float rel = std::remainder(way - ENTITY::GET_ENTITY_HEADING(rm.ped), 6.2831853f);
        const float to = std::atan2(-(rm.aimState.was[0] - cur[0]), rm.aimState.was[1] - cur[1]);
        const float f[4] = {0, 0, std::sin(to / 2), std::cos(to / 2)};
        const float w[4] = {0, 0, std::sin(way / 2), std::cos(way / 2)}, l[4] = {0, 0, std::sin(rel / 2), std::cos(rel / 2)};
        writeStick(m, mbr, w, l, f);
        if (g_aimLegs && setOff(m, mbr, rel, rm.aimPeak, dt)) guardedThink(rm.ped);
    }
    if (g_aimLegs && mbr > 0) strafeSpeeds(m);
    return 1.0f;
}

// Dev only: what a person's movement block says, 20 times a second: the way it goes and is wanted, its paces, where it goes.
void stepLog(const char* who, Ped p) {
    const uint64_t m = motionOf(p);
    if (!plausiblePtr(m)) return;
    float a[4] = {}, b[8] = {}, d = 0, wq[4] = {}, lq[4] = {};
    readBytes(static_cast<uintptr_t>(m) + 0x1310, a, sizeof a);
    readBytes(static_cast<uintptr_t>(m) + 0x1490, b, sizeof b);
    readBytes(static_cast<uintptr_t>(m) + 0x14D0, &d, 4);
    readBytes(static_cast<uintptr_t>(m) + 0x1540, lq, 16);
    const Vector3 v = vh::invoke<Vector3>(0x27306B56B7FA2D4Eull, p, 0);
    const float h = ENTITY::GET_ENTITY_HEADING(p);
    // Its speed to its left (+) or right (-), and forward.
    const float left = -v.x * std::cos(h) - v.y * std::sin(h), fwd = -v.x * std::sin(h) + v.y * std::cos(h);
    logf("step %s: goes left %+.1f fwd %+.1f | way now %+.2f wanted %+.2f | pace wanted %.2f now %.2f, legs %.2f | %.2f %.2f %.2f %.2f %.2f %.2f %.2f", who, left, fwd,
         a[2], 2 * std::atan2(lq[2], lq[3]), d, b[4], b[0], a[0], a[1], a[3], b[1], b[2], b[3], b[5]);
}

// Dev only (devcmd.h aimgap): how far an aiming copy is from where its player is drawn, along its way and beside it.
void gapLog(Remote& rm, const float cur[3], const float pose[3], const float vel[3], uint64_t now) {
    static uint64_t next = 0;
    static int n = 0;
    static float sum = 0, most = 0;
    const float dx = cur[0] - pose[0], dy = cur[1] - pose[1], g = std::hypot(dx, dy);
    ++n, sum += g, most = std::fmax(most, g);
    if (now < next) return;
    next = now + 200;
    const float sp = std::hypot(vel[0], vel[1]);
    logf("aimgap: his %.1f m/s, copy legs %.1f | off %.2f m now (%+.2f along his way), %.2f typical, %.2f most", sp, legSpeed(rm), g,
         sp > 0.1f ? (dx * vel[0] + dy * vel[1]) / sp : 0.0f, sum / n, most);
    n = 0, sum = most = 0;
}

// A copy thinks seldom, and a reload ordered between two thoughts began 1.2 s late: it is made to think
// (FORCE_PED_AI_AND_ANIMATION_UPDATE) every frame until the reload plays.
bool guardedThink(Ped p) {
    __try {
        vh::invoke<void>(0xEDB7D5E5DDF7BC7Full, p, FALSE, FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// One frame of a copy on foot, after follow.h's step `o` and before its orders are given. true: the copy has an aim
// order, so the walk order and the stand order of this frame must not be given (they would bring the weapon down).
bool frame(uint16_t id, Remote& rm, const follow::Step& o, const float cur[3], const float pose[3], uint64_t now, const float vel[3],
           float mbr) {
    if (!on()) return false;
    if (rm.aimPed != rm.ped) {  // a new ped: it has no order yet
        rm.aimPed = rm.ped;
        rm.aimState = aim::State{};
    }
    // Its player reloads (vimp.cpp plays EVENT_RELOAD): a standing copy's aim orders wait for its reload (aim.h).
    if (rm.reloadPed != rm.ped || rm.dead) rm.reloadAt = 0;
    bool walkReload = false, reloadPlays = false;
    if (rm.reloadAt) {
        const uint64_t since = now - rm.reloadAt;
        // Without an order: standing too while its player does and only the follow takes it the last bit to its place.
        const bool standing = rm.aimState.on ? !rm.aimState.walking : rm.follow.standing || std::hypot(vel[0], vel[1]) < 0.3f;
        bool reloading = false;
        static bool thinkBroken = false;
        guardedReloading(rm.ped, reloading);
        if (!reloading && since < aim::kReloadCheckMs && !thinkBroken) thinkBroken = !guardedThink(rm.ped);
        if (since >= aim::kReloadCheckMs) {
            if (rm.reloadTook < 0) {
                rm.reloadTook = reloading ? 1 : 0;
                if (often(++g_n.reloads))
                    logf("aim: player %u (%s) reloads: its copy %s 400 ms on (%s; %u so far)", id, rm.name.c_str(),
                         reloading ? "reloads" : "does NOT reload", standing ? "standing, aim orders held" : "walking", g_n.reloads);
            }
        }
        // Steered, its walk order follows its marker, stopping and turning with it: no other order until the reload is done
        // (a new one cut it short: 0.7 s of 2.3 when its player stopped).
        if (rm.aimState.on && rm.aimState.walking && steers(rm.ped) && aim::reloadHolds(since, true, reloading)) {
            rm.aimMovedAt = now;
            return true;
        }
        if (aim::reloadHolds(since, standing, reloading)) return rm.aimState.on;
        walkReload = !standing && g_haveWalkAim && aim::reloadHolds(since, true, reloading);
        reloadPlays = walkReload && reloading;
        // It stopped in the middle of it: the rest of it standing, once.
        if (walkReload && rm.aimState.walking && rm.follow.standing) {
            rm.aimState = aim::State{};
            rm.aimWalkAt = 0;
            rm.reloadAt = now;
            polishsync::guardedReload(rm.ped, arm::normalize(rm.weapon));
            return true;
        }
        if (!walkReload) {
            rm.reloadAt = 0;
            polishsync::reloadDone(rm);
        }
    }
    aim::Input in;
    aim::inputFrom(arm::normalize(rm.weapon) != 0, rm.aiming, rm.aimAt, rm.aimAtWhen, rm.shotAt, rm.shotAtWhen, in);
    float at[3] = {};
    bool want = aim::resolvedAt(in, rm.aimPrev, rm.aimPrevWhen, now, g_cfg.aimExtrapMs, at);
    bool moving = !rm.follow.standing && g_haveWalkAim;
    const bool steered = steers(rm.ped);
    if (steered) {  // a change of way passes through a moment of standing still: not a stop
        // Off as its player goes: the follow says so later, and a shot's pose held its feet for up to a second.
        const float* nv = rm.samples.empty() ? vel : rm.samples.back().second.vel;
        if (!rm.follow.standing || std::hypot(nv[0], nv[1]) > 0.5f) rm.aimMovedAt = now;
        moving = g_haveWalkAim && rm.aimMovedAt && now - rm.aimMovedAt < 500;
        if (moving && !rm.aimState.walking) rm.aimState.fired = 0;
        if (rm.aiming) marker(rm.aimMark, pose);  // asked for as it raises its gun, there when it walks
    }
    if (walkReload && !want) {  // gun up, the way it goes: so it reloads as it walks
        const float v = std::hypot(vel[0], vel[1]);
        if (v > aim::kRunStillMps) {
            want = true;
            at[0] = pose[0] + vel[0] / v * 20.0f, at[1] = pose[1] + vel[1] / v * 20.0f, at[2] = pose[2] + 0.4f;
        }
    }
    if (want && !moving && !g_haveWeaponTask) want = false;  // standing needs the weapon task
    if (rm.aimCheckAt && now >= rm.aimCheckAt) {
        // Did the order take? The gun task's type is on while a copy aims (ReVIved-MP's a92-07).
        rm.aimCheckAt = 0;
        if (rm.aimState.on) {
            int active = gunTaskActive(rm.ped);
            if (often(++g_n.checks) || (!active && often(g_n.misses + 1)))
                logf("aim: player %u (%s): gun task on its copy %d (1: it aims; %s order, %u checks so far)", id, rm.name.c_str(),
                     active, rm.aimState.walking ? "walking" : "standing", g_n.checks);
            if (!active) {
                // The order did not take, or something ended it (a fall, another task): given again now.
                ++g_n.misses;
                ++rm.sync.gunMisses;
                rm.sync.gunMiss = true;
                rm.aimState.given = 0;
                bb(id, "aim-miss");
            }
            rm.aimCheckAt = now + 2000;  // looked at again while it aims
        }
    }
    // Walking while it aims: like walk_order=straight, one order far along its player's way (4 m past its pose) at the
    // blend ratio for its player's speed, given again only when its class changes, the way turns 25 degrees, it nears
    // that point or 2.5 s passed (aim.h runOrderDue). Given again with every walk order (5 a second) to a goal 1-5 m ahead at the follow's
    // gait, the copy ran at 156-180 % of a walk and turned away from its aim (jumptest aim-walk 16-12).
    float sp = std::hypot(vel[0], vel[1]);
    bool walkOrder = o.task;
    float wgoal[3] = {};
    bool farGoal = moving && sp > aim::kRunStillMps;
    float aimMbr = mbr;
    uint8_t cls = 0;  // its movement class
    if (farGoal) {
        float dx = vel[0] / sp, dy = vel[1] / sp;
        // The order's blend ratio is its movement class's (aim.h), the wanted one is held every frame, no move rate.
        cls = aim::moveClass(sp);
        // The order itself at the pace it needs (SIX M): this game's walking aim takes its speed from the order, not from
        // the ratio held every frame (synctest 23-12: 1.8 m/s at a held 0.3), so the copy ran 2.5 m ahead of its player,
        // then to within a metre of the order's end, 4 m past its player, where it slowed to a crawl.
        aimMbr = std::clamp(mbr, 0.4f, cls == 2 ? 2.0f : 1.4f);
        if (rm.aimState.on && rm.aimState.walking) TASK::SET_PED_DESIRED_MOVE_BLEND_RATIO(rm.ped, aim::heldBlend(mbr));
        wgoal[0] = pose[0] + dx * 12.0f;
        wgoal[1] = pose[1] + dy * 12.0f;
        wgoal[2] = pose[2];
        float cosA = dx * rm.aimWalkDir[0] + dy * rm.aimWalkDir[1];
        float left = std::hypot(rm.aimWalkGoal[0] - cur[0], rm.aimWalkGoal[1] - cur[1]);
        // Not again within 300 ms (an order given the frame after another one did not take: the copy stood 2 s), but
        // again when it still stands 300 ms after one (the first one after the standing aim seldom takes).
        uint64_t since = now - rm.aimWalkAt;
        bool stuck = since > 300 && legSpeed(rm) < 0.3f;
        walkOrder = !rm.aimWalkAt || stuck || aim::runOrderDue(cls, rm.aimWalkClass, cosA, left < 5.0f, since) ||
                    (since > 700 && std::fabs(aimMbr - rm.aimWalkMbr) > 0.25f);
        // A new order would end the reload it plays as it walks: only when its way turns.
        if (reloadPlays && rm.aimState.on && rm.aimState.walking && cosA > 0.85f && left > 2.0f) return true;
    }
    if (steered && moving && want) {
        // The way its player goes; from then on steer() moves the goal along with it.
        const float ax = sp > 0.5f ? vel[0] : rm.aimDir[0], ay = sp > 0.5f ? vel[1] : rm.aimDir[1], al = std::fmax(std::hypot(ax, ay), 0.1f);
        farGoal = true;
        cls = 1;
        aimMbr = 1.0f;
        wgoal[0] = pose[0] + ax / al * 12.0f, wgoal[1] = pose[1] + ay / al * 12.0f, wgoal[2] = pose[2];
        const float left = std::hypot(rm.aimWalkGoal[0] - cur[0], rm.aimWalkGoal[1] - cur[1]);
        walkOrder = !rm.aimWalkAt || left < 5.0f || !rm.aimState.walking;
    }
    bool wasOn = rm.aimState.on;
    // A walking aim order is renewed for a 20 degree turn of the aim after 6 frames; a standing one for ~3 degrees after 300 ms.
    const bool runTune = moving;
    switch (aim::decide(rm.aimState, want, at, moving, walkOrder, cur, now, runTune ? aim::kRunAimTurn : aim::kRetaskTurn,
                        runTune ? aim::kRunMinMs : aim::kRetaskMinMs)) {
    case aim::AIM_STAND: {
        rm.aimWalkAt = 0;
        bb(id, "aim-stand", at);
        bool ok = weaponTask(rm.ped, aim::kModeAim, at, -1, 0);
        ++rm.sync.aimOrders;
        if (!ok) {
            ++g_n.failed;
            ++rm.sync.aimFailed;
            ++rm.sync.aimFailedNew;
        }
        if (!wasOn) rm.aimCheckAt = now + 500;
        if (often(++g_n.stand))
            logf("aim: player %u (%s) aims at %.1f %.1f %.1f, standing: weapon task %s (%u so far)", id, rm.name.c_str(), at[0], at[1], at[2],
                 ok ? "given" : "FAILED (guarded)", g_n.stand);
        break;
    }
    case aim::AIM_WALK: {
        // The walk order's own goal and gait (follow.h); between two of them, the last one's.
        // Between walk orders: where its player is drawn (the last walk order's goal could be the previous way's end,
        // and the copy walked back there at the start of the next one: jumptest aim-run 16-12).
        float goal[3] = {o.task ? o.goal[0] : pose[0], o.task ? o.goal[1] : pose[1], o.task ? o.goal[2] : pose[2]};
        float blend = o.task ? o.blend : (rm.follow.lastBlend > 0 ? rm.follow.lastBlend : 1.0f);
        if (farGoal) {
            for (int i = 0; i < 3; ++i) goal[i] = wgoal[i];
            blend = aimMbr;
            rm.aimWalkGoal[0] = wgoal[0];
            rm.aimWalkGoal[1] = wgoal[1];
            rm.aimWalkDir[0] = sp > 0.01f ? vel[0] / sp : 0.0f;
            rm.aimWalkDir[1] = sp > 0.01f ? vel[1] / sp : 0.0f;
            rm.aimWalkClass = cls;
            rm.aimWalkMbr = aimMbr;
            rm.aimWalkAt = now;
        } else if (!o.task && !rm.follow.lastIssued) {  // no walk goal yet: the next frame's walk order brings one
            rm.aimState.given = 0;
            break;
        }
        bb(id, "aim-walk", goal, blend);
        bool toMark = steered && farGoal && marker(rm.aimMark, pose);
        if (toMark) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.aimMark.thing, vec(goal[0], goal[1], goal[2]), FALSE, FALSE, FALSE, 0.0f);
        bool ok = toMark ? walkAimTo(rm.ped, rm.aimMark.thing, at, blend) : walkAimTask(rm.ped, goal, at, blend);
        ++rm.sync.aimOrders;
        if (!ok) {
            ++g_n.failed;
            ++rm.sync.aimFailed;
            ++rm.sync.aimFailedNew;
        }
        if (!wasOn) rm.aimCheckAt = now + 500;
        if (often(++g_n.walk))
            logf("aim: player %u (%s) aims at %.1f %.1f %.1f, walking to %.1f %.1f: walk-while-aiming task %s (%u so far)", id,
                 rm.name.c_str(), at[0], at[1], at[2], goal[0], goal[1], ok ? "given" : "FAILED (guarded)", g_n.walk);
        break;
    }
    case aim::END:
        rm.aimWalkAt = 0;
        bb(id, "aim-end");
        ++rm.sync.aimEnds;
        rm.aimCheckAt = 0;
        clearTasks(rm.ped);
        // The walk orders take over again: one now if the copy moves, else the stand order.
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        if (often(++g_n.ended)) logf("aim: player %u (%s) no longer aims: its copy's tasks cleared (%u so far)", id, rm.name.c_str(), g_n.ended);
        return false;
    default:
        break;
    }
    return rm.aimState.on;
}

}  // namespace aimsync
