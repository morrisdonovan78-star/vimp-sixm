// SIX M: the game keeps one slot for every car it has loaded, parked ones too, in a list of 200, and stops itself
// (int 3 at game+0x1427069) when it asks for one more. A friend's game went from 144 cars to 205 in a minute and closed
// that way (2026-12-25); most were the game's own, standing far off. So while few slots are left:
//   - the game is told to add no cars of its own;
//   - at the last few, parked cars of the game's own go: the farthest first, empty, no script's, no player near. One
//     that we shared goes in every game (trafficsync.h lets it go), so all still see the same;
//   - only then a copy of somebody's traffic waits, and more of those go to make room for it. A player's car comes first.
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
bool room(bool traffic) {
    Use u;
    if (g_cfg.carSlotsFree <= 0 || !read(u) || u.left() > (traffic ? kTraffic : kPlayersCar)) return true;
    g_need = true;
    ++g_waited;
    return false;
}

void thin(int count) {
    std::unordered_set<uintptr_t> keep;
    for (auto& [_, mv] : g_myVehicles)
        if (uintptr_t p = resolveEntity(&mv.veh)) keep.insert(p);
    for (auto& [_, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && rm.spawned)
            if (uintptr_t p = resolveEntity(&rm.ped)) keep.insert(p);
    struct Far { float d2; uintptr_t p; };
    std::vector<Far> far_;
    if (!trafficsync::g.active) return;  // where we stand is not known
    for (uintptr_t p : poolEntries(2)) {
        uint32_t bits = 0;
        float x = 0, y = 0, z = 0;
        if (keep.count(p) || !readU32(p + 0xE8, bits) || ((bits >> 18) & 15) != 5) continue;  // 5: parked by the game
        if (!population::entityPos(p, x, y, z)) continue;
        const float dx = x - trafficsync::g.myPos[0], dy = y - trafficsync::g.myPos[1], d2 = dx * dx + dy * dy;
        if (d2 < kFarM * kFarM || trafficsync::nearOther(x, y, z)) continue;
        far_.push_back({d2, p});
    }
    std::sort(far_.begin(), far_.end(), [](const Far& a, const Far& b) { return a.d2 > b.d2; });
    for (const Far& f : far_) {
        if (count <= 0) break;
        Entity ref;
        bool mission = false;
        if (!clearworld::refOf(f.p, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
        if (!npcsync::guardedCarMission(ref, mission) || mission || !trafficsync::removeCar(ref)) continue;
        ++g_removed;
        --count;
    }
}

// Every frame, after the densities of the frame are set (freeroam.h, population.h): the last word counts.
void step(uint64_t now) {
    static uint64_t thinned = 0, said = 0;
    static bool shape = false;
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
        if ((g_need || u.left() < std::max(kFewest, g_cfg.carSlotsFree / 2)) && now - thinned >= 250) {
            thinned = now;
            g_need = false;
            thin(4);
        }
    }
    if (now - said >= 60000) {
        said = now;
        logf("car slots: %d of %d in use (most %d); %d far parked cars taken away, copies waited %d times", u.used, u.slots, g_most, g_removed, g_waited);
    }
}

}  // namespace carslots
