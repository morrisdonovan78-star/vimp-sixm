// car_probe=1 (tests only): one-line orders from the file vimp-dev.txt beside the mod, read twice a second, so a
// running game can be measured with and without something. Never on for a player.
//   cars           what the cars within 150 m are: ours, a copy, the game's own, awake or asleep, off their wheels
//   delcars <m>    removes the game's cars within m (not one with a player or a script's person in it)
//   delpeds <m>    the same for people
//   engine <0|1>   engines off (or on) of every car within 150 m with nobody at the wheel
//   anim <dict> <clip> <phase> <rate> <flags> <task flags> [filter]   that clip on the nearest player's copy (hex names)
//   hold <0|1>     1: copies of cars and people are not moved at all
#pragma once
namespace polishsync { bool takeBall(uint32_t item); }
namespace devcmd {
inline void cars(Ped me) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    std::unordered_set<uintptr_t> copies;
    for (auto& [id, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && rm.spawned) if (uintptr_t p = resolveEntity(&rm.ped)) copies.insert(p);
    struct Sum { int n = 0, awake = 0, moving = 0, offWheels = 0, mission = 0, engine = 0, high = 0; } s[3];
    std::string offW;
    for (uintptr_t ptr : poolEntries(2)) {
        float x, y, z;
        if (!population::entityPos(ptr, x, y, z) || std::hypot(x - at.x, y - at.y) > 150.0f) continue;
        Entity e;
        if (!clearworld::refOf(ptr, e)) continue;
        const int k = copies.count(ptr) ? 1 : trafficsync::g.byPtr.count(ptr) ? 0 : 2;
        Sum& c = s[k];
        ++c.n;
        Vector3 v{};
        bool b = false, mission = false;
        if (clearworld::guardedBool(0x5F09479E79B97520ull, e, b) && !b) ++c.awake;      // IS_ENTITY_STATIC
        if (guardedSpeedVec(e, v) && std::hypot(v.x, v.y) + std::fabs(v.z) > 0.05f) ++c.moving;
        const bool wheels = clearworld::guardedBool(0xD69AB11FF2A2EE6Aull, e, b) && b;  // IS_VEHICLE_ON_ALL_WHEELS
        if (!wheels) ++c.offWheels;
        if (trafficsync::guardedIsMissionVeh(e, mission) && mission) ++c.mission;
        if (clearworld::guardedBool(0xD33613CFE552CF8Aull, e, b) && b) ++c.engine;
        if (!wheels && offW.size() < 300) {
            char t[64];
            std::snprintf(t, sizeof t, " %.0fm/%+.1f/%.2fm/s", std::hypot(x - at.x, y - at.y), z - at.z, std::hypot(v.x, v.y) + std::fabs(v.z));
            offW += t;
        }
    }
    const char* names[3] = {"shared by us", "copies", "the game's own"};
    for (int k = 0; k < 3; ++k)
        logf("dev: cars %s: %d, awake %d, moving %d, engine on %d, off their wheels %d, a script's %d", names[k], s[k].n, s[k].awake, s[k].moving, s[k].engine, s[k].offWheels, s[k].mission);
    logf("dev: off their wheels (away/height/speed):%s", offW.c_str());
}

inline void del(Ped me, int type, float m) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    int n = 0, no = 0;
    for (uintptr_t ptr : poolEntries(type)) {
        float x, y, z;
        Entity e;
        if (!population::entityPos(ptr, x, y, z) || std::hypot(x - at.x, y - at.y) > m || !clearworld::refOf(ptr, e) || e == me) continue;
        bool mission = false, player = false;
        if (type == 3 && (!npcsync::guardedMission(e, mission, player) || player)) continue;
        (type == 2 ? trafficsync::removeCar(e) : clearworld::guardedDelete(e, false)) ? ++n : ++no;
    }
    logf("dev: removed %d within %.0f m, %d could not be", n, m, no);
}

// Both kinds of pool cue near us: where, how turned, how big (cuesync.h).
inline void cues(Ped me) {
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    for (uintptr_t p : poolEntries(4)) {
        const uint32_t m = objsync::modelAt(p);
        loosemath::V v;
        loosemath::Q q;
        Entity e;
        if ((m != cuemath::kCueInHand && m != cuemath::kCueObject) || !looseobj::poseOf(p, v, q) || std::hypot(v.x - at.x, v.y - at.y) > 6 || !clearworld::refOf(p, e)) continue;
        const float zero[3] = {};
        const auto s = bodyOf(zero, 0, modelKeyOf(e)).size;
        const loosemath::V x = loosemath::turn(q, {1, 0, 0}), y = loosemath::turn(q, {0, 1, 0}), z = loosemath::turn(q, {0, 0, 1});
        logf("dev: cue 0x%016llX at %.3f %.3f %.3f x(%.2f %.2f %.2f) y(%.2f %.2f %.2f) z(%.2f %.2f %.2f) box %.3f %.3f %.3f .. %.3f %.3f %.3f", (unsigned long long)modelKeyOf(e), v.x, v.y, v.z,
             x.x, x.y, x.z, y.x, y.y, y.z, z.x, z.y, z.z, s.lo[0], s.lo[1], s.lo[2], s.hi[0], s.hi[1], s.hi[2]);
    }
}

