// car_probe=1 (tests only): one-line orders from the file vimp-dev.txt beside the mod, read twice a second, so a
// running game can be measured with and without something. Never on for a player.
//   cars           what the cars within 150 m are: ours, a copy, the game's own, awake or asleep, off their wheels
//   delcars <m>    removes the game's cars within m (not one with a player or a script's person in it)
//   delpeds <m>    the same for people
//   engine <0|1>   engines off (or on) of every car within 150 m with nobody at the wheel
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
    for (uintptr_t ptr : poolEntries(2, 2048)) {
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
    for (uintptr_t ptr : poolEntries(type, 2048)) {
        float x, y, z;
        Entity e;
        if (!population::entityPos(ptr, x, y, z) || std::hypot(x - at.x, y - at.y) > m || !clearworld::refOf(ptr, e) || e == me) continue;
        bool mission = false, player = false;
        if (type == 3 && (!npcsync::guardedMission(e, mission, player) || player)) continue;
        (type == 2 ? trafficsync::removeCar(e) : clearworld::guardedDelete(e, false)) ? ++n : ++no;
    }
    logf("dev: removed %d within %.0f m, %d could not be", n, m, no);
}

// The loose objects within m: their model, how far, how fast (a ball on a court is one).
inline void objs(Ped me, float m) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    std::map<uint64_t, std::pair<int, std::string>> by;
    int n = 0;
    for (uintptr_t ptr : poolEntries(4, 8192)) {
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
    for (uintptr_t ptr : poolEntries(2, 2048)) {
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

inline void step(Ped me, uint64_t now) {
    static uint64_t next = 0;
    static std::string last;
    if (!g_cfg.carProbe || now < next || !me.valid()) return;
    next = now + 500;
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
    else if (w == "objs") objs(me, a);
    else if (w == "wmodel") {
        unsigned h = 0;
        std::sscanf(line.c_str(), "%*s %x", &h);
        weaponModel(me, h);
    }
    else if (w == "hold") g_devHold = a != 0;
    else if (w == "take" || w == "give" || w == "draw") {  // take: as a ball picked up; give, draw: its two halves
        unsigned h = 0;
        std::sscanf(line.c_str(), "%*s %x", &h);
        const int r = w == "take" ? polishsync::takeBall(h) : w == "give" ? wsync::giveInternalAny(me, h, nullptr) : guardedSetWeapon(me, h);
        logf("dev: %s 0x%08X: %d", w.c_str(), h, r);
    }
}
}  // namespace devcmd
