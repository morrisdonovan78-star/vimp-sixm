// SIX M: the game keeps one slot for every car model it has loaded, in a list of 200, and stops itself (int 3 at
// game+0x1427069) when it needs one more. All cars of a model share its slot (298 cars, 102 slots). A friend's game
// closed that way (2026-12-25): each copy's model was asked for and never let go, 207 different ones in a session.
// Measured: 31 models asked for: 109 -> 140 slots, the same with their cars gone; let go: 110.
// So a model is let go once its copy is made (letGo); the cars that are there keep it loaded. And should the list
// still get full:
//   - the game is told to add no cars of its own;
//   - at the last few, models go whose cars all are the game's own, parked, empty and far from every player. A car that
//     we shared goes in every game (trafficsync.h lets it go), so all still see the same;
//   - only then a copy waits whose model is not loaded, and more of those go to make room. A player's car comes first.
// The list: *(game+0x8FE0848): +0x08 item size (0x700), +0x0C slots, +0x10 in use.
// vimp.ini: car_slots_free=30 (0: off): slots left below which the game adds none. Log lines start "car slots:".
#pragma once

namespace carslots {

constexpr uint32_t kListRva = 0x8FE0848, kItem = 0x700;
constexpr int kPlayersCar = 4, kTraffic = 10, kFewest = 16, kAgain = 12;  // left for a player's car; cars go below it; room again: this many more
constexpr float kFarM = 120.0f;

struct Use { int used = 0, slots = 0; int left() const { return slots - used; } };
bool g_low = false, g_need = false;
int g_removed = 0, g_most = 0, g_waited = 0;

bool read(Use& u) {
    static uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    uint64_t list = 0;
    uint32_t h[3] = {};
    if (!base || !readU64(base + kListRva, list) || list < 0x10000 || !readBytes(static_cast<uintptr_t>(list) + 8, h, sizeof h)) return false;
    if (h[0] != kItem || h[1] < 50 || h[1] > 5000 || h[2] > h[1]) return false;
    u.slots = static_cast<int>(h[1]);
    u.used = static_cast<int>(h[2]);
    return true;
}

// May a copy of a car be made now?
bool room(bool traffic, uint64_t model) {
    Use u;
    bool in = false;
    if (g_cfg.carSlotsFree <= 0 || !read(u) || u.left() > (traffic ? kTraffic : kPlayersCar)) return true;
    if (guardedHasModel(model, in) && in) return true;  // its slot is there already
    g_need = true;
    ++g_waited;
    return false;
}

// Lets go of what was asked for kHoldMs ago and is not being made; a player's look stays, for the next time it is made.
constexpr uint64_t kHoldMs = 6000;
int g_let = 0;
void letGo(uint64_t now) {
    static bool broken = false;
    if (broken) return;
    for (auto it = g_askedModels.begin(); it != g_askedModels.end();) {
        bool keep = now - it->second < kHoldMs;
        for (const SpawnJob& j : g_jobs) keep = keep || ((j.state == 1 || j.state == 2) && j.model == it->first);
        for (auto& [_, rm] : g_remotes) keep = keep || (rm.kind == ENTITY_PLAYER && !rm.left && rm.model == it->first);
        if (keep) {
            ++it;
            continue;
        }
        if (!guardedLetModelGo(it->first)) {
            broken = true;
            logf("car slots: a model could not be let go (guarded): off for this session");
            return;
        }
        ++g_let;
        it = g_askedModels.erase(it);
    }
}

// Takes away every car of up to `models` models whose cars all may go: fewest cars first.
void thin(int models) {
    if (!trafficsync::g.active) return;  // where we stand is not known
    std::unordered_set<uintptr_t> keep;
    for (auto& [_, mv] : g_myVehicles)
        if (uintptr_t p = resolveEntity(&mv.veh)) keep.insert(p);
    for (auto& [_, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && rm.spawned)
            if (uintptr_t p = resolveEntity(&rm.ped)) keep.insert(p);
    struct Group { bool may = true; std::vector<uintptr_t> cars; };
    std::unordered_map<uint32_t, Group> by;
    for (uintptr_t p : poolEntries(2)) {
        uint32_t bits = 0, index = 0;
        uint64_t dyn = 0;
        float x = 0, y = 0, z = 0;
        if (!readU64(p + 0x20, dyn) || !dyn || !readU32(static_cast<uintptr_t>(dyn) + 0x5C, index)) continue;
        Group& g = by[index];
        g.cars.push_back(p);
        const bool parked = readU32(p + 0xE8, bits) && ((bits >> 18) & 15) == 5;  // 5: parked by the game
        if (keep.count(p) || !parked || !population::entityPos(p, x, y, z)) {
            g.may = false;
            continue;
        }
        const float dx = x - trafficsync::g.myPos[0], dy = y - trafficsync::g.myPos[1];
        g.may = g.may && dx * dx + dy * dy >= kFarM * kFarM && !trafficsync::nearOther(x, y, z);
    }
    std::vector<const Group*> go;
    for (auto& [_, g] : by)
        if (g.may && g.cars.size() <= 6) go.push_back(&g);
    std::sort(go.begin(), go.end(), [](const Group* a, const Group* b) { return a->cars.size() < b->cars.size(); });
    for (const Group* g : go) {
        if (models-- <= 0) break;
        for (uintptr_t p : g->cars) {
            Entity ref;
            bool mission = false;
            if (!clearworld::refOf(p, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
            if (!npcsync::guardedCarMission(ref, mission) || mission || !trafficsync::removeCar(ref)) continue;
            ++g_removed;
        }
    }
}

// Every frame, after the densities of the frame are set (freeroam.h, population.h): the last word counts.
void step(uint64_t now) {
    static uint64_t thinned = 0, said = 0;
    static bool shape = false;
    static uint64_t letAt = 0;
    if (now - letAt >= 1000) letAt = now, letGo(now);
    Use u;
    if (g_cfg.carSlotsFree <= 0) return;
    if (!read(u)) return;
    if (!shape) {
        shape = true;
        logf("car slots: %d of %d in use; the game adds no cars of its own while under %d are left", u.used, u.slots, g_cfg.carSlotsFree);
    }
    g_most = std::max(g_most, u.used);
    const bool low = u.left() < g_cfg.carSlotsFree + (g_low ? kAgain : 0);
    if (low != g_low) logf("car slots: %d of %d in use: %s", u.used, u.slots, low ? "nearly full: the game adds no more cars for now" : "room again");
    g_low = low;
    if (low) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0f);
        if ((g_need || u.left() < std::max(kFewest, g_cfg.carSlotsFree / 2)) && now - thinned >= 1000) {
            thinned = now;
            g_need = false;
            thin(3);
        }
    }
    if (now - said >= 60000) {
        said = now;
        logf("car slots: %d of %d in use (most %d); %zu models held, %d let go; %d far parked cars taken away, copies waited %d times", u.used, u.slots, g_most, g_askedModels.size(), g_let, g_removed, g_waited);
    }
}

}  // namespace carslots