// The loose objects within m: their model, how far, how fast (a ball on a court is one).
inline void objs(Ped me, float m) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    std::map<uint64_t, std::pair<int, std::string>> by;
    int n = 0;
    for (uintptr_t ptr : poolEntries(4)) {
        float x, y, z;
        Entity e;
        if (!population::entityPos(ptr, x, y, z) || std::hypot(x - at.x, y - at.y) > m || !clearworld::refOf(ptr, e)) continue;
        ++n;
        auto& b = by[modelKeyOf(e)];
        if (b.first++ < 2) {
            char t[64];
            std::snprintf(t, sizeof t, " %.1f,%.1f,%.1f", x, y, z);
            b.second += t;
        }
    }
    logf("dev: %d objects within %.0f m, %zu models", n, m, by.size());
    for (auto& [k, b] : by) logf("dev: obj 0x%016llX x%d at%s", (unsigned long long)k, b.first, b.second.c_str());
}

// Everything of every kind the game keeps, within m of us: what a thing seen is when it is no loose object.
inline void every(Ped me, float m) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    for (int type = 0; type < 32; ++type) {
        const auto all = poolEntries(type);
        if (!all.empty()) logf("dev: kind %d: %zu", type, all.size());
        int n = 0;
        for (size_t i = 0; i < all.size(); ++i) {
            float x, y, z;
            if (!population::entityPos(all[i], x, y, z) || std::hypot(x - at.x, y - at.y) > m || ++n > 60) continue;
            looseobj::V low, turn{};
            looseobj::Q q;
            if (looseobj::poseOf(all[i], low, q)) turn = loosemath::toEuler(q);
            logf("dev: kind %d no. %zu model 0x%08X at %.2f,%.2f,%.2f turned %.3f", type, i, objsync::modelAt(all[i]), x, y, z, turn.z);
        }
    }
}

// Where in the game's weapon info a weapon's own model is (from the weapon in hand), and what another weapon has there.
inline void weaponModel(Ped me, uint32_t other) {
    Entity w = vh::invoke<Entity>(0x650F4A03C4C6F56Cull, me, 0);  // GET_CURRENT_PED_WEAPON_ENTITY_INDEX
    const uint32_t held = static_cast<uint32_t>(currentWeapon(me));
    const uint64_t want = w.valid() ? modelKeyOf(w) : 0, a = wsync::weaponInfo(held), b = wsync::weaponInfo(other);
    logf("dev: in hand 0x%08X, its object's model 0x%016llX, info %p; 0x%08X info %p, defined %d", held, (unsigned long long)want, (void*)a, other, (void*)b,
         wsync::weaponExists(other) ? 1 : 0);
    if (!a || !b || !want) return;
    for (uint32_t off = 0; off < 0x1800; off += 4) {
        uint64_t v = 0, o = 0;
        uint32_t v4 = 0, o4 = 0;
        if (readU64(static_cast<uintptr_t>(a) + off, v) && v == want && readU64(static_cast<uintptr_t>(b) + off, o))
            logf("dev: +0x%X holds the whole model; the other has 0x%016llX", off, (unsigned long long)o);
        else if (readU32(static_cast<uintptr_t>(a) + off, v4) && v4 == static_cast<uint32_t>(want) && readU32(static_cast<uintptr_t>(b) + off, o4))
            logf("dev: +0x%X holds the model's low half; the other has 0x%08X", off, o4);
    }
}

inline void engines(Ped me, bool on) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    int n = 0;
    for (uintptr_t ptr : poolEntries(2)) {
        float x, y, z;
        Entity e;
        bool runs = false;
        if (!population::entityPos(ptr, x, y, z) || std::hypot(x - at.x, y - at.y) > 150.0f || !clearworld::refOf(ptr, e) || pedInSeat(e, -1).valid()) continue;
        if (!clearworld::guardedBool(0xD33613CFE552CF8Aull, e, runs) || runs == on) continue;
        vh::invoke<void>(0x3465D18749B305EBull, e, on ? TRUE : FALSE, TRUE, FALSE);  // SET_VEHICLE_ENGINE_ON
        ++n;
    }
    logf("dev: %d engines turned %s", n, on ? "on" : "off");
}

