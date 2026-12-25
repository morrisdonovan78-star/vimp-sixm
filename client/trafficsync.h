// S13-S16: Shared traffic (driven cars + parked cars, separate quotas/rates, parked car matching on entry,
// and seamless handover when owner moves away; the handover is off for now).
// Always on with a server that answers HELLO_TRAFFIC. Where two players' areas meet, one game makes the cars
// (npcowner.h, as for people): of the players who share cars, the one with the lowest id whose keep range
// (traffic_radius + 25 m) reaches a place. Every other game there drops the cars it shares (GONE), removes them and
// its game's own (with the people in them who are not players) and shows that player's copies instead: two games on
// the same save make the same parked cars, and each showed its own and the other's copy on the same spot.
// Included by vimp.cpp inside its anonymous namespace, after npcsync.h.
// Log: "traffic:" every 60 s with driven/parked/handover/matched counters.
#pragma once

namespace trafficsync {

constexpr uint8_t KIND_HELLO_TRAFFIC = 45, KIND_TRAFFIC_RELEASE = 46;
constexpr uint8_t NODE_TRAFFIC = 16;
constexpr uint8_t TRAFFIC_DRIVEN = 1, TRAFFIC_PARKED = 2;
constexpr uint16_t kLocalTrafficBase = 0x5000;

struct SharedVeh {
    Vehicle ref;
    uintptr_t ptr = 0;
    uint16_t net = 0;
    uint64_t model = 0;
    uint8_t kind = TRAFFIC_DRIVEN;  // 1 driven, 2 parked
    bool metaSent = false;
    uint64_t lastMove = 0, claimedAt = 0;
    double nextMove = 0;  // when its next pose goes (syncrates::due)
    uint16_t version = 0;
    float at[3] = {};        // where the last scan saw it, and since when it stands there
    uint64_t movedAt = 0;
    float prev[3] = {};      // at its last pose: its speed comes from the way since
    uint64_t prevT = 0;
    bool scripted = false;   // a script of ours made it: it stays ours (scripted.h)
    bool taken = false;      // handed to us by another game: ours to take away again (oneworld.h, unseen)
    uint64_t unseenSince = 0;
};

// A shared car of another player: where it stands now (step, makeRoom).
struct Spot {
    uint16_t net = 0, owner = 0;
    float pos[3] = {};
    footprint::Body body;
};

struct State {
    bool asked = false, active = false, handover = false, drivenOk = false, parkedOk = false;
    bool hits = false;  // the server tells a car's owner what another game did to it (carstate.h)
    int maxDriven = 0, maxParked = 0;
    std::map<uint16_t, SharedVeh> mine;
    std::unordered_map<uintptr_t, uint16_t> byPtr;
    std::unordered_map<uint16_t, uint8_t> remoteKind;  // net -> TRAFFIC_DRIVEN / TRAFFIC_PARKED (from NODE_TRAFFIC)
    uint16_t nextLocal = 0;
    uint64_t scanAt = 0, sumAt = 0;
    uint32_t claimed = 0, released = 0, handoversIn = 0, matchedOnEntry = 0;
    // Where another game makes the cars (npcowner.h).
    npcowner::Sharers sharers;
    std::vector<npcowner::Sharer> others;
    std::vector<npcowner::Sharer> players;  // every other player, sharing or not (npcowner::nearAny)
    std::unordered_set<uint16_t> yieldSaid;
    float myPos[3] = {};
    uint32_t leftoversGone = 0;
    uint32_t yieldedOut = 0, yieldedDeleted = 0, yieldFailed = 0, unsharedRemoved = 0, unsharedSeen = 0;
    uint32_t yieldedBySize = 0;               // of those that made way: told by their size, not by their centres
    uint32_t nowDriven = 0, nowParked = 0;    // cars whose kind changed (oneworld::kindNow)
    std::unordered_set<uintptr_t> scripted;   // a script's cars near us, not shared (counted for the log)
} g;

constexpr float kKeepMargin = 25.0f;  // a shared car is kept up to traffic_radius + 25 m from its player

inline bool active() { return g.active; }
inline bool drivenActive() { return g.active && g.drivenOk; }
inline bool parkedActive() { return g.active && g.parkedOk; }
inline bool shares(uintptr_t p) { return g.byPtr.count(p) != 0; }
inline float radius() { return g_cfg.trafficRadius; }
inline bool full() {
    // SIX M: one limit for both, as the server counts them: a car park of 200 left every car past 128 on one screen only.
    return static_cast<int>(g.mine.size()) >= g.maxDriven + g.maxParked;
}

inline void reset() {
    g.asked = g.active = g.handover = g.drivenOk = g.parkedOk = false;
    g.mine.clear();
    g.byPtr.clear();
    g.remoteKind.clear();
    g.sharers = npcowner::Sharers{};
    g.others.clear();
    g.players.clear();
    g.yieldSaid.clear();
}

// Who shares cars, and where they are: a player who owns a shared traffic or parked car lately.
inline void lookAtSharers(uint64_t now) {
    for (auto& [net, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && !rm.left && rm.owner && static_cast<int>(rm.owner) != g_myId && g.remoteKind.count(net))
            g.sharers.saw(rm.owner, now);
    g.sharers.forget(now);
    g.others.clear();
    g.players.clear();
    for (auto& [id, rm] : g_remotes) {
        if (rm.kind != ENTITY_PLAYER || id == kMirrorId || rm.stale || rm.samples.empty()) continue;
        npcowner::Sharer s;
        s.id = id;
        std::memcpy(s.pos, rm.samples.back().second.pos, sizeof s.pos);
        g.players.push_back(s);
        if (!g.sharers.is(id, now)) continue;
        g.others.push_back(s);
        if (static_cast<int>(id) < g_myId && g.yieldSaid.insert(id).second)
            logf("traffic: player %u shares cars too and has the lower id: where its area meets ours, its game makes the "
                 "cars and ours are removed", id);
    }
}

// Whether another player is near enough to a place to see or hit a car there (its traffic range and the keep margin).
bool nearOther(float x, float y, float z) {
    const float at[3] = {x, y, z};
    return npcowner::nearAny(g.players, at, g_cfg.trafficRadius + kKeepMargin);
}
// At the cap with another player in range: the game makes no more cars of its own (they could not be shared).
bool fullNearOther() {
    return g.active && full() && npcowner::nearAny(g.players, g.myPos, 2.0f * (g_cfg.trafficRadius + kKeepMargin));
}

// A place we left and another player is at (oneworld.h).
bool leftBehind(const float at[3]) { return oneworld::leftBehind(at, g.myPos, g.players); }

// Whether the cars at a place are another game's to make (npcowner.h).
bool yieldsAt(float x, float y, float z) {
    if (!g.active) return false;
    const float at[3] = {x, y, z};
    return npcowner::yields(g_myId, g.myPos, at, g.others, g_cfg.trafficRadius, kKeepMargin);
}

// A car of the game's own where another game makes the cars: the people in it who are not players, then the car.
// false: one sits in it who is a player or a script's, so it stays. The game takes it away with the frame, so it may
// still be there right after (counted as "kept" at first, and shared for one more scan).
inline bool removeCar(Vehicle v) {
    std::vector<Entity> riders;
    for (int s = -1; s < 8; ++s) {
        Entity p = pedInSeat(v, s);
        if (!p.valid() || !ENTITY::DOES_ENTITY_EXIST(p)) continue;
        bool mission = false, player = false;
        if (!npcsync::guardedMission(p, mission, player) || mission || player) return false;
        riders.push_back(p);
    }
    for (Entity p : riders) clearworld::guardedDelete(p, false);
    return clearworld::guardedDelete(v, true);
}

inline void forget(uint16_t net) { g.remoteKind.erase(net); }

// Our part of the moving cars where we are (population.h).
float makePart() { return oneworld::makeShare(g.myPos, g.others); }
// A copy of a car another game shares as traffic or parked (not a player's own car).
bool sharedCopy(uint16_t net) { return g.remoteKind.count(net) != 0; }
// The same, standing with nobody at its wheel.
bool parkedCopy(uint16_t net) {
    auto k = g.remoteKind.find(net);
    return k != g.remoteKind.end() && k->second == TRAFFIC_PARKED;
}

// One of our game's shared cars is within `m` of this place.
bool ownCarAt(const float at[3], float m) {
    for (auto& [l, sv] : g.mine)
        if (oneworld::samePlace(sv.at, at, m)) return true;
    return false;
}

// The others' shared cars that stand or roll slowly: two games' cars on one spot are told by these.
inline std::vector<Spot> spots() {
    std::vector<Spot> out;
    for (auto& [net, rm] : g_remotes) {
        if (rm.kind != ENTITY_VEHICLE || rm.left || rm.stale || rm.samples.empty() || static_cast<int>(rm.owner) == g_myId || !sharedCopy(net)) continue;
        const Pose& p = rm.samples.back().second;
        if (p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] > 9.0f) continue;
        Spot s;
        s.net = net;
        s.owner = rm.owner;
        std::memcpy(s.pos, p.pos, sizeof s.pos);
        s.body = bodyOf(p.pos, p.heading, rm.model);
        out.push_back(s);
    }
    return out;
}
// The one on this place whose car stays while ours goes (oneworld.h); null: ours stays.
inline const Spot* theirs(const std::vector<Spot>& all, Vehicle ours, uint64_t model, const float at[3], bool claimed) {
    footprint::Body b;
    bool have = false;
    for (const Spot& s : all) {
        if (!oneworld::theirsStays(claimed, g_myId, s.owner)) continue;
        if (oneworld::samePlace(s.pos, at, oneworld::kSameCarM)) return &s;
        const float dx = s.pos[0] - at[0], dy = s.pos[1] - at[1];
        if (!s.body.size.known || dx * dx + dy * dy > footprint::kReachM * footprint::kReachM) continue;
        if (!have) {
            have = true;
            b = bodyOf(at, ENTITY::GET_ENTITY_HEADING(ours), model ? model : modelOf(ours));
        }
        if (footprint::sameSpot(b, s.body)) {
            ++g.yieldedBySize;
            return &s;
        }
    }
    return nullptr;
}

inline void onNode(uint16_t net, const std::vector<uint8_t>& d) {
    if (!d.empty() && (d[0] == TRAFFIC_DRIVEN || d[0] == TRAFFIC_PARKED)) g.remoteKind[net] = d[0];
}

inline void hello() {
    reset();
    if (g_cfg.trafficSync || g_cfg.parkedSync) {
        g.asked = true;
        sendBlob(KIND_HELLO_TRAFFIC, {});
    }
}

// Before a copy of another game's shared car is made at `at`: our own game's car on that very spot goes, and only that
// one (CLEAR_AREA took every car within 4 m, ours that the others saw too: 275 times in one session). false: ours
// stays there (we shared it and have the lower id, or a player is in it): the copy waits, its owner takes it away.
bool makeRoom(uint16_t owner, const float at[3], float heading, uint64_t model) {
    if (population::g.posAt < 0) return true;
    bool still = false;
    const footprint::Body theirBody = bodyOf(at, heading, model);
    std::unordered_set<uintptr_t> keep;
    for (auto& [_, mv] : g_myVehicles)
        if (uintptr_t p = resolveEntity(&mv.veh)) keep.insert(p);
    for (auto& [_, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && rm.spawned)
            if (uintptr_t p = resolveEntity(&rm.ped)) keep.insert(p);
    for (uintptr_t ptr : poolEntries(2)) {
        float c[3] = {};
        if (keep.count(ptr) || !population::entityPos(ptr, c[0], c[1], c[2])) continue;
        Entity ref;
        const bool centre = oneworld::samePlace(c, at, oneworld::kSameCarM);
        if (!centre) {
            const float dx = c[0] - at[0], dy = c[1] - at[1];
            if (!theirBody.size.known || dx * dx + dy * dy > footprint::kReachM * footprint::kReachM) continue;
            if (!clearworld::refOf(ptr, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
            if (!footprint::sameSpot(bodyOf(c, ENTITY::GET_ENTITY_HEADING(ref), modelOf(ref)), theirBody)) continue;
        }
        auto b = g.byPtr.find(ptr);
        if (!oneworld::theirsStays(b != g.byPtr.end(), g_myId, owner)) return false;
        bool mission = false;
        if (centre && !clearworld::refOf(ptr, ref)) return false;
        if (!npcsync::guardedCarMission(ref, mission) || mission || !removeCar(ref)) {
            ++g.yieldFailed;
            return false;
        }
        ++g.yieldedDeleted;
        if (!centre) ++g.yieldedBySize;
        still = still || ENTITY::DOES_ENTITY_EXIST(ref);
        if (b == g.byPtr.end()) continue;
        auto it = g.mine.find(b->second);
        g.byPtr.erase(b);
        if (it == g.mine.end()) continue;
        if (it->second.net) {
            Item gi;
            gi.kind = ITEM_GONE;
            gi.net = it->second.net;
            g_relSend.push(gi);
        }
        g.mine.erase(it);
    }
    return !still;
}

inline bool onBlob(uint8_t kind, const std::vector<uint8_t>& b) {
    if (kind != KIND_HELLO_TRAFFIC) return false;
    if (b.size() < 3) return true;
    g.maxDriven = std::min<int>(b[0], 255);  // SIX M: the server's cap (a byte), was held at 48 here
    g.maxParked = std::min<int>(b[1], 255);
    g.handover = (b[2] & 1) != 0;
    g.hits = (b[2] & 4) != 0;
    g.parkedOk = g.maxParked > 0 && (b[2] & 2) != 0;
    g.drivenOk = g.maxDriven > 0;
    g.active = g.asked && (g.drivenOk || g.parkedOk);
    if (g.active)
        logf("traffic: server shares traffic (up to %d driven, %d parked, handover %d)", g.maxDriven, g.maxParked, (int)g.handover);
    return true;
}

inline bool onEntity(uint16_t net, uint16_t local) {
    if (local < kLocalTrafficBase || local >= kLocalTrafficBase + 0x2000) return false;
    auto it = g.mine.find(local);
    if (it == g.mine.end()) {
        Item g_item;
        g_item.kind = ITEM_GONE;
        g_item.net = net;
        g_relSend.push(g_item);
        return true;
    }
    it->second.net = net;
    return true;
}

// We got into a car we share as traffic or parked: it becomes our own car (the caller claims it). Its traffic share
// goes first (GONE), or the others saw it twice: the traffic copy, standing still, and our car's copy driving off.
void takenByUs(Vehicle v) {
    if (!g.active || !ENTITY::DOES_ENTITY_EXIST(v)) return;
    uintptr_t ptr = resolveEntity(&v);
    auto b = g.byPtr.find(ptr);
    if (!ptr || b == g.byPtr.end()) return;
    auto it = g.mine.find(b->second);
    g.byPtr.erase(b);
    if (it == g.mine.end()) return;
    if (it->second.net) {
        Item gi;
        gi.kind = ITEM_GONE;
        gi.net = it->second.net;
        g_relSend.push(gi);
    }
    logf("traffic: we got into %s car %u we shared: it is our own car now",
         it->second.kind == TRAFFIC_PARKED ? "parked" : "driven", it->second.net);
    g.mine.erase(it);
}

// S16: Server handed a traffic vehicle to us via KIND_OWNER, or took one of ours away. With no handover a shared
// traffic or parked car changes hands only when a player takes it (or the server keeps it when its owner left): it is
// no game's traffic any more, and its new owner does not share cars because of it (lookAtSharers).
inline bool onOwner(uint16_t net, uint16_t owner) {
    if (!g.handover) g.remoteKind.erase(net);
    if (static_cast<int>(owner) == g_myId) {
        if (!g.handover) return false;
        auto rk = g.remoteKind.find(net);
        if (rk == g.remoteKind.end()) return false;  // not a traffic/parked entity (e.g. a player vehicle)
        auto it = g_remotes.find(net);
        if (it == g_remotes.end() || it->second.kind != ENTITY_VEHICLE || !it->second.spawned || !ENTITY::DOES_ENTITY_EXIST(it->second.ped))
            return false;
        // If our local player is sitting in this car (e.g. entered a parked car), let normal onOwner promote it to g_myVehicles.
        Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && PED::IS_PED_IN_VEHICLE(me, it->second.ped, FALSE, FALSE, FALSE)) return false;
        uintptr_t ptr = resolveEntity(&it->second.ped);
        if (!ptr || g.byPtr.count(ptr)) return true;
        uint16_t local = static_cast<uint16_t>(kLocalTrafficBase + g.nextLocal);
        g.nextLocal = static_cast<uint16_t>((g.nextLocal + 1) % 0x1FFF);
        SharedVeh& sv = g.mine[local];
        sv.ref = it->second.ped;
        sv.ptr = ptr;
        sv.net = net;
        sv.model = it->second.model;
        sv.kind = rk->second;
        sv.metaSent = true;
        sv.claimedAt = nowMs();
        sv.scripted = scripted::made(ptr, sv.ref);
        sv.taken = !sv.scripted;
        ENTITY::SET_ENTITY_INVINCIBLE(sv.ref, FALSE);
        ENTITY::SET_ENTITY_COLLISION(sv.ref, TRUE, TRUE, FALSE);
        g.byPtr[ptr] = local;
        g_remotes.erase(it);  // prevent trySpawn from creating a duplicate copy
        ++g.handoversIn;
        if (!sv.scripted && !letGo(sv.ref, true)) logf("traffic: car %u is ours now, but could not be given back to the game", net);
        return true;
    }
    for (auto it = g.mine.begin(); it != g.mine.end(); ++it) {
        if (it->second.net == net) {
            if (ENTITY::DOES_ENTITY_EXIST(it->second.ref)) {
                uint64_t now = nowMs();
                Remote& rm = g_remotes[net];
                rm.kind = ENTITY_VEHICLE;
                rm.owner = owner;
                rm.ped = it->second.ref;
                rm.spawned = true;
                rm.model = rm.spawnedModel = it->second.model;
                rm.haveInfo = true;
                rm.left = false;
                rm.firstSeen = rm.lastSeen = now;
                rm.carPlaced = true;
                rm.carPrevT = 0;
                rm.carBoat = -1;
                rm.carAirSince = 0;
            }
            g.byPtr.erase(it->second.ptr);
            g.mine.erase(it);
            return true;
        }
    }
    return false;
}

inline bool guardedIsMissionVeh(Entity ref, bool& out) {
    __try {
        out = vh::invoke<BOOL>(0xB24B442EEC7E6F09ull, ref) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// S15: Match a local ambient parked car the player is entering against a known remote parked vehicle (same model within 4 m).
// Replaces any unentered duplicate remote copy with `v` so subsequent frames recognize `rm.ped == v` and handover promotes `v`.
// Only a car shared as parked (NODE_TRAFFIC) that no player sits in: another player's car of the same model close by
// (two cars that crash, a derby where everyone has the same one) is theirs, and taking it wrecks it for them.
// The caller never passes a vehicle of our own (g_myVehicles).
inline bool remoteHasPlayer(uint16_t net) {
    for (const auto& [_, p] : g_remotes)
        if (p.kind == ENTITY_PLAYER && p.vehNet == net) return true;
    return false;
}

inline uint16_t matchParkedOnEntry(Vehicle v) {
    if (!parkedActive() || !ENTITY::DOES_ENTITY_EXIST(v)) return 0;
    uint64_t mod = modelOf(v);
    Vector3 at = ENTITY::GET_ENTITY_COORDS(v, FALSE);
    const float r2 = 4.0f * 4.0f;
    for (auto& [net, rm] : g_remotes) {
        if (rm.kind != ENTITY_VEHICLE || rm.model != mod || rm.samples.empty()) continue;
        auto kind = g.remoteKind.find(net);
        if (kind == g.remoteKind.end() || kind->second != TRAFFIC_PARKED || remoteHasPlayer(net)) continue;
        const Pose& p = rm.samples.back().second;
        float dx = p.pos[0] - at.x, dy = p.pos[1] - at.y, dz = p.pos[2] - at.z;
        if (dx * dx + dy * dy + dz * dz <= r2) {
            if (rm.spawned && rm.ped != v) deletePed(rm);
            rm.ped = v;
            rm.spawned = true;
            rm.spawnedModel = mod;
            rm.haveInfo = true;
            rm.carPlaced = true;
            ++g.matchedOnEntry;
            return net;
        }
    }
    return 0;
}

inline void step(Ped me, uint64_t now) {
    if (!g.active || g_myId < 0 || !me.valid()) return;
    if (now - g.sumAt >= 60000) {
        int driven = 0, parked = 0;
        for (auto& [_, sv] : g.mine) ++(sv.kind == TRAFFIC_PARKED ? parked : driven);
        if (g.sumAt && (driven || parked || g.claimed || g.released || g.handoversIn || g.matchedOnEntry))
            logf("traffic: sharing %d driven, %d parked (claimed %u, released %u, handoverIn %u, matched %u)",
                 driven, parked, g.claimed, g.released, g.handoversIn, g.matchedOnEntry);
        if (!g.players.empty() || g.unsharedRemoved)
            logf("traffic: %zu other players in the world; the game's own cars near one that we could not share: %u seen "
                 "(scans), %u removed (else they would stand on our screen only)", g.players.size(), g.unsharedSeen, g.unsharedRemoved);
        g.unsharedRemoved = g.unsharedSeen = 0;
        if (g.leftoversGone) logf("traffic: %u cars other games left to us went, out of everyone's sight", g.leftoversGone);
        g.leftoversGone = 0;
        if (g.yieldedOut || g.yieldedDeleted || g.yieldFailed || g.nowDriven || g.nowParked || !g.scripted.empty())
            logf("traffic: one car a spot: %u of ours we shared and %u of the game's own made way for another player's, %u kept (a "
                 "player or a script's person in it) (%zu sharing players near); %u now driven, %u now parked; %zu of a script's not shared",
                 g.yieldedOut, g.yieldedDeleted, g.yieldFailed, g.others.size(), g.nowDriven, g.nowParked, g.scripted.size());
        if (g.yieldedBySize) logf("traffic: %u of those stood on the same spot with their centres apart (another model)", g.yieldedBySize);
        g.yieldedBySize = 0;
        g.yieldedOut = g.yieldedDeleted = g.yieldFailed = g.nowDriven = g.nowParked = 0;
        g.scripted.clear();
        g.sumAt = now;
    }
    if (population::g.posAt < 0) return;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    if (now - g.scanAt >= 500) {
        g.scanAt = now;
        lookAtSharers(now);
        g.myPos[0] = at.x;
        g.myPos[1] = at.y;
        g.myPos[2] = at.z;
        const std::vector<Spot> theirCars = spots();
        const float out2 = (g_cfg.trafficRadius + 25.f) * (g_cfg.trafficRadius + 25.f);
        int pool = 0, plenty = population::nearCount(2, at, 150.f, pool);
        for (auto it = g.mine.begin(); it != g.mine.end();) {
            auto& sv = it->second;
            float x = 0, y = 0, z = 0;
            bool same = resolveEntity(&sv.ref) == sv.ptr && ENTITY::DOES_ENTITY_EXIST(sv.ref);
            // SIX M: nothing is removed. One of ours stays shared while it is in our range or another player can see
            // it; where another game makes the cars it stays too (shared, so both screens show it).
            bool inReach = same && population::entityPos(sv.ptr, x, y, z) &&
                           ((x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z) <= out2 || nearOther(x, y, z));
            if (inReach && sv.scripted) inReach = scripted::within(std::array<float, 3>{x, y, z}.data(), g.myPos, scripted::kKeepM);
            bool unanswered = !sv.net && now - sv.claimedAt > 10000;
            if (!same || !inReach || unanswered) {
                if (sv.net) {
                    // Out of our reach, or taken away by our game far behind us: the player still near it goes on with it.
                    if (!unanswered && !sv.scripted && g.handover && (same ? !inReach : leftBehind(sv.at))) {
                        std::vector<uint8_t> b(2);
                        std::memcpy(b.data(), &sv.net, 2);
                        sendBlob(KIND_TRAFFIC_RELEASE, b);
                    } else {
                        Item gi;
                        gi.kind = ITEM_GONE;
                        gi.net = sv.net;
                        g_relSend.push(gi);
                    }
                    ++g.released;
                }
                g.byPtr.erase(sv.ptr);
                it = g.mine.erase(it);
            } else {
                const float pos[3] = {x, y, z};
                float moved = std::sqrt((x - sv.at[0]) * (x - sv.at[0]) + (y - sv.at[1]) * (y - sv.at[1]) + (z - sv.at[2]) * (z - sv.at[2]));
                if (!sv.movedAt) moved = 0;
                if (!sv.movedAt || moved > oneworld::kMovedM) sv.movedAt = now;
                std::memcpy(sv.at, pos, sizeof sv.at);
                // One handed to us that nobody can see any more goes while there are plenty (oneworld.h, unseen).
                if (sv.taken && plenty > oneworld::kPlentyCars) {
                    bool script = false;
                    if (!oneworld::unseen(pos, g.myPos, g.players, ENTITY::IS_ENTITY_ON_SCREEN(sv.ref) != 0)) sv.unseenSince = 0;
                    else if (!sv.unseenSince) sv.unseenSince = now;
                    else if (now - sv.unseenSince >= oneworld::kUnseenMs &&
                             clearworld::guardedBool(0xB24B442EEC7E6F09ull, sv.ref, script) && !script && removeCar(sv.ref)) {
                        if (sv.net) {
                            Item gi;
                            gi.kind = ITEM_GONE;
                            gi.net = sv.net;
                            g_relSend.push(gi);
                        }
                        --plenty;
                        ++g.leftoversGone;
                        g.byPtr.erase(sv.ptr);
                        it = g.mine.erase(it);
                        continue;
                    }
                }
                // Another player's car on the same spot, shared too, and theirs stays: ours goes.
                if (!sv.scripted && moved < 1.5f && theirs(theirCars, sv.ref, sv.model, pos, true)) {
                    if (removeCar(sv.ref)) {
                        if (sv.net) {
                            Item gi;
                            gi.kind = ITEM_GONE;
                            gi.net = sv.net;
                            g_relSend.push(gi);
                        }
                        ++g.yieldedOut;
                        g.byPtr.erase(sv.ptr);
                        it = g.mine.erase(it);
                        continue;
                    }
                    ++g.yieldFailed;
                }
                Entity atWheel = pedInSeat(sv.ref, -1);
                const uint8_t kindIs = oneworld::kindNow(sv.kind, atWheel.valid() && ENTITY::DOES_ENTITY_EXIST(atWheel), moved, now - sv.movedAt);
                if (kindIs != sv.kind) {
                    ++(kindIs == TRAFFIC_DRIVEN ? g.nowDriven : g.nowParked);
                    sv.kind = kindIs;
                    if (sv.metaSent) {
                        Item tm;
                        tm.kind = ITEM_NODE;
                        tm.net = sv.net;
                        tm.node = NODE_TRAFFIC;
                        tm.version = ++sv.version;
                        tm.data = {sv.kind, 0, 0};
                        g_relSend.push(tm);
                    }
                }
                ++it;
            }
        }
        int driven = 0, parked = 0;
        for (auto& [_, sv] : g.mine) ++(sv.kind == TRAFFIC_PARKED ? parked : driven);
        std::unordered_set<uintptr_t> skip;
        for (auto& [_, mv] : g_myVehicles)
            if (ENTITY::DOES_ENTITY_EXIST(mv.veh))
                if (uintptr_t p = resolveEntity(&mv.veh)) skip.insert(p);
        for (auto& [_, rm] : g_remotes)
            if (rm.kind == ENTITY_VEHICLE && rm.spawned && ENTITY::DOES_ENTITY_EXIST(rm.ped))
                if (uintptr_t p = resolveEntity(&rm.ped)) skip.insert(p);
        if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) {
            Entity v = vh::invoke<Entity>(0xE5D157829F6B52FEull, me, FALSE);  // GET_VEHICLE_PED_IS_USING
            if (v.valid())
                if (uintptr_t p = resolveEntity(&v)) skip.insert(p);
        }
        const float r2 = g_cfg.trafficRadius * g_cfg.trafficRadius;
        // The game's own cars within our range, and any further off that another player is near; nearest first, so
        // the cap keeps the cars closest to us and anything removed is the furthest.
        struct Near { float d2; uintptr_t ptr; float x, y, z; };
        std::vector<Near> cand;
        for (uintptr_t ptr : poolEntries(2)) {
            if (skip.count(ptr) || g.byPtr.count(ptr)) continue;
            float x = 0, y = 0, z = 0;
            if (!population::entityPos(ptr, x, y, z)) continue;
            float d2 = (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z);
            if (d2 > r2 && !nearOther(x, y, z)) continue;
            cand.push_back({d2, ptr, x, y, z});
        }
        std::sort(cand.begin(), cand.end(), [](const Near& a, const Near& b) { return a.d2 < b.d2; });
        for (const Near& n : cand) {
            const uintptr_t ptr = n.ptr;
            const float x = n.x, y = n.y, z = n.z;
            if (!newcars::refsFree(pending::kShareSpare, "sharing more cars")) break;
            Entity ref;
            if (!clearworld::refOf(ptr, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
            bool isMission = false;
            const float pos[3] = {x, y, z};
            const bool known = guardedIsMissionVeh(ref, isMission);
            const bool script = known && isMission && scripted::within(pos, g.myPos, scripted::kReachM) && scripted::is(ptr, now);
            if (!known || (isMission && !script)) {
                g.scripted.insert(ptr);
                continue;
            }
            if (!script && theirs(theirCars, ref, 0, pos, false)) {  // another player's car is on this spot already: ours goes
                if (removeCar(ref)) {
                    ++g.yieldedDeleted;
                    continue;
                }
                ++g.yieldFailed;
            }
            Entity driver = pedInSeat(ref, -1);
            bool hasDriver = driver.valid() && ENTITY::DOES_ENTITY_EXIST(driver);
            uint8_t k = hasDriver ? TRAFFIC_DRIVEN : TRAFFIC_PARKED;
            const bool kindOn = k == TRAFFIC_DRIVEN ? g.drivenOk : g.parkedOk;
            const bool capped = driven + parked >= g.maxDriven + g.maxParked;
            if (!kindOn) continue;  // this kind is not shared on this server at all
            if (capped) {
                // SIX M: nothing is removed. At the cap it stays the game's own (counted when another player is near).
                if (nearOther(x, y, z)) ++g.unsharedSeen;
                continue;
            }
            uint16_t local = static_cast<uint16_t>(kLocalTrafficBase + g.nextLocal);
            g.nextLocal = static_cast<uint16_t>((g.nextLocal + 1) % 0x1FFF);
            SharedVeh& sv = g.mine[local];
            sv.ref = ref;
            sv.ptr = ptr;
            sv.model = modelOf(ref);
            sv.kind = k;
            sv.claimedAt = now;
            sv.scripted = script;
            if (script) scripted::g_made[ptr] = ref;
            if (script && ++scripted::g_cars <= 60) logf("scripted: car 0x%016llX of a script of ours is shared (%d so far)", (unsigned long long)sv.model, scripted::g_cars);
            g.byPtr[ptr] = local;
            ++g.claimed;
            if (k == TRAFFIC_DRIVEN) ++driven; else ++parked;
            Item c;
            c.kind = ITEM_CLAIM;
            c.local = local;
            c.entityKind = ENTITY_VEHICLE;
            g_relSend.push(c);
        }
    }
    // Emit poses (driven at 10 Hz or the server's vimp_traffic_hz, parked at 1 Hz).
    for (auto& [local, sv] : g.mine) {
        if (!sv.net || !ENTITY::DOES_ENTITY_EXIST(sv.ref)) continue;
        double every = sv.kind == TRAFFIC_PARKED ? 1000.0 : g_rates.everyMs(syncrates::kTraffic);
        if (!syncrates::due(sv.nextMove, now, every)) continue;
        sv.lastMove = now;
        if (!sv.metaSent) {
            Item app;
            app.kind = ITEM_NODE;
            app.net = sv.net;
            app.node = NODE_APPEARANCE;
            app.version = ++sv.version;
            app.data.assign(16, 0);
            std::memcpy(app.data.data(), &sv.model, 8);
            g_relSend.push(app);
            Item tm;
            tm.kind = ITEM_NODE;
            tm.net = sv.net;
            tm.node = NODE_TRAFFIC;
            tm.version = ++sv.version;
            tm.data = {sv.kind, 0, 0};
            g_relSend.push(tm);
            sv.metaSent = true;
        }
        Vector3 c = ENTITY::GET_ENTITY_COORDS(sv.ref, FALSE);
        Pose p;
        p.pos[0] = c.x; p.pos[1] = c.y; p.pos[2] = c.z;
        p.heading = ENTITY::GET_ENTITY_HEADING(sv.ref);
        p.flags = 1 << 5;
        // Its lean and speed too, as a player's own car sends them (vimp.cpp): without a speed the copies stood still
        // between two poses and jumped to the next one.
        Vector3 r = vh::invoke<Vector3>(0x3CD34B701F635079ull, sv.ref, 2);  // GET_ENTITY_ROTATION
        p.rot[0] = r.x;
        p.rot[1] = r.y;
        const uint64_t simT = g_sim.at(now);  // simclock.h
        if (sv.kind == TRAFFIC_DRIVEN && sv.prevT && simT > sv.prevT && simT - sv.prevT < 500) {
            const float dt = static_cast<float>(simT - sv.prevT) / 1000.0f;
            for (int k = 0; k < 3; ++k) p.vel[k] = (p.pos[k] - sv.prev[k]) / dt;
            if (p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] > 100.f * 100.f) p.vel[0] = p.vel[1] = p.vel[2] = 0;
        }
        std::memcpy(sv.prev, p.pos, sizeof sv.prev);
        sv.prevT = simT;
        Writer w(MOVE);
        w.put<uint16_t>(sv.net);
        w.put<uint32_t>(++g_seq);
        w.put<uint32_t>(sharedNow(now));
        w.pose(p);
        sendMsg(w);
    }
}

}  // namespace trafficsync
