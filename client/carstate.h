// SIX M: every shared car looks the same in every game: damage, fire, wrecks, paint, police lights.
// VI:MP sent a car's state (vehsync.h, NODE_VEHSTATE) only for the cars a player had driven. The game's own cars, on
// the road and parked, had none: one burning on one screen was whole on the other, in another colour.
//
// Ours: each car our game shares as traffic or parked sends its state too, when it changes.
// Theirs: a copy shows its owner's state (vsync::copies). What our player, our car or a blast here does to it goes to
// the owner (KIND_CAR_HIT -> KIND_CAR_HURT), whose car takes the worse of both, so both end the same. Damage a copy
// got here by itself (it bumped into something) is nobody's and is put right again.
// Not shared: the shape of a dent. This game has no function that reads or sets it.
// Log: "cars:" lines. Included by vimp.cpp inside its namespace, after trafficsync.h.
#pragma once

namespace carstate {

constexpr uint8_t KIND_CAR_HIT = 61, KIND_CAR_HURT = 62;
constexpr uint64_t kDamagedBy = 0xEEBC537984918413ull;  // HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY
constexpr uint64_t kClearDamager = 0xB23102F044E65382ull;  // CLEAR_ENTITY_LAST_DAMAGE_ENTITY

struct Ours {
    uint64_t fullAt = 0;
    int blowUps = 0;  // blown up in another game and still whole here: tried again so often
};
struct Theirs {
    uint64_t toldAt = 0, healAt = 0, oursAt = 0, oddAt = 0;
    int told = 0, heals = 0;
    uint8_t want[vehstate::kParts] = {};  // what the heals are for
};
std::map<uint16_t, Ours> g_ours;
std::map<uint16_t, Theirs> g_theirs;
uint16_t g_oursNext = 0, g_theirsNext = 0;
uint64_t g_at = 0, g_sumAt = 0;
bool g_off = false;
uint32_t g_sent = 0, g_told = 0, g_taken = 0, g_healed = 0, g_putOut = 0;

void reset() {
    g_ours.clear();
    g_theirs.clear();
}

bool askBurning(Vehicle v, bool& on) {
    __try {
        on = vh::invoke<BOOL>(vsync::kOnFireNow, v) != FALSE;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool askHealth(Vehicle v, uint8_t& body, uint8_t& engine) {
    __try {
        body = vehstate::health(vh::invoke<float>(0x81CC3E91BDEEC47Aull, v));    // GET_VEHICLE_BODY_HEALTH
        engine = vehstate::health(vh::invoke<float>(0xBC4DDF7E6F240053ull, v));  // GET_VEHICLE_ENGINE_HEALTH
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool askSiren(Vehicle v, bool& on, bool& sound) {
    __try {
        on = vh::invoke<BOOL>(0x2BD8340A7E0612F6ull, v) != FALSE;     // IS_VEHICLE_SIREN_ON
        sound = vh::invoke<BOOL>(0xC32047AEEAF9E21Bull, v) != FALSE;  // IS_VEHICLE_SIREN_AUDIO_ON
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool askDamagedBy(Vehicle v, Entity who, bool& yes) {
    __try {
        yes = who.valid() && vh::invoke<BOOL>(kDamagedBy, v, who, TRUE, TRUE) != FALSE;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool forgetDamager(Vehicle v) {
    __try {
        vh::invoke<void>(kClearDamager, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool fire(Vehicle v, bool on) {
    __try {
        if (on) vh::invoke<void>(vsync::kStartFire, v, vsync::kFireIntensity, -1, 0);
        else vh::invoke<void>(vsync::kStopFire, v, FALSE, FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void off(const char* what) {
    g_off = true;
    logf("cars: damage sharing off: %s failed (guarded)", what);
}

// All of one of our cars. What cannot be read stays as last said. Not sent for these: the horn, the radio, the engine
// and the locks (a copy locked as the game's own cars are could not be broken into).
bool readAll(Vehicle v, vehstate::State& st) {
    uint8_t parts[vehstate::kParts];
    if (vsync::readParts(v, parts, st.parts[vehstate::kWindows])) std::memcpy(st.parts, parts, sizeof st.parts);
    uint32_t preset = 0, pri = 0, sec = 0;
    if (!st.preset && vsync::readPreset(v, preset)) st.preset = preset;  // one handed to us keeps its maker's
    if (vsync::readPaint(v, pri, sec)) st.paintPri = pri, st.paintSec = sec;
    st.flags = st.flags2 = st.flags3 = 0;
    st.radioStation = 0;
    bool a = false, b = false;
    if (vsync::readLights(v, a, b))
        st.flags |= vehstate::kLightsKnown | (a ? vehstate::kLights : 0) | (b ? vehstate::kHighBeams : 0);
    if (g_cfg.vehWreck && !vsync::g_wreckBroken && vsync::isWreck(v, a) && a) st.flags2 |= vehstate::kWrecked;
    if (!askSiren(v, a, b)) return off("reading a siren"), false;
    if (a) st.flags |= vehstate::kSiren;
    if (b) st.flags2 |= vehstate::kSirenAudio;
    if (!askBurning(v, a)) return off("IS_ENTITY_ON_FIRE"), false;
    if (a) st.flags3 |= vehstate::kOnFire;
    float dirt = 0.f;
    if (vsync::readDirt(v, dirt)) st.dirt = static_cast<uint8_t>(dirt * vehstate::kDirtSteps + 0.5f);
    st.flags2 |= vehstate::kBodyKnown;
    return true;
}

// Goes round the map from the key after `from`; f false: enough for now. Returns the last key done.
template <typename M, typename F> uint16_t round(M& m, uint16_t from, F f) {
    auto it = m.upper_bound(from);
    uint16_t last = from;
    for (size_t n = m.size(); n > 0; --n) {
        if (it == m.end()) it = m.begin();
        if (!f(it->first, it->second)) break;
        last = it->first;
        ++it;
    }
    return last;
}

// The cars our game shares: a short look (health, fire) at up to 64 a time, all of it for up to 8.
void ours(uint64_t now) {
    int looks = 64, reads = 8;
    g_oursNext = round(trafficsync::g.mine, g_oursNext, [&](uint16_t, trafficsync::SharedVeh& sv) {
        if (!sv.net || !sv.metaSent) return true;
        if (g_off || looks <= 0 || reads <= 0) return false;
        if (!ENTITY::DOES_ENTITY_EXIST(sv.ref)) return true;
        Ours& o = g_ours[sv.net];
        vsync::Known& k = vsync::g_known[sv.net];
        if (o.fullAt && now - o.fullAt < 6000) {
            --looks;
            uint8_t body = 250, engine = 250;
            bool burning = false;
            if (!askHealth(sv.ref, body, engine)) return off("reading a car's health"), false;
            if (!askBurning(sv.ref, burning)) return off("IS_ENTITY_ON_FIRE"), false;
            const bool same = std::abs(body - k.st.parts[vehstate::kBody]) < 8 && std::abs(engine - k.st.parts[vehstate::kEngine]) < 8 &&
                              burning == ((k.st.flags3 & vehstate::kOnFire) != 0);
            if (same) return true;
        }
        --reads;
        o.fullAt = now;
        vehstate::State st = k.st;
        if (g_cfg.carProbe && !k.sentAt) vsync::probeLook(sv.net, sv.ref, sv.model);
        if (!readAll(sv.ref, st)) return false;
        if (!k.any || !k.sentAt || vehstate::differs(st, k.st)) {
            const bool worse = vehstate::isWorse(st.parts, k.st.parts) || ((st.flags3 & ~k.st.flags3) & vehstate::kOnFire) ||
                               ((st.flags2 & ~k.st.flags2) & vehstate::kWrecked);
            if (worse && (++g_taken, g_sent < 40 || !(g_sent & 15)))
                logf("cars: ours (%u) sent: %s%s%s", sv.net, vsync::partsText(st).c_str(), (st.flags3 & vehstate::kOnFire) ? ", on fire" : "",
                     (st.flags2 & vehstate::kWrecked) ? ", wrecked" : "");
            vsync::send(sv.net, k, st);
            ++g_sent;
        }
        return true;
    });
}

// Blown up in another player's game. A parked car the game keeps asleep did not take it (22-12-2026): looked at again
// until it is a wreck, and the last try takes its engine's life, which wrecks any car.
bool killEngine(Vehicle v) {
    __try {
        vh::invoke<void>(0x74B9AB107423A466ull, v, 0.f);  // SET_VEHICLE_ENGINE_HEALTH: under 0.8 it burns and is dead
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void blowUps() {
    for (auto& [net, o] : g_ours) {
        if (o.blowUps <= 0) continue;
        for (auto& [l, sv] : trafficsync::g.mine) {
            if (sv.net != net) continue;
            bool dead = false;
            if (!ENTITY::DOES_ENTITY_EXIST(sv.ref) || !vsync::isWreck(sv.ref, dead) || dead) {
                o.blowUps = 0;
                o.fullAt = 0;
                break;
            }
            const bool last = --o.blowUps == 0;
            if (!(last ? killEngine(sv.ref) : vsync::blowUp(sv.ref, false))) return off("EXPLODE_VEHICLE");
            o.fullAt = 0;
            if (last) logf("cars: ours (%u) did not blow up as told: its engine was", net);
            break;
        }
    }
}

void tell(uint16_t net, const vehstate::CarHit& h) {
    std::vector<uint8_t> b(2);
    std::memcpy(b.data(), &net, 2);
    b.insert(b.end(), h.parts, h.parts + vehstate::kParts);
    b.push_back(h.flags);
    sendBlob(KIND_CAR_HIT, b);
    ++g_told;
}

// The copies of the others' cars: what was done to them here.
void theirs(Ped me, uint64_t now) {
    const Vehicle myCar = vh::invoke<Entity>(0xE5D157829F6B52FEull, me, FALSE);  // GET_VEHICLE_PED_IS_USING
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    int looks = 48, reads = 4;
    g_theirsNext = round(vsync::g_copies, g_theirsNext, [&](uint16_t net, vsync::Copy& c) {
        if (g_off || looks <= 0) return false;
        auto f = g_remotes.find(net);
        auto k = vsync::g_known.find(net);
        if (f == g_remotes.end() || !f->second.spawned || f->second.stale || !(f->second.ped == c.v) ||
            now - c.since < 3000 || !ENTITY::DOES_ENTITY_EXIST(c.v))
            return true;
        --looks;
        static const vehstate::State kWhole;  // its owner has not said yet: as new
        const bool known = k != vsync::g_known.end() && k->second.any;
        const vehstate::State& st = known ? k->second.st : kWhole;
        Theirs& t = g_theirs[net];
        bool byMe = false, byCar = false, dead = false, burning = false;
        if (!askDamagedBy(c.v, me, byMe) || !askDamagedBy(c.v, myCar, byCar)) return off("HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY"), false;
        if (!vsync::isWreck(c.v, dead) || !askBurning(c.v, burning)) return off("reading a copy's fire"), false;
        const bool wreckHere = dead && !(st.flags2 & vehstate::kWrecked) && !c.wrecked;
        const bool fireHere = burning && !dead && !(st.flags3 & vehstate::kOnFire) && !c.fireLit;
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(c.v, FALSE);
        const bool near60 = (p.x - at.x) * (p.x - at.x) + (p.y - at.y) * (p.y - at.y) < 60.f * 60.f;
        const bool blast = boom::oursNear(p, 15.f, now);
        if (byMe || byCar || blast) t.oursAt = now;
        const bool oursLately = t.oursAt && now - t.oursAt < 8000;
        if (!wreckHere && !fireHere) t.oddAt = 0;
        else if (!oursLately) {
            // Not ours: the game it came from says what came of it. If none does, this copy goes back to its owner's.
            if (!t.oddAt) t.oddAt = now;
            if (now - t.oddAt < 3000) return true;
            t.oddAt = 0;
            ++g_putOut;
            if (wreckHere) {
                logf("cars: vehicle %u blew up here only: made again as its owner's", net);
                deletePed(f->second);
                f->second.nextSpawnTry = now;
            } else if (!fire(c.v, false)) return off("STOP_ENTITY_FIRE"), false;
            return true;
        }
        if (byMe || byCar || blast || wreckHere || fireHere) {
            if (now - t.toldAt < 700) return true;
            vehstate::CarHit h;
            uint8_t read[vehstate::kParts];
            if (!c.baseKnown) return true;  // its owner's state is just being put on it
            if (!vsync::readParts(c.v, read, st.parts[vehstate::kWindows])) return true;
            vehstate::sinceBase(read, c.base, st.parts, h.parts);
            h.flags = (wreckHere ? vehstate::kHitWreck : 0) | (fireHere ? vehstate::kHitFire : 0);
            const bool worse = vehstate::isWorse(h.parts, st.parts);
            if ((byMe || byCar) && !forgetDamager(c.v)) return off("CLEAR_ENTITY_LAST_DAMAGE_ENTITY"), false;
            if (!worse && !h.flags) return true;
            if (!byMe && !byCar && !wreckHere && !fireHere && reads-- <= 0) return true;
            if (now - t.toldAt > 20000) t.told = 0;
            t.toldAt = now;
            ++t.told;
            if (trafficsync::g.hits && t.told <= 4) {
                if (g_told < 40 || !(g_told & 15))
                    logf("cars: vehicle %u was hit here (%s%s%s): told to its owner #%u: body %u engine %u, tyres 0x%02X%s%s", net,
                         byMe ? "by us" : "", byCar ? " by our car" : "", byMe || byCar ? "" : "by a fire or a blast", f->second.owner,
                         h.parts[vehstate::kBody], h.parts[vehstate::kEngine], h.parts[vehstate::kTyres], fireHere ? ", on fire" : "",
                         wreckHere ? ", wrecked" : "");
                tell(net, h);
                return true;
            }
            // Its owner does not take it (another player's rule, or an older server): the copy goes back to its owner's.
            if (fireHere && !fire(c.v, false)) return off("STOP_ENTITY_FIRE"), false;
            if (wreckHere && t.told > 4) {
                logf("cars: vehicle %u blew up here only: made again as its owner's", net);
                deletePed(f->second);
                f->second.nextSpawnTry = now;
                t.told = 0;
            }
            ++g_putOut;
            return true;
        }
        // Not ours and not told lately: what the copy got by itself is put right.
        // Both burn: the fire takes its course in each, a repair now and then would only make it flicker.
        if (burning && (st.flags3 & vehstate::kOnFire)) return true;
        if (dead || !known || !near60 || !c.baseKnown || reads <= 0 || now - t.toldAt < 5000 || now - t.healAt < 5000 || now < c.busyUntil) return true;
        --reads;
        uint8_t read[vehstate::kParts], parts[vehstate::kParts];
        if (std::memcmp(t.want, st.parts, sizeof t.want) != 0) {
            std::memcpy(t.want, st.parts, sizeof t.want);
            t.heals = 0;
        }
        t.healAt = now;
        if (!vsync::readParts(c.v, read, st.parts[vehstate::kWindows])) return true;
        vehstate::sinceBase(read, c.base, st.parts, parts);
        if (!vehstate::looksOther(parts, st.parts)) {
            t.heals = 0;
            return true;
        }
        if (++t.heals > 4) {  // something this model cannot do: looked at again when its owner's changes
            if (t.heals == 5)
                logf("cars: vehicle %u stays other than its owner's: here tyres 0x%02X windows 0x%02X doors 0x%02X body %u engine %u, there 0x%02X 0x%02X 0x%02X %u %u",
                     net, parts[vehstate::kTyres], parts[vehstate::kWindows], parts[vehstate::kDoorsBroken], parts[vehstate::kBody],
                     parts[vehstate::kEngine], st.parts[vehstate::kTyres], st.parts[vehstate::kWindows], st.parts[vehstate::kDoorsBroken],
                     st.parts[vehstate::kBody], st.parts[vehstate::kEngine]);
            return true;
        }
        c.haveRead = false;  // vsync::repairAndBreak reads it and puts its owner's state on it
        ++g_healed;
        return true;
    });
}

bool onBlob(uint8_t kind, const std::vector<uint8_t>& b, uint64_t now) {
    if (kind != KIND_CAR_HURT) return false;
    if (b.size() < 4 + vehstate::kParts + 1 || g_off) return true;
    uint16_t net = 0, by = 0;
    std::memcpy(&net, b.data(), 2);
    std::memcpy(&by, b.data() + 2, 2);
    vehstate::CarHit h;
    std::memcpy(h.parts, b.data() + 4, sizeof h.parts);
    h.flags = b[4 + vehstate::kParts];
    Vehicle v;
    for (auto& [l, mv] : g_myVehicles)
        if (mv.net == net) v = mv.veh;
    for (auto& [l, sv] : trafficsync::g.mine)
        if (sv.net == net) v = sv.ref;
    if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return true;
    bool dead = false, burning = false;
    if (!vsync::isWreck(v, dead) || dead) return true;
    uint8_t have[vehstate::kParts], want[vehstate::kParts];
    auto k = vsync::g_known.find(net);
    if (vsync::readParts(v, have, k != vsync::g_known.end() ? k->second.st.parts[vehstate::kWindows] : 0)) {
        std::memcpy(want, have, sizeof want);
        vehstate::addWorse(want, h.parts);
        if (std::memcmp(have, want, sizeof have) != 0 && vsync::putParts(v, have, want) < 0) return off("a vehicle setter"), true;
    }
    if ((h.flags & vehstate::kHitFire) && askBurning(v, burning) && !burning && !fire(v, true)) return off("START_ENTITY_FIRE"), true;
    if ((h.flags & vehstate::kHitWreck) && g_cfg.vehWreck && !vsync::blowUp(v, false)) return off("EXPLODE_VEHICLE"), true;
    g_ours[net].fullAt = 0;  // said to everyone at the next look
    if ((h.flags & vehstate::kHitWreck) && g_cfg.vehWreck) g_ours[net].blowUps = 4;
    static int lines = 0;
    if (++lines <= 40)
        logf("cars: ours (%u) was hit in #%u's game: body %u engine %u, tyres 0x%02X%s%s", net, by, h.parts[vehstate::kBody],
             h.parts[vehstate::kEngine], h.parts[vehstate::kTyres], (h.flags & vehstate::kHitFire) ? ", set on fire" : "",
             (h.flags & vehstate::kHitWreck) ? ", blown up" : "");
    (void)now;
    return true;
}

// Four times a second.
void step(Ped me, uint64_t now) {
    if (g_off || g_myId < 0 || !me.valid() || now - g_at < 250 || !vsync::on() || !trafficsync::active()) return;
    g_at = now;
    vsync::g_hitsGo = trafficsync::g.hits;
    blowUps();
    ours(now);
    if (!g_off) theirs(me, now);
    if (now - g_sumAt < 60000) return;
    if (g_sumAt && (g_sent || g_told || g_healed))
        logf("cars: %zu of ours watched: %u states sent (%u damaged), %u hits on others' cars told, %u copies put right, %u not taken",
             g_ours.size(), g_sent, g_taken, g_told, g_healed, g_putOut);
    g_sumAt = now;
    g_sent = g_told = g_taken = g_healed = g_putOut = 0;
    for (auto it = g_ours.begin(); it != g_ours.end();) {
        bool still = false;
        for (auto& [l, sv] : trafficsync::g.mine) still = still || sv.net == it->first;
        it = still ? std::next(it) : g_ours.erase(it);
    }
    for (auto it = g_theirs.begin(); it != g_theirs.end();) it = g_remotes.count(it->first) ? std::next(it) : g_theirs.erase(it);
}

}  // namespace carstate