// A clip on the copy of the player nearest to us; asked for until its dictionary is there (3 s).
struct Anim { uint32_t dict = 0, clip = 0, flags = 0, task = 0, filter = 0; float phase = 0, rate = 0; uint64_t until = 0; } g_anim;
inline void animStep(Ped me, uint64_t now) {
    if (!g_anim.until) return;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    Remote* best = nullptr;
    float d = 1e9f;
    for (auto& [id, rm] : g_remotes) {
        if (rm.kind != ENTITY_PLAYER || !rm.spawned) continue;
        Vector3 p = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        if (const float m = std::hypot(p.x - at.x, p.y - at.y); m < d) d = m, best = &rm;
    }
    if (!best) return;
    vh::invoke<void>(0xCDE06B4B579D5D52ull, static_cast<Hash>(g_anim.dict), FALSE);
    const bool there = vh::invoke<BOOL>(0xFF64BF35D8009017ull, static_cast<Hash>(g_anim.dict)) != 0;
    if (!there && now < g_anim.until) return;
    g_anim.until = 0;
    if (!there) return logf("dev: anim 0x%08X did not load", g_anim.dict);
    alignas(16) static uint8_t b[gear::kPointBlock];
    gear::pointParams(b, g_anim.dict, g_anim.clip);
    const uint64_t fl = g_anim.flags, tf = g_anim.task, no = 0;
    std::memcpy(b + 0x10, &g_anim.phase, 4), std::memcpy(b + 0x14, &g_anim.rate, 4), std::memcpy(b + 0x1C, &g_anim.filter, 4);
    std::memcpy(b + 0x38, &fl, 8), std::memcpy(b + 0x40, &tf, 8), std::memcpy(b + 0x48, &no, 8);
    vh::invoke<void>(gear::kPlayScripted, best->ped, reinterpret_cast<Any>(b));
    logf("dev: anim 0x%08X/0x%08X on %s's copy", g_anim.dict, g_anim.clip, best->name.c_str());
}

// One melee move on the nearest player's copy, at us (TASK_MELEE), with the form's three switches.
inline void blow(Ped me, uint32_t move, unsigned a, unsigned b, unsigned c) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    Remote* best = nullptr;
    float d = 1e9f;
    for (auto& [id, rm] : g_remotes) {
        if (rm.kind != ENTITY_PLAYER || !rm.spawned) continue;
        Vector3 p = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        if (const float m = std::hypot(p.x - at.x, p.y - at.y); m < d) d = m, best = &rm;
    }
    if (best) logf("dev: blow 0x%08X on %s's copy: %s", move, best->name.c_str(), guardedTaskMelee(best->ped, me, move, a, b, c) ? "asked" : "faulted (guarded)");
}

inline Remote* nearest(Ped me, float d) {
    Remote* best = nullptr;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    for (auto& [id, rm] : g_remotes)
        if (rm.kind == ENTITY_PLAYER && rm.spawned) {
            const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
            if (const float m = std::hypot(c.x - at.x, c.y - at.y); m < d) d = m, best = &rm;
        }
    return best;
}
// The moves of a hold as they change, ours and the nearest copy's.
inline void grabLog(Ped me, uint64_t now) {
    static uint64_t from = 0;
    static std::string last;
    static int lines = 0;
    Remote* o = nearest(me, 4.0f);
    if (!o || lines > 400) return;
    auto one = [](Ped p) {
        char t[80];
        std::snprintf(t, sizeof t, "%08X g%d h%d s%d", meleeMove(p), PED::GET_PED_IS_GRAPPLING(p) != 0, PED::GET_PED_IS_BEING_GRAPPLED(p) != 0, vh::invoke<int>(0x68E5597FDCEE0EA2ull, p));
        return std::string(t);
    };
    const std::string is = "we " + one(me) + " | " + o->name + " " + one(o->ped);
    if (is == last) return;
    if (now - from > 6000) from = now;
    last = is, ++lines;
    logf("dev: hold +%llu %s", (unsigned long long)(now - from), is.c_str());
}

