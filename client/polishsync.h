// Phase 5 (S22-S31): Player & vehicle polish — reload, drive-by, bikes/boats/aircraft, vehicle deformation,
// held props/hair/tattoos, injured walk, thrown projectiles, and parachutes.
// Every feature is behind its own vimp.ini flag and guarded with SEH. On by default (a server turns each off with its
// vimp_* convar): reload_sync, driveby_sync, injured_walk_sync, parachute_sync. Off: the vehicle ones, which are
// someone else's. Thrown and fired projectiles (C9, C10) are always on: throwsync.h says how.
// The copy's side of a parachute is a stance (animsync.h stanceRemote); drive-by is played from seatPed (vimp.cpp).
// Included by vimp.cpp inside its anonymous namespace.
// Log: "polish:" every 60 s with per-feature counters.
#pragma once

// reloadsync.h is included at file scope by vimp.cpp.

namespace polishsync {

constexpr uint8_t NODE_AIRCRAFT = 18;
constexpr uint8_t NODE_VEH_DAMAGE = 19;
constexpr uint8_t NODE_PED_PROPS = 20;
constexpr uint8_t EVENT_PROJECTILE = 9;
constexpr uint8_t EVENT_TAKE = 12;    // SIX M: someone takes a thrown ball (throwsync::encodeTake)
constexpr uint8_t EVENT_FLIGHT = 11;  // SIX M: where a thrown thing is now (throwsync::Where)

// Verified ViceHook native hashes (sdk/inc/natives.h).
constexpr uint64_t kIsPedReloading = 0x739BA6AEDB4EFF39ull;         // IS_PED_RELOADING
constexpr uint64_t kTaskReloadWeapon = 0xA94632D29D2D6E90ull;       // TASK_RELOAD_WEAPON
constexpr uint64_t kIsPedDoingDriveby = 0xE4070D404D3F7933ull;      // IS_PED_DOING_DRIVEBY
constexpr uint64_t kGetParachuteState = 0x833686498630267Dull;      // GET_PED_PARACHUTE_STATE
constexpr uint64_t kIsParachuteFreeFall = 0xF0E3EDFF82317425ull;    // IS_PED_IN_PARACHUTE_FREE_FALL
constexpr uint64_t kTaskParachute = 0x68117E542D0E3AC3ull;          // TASK_PARACHUTE
constexpr uint64_t kForceOpenParachute = 0xF4B8DDDEE91BD17Full;     // FORCE_PED_TO_OPEN_PARACHUTE
constexpr uint64_t kProjectileLaunchedBy = 0x45C31B9F8782A497ull;   // _GET_PROJECTILE_LAUNCHED_BY_PED (rage.tools; game+0x4A857D0)
// _REMOVE_ALL_PROJECTILES_OWNED_BY_PED (rage.tools): its handler (game+0x3E8EF00) goes through the projectiles and
// removes those whose owner is the ped (game+0x2568410, owner test game+0x7B28D0).
constexpr uint64_t kRemoveProjectilesOwnedBy = 0x3D5E3D9C92683648ull;
constexpr uint64_t kSkyDive = 0x1AC94F5F9FE8C930ull;                // TASK_SKY_DIVE (corroborated)
constexpr uint64_t kTaskDriveBy = 0xD88C5E8ED0750F17ull;            // TASK_DRIVE_BY (corroborated)
// The one native this build's table names for an injured walk: a third party's name, not checked in game ("guide").
// Called only on copies, guarded; the first fault turns it off for the session.
constexpr uint64_t kLocoInjured = 0xA7167B7E74C34F7Eull;            // _FAKE_SET_PED_LOCO_INJURED

struct State {
    bool wasReloading = false;
    Ped reloadSource{};
    bool wasDriveby = false;
    int lastChuteState = -1;
    bool wasInjured = false;
    uint64_t stepAt = 0, sumAt = 0;
    std::map<uint16_t, bool> remoteInjured;
    struct Driveby {
        bool on = false;
        float at[3] = {};
        uint64_t since = 0, checked = 0;
        int drops = 0;
    };
    int drivebyLines = 0;
    std::map<uint16_t, Driveby> remoteDriveby;
    bool injuredBroken = false;
    std::map<uint16_t, std::vector<uint8_t>> remoteAircraft;
    std::map<uint16_t, std::vector<uint8_t>> remoteDamage;
    std::map<uint16_t, std::vector<uint8_t>> remoteProps;
    uint32_t reloadsTx = 0, reloadsRx = 0, drivebyCount = 0, chuteTx = 0, chuteRx = 0;
    uint32_t projTx = 0, projRx = 0, injuredCount = 0, aircraftRx = 0, damageRx = 0, propsRx = 0, errors = 0;
    uint32_t injuredRx = 0, drivebyRx = 0;
} g;

// ---- C9, C10: thrown and fired projectiles (throwsync.h) ------------------------------------------------------------
struct Thrown {
    uint16_t net = 0;
    throwsync::Flight f;
    throwsync::Track track;
    uint64_t askedAt = 0;
    int ticket = 0;     // its stand-in asked for (askStandIn); 0 once it came
    Object obj{};
    bool done = false;  // ended: removed as soon as its stand-in is there
};
std::vector<Thrown> g_thrown;
struct Ours {  // a thrown thing of ours that still exists
    uint64_t firstAt = 0;    // when it left the hand
    int askedBy = -1;        // the player it is being handed to: the game lets go of a deleted thing at the end of the frame
    uint64_t askedAt = 0;
    Entity e{};
    uint32_t seq = 0;
    uint64_t model = 0;
    float az = -9.8f;
    throwsync::Teller tell;
};
std::vector<Ours> g_ours;
int g_endSaid = 0;
uint32_t g_seq = 0, g_whereTx = 0, g_whereRx = 0;
throwsync::Measure g_measure;
Entity g_measured{}, g_lastLaunched{};
bool g_launchBroken = false, g_noModelSaid = false;
uint32_t g_thrownShown = 0, g_thrownOld = 0, g_thrownBusy = 0, g_thrownRefused = 0, g_copyLaunches = 0;
bool g_copyGuardBroken = false;

inline bool sameEntity(const Entity& a, const Entity& b) { return a.a == b.a && a.b == b.b; }

inline bool isChuting() { return g.lastChuteState > 0; }
inline bool chuteOpen() { return g.lastChuteState == 2; }
inline bool isInjured() { return g.wasInjured; }

void endThrown(bool all, uint16_t net = 0);

inline void reset() {
    endThrown(true);
    g_ours.clear();
    g_measure.on = false;
    g.wasReloading = g.wasDriveby = g.wasInjured = false;
    g.reloadSource = Ped{};
    g.lastChuteState = -1;
    g.remoteInjured.clear();
    g.remoteDriveby.clear();
    g.remoteAircraft.clear();
    g.remoteDamage.clear();
    g.remoteProps.clear();
}

inline void forget(uint16_t net) {
    endThrown(false, net);
    g.remoteInjured.erase(net);
    g.remoteDriveby.erase(net);
    g.remoteAircraft.erase(net);
    g.remoteDamage.erase(net);
    g.remoteProps.erase(net);
}

// The rounds in the magazine of the weapon in a ped's hand, and the weapon's inventory id (16 bytes). SET_AMMO_IN_CLIP
// (game+0x4A8E1C0, read 2026-12-24) takes ped, a pointer to that id and a count, and does nothing for an id it does not
// find; so the id must first have given a count through _GET_AMMO_IN_CLIP_BY_INVENTORY_UID. false: none, or faulted.
inline bool guardedClip(Ped p, uint8_t guid[32], int& rounds) {
    __try {
        for (int which = 0; which < 2; ++which) {
            std::memset(guid, 0, 32);
            if (!vh::invoke<BOOL>(0xA71ADD9A96D61DDEull, p, guid, 0, which ? TRUE : FALSE)) continue;
            uint64_t some = 0;
            for (int i = 0; i < 16; ++i) some |= guid[i];
            alignas(16) int out[4] = {-1, 0, 0, 0};
            if (some && vh::invoke<BOOL>(0x767F0AE99870FF7Aull, p, out, guid) && out[0] >= 0 && out[0] < 10000) {
                rounds = out[0];
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool guardedSetClip(Ped p, const uint8_t guid[32], int n) {
    __try {
        return vh::invoke<BOOL>(0x29A34B68232D56CBull, p, guid, n) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// A copy's reload: its magazine emptied (a full one plays no reload), then TASK_RELOAD_WEAPON. 0.3.5-beta.8 emptied the copy's clip first with SET_AMMO_IN_CLIP
// (#323), but that native takes no weapon hash in GTA VI: its handler faulted while holding a lock of the game's, and
// the game froze. If the copy still has rounds in its clip the game may play no reload; that is the price.
// `weapon` is the held weapon reloadsync matched; false: faulted.
// MAKE_PED_RELOAD is no help: it only sets a flag a player's own weapon control reads (game+0x4AA6150; false for a copy).
inline bool guardedReload(Ped copy, uint32_t weapon) {
    if (!weapon) return false;
    __try {
        vh::invoke<void>(kTaskReloadWeapon, copy, TRUE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Never use the process-wide source mapping cache to prove a specific copy's held item.
inline uint32_t canonicalReloadWeapon(Ped ped, uint32_t raw) {
    const uint32_t hash = arm::normalize(raw);
    if (!hash || !wsync::on()) return 0;
    if (wsync::weaponExists(hash)) return hash;
    return wsync::itemOfInfo(wsync::inventoryOf(pedId(ped)), hash);
}

// The reload is over: a magazine nothing filled again is as it was.
inline void reloadDone(Remote& rm) {
    alignas(16) uint8_t guid[32] = {};
    int rounds = -1;
    if (rm.reloadRounds > 0 && rm.ped.valid() && ENTITY::DOES_ENTITY_EXIST(rm.ped) && guardedClip(rm.ped, guid, rounds) && rounds == 0)
        guardedSetClip(rm.ped, guid, rm.reloadRounds);
    rm.reloadRounds = 0;
}

inline bool playReload(uint16_t net, Remote& rm, const std::vector<uint8_t>& data, int late) {
    ++g.reloadsRx;
    const uint32_t raw = reloadsync::decode(data.data(), data.size());
    const bool ready = rm.spawned && !rm.stale && !rm.left && !rm.dead && rm.ped.valid()
        && ENTITY::DOES_ENTITY_EXIST(rm.ped) && !ENTITY::IS_ENTITY_DEAD(rm.ped);
    uint32_t sample = 0, wanted = 0, held = 0;
    if (raw && ready && late >= 0 && late <= reloadsync::kMaxLatenessMs && readCurrentWeapon(rm.ped, sample)) {
        wanted = canonicalReloadWeapon(rm.ped, raw);
        held = canonicalReloadWeapon(rm.ped, sample);
    }
    const bool matches = reloadsync::mayPlay(late, ready, wanted, held);
    alignas(16) uint8_t guid[32] = {};
    int rounds = -1, left = -1;
    // A walking copy gets no task (its next walk order would end it): aimsync.h has it walk with its gun up, and the
    // game's gun task reloads an empty magazine by itself.
    const bool walking = !(rm.aimState.on ? !rm.aimState.walking : rm.follow.standing);
    bool emptied = false;
    if (matches && guardedClip(rm.ped, guid, rounds) && rounds > 0) {
        emptied = guardedSetClip(rm.ped, guid, 0);
        guardedClip(rm.ped, guid, left);
    }
    const bool applied = matches && (walking && emptied ? true : guardedReload(rm.ped, held));
    rm.reloadRounds = emptied ? rounds : 0;
    if (matches && !applied) ++g.errors;
    if (g.reloadsRx <= 16 || !(g.reloadsRx & (g.reloadsRx - 1)))
        logf("reload: player %u: native=%s event=0x%08X held=0x%08X late=%dms, magazine %d -> %d%s%s", net,
             applied ? "submitted" : matches ? "unavailable" : "skipped", raw, held, late, rounds, left, emptied ? "" : " (not emptied)", walking ? ", walking" : "");
    return applied;
}

// Free to take a ball: alive, on foot, none in hand. at: the middle of the body.
inline bool freeHands(Ped me, float at[3]) {
    if (!me.valid() || ENTITY::IS_ENTITY_DEAD(me) || PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) || sports::inHand(me)) return false;
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    at[0] = c.x, at[1] = c.y, at[2] = c.z;
    return true;
}
inline bool takeBall(uint32_t item) {
    Ped me = PLAYER::PLAYER_PED_ID();
    const sports::Thing* what = sports::ofItem(item);
    if (!what || !what->thrown || !me.valid() || ENTITY::IS_ENTITY_DEAD(me)) return false;
    const int r = wsync::giveInternalAny(me, item, nullptr);
    guardedSetWeapon(me, item);
    return r > 0;
}

inline void onEvent(uint16_t net, uint8_t ev, const std::vector<uint8_t>& d) {
    if (ev == EVENT_TAKE) {
        uint16_t thrower = 0;
        uint32_t seq = 0;
        if (!throwsync::decodeTake(d, thrower, seq) || static_cast<int>(thrower) != g_myId) return;
        for (auto it = g_ours.begin(); it != g_ours.end(); ++it) {
            if (it->seq != seq) continue;
            const sports::Thing* what = sports::ofModel(it->model);
            if (!what || !what->thrown) return;  // a grenade is nobody's to take
            if (it->askedBy >= 0) return;        // the first to ask gets it
            it->askedBy = net;
            it->askedAt = nowMs();
            deleteProp(it->e);                   // whereSend says whose it is once it is really gone
            return;
        }
        return;  // someone else was first, or it is gone: they were told
    }
    if (ev == EVENT_FLIGHT) {
        throwsync::Where w;
        if (!throwsync::decodeWhere(d, w)) return;
        if ((w.flags & throwsync::kTaken) && static_cast<int>(w.model & 0xFFFF) == g_myId) {
            const uint32_t item = static_cast<uint32_t>(w.model >> 16);
            const bool ok = takeBall(item);
            logf("throw: we took player %u's #%u: 0x%08X in hand%s", net, w.seq, item, ok ? "" : " (the game refused it)");
        }
        ++g_whereRx;
        const uint64_t now = nowMs();
        int live = 0;
        for (auto& t : g_thrown) {
            live += t.done ? 0 : 1;
            if (t.net == net && t.f.l.seq == w.seq) {
                t.track.hear(w, now);
                return;
            }
        }
        // Thrown before we came near (or its launch was not shown): shown from here on.
        if ((w.flags & throwsync::kGone) || live >= throwsync::kMaxFlights) return;
        Thrown t;
        t.net = net;
        t.f.l.model = w.model;
        t.f.l.seq = w.seq;
        std::memcpy(t.f.l.pos, w.pos, sizeof w.pos);
        t.f.start = now;
        t.track.hear(w, now);
        t.ticket = askStandIn(w.model, w.pos);
        if (t.ticket) g_thrown.push_back(t);
        return;
    }
    if (ev == EVENT_PROJECTILE && d.size() >= throwsync::kOldSize) {
        ++g.projRx;
        throwsync::Launch l;
        if (!throwsync::decode(d, l)) {
            ++g_thrownOld;  // an older game's message: any projectile near it, its own position, no speed
            return;
        }
        int live = 0;
        for (auto& t : g_thrown) {
            live += t.done ? 0 : 1;
            // Its first Where came before its launch (that one waits 150 ms for the fall): it is on show already.
            if (l.seq && t.net == net && t.f.l.seq == l.seq) return;
        }
        Thrown t;
        t.net = net;
        t.f.l = l;
        t.f.start = nowMs();
        if (live < throwsync::kMaxFlights) t.ticket = askStandIn(l.model, l.pos);
        if (!t.ticket) {
            ++g_thrownBusy;
            return;
        }
        g_thrown.push_back(t);
    }
}

inline void onNode(uint16_t net, uint8_t node, const std::vector<uint8_t>& d) {
    if (node == NODE_AIRCRAFT) {
        g.remoteAircraft[net] = d;
        ++g.aircraftRx;
    } else if (node == NODE_VEH_DAMAGE) {
        g.remoteDamage[net] = d;
        ++g.damageRx;
    } else if (node == NODE_PED_PROPS) {
        g.remoteProps[net] = d;
        ++g.propsRx;
    }
}

// S31: the copy's parachute, from its stance (animsync.h): 1 free fall (TASK_SKY_DIVE), 2 the chute open
// (TASK_PARACHUTE, which gives it a parachute, then FORCE_PED_TO_OPEN_PARACHUTE). False if the game faulted.
inline bool guardedDriveby(Ped me, bool& out);
inline bool chute(Ped copy, int state) {
    __try {
        if (state == 1) {
            vh::invoke<void>(kSkyDive, copy, TRUE);
        } else if (state == 2) {
            vh::invoke<void>(kTaskParachute, copy, TRUE, FALSE);
            vh::invoke<void>(kForceOpenParachute, copy);
        }
        ++g.chuteRx;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ++g.errors;
        return false;
    }
}

inline bool guardedLocoInjured(Ped copy, bool on) {
    __try {
        vh::invoke<void>(kLocoInjured, copy, on ? TRUE : FALSE, 1.0f);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// S29: a copy walks injured while its player's MOTION node says so (MB_INJURED); set on a change only.
inline void injuredRemote(uint16_t net, Ped copy, bool injured) {
    if (g.injuredBroken || !ENTITY::DOES_ENTITY_EXIST(copy)) return;
    auto it = g.remoteInjured.find(net);
    if (it != g.remoteInjured.end() && it->second == injured) return;
    if (it == g.remoteInjured.end() && !injured) {
        g.remoteInjured[net] = false;
        return;
    }
    g.remoteInjured[net] = injured;
    if (!guardedLocoInjured(copy, injured)) {
        g.injuredBroken = true;
        ++g.errors;
        logf("polish: injured walk off: _FAKE_SET_PED_LOCO_INJURED faulted (guarded)");
        return;
    }
    if (injured) ++g.injuredRx;
}

inline bool guardedDriveBy(Ped copy, const float at[3]) {
    __try {
        // No target ped or vehicle, the point it aims at, 300 m, 0 % accuracy (its shots are the SHOOT events'),
        // the game's own firing pattern.
        vh::invoke<void>(kTaskDriveBy, copy, Entity{}, Entity{}, vec(at[0], at[1], at[2]), 300.0f, 0, FALSE, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// S23: a seated copy whose player aims leans out and aims at the same point (TASK_DRIVE_BY), told again when the
// point moves 3 m or the game dropped the task; when its player stops aiming, its tasks are cleared (it stays seated).
inline void drivebyRemote(uint16_t net, Ped copy, bool aiming, const float at[3], uint64_t now) {
    if (!ENTITY::DOES_ENTITY_EXIST(copy)) return;
    auto& d = g.remoteDriveby[net];
    if (!aiming) {
        if (d.on) {
            d.on = false;
            __try {
                TASK::CLEAR_PED_TASKS(copy, FALSE, FALSE);
            } __except (EXCEPTION_EXECUTE_HANDLER) { ++g.errors; }
        }
        return;
    }
    float dx = at[0] - d.at[0], dy = at[1] - d.at[1], dz = at[2] - d.at[2];
    bool moved = dx * dx + dy * dy + dz * dz > 9.0f;
    bool dropped = false;
    if (d.on && !moved && now - d.since > 1000 && now - d.checked > 500) {
        d.checked = now;
        bool doing = true;
        if (guardedDriveby(copy, doing)) dropped = !doing;
        if (dropped && ++d.drops <= 3 && g.drivebyLines < 40) {
            ++g.drivebyLines;
            logf("polish: driveby: player %u's copy is not doing a drive-by 1 s after TASK_DRIVE_BY (weapon in hand 0x%llX): given again",
                 net, (unsigned long long)currentWeapon(copy));
        }
    }
    if (d.on && !moved && !dropped) return;
    if (!guardedDriveBy(copy, at)) {
        ++g.errors;
        return;
    }
    if (!d.on) {
        ++g.drivebyRx;
        d.drops = 0;
        if (g.drivebyLines < 40) {
            ++g.drivebyLines;
            logf("polish: driveby: player %u aims from its seat: its copy leans out (TASK_DRIVE_BY at %.1f %.1f %.1f, weapon in hand 0x%llX)",
                 net, at[0], at[1], at[2], (unsigned long long)currentWeapon(copy));
        }
    }
    d.on = true;
    std::memcpy(d.at, at, sizeof d.at);
    d.since = now;
}

inline int guardedMaxHealth(Ped me) {
    __try { return ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline bool guardedReloading(Ped me, bool& out) {
    __try { out = vh::invoke<BOOL>(kIsPedReloading, me) != 0; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool guardedDriveby(Ped me, bool& out) {
    __try { out = vh::invoke<BOOL>(kIsPedDoingDriveby, me) != 0; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool guardedLaunched(Ped me, Entity& out) {
    __try { out = vh::invoke<Entity>(kProjectileLaunchedBy, me); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline bool guardedRemoveOwned(Ped p) {
    __try { vh::invoke<void>(kRemoveProjectilesOwnedBy, p); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// A copy (of a player or of a shared person) never keeps a projectile of its own: a copy firing its weapon for its
// player's shot (aimsync.h) with a grenade or a launcher in hand would throw a real one here, which would go off
// besides the blast its player's game tells. Removed in the frame after it leaves; the stand-in shows it instead.
inline void copiesKeepNoProjectiles() {
    if (g_copyGuardBroken) return;
    for (auto& [net, rm] : g_remotes) {
        if (!rm.spawned || (rm.kind != ENTITY_PLAYER && rm.kind != ENTITY_PED) || !rm.ped.valid()) continue;
        Entity e{};
        if (!guardedLaunched(rm.ped, e)) {
            g_copyGuardBroken = true;
            logf("throw: _GET_PROJECTILE_LAUNCHED_BY_PED faulted on a copy: copies' projectiles are not looked for this session");
            return;
        }
        if (!e.valid()) continue;
        uint64_t model = modelKeyOf(e);
        if (!guardedRemoveOwned(rm.ped)) {
            g_copyGuardBroken = true;
            logf("throw: _REMOVE_ALL_PROJECTILES_OWNED_BY_PED faulted: copies' projectiles are left this session");
            return;
        }
        ++g_copyLaunches;
        if (g_copyLaunches <= 8 || (g_copyLaunches & (g_copyLaunches - 1)) == 0)
            logf("throw: %s %u's copy launched a projectile of its own (model 0x%016llX): removed, it would go off here (%u so far)",
                 rm.kind == ENTITY_PLAYER ? "player" : "person", net, (unsigned long long)model, g_copyLaunches);
    }
}

// Ends the stand-ins (all, or one player's): removed now, or as soon as one still being made comes.
void endThrown(bool all, uint16_t net) {
    for (auto it = g_thrown.begin(); it != g_thrown.end();) {
        if (!all && it->net != net) {
            ++it;
            continue;
        }
        it->done = true;
        if (it->ticket) {
            ++it;
            continue;
        }
        deleteProp(it->obj);
        it = g_thrown.erase(it);
    }
}

// An explosion shown here (EVENT_EXPLOSION, boom.h): the stand-ins near it are ended (the blast is the real one).
inline void onBoom(const std::vector<uint8_t>& d) {
    if (d.size() < 12) return;
    float p[3];
    std::memcpy(p, d.data(), 12);
    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return;
    uint64_t now = nowMs();
    for (auto& t : g_thrown)
        if (!t.done && t.f.nearBoom(p, now)) t.done = true;
}

// Ours: a projectile we launched is read now and kMeasureMs later, then sent (throwsync.h). Every frame: the game
// finds it only in the frame after its launch.
inline bool guardedRot(Entity e, Vector3& r) {
    __try { r = vh::invoke<Vector3>(0x3CD34B701F635079ull, e, 2); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }  // GET_ENTITY_ROTATION
}
// Where each thrown thing of ours is, for as long as it exists (throwsync.h, Where).
inline void whereSend(uint64_t now) {
    for (auto it = g_ours.begin(); it != g_ours.end();) {
        Ours& o = *it;
        throwsync::Where w;
        w.seq = o.seq;
        w.model = o.model;
        w.ms = static_cast<uint32_t>(now);
        Vector3 v{}, r{};
        const bool here = ENTITY::DOES_ENTITY_EXIST(o.e) && guardedSpeedVec(o.e, v);
        if (!here) {
            const sports::Thing* what = o.askedBy >= 0 ? sports::ofModel(o.model) : nullptr;
            const bool mine = what && o.askedBy == g_myId;
            w.flags = throwsync::kGone;
            if (what && !mine) {
                w.model = throwsync::takenBy(what->item, static_cast<uint16_t>(o.askedBy));
                w.flags |= throwsync::kTaken;
            }
            pushEvent(EVENT_FLIGHT, throwsync::encodeWhere(w), now);
            if (mine) logf("throw: our own #%u picked up again%s", o.seq, takeBall(what->item) ? "" : " (the game refused it)");
            else if (what) logf("throw: player %d took our #%u", o.askedBy, o.seq);
            else logf("throw: ours #%u is gone here (picked up, gone off or taken away): told", o.seq);
            it = g_ours.erase(it);
            continue;
        }
        // Our own ball: the game has no way to pick it up again, so it is taken like a friend's, by reaching it.
        if (!o.firstAt) o.firstAt = now;
        if (o.askedBy < 0 && now > o.firstAt + 1200 && now > o.askedAt + 2000) {
            const sports::Thing* what = sports::ofModel(o.model);
            float at[3];
            if (what && what->thrown && freeHands(PLAYER::PLAYER_PED_ID(), at)) {
                const Vector3 c = ENTITY::GET_ENTITY_COORDS(o.e, FALSE);
                const float b[3] = {c.x, c.y, c.z};
                if (sports::inReach(at, b)) {
                    o.askedBy = g_myId;
                    o.askedAt = now;
                    deleteProp(o.e);
                }
            }
        }
        if (o.askedBy >= 0 && now > o.askedAt + 1000) {
            logf("throw: player %d asks for our #%u, which the game does not let go: it stays ours", o.askedBy, o.seq);
            o.askedBy = -1;
        }
        w.vel[0] = v.x, w.vel[1] = v.y, w.vel[2] = v.z;
        if (g_cfg.carProbe) {
            Vector3 p = ENTITY::GET_ENTITY_COORDS(o.e, FALSE);
            logf("ball: ours %u %llu %.3f %.3f %.3f", o.seq, (unsigned long long)now, p.x, p.y, p.z);
        }
        if (o.tell.due(w.vel, o.az, now)) {
            Vector3 p = ENTITY::GET_ENTITY_COORDS(o.e, FALSE);
            w.pos[0] = p.x, w.pos[1] = p.y, w.pos[2] = p.z;
            if (guardedRot(o.e, r)) w.rot[0] = r.x, w.rot[1] = r.y, w.rot[2] = r.z;
            if (o.tell.rested) w.flags = throwsync::kResting;
            pushEvent(EVENT_FLIGHT, throwsync::encodeWhere(w), now);
            ++g_whereTx;
        }
        ++it;
    }
}

inline void throwSend(Ped me, uint64_t now) {
    if (g_launchBroken) return;
    whereSend(now);
    if (g_measure.due(now)) {
        Vector3 v{};
        bool alive = ENTITY::DOES_ENTITY_EXIST(g_measured) && guardedSpeedVec(g_measured, v);
        throwsync::Launch l = g_measure.finish(alive, v.z, now);
        for (auto& o : g_ours)
            if (o.seq == l.seq && l.az < 0) o.az = l.az;
        pushEvent(EVENT_PROJECTILE, throwsync::encode(l), g_measure.at);
        ++g.projTx;
        if (g.projTx <= 8 || (g.projTx & (g.projTx - 1)) == 0)
            logf("throw: ours sent: weapon 0x%08X, model 0x%016llX, from %.1f %.1f %.1f at %.1f %.1f %.1f m/s, fall %.1f m/s2%s (%u so far)",
                 l.weapon, (unsigned long long)l.model, l.pos[0], l.pos[1], l.pos[2], l.vel[0], l.vel[1], l.vel[2], l.az,
                 alive ? "" : " (gone in 150 ms)", g.projTx);
        g_measured = Entity{};
    }
    if (g_measure.on) return;
    Entity e{};
    if (!guardedLaunched(me, e)) {
        g_launchBroken = true;
        logf("throw: _GET_PROJECTILE_LAUNCHED_BY_PED faulted: our throws are not sent this session");
        return;
    }
    if (!e.valid() || sameEntity(e, g_lastLaunched) || !ENTITY::DOES_ENTITY_EXIST(e)) return;
    g_lastLaunched = e;
    throwsync::Launch l;
    l.weapon = static_cast<uint32_t>(currentWeapon(me));
    Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    Vector3 v{};
    if (!guardedSpeedVec(e, v)) return;
    l.pos[0] = p.x;
    l.pos[1] = p.y;
    l.pos[2] = p.z;
    l.vel[0] = v.x;
    l.vel[1] = v.y;
    l.vel[2] = v.z;
    l.model = modelKeyOf(e);
    if (const sports::Thing* what = sports::ofModel(l.model)) l.weapon = what->item;  // read after the throw it is our fists
    if (!l.model) {
        if (!g_noModelSaid) logf("throw: a projectile of ours with no model read: not sent");
        g_noModelSaid = true;
        return;
    }
    l.seq = ++g_seq;
    Ours o;
    o.e = e;
    o.seq = l.seq;
    o.model = l.model;
    if (g_ours.size() >= static_cast<size_t>(throwsync::kMaxFlights)) g_ours.erase(g_ours.begin());
    g_ours.push_back(o);
    g_measure.start(l, now);
    g_measured = e;
}

// Theirs: each stand-in, once made, put on its curve every frame, rested on the ground, and removed when it ends.
inline void throwStep(uint64_t now) {
    for (auto it = g_thrown.begin(); it != g_thrown.end();) {
        Thrown& t = *it;
        if (t.ticket) {
            Entity o{};
            int st = scriptPropResult(t.ticket, &o);
            if (st == 0) {
                if (t.f.expired(now)) t.done = true;
                ++it;
                continue;
            }
            t.ticket = 0;
            if (st < 0) {
                if (++g_thrownRefused <= 4)
                    logf("throw: player %u's projectile model 0x%016llX could not be made here: not shown", t.net,
                         (unsigned long long)t.f.l.model);
                it = g_thrown.erase(it);
                continue;
            }
            t.obj = o;
            if (!t.done) {
                ++g_thrownShown;
                if (g_thrownShown <= 8 || (g_thrownShown & (g_thrownShown - 1)) == 0)
                    logf("throw: player %u's projectile shown: weapon 0x%08X, model 0x%016llX, %.1f m/s, fall %.1f m/s2 (%u so far)", t.net,
                         t.f.l.weapon, (unsigned long long)t.f.l.model,
                         std::sqrt(t.f.l.vel[0] * t.f.l.vel[0] + t.f.l.vel[1] * t.f.l.vel[1] + t.f.l.vel[2] * t.f.l.vel[2]), t.f.l.az,
                         g_thrownShown);
            }
        }
        const bool told = t.track.any();
        if (t.done || (told || t.track.gone ? t.track.ended(now) : t.f.expired(now)) || !t.obj.valid() || !ENTITY::DOES_ENTITY_EXIST(t.obj)) {
            if (g_endSaid++ < 40)
                logf("throw: player %u's #%u taken away: %s%s%s%s", t.net, t.f.l.seq, t.done ? "done " : "", t.track.gone ? "its thrower's is gone " : "",
                     told && t.track.ended(now) ? "told nothing " : "", t.obj.valid() && ENTITY::DOES_ENTITY_EXIST(t.obj) ? "" : "THE GAME REMOVED IT");
            deleteProp(t.obj);
            it = g_thrown.erase(it);
            continue;
        }
        float p[3], v[3], rot[3];
        if (told && t.track.where(now, p, rot)) {
            // A ball within reach is taken by walking to it or getting in its way, as a pass is caught. Not in its first
            // moment (it leaves its thrower's hand), and not with one in hand already.
            const sports::Thing* what = sports::ofModel(t.f.l.model);
            if (what && what->thrown && now > t.f.start + 500 && (!t.askedAt || now > t.askedAt + 1000)) {
                float at[3];
                if (freeHands(PLAYER::PLAYER_PED_ID(), at) && sports::inReach(at, p)) {
                    t.askedAt = now;
                    pushEvent(EVENT_TAKE, throwsync::encodeTake(t.net, t.f.l.seq), now);
                    logf("throw: player %u's #%u is within our reach: asked for", t.net, t.f.l.seq);
                }
            }
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(t.obj, vec(p[0], p[1], p[2]), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::SET_ENTITY_ROTATION(t.obj, vec(rot[0], rot[1], rot[2]), 2, TRUE);
            if (g_cfg.carProbe) logf("ball: theirs %u %llu %.3f %.3f %.3f", t.f.l.seq, (unsigned long long)now, p[0], p[1], p[2]);
            ++it;
            continue;
        }
        t.f.where(now, p);
        if (!t.f.resting) {
            float gz = 0;
            bool known = guardedGroundZ(p[0], p[1], p[2] + 1.0f, gz);
            t.f.land(now, known, gz);
            t.f.where(now, p);
        }
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(t.obj, vec(p[0], p[1], p[2]), FALSE, FALSE, FALSE, -1.0f);
        if (!t.f.resting) {
            t.f.velocity(now, v);
            float pitch = 0, heading = 0;
            throwsync::facing(v, pitch, heading);
            ENTITY::SET_ENTITY_ROTATION(t.obj, vec(pitch, 0.0f, heading), 2, TRUE);
        }
        ++it;
    }
}
inline bool guardedChute(Ped me, int& st, bool& ff) {
    __try {
        st = vh::invoke<int>(kGetParachuteState, me);
        ff = vh::invoke<BOOL>(kIsParachuteFreeFall, me) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline void step(Ped me, uint64_t now) {
    if (g_myId < 0 || !me.valid()) return;
    if (now - g.sumAt >= 60000) {
        if (g.sumAt && (g.reloadsTx || g.reloadsRx || g.drivebyCount || g.drivebyRx || g.chuteTx || g.chuteRx || g.projTx || g.projRx ||
                        g.injuredRx || g.errors))
            logf("polish: reload %u/%u, driveby %u/%u, chute %u/%u, proj %u/%u (shown %u, older %u, not shown %u, copies' own removed %u), injured %u/%u, air %u, dmg %u, props %u, err %u",
                 g.reloadsTx, g.reloadsRx, g.drivebyCount, g.drivebyRx, g.chuteTx, g.chuteRx, g.projTx, g.projRx, g_thrownShown, g_thrownOld, g_thrownBusy + g_thrownRefused, g_copyLaunches,
                 g.injuredCount, g.injuredRx, g.aircraftRx, g.damageRx, g.propsRx, g.errors);
        g.sumAt = now;
    }
    throwSend(me, now);
    throwStep(now);
    copiesKeepNoProjectiles();
    if (now - g.stepAt < 100) return;
    g.stepAt = now;
    uint16_t myNet = static_cast<uint16_t>(g_myId);

    // S22: a valid rising edge names the weapon that actually began reloading.
    if (g.reloadSource != me || ENTITY::IS_ENTITY_DEAD(me)) {
        g.reloadSource = me;
        g.wasReloading = false;
    }
    bool rel = false;
    if (!ENTITY::IS_ENTITY_DEAD(me)) {
        if (!guardedReloading(me, rel)) {
            ++g.errors; // unknown preserves the edge state, so it won't fabricate a second reload
        } else {
            if (rel && !g.wasReloading) {
                uint32_t raw = 0;
                const uint64_t w = readCurrentWeapon(me, raw) ? canonicalReloadWeapon(me, raw) : 0;
                if (arm::normalize(w)) {
                    Item it;
                    it.kind = ITEM_EVENT;
                    it.net = myNet;
                    it.t = sharedNow(now);
                    it.event = EVENT_RELOAD;
                    it.data.resize(8);
                    std::memcpy(it.data.data(), &w, 8);
                    g_relSend.push(it);
                    ++g.reloadsTx;
                }
            }
            g.wasReloading = rel;
        }
    }

    // S23: Drive-by detection.
    bool db = false;
    if (!guardedDriveby(me, db)) ++g.errors;
    if (db && !g.wasDriveby) ++g.drivebyCount;
    g.wasDriveby = db;

    // S29: Injured walk detection (health low but alive).
    // Under 30 % of its health (this build's maximum is read; 200 if it says nothing).
    int hp = ENTITY::IS_ENTITY_DEAD(me) ? 0 : ENTITY::GET_ENTITY_HEALTH(me);
    int mx = guardedMaxHealth(me);
    if (mx <= 0) mx = 200;
    bool inj = hp > 0 && hp * 100 < mx * 30;
    if (inj && !g.wasInjured) ++g.injuredCount;
    g.wasInjured = inj;

    // S30's old projectile message (any projectile near us, our own position, no speed) is gone: throwSend sends ours.

    // S31: Parachute state detection.
    int st = -1;
    bool ff = false;
    if (!guardedChute(me, st, ff)) ++g.errors;
    int norm = ff ? 1 : (st >= 1 && st <= 3 ? 2 : 0);
    if (norm != g.lastChuteState) {
        g.lastChuteState = norm;
        if (norm > 0) ++g.chuteTx;
    }
}

}  // namespace polishsync