inline void step(Ped me, uint64_t now) {
    animStep(me, now);
    if (g_cfg.carProbe && me.valid()) grabLog(me, now);
    static uint64_t next = 0;
    static std::string last;
    if (!g_cfg.carProbe || now < next || !me.valid()) return;
    next = now + 100;
    std::ifstream f(g_dir + "vimp-dev.txt");
    std::string line;
    if (!f || !std::getline(f, line) || line == last) return;
    last = line;
    char what[32] = {};
    float a = 0;
    std::sscanf(line.c_str(), "%31s %f", what, &a);
    const std::string w = what;
    logf("dev: %s", line.c_str());
    if (w == "cars") cars(me);
    else if (w == "delcars") del(me, 2, a);
    else if (w == "delpeds") del(me, 3, a);
    else if (w == "engine") engines(me, a != 0);
    else if (w == "fling") {
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        looseobj::fling({c.x, c.y, c.z}, a);
    }
    else if (w == "objs") objs(me, a);
    else if (w == "every") every(me, a);
    else if (w == "cues") cues(me);
    else if (w == "bikes") {  // the two-wheelers among all the models the game knows
        int cars = 0, bikes = 0, known = 0;
        for (uint32_t i = 0; i < 1000000; ++i) {
            const uint64_t mi = modelInfoOf(i);
            uint64_t key = 0;
            uint32_t nh = 0;
            if (!plausiblePtr(mi) || !readU64(mi + 0x60, key) || !readU32(mi + 0x68, nh) || !key) continue;
            ++known;
            if (!vh::invoke<BOOL>(0xD21824F5CAB09D98ull, key)) continue;  // IS_MODEL_A_VEHICLE
            ++cars;
            if (!vh::invoke<BOOL>(0xDEDA33888CCE42E0ull, key)) continue;  // IS_THIS_MODEL_A_BIKE
            if (++bikes <= 60) logf("dev: bike %u: model 0x%016llX name %08X", i, (unsigned long long)key, nh);
        }
        logf("dev: %d models, %d vehicles, %d bikes", known, cars, bikes);
    }
    else if (w == "wmodel") {
        unsigned h = 0;
        std::sscanf(line.c_str(), "%*s %x", &h);
        weaponModel(me, h);
    }
    else if (w == "anim") {
        g_anim = {};
        std::sscanf(line.c_str(), "%*s %x %x %f %f %x %x %x", &g_anim.dict, &g_anim.clip, &g_anim.phase, &g_anim.rate, &g_anim.flags, &g_anim.task, &g_anim.filter);
        g_anim.until = now + 3000;
    }
    else if (w == "pull") g_cfg.carPull = a / 10.0f;
    else if (w == "bike") g_bikeMode = static_cast<int>(a);
    else if (w == "accel") g_cfg.carAccel = a != 0;
    else if (w == "ride") g_rideMode = static_cast<int>(a);  // 0 as released, 1 angles and height, 2 turned on its springs
    else if (w == "stick") g_aimSteer = a != 0, g_aimGapLog = true;
    else if (w == "legs") g_aimLegs = static_cast<int>(a);
    else if (w == "trim") g_cfg.trimMaxM = a / 1000.0f;  // mm a step (trim_max_m)
    else if (w == "feet") g_devFeet = a != 0;
    else if (w == "setoff") g_setOff = static_cast<int>(a);
    else if (w == "blow") {
        unsigned h = 0, p = 0, q = 0, r = 0;
        std::sscanf(line.c_str(), "%*s %x %u %u %u", &h, &p, &q, &r);
        blow(me, h, p, q, r);
    }
    else if (w == "grab") {  // the nearest player's copy takes hold of us: grab <move> <a> <b> <c> <1 grapple, 0 melee>
        unsigned h = 0, p = 0, q = 0, r = 0, k = 1;
        std::sscanf(line.c_str(), "%*s %x %u %u %u %u", &h, &p, &q, &r, &k);
        Remote* best = nullptr;
        float d = 5.0f;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        for (auto& [id, rm] : g_remotes)
            if (rm.kind == ENTITY_PLAYER && rm.spawned) {
                const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
                if (std::hypot(c.x - at.x, c.y - at.y) < d) d = std::hypot(c.x - at.x, c.y - at.y), best = &rm;
            }
        if (best) {
            best->blow = h, best->blowAt = now, best->blowSeen = 0;
            const bool ok = guardedTaskMelee(best->ped, me, h, static_cast<uint8_t>(p), static_cast<uint8_t>(q), static_cast<uint8_t>(r), k ? kPutIntoGrapple : kPutIntoMelee);
            logf("dev: grab: %d, %.2f m", ok, d);
        }
    }
    else if (w == "pace") g_devPaceAt = a != 0 ? now : 0;  // copies named P<pace x 100> walk off at that pace, speeds logged
    else if (w == "hold") g_devHold = a != 0;
    else if (w == "shove") g_noBlocked = a != 0;  // 1: a copy whose spot is taken is pushed for ever, as released
    else if (w == "take" || w == "give" || w == "draw") {  // take: as a ball picked up; give, draw: its two halves
        unsigned h = 0;
        std::sscanf(line.c_str(), "%*s %x", &h);
        const int r = w == "take" ? polishsync::takeBall(h) : w == "give" ? wsync::giveInternalAny(me, h, nullptr) : guardedSetWeapon(me, h);
        logf("dev: %s 0x%08X: %d", w.c_str(), h, r);
    }
}
}  // namespace devcmd
