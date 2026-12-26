// A vehicle's look and state the same in every game: its preset (variant, paint and fitted parts), its doors, tyres,
// windows and health, whether it burns out and its headlights go from whoever drives it to the others in
// NODE_VEHSTATE (vehstate.h), and their copies apply what differs.
// vimp.ini: veh_state=0 turns the whole node off; veh_look the preset, veh_parts the doors, tyres, windows and
// health, veh_burnout the burnout, veh_lights the headlights and high beams. Included by vimp.cpp inside its
// namespace, after pendingguard.h; log lines start "veh state:", "veh look:" and "veh lights:".
//
// Ported from ReVIved-MP (https://github.com/ReVIvedMP/ReVIved-MP, commit 60ea182), client/src/game/dedicated.rs
// (veh_look_comp, veh_preset, veh_preset_tick, VehNatives and veh_status_tick), GPL-3.0-or-later, Copyright (c) the
// ReVIvedMP contributors.
// Changed: written in C++ for VI:MP's client; preset and state go in one state node of the vehicle entity; a car
// handed over keeps the preset its maker said; a repair is told by a broken part becoming whole (not only by the
// whole car reading as new); doors are left alone on a copy while someone gets in or out; burnout and lights are
// added (the lights' reader is not from there: it was read from the game's dump).
#pragma once

namespace vsync {

// ---- the preset --------------------------------------------------------------------------------
// The game's lookup of a vehicle's appearance component by its id (component 0x1E), as the worker of
// _APPLY_VEHICLE_PRESET_BY_HASH uses it; the preset is the u32 at the component's +0x2E4.
const GameFn kLookComp = {
    0x4E68150, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1},
    "appearance lookup"};
constexpr uint32_t kPresetAt = 0x2E4;
constexpr uint64_t kApplyPreset = 0x6641A3E95C5A9BCFull;  // _APPLY_VEHICLE_PRESET_BY_HASH(vehicle, preset)

// ---- the lights' reader --------------------------------------------------------------------------
// No native reads a vehicle's lights. SET_VEHICLE_LIGHTS and SET_VEHICLE_FULLBEAM write them as variables of the
// vehicle, looked up by its id, and the game's own code reads them back with the function below (read from the dump).
const GameFn kStateStore = {
    0x4E9DBE0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1},
    "vehicle variables lookup"};
const GameFn kStateBool = {
    0x6BD00, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0x89, 0xD1, 0xE8, 0xD1, 0x01, 0x00, 0x00, 0x83},
    "vehicle variable read"};
constexpr uint32_t kLightsVar = 0xC6A2C4F2, kHighBeamVar = 0xE3A0BAC9;

constexpr uint64_t kGetPaintSlot = 0x5F92584040AFFA8Bull;  // _GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE (it ended in F here: no paint was ever shared)
constexpr uint64_t kFitModItem = 0xF8D9720AB9633C40ull;
constexpr uint64_t kRemoveModItem = 0xBAF45734DD937C4Eull;
constexpr uint32_t kPaint1 = 0xFDB508CBu, kPaint2 = 0x96853611u;
constexpr uint32_t kSirenParts[] = {0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u, 0x8B99F1D5u};

int g_on = -1, g_look = -1, g_lights = -1, g_paint = -1, g_fit = -1;  // -1 not checked, 0 off, 1 on
uintptr_t g_base = 0;

// What the server holds of each vehicle, as far as we know: said by its driver, or sent by us.
struct Known {
    vehstate::State st;
    uint16_t version = 0;  // of the node: the next one we send is newer
    bool any = false;
    uint64_t sentAt = 0, saidAt = 0;
    Vehicle read;          // ours: the handle whose first reading was logged
    // SIX M: every part fitted on it (vehparts.h), tidied; empty: not told (a plain VI:MP player's car).
    std::vector<uint32_t> list;
    vehparts::Inbox inbox;
    uint16_t listVersion = 0;
    // Ours: read once a second, sent once two readings in a row agree (a car being put together gains parts by the frame).
    uint64_t listAt = 0;
    uint32_t listRead = 0, listBase = 0;  // sums: the last reading; a car handed to us: as it was once dressed here
    // Putting the list on the vehicle here: a copy, or one handed to us before its copy had it.
    Vehicle fitOn;
    uint32_t fitSum = 0;
    int fitTries = 0;
    uint64_t fitAt = 0;
    bool fitDone = false;
};
std::map<uint16_t, Known> g_known;
// A copy of someone else's vehicle, and what we did to it.
struct Copy {
    Vehicle v;
    uint64_t since = 0;
    uint32_t preset = 0;  // the preset the tries are for
    int tries = 0;
    uint64_t triedAt = 0;
    bool said = false;  // applied or refused, once
    // What we last put on it (read from it first).
    vehstate::State have;
    bool haveRead = false, burnout = false;
    uint64_t partsAfter = 0;  // not before: it was just made or dressed
    uint64_t lightsAt = 0, lightsSaidAt = 0;
    uint8_t lightsWant = 0;
    int lightsTries = 0;
    bool highHeld = false;  // its high beams took and are kept on (keepHighBeams)
    int highAgain = 0;      // how many times they were put back on since
    // Someone getting in or out: its doors are left alone until then.
    uint64_t busyUntil = 0, saidAt = 0;
    Entity seats[4] = {};
    bool seatsRead = false, weIn = false;
    // SIX M: made invincible; nothing can be broken on it then, not by its owner's state either (22-12-2026).
    bool shielded = true;
    bool crashProof = false;  // no harm from bumps here (shield)
    uint64_t openUntil = 0;  // open for a moment, to take its owner's state
    uint8_t base[vehstate::kParts] = {};  // how it read once its owner's state was on it (vehstate::sinceBase)
    bool baseKnown = false;
    uint64_t baseAt = 0;
    bool wrecked = false;  // blown up here because its driver's blew up (veh_wreck)
    bool horn = false, engineOn = false, sirenAudio = false, locked = false;  // horn: the copy's is sounding (ours)
    uint64_t sirenAt = 0;     // when the copy's siren was last set (at most every 1.5 s)
    uint64_t roofAt = 0;      // when the copy's roof was last moved (at most every 2 s)
    uint64_t fireAt = 0;      // when we last set the copy on fire (at most every 3 s)
    bool fireLit = false;     // the copy burns because we lit it (only that fire is put out here)
    bool sirenParts = false;  // the police parts fitted (once: they were fitted every frame before)
    uint8_t indicators = 0;
    uint64_t indicatorsAt = 0;  // when the copy's indicators were last set
    uint32_t radio = 0;
};
std::map<uint16_t, Copy> g_copies;
std::map<uint16_t, uint16_t> g_playerCar;  // remote player -> the vehicle its VEHICLE node last named (0: none)
std::map<uint16_t, uint16_t> g_playerLeft;  // and the one it last got out of
uint64_t g_lastStep = 0;

bool on() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    if (!g_cfg.vehState) {
        logf("veh state: off: veh_state=0");
        logf("veh look: off: veh_state=0");
        logf("veh lights: off: veh_state=0");
        g_look = g_lights = 0;
        return false;
    }
    g_on = 1;
    logf("veh state: on (node %u; parts %d, burnout %d)", vehstate::NODE_VEHSTATE, (int)g_cfg.vehParts, (int)g_cfg.vehBurnout);
    g_look = 0;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_cfg.vehLook) logf("veh look: off: veh_look=0");
    else if (!g_base) logf("veh look: off: no game image");
    else if (!headMatches(g_base, kLookComp) || !headMatches(g_base, kObjectFromRef)) {
        const GameFn& f = !headMatches(g_base, kLookComp) ? kLookComp : kObjectFromRef;
        logf("veh look: off: the %s at +0x%X is not what the dump has (%s)", f.what, f.rva, headText(g_base, f.rva).c_str());
    } else {
        g_look = 1;
        logf("veh look: on (appearance lookup matches the dump)");
    }
    g_paint = 0;
    if (!g_cfg.vehPaint) logf("veh paint: off: veh_paint=0");
    else if (nativeExists(kGetPaintSlot) && nativeExists(kFitModItem)) {
        g_paint = 1;
        logf("veh paint: on (mod-slot natives found; Kerosene vehcustom path)");
    } else
        logf("veh paint: off: mod-slot natives not in this game");
    g_fit = 0;
    if (!g_cfg.vehFit) logf("veh fit: off: veh_fit=0");
    else if (g_look != 1 || !nativeExists(kFitModItem) || !nativeExists(kRemoveModItem)) logf("veh fit: off: this game's look or part natives were not found");
    else {
        g_fit = 1;
        logf("veh fit: on (every fitted part goes with a car, nodes %u to %u)", vehparts::NODE_VEHPARTS, vehparts::NODE_VEHPARTS + vehparts::kChunks - 1);
    }
    g_lights = 0;
    if (!g_cfg.vehLights) logf("veh lights: off: veh_lights=0");
    else if (!g_base) logf("veh lights: off: no game image");
    else {
        const GameFn* wrong = nullptr;
        for (const GameFn* f : {&kStateStore, &kStateBool, &kObjectFromRef})
            if (!wrong && !headMatches(g_base, *f)) wrong = f;
        if (wrong) {
            logf("veh lights: off: the %s at +0x%X is not what the dump has (%s)", wrong->what, wrong->rva,
                 headText(g_base, wrong->rva).c_str());
        } else {
            g_lights = 1;
            logf("veh lights: on (the lights' reader matches the dump)");
        }
    }
    return true;
}

uint64_t lookComp(uint32_t id) {
    __try {
        return reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + kLookComp.rva)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// false: not readable (no object, no component).
bool readPreset(Vehicle v, uint32_t& preset) {
    uintptr_t object = 0;
    uint32_t id = 0;
    if (g_look != 1 || !vehicleObject(v, object, id)) return false;
    uint64_t comp = lookComp(id);
    return comp >= 0x10000 && readU32(static_cast<uintptr_t>(comp) + kPresetAt, preset);
}

// 1 read, 0 the vehicle has no variables, -1 the call faulted.
int askLights(uint32_t id, bool& lights, bool& high) {
    __try {
        uint64_t store = reinterpret_cast<uint64_t (*)(uint32_t)>(g_base + kStateStore.rva)(id);
        if (store < 0x10000) return 0;
        auto get = reinterpret_cast<bool (*)(uint64_t, uint32_t)>(g_base + kStateBool.rva);
        lights = get(store, kLightsVar);
        high = get(store, kHighBeamVar);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool readLights(Vehicle v, bool& lights, bool& high) {
    uintptr_t object = 0;
    uint32_t id = 0;
    if (g_lights != 1 || !vehicleObject(v, object, id)) return false;
    int got = askLights(id, lights, high);
    if (got < 0) {
        g_lights = 0;
        logf("veh lights: off: reading them failed (guarded)");
    }
    return got == 1;
}

bool putLights(Vehicle v, bool lights, bool high, bool setLights, bool setHigh) {
    __try {
        if (setLights) vh::invoke<void>(0x6AD351829D60F5F1ull, v, lights ? 2 : 1);  // SET_VEHICLE_LIGHTS: on, off
        if (setHigh) vh::invoke<void>(0x9408EC238C9C66B2ull, v, high ? TRUE : FALSE);  // SET_VEHICLE_FULLBEAM
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool applyPreset(Vehicle v, uint32_t preset) {
    __try {
        vh::invoke<void>(kApplyPreset, v, preset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int64_t paintSlot(Vehicle v, uint32_t slot) {
    __try {
        const uint32_t r = vh::invoke<uint32_t>(kGetPaintSlot, v, static_cast<uint64_t>(slot));
        return r == slot || r == 0xFFFFFFFFu ? -1 : static_cast<int64_t>(r);  // FFFFFFFF: the vehicle is not there
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool readPaint(Vehicle v, uint32_t& pri, uint32_t& sec) {
    pri = sec = 0;
    if (g_paint != 1) return false;
    const int64_t a = paintSlot(v, kPaint1), b = paintSlot(v, kPaint2);
    if (a <= 0 && b <= 0) return false;
    if (a > 0) pri = static_cast<uint32_t>(a);
    if (b > 0) sec = static_cast<uint32_t>(b);
    return pri || sec;
}

bool fitMod(Vehicle v, uint32_t item) {
    __try {
        vh::invoke<void>(kFitModItem, v, static_cast<uint64_t>(item), uint64_t(0));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool applyPaint(Vehicle v, uint32_t pri, uint32_t sec) {
    if (g_paint != 1) return false;
    __try {
        if (pri) {
            const int64_t cur = paintSlot(v, kPaint1);
            if (cur > 0 && static_cast<uint32_t>(cur) != pri) vh::invoke<void>(kRemoveModItem, v, static_cast<uint64_t>(cur));
            if (cur != static_cast<int64_t>(pri)) fitMod(v, pri);
        }
        if (sec) {
            const int64_t cur = paintSlot(v, kPaint2);
            if (cur > 0 && static_cast<uint32_t>(cur) != sec) vh::invoke<void>(kRemoveModItem, v, static_cast<uint64_t>(cur));
            if (cur != static_cast<int64_t>(sec)) fitMod(v, sec);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The parts fitted on a vehicle: the component the preset is in keeps their count at +0x304 and pointers to their
// definitions at +0x308, a definition its item hash at +0x20 (as the game's _GET_MOD_ITEMS_ON_VEHICLE, 0x4AB04A0, reads them).
int askList(uint64_t comp, uint32_t* out, int max) {
    __try {
        const uint32_t n = *reinterpret_cast<const uint32_t*>(comp + 0x304);
        const uint64_t* defs = *reinterpret_cast<const uint64_t* const*>(comp + 0x308);
        if (n > static_cast<uint32_t>(max) || (n && reinterpret_cast<uint64_t>(defs) < 0x10000)) return -1;
        for (uint32_t i = 0; i < n; ++i) out[i] = defs[i] < 0x10000 ? 0 : *reinterpret_cast<const uint32_t*>(defs[i] + 0x20);
        return static_cast<int>(n);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
bool readList(Vehicle v, std::vector<uint32_t>& out) {
    out.clear();
    uintptr_t object = 0;
    uint32_t id = 0;
    if (g_fit != 1 || !vehicleObject(v, object, id)) return false;
    const uint64_t comp = lookComp(id);
    if (comp < 0x10000) return false;
    uint32_t raw[512];
    const int n = askList(comp, raw, 512);
    if (n <= 0) return false;
    out.assign(raw, raw + n);
    vehparts::tidy(out);
    return !out.empty();
}
bool dropMod(Vehicle v, uint32_t item) {
    __try {
        vh::invoke<void>(kRemoveModItem, v, static_cast<uint64_t>(item));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Its owner's parts on the vehicle here: what it lacks is fitted (a slot's old part goes with that), what is left over
// comes off, once a second until the list is its owner's, 5 times at most. True: it did something, or has more to do.
bool fitList(uint16_t net, Known& k, Vehicle v, uint64_t now) {
    if (g_fit != 1 || k.list.empty()) return false;
    const uint32_t want = vehparts::sum(k.list);
    if (!(k.fitOn == v) || k.fitSum != want) {
        k.fitOn = v;
        k.fitSum = want;
        k.fitTries = 0;
        k.fitAt = 0;
        k.fitDone = false;
    }
    if (k.fitDone) return false;
    if (k.fitAt && now - k.fitAt < 1000) return true;
    std::vector<uint32_t> have;
    if (!readList(v, have)) return true;  // not put together yet
    vehparts::Diff d = vehparts::diff(have, k.list);
    d.drop.erase(std::remove_if(d.drop.begin(), d.drop.end(),
                                [](uint32_t p) { return std::find(std::begin(kSirenParts), std::end(kSirenParts), p) != std::end(kSirenParts); }),
                 d.drop.end());
    if (d.none() || k.fitTries >= 5) {
        k.fitDone = true;
        if (d.none()) logf("veh fit: vehicle %u has all %zu parts of its owner's (after %d tries)", net, k.list.size(), k.fitTries);
        else
            logf("veh fit: vehicle %u: %zu of %zu parts not on and %zu left over after %d tries (first %08X / %08X)", net, d.add.size(), k.list.size(),
                 d.drop.size(), k.fitTries, d.add.empty() ? 0 : d.add[0], d.drop.empty() ? 0 : d.drop[0]);
        return false;
    }
    ++k.fitTries;
    k.fitAt = now;
    LARGE_INTEGER t0, t1, hz;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&t0);
    bool ok = true;
    for (uint32_t p : d.add) ok = ok && fitMod(v, p);
    const size_t adds = d.add.size();
    if (ok && readList(v, have)) {
        d = vehparts::diff(have, k.list);
        for (uint32_t p : d.drop)
            if (std::find(std::begin(kSirenParts), std::end(kSirenParts), p) == std::end(kSirenParts)) ok = ok && dropMod(v, p);
    }
    QueryPerformanceCounter(&t1);
    logf("veh fit: vehicle %u: fitted %zu, took off %zu, of its owner's %zu (try %d, %.1f ms)", net, adds, d.drop.size(), k.list.size(), k.fitTries,
         1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(hz.QuadPart));
    if (!ok) {
        g_fit = 0;
        logf("veh fit: off: fitting a part failed (guarded)");
    }
    return true;
}

// The parts of a vehicle of ours, told when they change.
void sendList(uint16_t net, Known& k, Vehicle v, bool handed, uint64_t now) {
    if (g_fit != 1 || now - k.listAt < 1000) return;
    k.listAt = now;
    // Handed to us before our copy had its maker's parts: those first. Until then ours are not the car's.
    if (handed && !k.list.empty() && fitList(net, k, v, now)) return;
    std::vector<uint32_t> have;
    if (!readList(v, have)) return;
    const uint32_t s = vehparts::sum(have);
    const bool steady = s == k.listRead;
    k.listRead = s;
    if (!steady) return;
    if (handed && !k.listBase) k.listBase = s;       // as we got it: its maker told the rest, or could not
    if (handed ? s == k.listBase : have == k.list) return;
    const auto chunks = vehparts::chunks(have);
    if (chunks.empty()) return;
    k.list = have;
    k.listBase = s;
    ++k.listVersion;
    for (size_t i = 0; i < chunks.size(); ++i) {
        Item it;
        it.kind = ITEM_NODE;
        it.net = net;
        it.node = static_cast<uint8_t>(vehparts::NODE_VEHPARTS + i);
        it.version = k.listVersion;
        it.data = chunks[i];
        g_relSend.push(it);
    }
    logf("veh fit: ours (vehicle %u): %zu parts sent", net, have.size());
}

// car_probe=1 (tests): what the game says of a car's look: its preset, paint, siren parts and the list of its fitted parts
// (_GET_MOD_ITEMS_ON_VEHICLE; how it fills its array is not known, so the first cells are shown as they come).
bool askModItems(Vehicle v, uint64_t* cells) {
    __try {
        vh::invoke<uint64_t>(0xA94B764BC661FD57ull, v, cells);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void probeLook(uint16_t net, Vehicle v, uint64_t model) {
    static uint64_t cells[8192];
    static int said = 0;
    static bool broken = false;
    if (++said > 150) return;
    uint32_t preset = 0, pri = 0, sec = 0;
    const bool haveP = readPreset(v, preset), haveC = readPaint(v, pri, sec);
    std::string s;
    char b[48];
    for (uint32_t part : kSirenParts) snprintf(b, sizeof b, " %llX", (unsigned long long)paintSlot(v, part)), s += b;
    s += " | parts:";
    if (!broken) {
        std::memset(cells, 0, sizeof cells);
        cells[0] = 256;  // the size a script array starts with
        broken = !askModItems(v, cells);
        int n = 0;
        for (int i = 0; i < 1024 && n < 40; ++i)
            if (cells[i]) snprintf(b, sizeof b, " %d:%llX", i, (unsigned long long)cells[i]), s += b, ++n;
        if (broken) s += " failed (guarded)";
    }
    logf("car probe: %u model %016llX preset %s%08X paint %s%08X %08X siren slots:%s", net, (unsigned long long)model, haveP ? "" : "?", preset,
         haveC ? "" : "?", pri, sec, s.c_str());
}

void applySiren(Vehicle v) {
    for (uint32_t part : kSirenParts) fitMod(v, part);
}

// ---- the parts ---------------------------------------------------------------------------------
// The title's own queries and setters (bit = door, wheel or window index). Guarded: one that fails turns them off.
bool g_partsBroken = false, g_burnoutBroken = false;

bool askParts(Vehicle v, uint8_t (&b)[vehstate::kParts]) {
    __try {
        for (int k = 0; k < vehstate::kBody; ++k) b[k] = 0;
        for (int i = 0; i < 6; ++i) {
            uint8_t bit = static_cast<uint8_t>(1 << i);
            if (vh::invoke<BOOL>(0xC3856EF8851E6EEBull, v, i)) b[vehstate::kDoorsOpen] |= bit;    // IS_VEHICLE_DOOR_FULLY_OPEN
            if (vh::invoke<BOOL>(0xFD52CBFD168644A9ull, v, i)) b[vehstate::kDoorsBroken] |= bit;  // IS_VEHICLE_DOOR_BROKEN
            if (vh::invoke<BOOL>(0x0522993D57192214ull, v, i, FALSE)) b[vehstate::kTyres] |= bit;  // IS_VEHICLE_TYRE_BURST
            if (!vh::invoke<BOOL>(0xC1FA4ED3F186EF59ull, v, i)) b[vehstate::kWindows] |= bit;      // IS_VEHICLE_WINDOW_INTACT
        }
        b[vehstate::kBody] = vehstate::health(vh::invoke<float>(0x81CC3E91BDEEC47Aull, v));    // GET_VEHICLE_BODY_HEALTH
        b[vehstate::kEngine] = vehstate::health(vh::invoke<float>(0xBC4DDF7E6F240053ull, v));  // GET_VEHICLE_ENGINE_HEALTH
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Glass {
    uint8_t seen = 0;
    uint64_t at = 0;
};
std::map<std::pair<uint64_t, uint64_t>, Glass> g_glass;  // by the car: its windows this game saw whole

// `knownGone`: the windows this car is known to miss.
bool readParts(Vehicle v, uint8_t (&b)[vehstate::kParts], uint8_t knownGone) {
    if (!g_cfg.vehParts || g_partsBroken) return false;
    if (askParts(v, b)) {
        const uint64_t now = nowMs();
        Glass& g = g_glass[{v.a, v.b}];
        if (now - g.at > 120000) g.seen = 0;  // not looked at for long: the game may have given the name to another car
        g.at = now;
        b[vehstate::kWindows] = vehstate::windowsGone(b[vehstate::kWindows], g.seen, knownGone);
        if (g_glass.size() > 512)
            for (auto it = g_glass.begin(); it != g_glass.end();) it = now - it->second.at > 120000 ? g_glass.erase(it) : std::next(it);
        return true;
    }
    g_partsBroken = true;
    logf("veh state: parts off: a vehicle query failed (guarded)");
    return false;
}

// What differs between `have` and `want` is put on `v`. Returns the calls made, -1 when one failed.
int putParts(Vehicle v, const uint8_t (&have0)[vehstate::kParts], const uint8_t (&want)[vehstate::kParts]) {
    __try {
        uint8_t have[vehstate::kParts];
        std::memcpy(have, have0, sizeof have);
        int calls = 0;
        if (vehstate::needsRepair(have, want)) {
            vh::invoke<void>(0x562E51A9867EED7Dull, v);  // SET_VEHICLE_FIXED
            return 1;  // the rest in a later frame (repairAndBreak)
        }
        if (std::abs(want[vehstate::kBody] - have[vehstate::kBody]) >= 8) {
            vh::invoke<void>(0x0D73985FAA33551Bull, v, vehstate::bodyToSet(want[vehstate::kBody]));  // SET_VEHICLE_BODY_HEALTH
            ++calls;
        }
        if (std::abs(want[vehstate::kEngine] - have[vehstate::kEngine]) >= 8) {
            vh::invoke<void>(0x74B9AB107423A466ull, v, vehstate::engineToSet(want[vehstate::kEngine]));  // SET_VEHICLE_ENGINE_HEALTH
            ++calls;
        }
        for (int i = 0; i < 6; ++i) {
            uint8_t bit = static_cast<uint8_t>(1 << i);
            bool broken = (want[vehstate::kDoorsBroken] & bit) != 0;
            if (broken && !(have[vehstate::kDoorsBroken] & bit)) {
                // Its last argument FALSE: the door falls off onto the ground. TRUE deleted it, and the door was seen
                // vanishing from the copy instead of falling (synctest 19-12, detach lane).
                vh::invoke<void>(0x5E39287F699930DFull, v, i, FALSE);  // SET_VEHICLE_DOOR_BROKEN
                ++calls;
            } else if (!broken && ((want[vehstate::kDoorsOpen] ^ have[vehstate::kDoorsOpen]) & bit)) {
                if (want[vehstate::kDoorsOpen] & bit) vh::invoke<void>(0x5B98DBEDAAF31C6Dull, v, i, FALSE, FALSE);  // SET_VEHICLE_DOOR_OPEN
                else vh::invoke<void>(0xE02F15F695C3DB46ull, v, i, FALSE);  // SET_VEHICLE_DOOR_SHUT
                ++calls;
            }
            if ((want[vehstate::kTyres] & bit) && !(have[vehstate::kTyres] & bit)) {
                vh::invoke<void>(0x7EBEF0D1E7E88C8Dull, v, i, FALSE, 1000.f);  // SET_VEHICLE_TYRE_BURST
                ++calls;
            }
            if ((want[vehstate::kWindows] & bit) && !(have[vehstate::kWindows] & bit)) {
                vh::invoke<void>(0xEA0D220E8BA0EA5Dull, v, i);  // REMOVE_VEHICLE_WINDOW
                ++calls;
            }
        }
        return calls;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool askBurnout(Vehicle v, bool& on) {
    __try {
        on = vh::invoke<BOOL>(0x03F9F3B7C0AFD657ull, v) != 0;  // IS_VEHICLE_IN_BURNOUT
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool putBurnout(Vehicle v, bool on) {
    __try {
        // SET_VEHICLE_BURNOUT, as rage.tools names it: its handler sets bit 1 of the vehicle's word at +0xFC, next to
        // the bit 2 IS_VEHICLE_IN_BURNOUT reads. 0x59D3075D3CDA5945, called here before, sets a flag of the entity's
        // own instead (rage.tools: _SET_VEHICLE_CAN_BE_COMMANDEERED) and never made a burnout.
        vh::invoke<void>(0x7DC679BC88D6D0F1ull, v, on ? TRUE : FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void burnoutFailed() {
    g_burnoutBroken = true;
    logf("veh state: burnout off: IS_VEHICLE_IN_BURNOUT or SET_VEHICLE_BURNOUT failed (guarded)");
}

std::string partsText(const vehstate::State& s) {
    char b[200];
    const char* lights = !(s.flags & vehstate::kLightsKnown) ? "not read"
                         : (s.flags & vehstate::kHighBeams)  ? "high beams"
                         : (s.flags & vehstate::kLights)     ? "on"
                                                             : "off";
    std::snprintf(b, sizeof b, "doors open 0x%02X broken 0x%02X, tyres 0x%02X, windows gone 0x%02X, body %u engine %u, lights %s%s",
                  s.parts[0], s.parts[1], s.parts[2], s.parts[3], s.parts[4], s.parts[5], lights,
                  (s.flags & vehstate::kBurnout) ? ", burnout" : "");
    return b;
}

// ---- the node ------------------------------------------------------------------------------------
// A vehicle entity under this id is announced: what we knew of the id was another's (its nodes follow).
// SIX M: a copy was given its owner's dents. A wheel or glass that falls with them is part of that shape, not new
// damage to tell the owner of: what is broken on it is read anew first.
void reshaped(uint16_t net, uint64_t now) {
    auto it = g_copies.find(net);
    if (it == g_copies.end()) return;
    it->second.baseKnown = false;
    it->second.baseAt = now + 1000;
}

void forget(uint16_t net) {
    g_known.erase(net);
    g_copies.erase(net);
}

// Blown up in its driver's game. IS_ENTITY_DEAD alone is not that: it is also true of a car whose engine died in a crash,
// burning or not, and such a car was blown up in the other games while it stood whole in its driver's. Measured in the
// running game (2026-12-23): a blast, or a fire that reaches the tank, leaves dead + petrol 0; a dead engine keeps its
// petrol (1.00), with or without a fire; a tank run down to 0.04 is burning but not dead yet.
bool isWreck(Vehicle v, bool& dead) {
    __try {
        dead = ENTITY::IS_ENTITY_DEAD(v) != FALSE && vh::invoke<float>(0x92AF6741E1A564CAull, v) <= 0.001f;  // GET_VEHICLE_PETROL_TANK_HEALTH
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// A copy blown up as its driver's was: loud, or quiet for a copy just made of a wreck (it blew up before we came).
bool blowUp(Vehicle v, bool quiet) {
    __try {
        ENTITY::SET_ENTITY_INVINCIBLE(v, FALSE);
        vh::invoke<void>(0x13A896288A231261ull, v, quiet ? FALSE : TRUE, quiet ? TRUE : FALSE, Entity{});  // EXPLODE_VEHICLE
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool g_wreckBroken = false;
bool g_polishBroken = false;
uint64_t g_polishLogAt = 0;
uint32_t g_polishApplied = 0, g_polishErrors = 0;

// The horn, the convertible roof and the dirt (D6, D15, D17). ViceHook's list has these natives unnamed; their names
// are rage.tools' (https://rage.tools, the same Xbox Series 1.0.2.1 build), and each was read in the exe before use:
// - _IS_PED_PRESSING_HORN (ped): the ped's player pressed control 0xC5 in the last 250 ms (game+0x4BE7370).
// - _PLAY_VEHICLE_HORN_FOR_DURATION (vehicle, ms): stops the horn, then sounds it for ms, or until stopped for -1
//   (game+0x4AA58D0: -1 is 1e8 s). _STOP_VEHICLE_HORN (vehicle) is the stop it starts with (game+0x158B360).
// - GET_CONVERTIBLE_ROOF_STATE (vehicle): 0 up; 2 down (what it answers for a roof with no animation running: flag 4
//   of +0x1C0, game+0x4EBF770). 1 and 3, while it moves, are GTA V's lowering and raising: not checked, so a moving
//   roof's state is logged. LOWER_CONVERTIBLE_ROOF and RAISE_CONVERTIBLE_ROOF (vehicle, at once).
// - GET_VEHICLE_DIRT_LEVEL (vehicle) -> 0..1 (+0xA4 of its drawable); SET_VEHICLE_DIRT_LEVEL (vehicle, 0..1) ignores
//   anything outside that (game+0x5E8B700).
constexpr uint64_t kPressingHorn = 0x379EC409C764E2E7ull, kHornFor = 0x73018455AC002583ull, kStopHorn = 0xF11E7CCD193A47CCull;
constexpr uint64_t kRoofState = 0xB0FD0B996326BA85ull, kLowerRoof = 0x2B04D92D74EB602Dull, kRaiseRoof = 0x7B979FB614C5499Eull;
constexpr uint64_t kGetDirt = 0x08DEC77710F86AAAull, kSetDirt = 0x116EA2F58A73CB9Full;
// A burning vehicle (D14). IS_ENTITY_ON_FIRE, START_ENTITY_FIRE and STOP_ENTITY_FIRE are named in ViceHook's list.
// START_ENTITY_FIRE is RDR2's (entity, intensity, bone index, fire flags): its handler fills the game's fire request
// with the entity, the bone at +0x18 (the game's own caller puts -1 there: none), the intensity at +0x24 and the flags
// at +0x34 (game+0x3C231A0). STOP_ENTITY_FIRE (entity, bool, bool) passes both on to the fire's stop (game+0x3C226A0);
// false, false is the plainest.
constexpr uint64_t kOnFireNow = 0x31DA83C1E4283C8Eull, kStartFire = 0x5BB297DD3B238BE7ull, kStopFire = 0x3BF3E1677C6F8AE2ull;
constexpr float kFireIntensity = 1.0f;
bool roofDown(int state) { return state == 1 || state == 2; }
// GET_VEHICLE_DIRT_LEVEL reads the vehicle's drawable without checking it is there: guarded on its own, so a vehicle
// with none costs its dirt and not the rest.
bool readDirt(Vehicle v, float& dirt) {
    __try {
        dirt = vh::invoke<float>(kGetDirt, v);
        return dirt >= 0.f && dirt <= 1.f;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
int g_roofSeen = -1;  // the last roof state read on our vehicle, logged when it changes
uint64_t g_hornSaidAt = 0;
// enter_lock_door (passenger.h) locks a car's driver's door here for a moment while we get in by G; the car's lock
// status reads 11 meanwhile. That lock is ours alone: a car we own is not sent as locked for it (the lock status it
// had before is), or every copy of it was locked with SET_VEHICLE_DOORS_LOCKED 2 and stayed so.
Vehicle g_doorLockHere;
int g_doorLockWas = 1;

bool engineRuns(Vehicle v) {
    __try {
        return vh::invoke<BOOL>(0xD33613CFE552CF8Aull, v) != FALSE;  // GET_IS_VEHICLE_ENGINE_RUNNING
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// S6/S7/S8 guarded native helpers (hashes verified against ViceHook sdk/inc/natives.h).
bool readPolish(Vehicle v, Ped me, vehstate::State& st) {
    if (g_polishBroken) return false;
    __try {
        if (pedInSeat(v, -1) == me && vh::invoke<BOOL>(kPressingHorn, me)) {
            st.flags2 |= vehstate::kHorn;
            if (nowMs() - g_hornSaidAt >= 5000) logf("veh polish: ours: horn pressed");
            g_hornSaidAt = nowMs();
        }
        float dirt = 0.f;
        if (readDirt(v, dirt)) st.dirt = static_cast<uint8_t>(dirt * vehstate::kDirtSteps + 0.5f);
        int roof = vh::invoke<int>(kRoofState, v);
        if (roof != g_roofSeen) {
            if (g_roofSeen >= 0 || roof) logf("veh polish: ours: convertible roof state %d (was %d)", roof, g_roofSeen);
            g_roofSeen = roof;
        }
        st.flags3 = roofDown(roof) ? vehstate::kRoofDown : 0;
        if (vh::invoke<BOOL>(kOnFireNow, v)) st.flags3 |= vehstate::kOnFire;
        st.flags2 |= vehstate::kBodyKnown;
        if (vh::invoke<BOOL>(0x2BD8340A7E0612F6ull, v)) st.flags |= vehstate::kSiren;        // IS_VEHICLE_SIREN_ON
        if (vh::invoke<BOOL>(0xC32047AEEAF9E21Bull, v)) st.flags2 |= vehstate::kSirenAudio;  // IS_VEHICLE_SIREN_AUDIO_ON
        if (engineRuns(v)) st.flags2 |= vehstate::kEngineOn;
        int lockSt = v == g_doorLockHere ? g_doorLockWas : vh::invoke<int>(0xB0DB962C379802EBull, v);  // GET_VEHICLE_DOOR_LOCK_STATUS
        if (lockSt >= 2) st.flags2 |= vehstate::kDoorsLocked;
        if (PED::IS_PED_IN_VEHICLE(me, v, FALSE, FALSE, FALSE)) {
            int idx = vh::invoke<int>(0x3F95236C1750883Bull);  // GET_PLAYER_RADIO_STATION_INDEX
            if (idx >= 0 && idx < 255) {
                st.radioStation = static_cast<uint32_t>(idx + 1);
                st.flags2 |= vehstate::kRadioKnown;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_polishBroken = true;
        ++g_polishErrors;
        logf("veh polish: off: readPolish failed (guarded)");
        return false;
    }
}

// The copy's siren. Until now it only got the police parts and SET_SIREN_WITH_NO_DRIVER, which lets a
// siren sound with no driver but turns none on: the others never saw or heard it. Read from the exe (VI's names for
// these are not known, so each is said by what it does):
// - IS_VEHICLE_SIREN_ON is the siren mode in bits 3-5 of the vehicle's byte +0x60 being non-zero (game+0x4AA6E70).
// - _0x23E82748BCEE97B8 (vehicle, mode 0..5, transition 0..2, time) is the one native that sets that mode
//   (game+0x4AA26A0 -> game+0x19B8100, which writes those bits): 0 off, 1 the default siren (the one the game falls back
//   to when a vehicle has not the asked one). Transition 0 and time 0: at once.
// - SET_VEHICLE_HAS_MUTED_SIRENS sets the vehicle's flag 0x23 (game+0x213B6B0), which is what IS_VEHICLE_SIREN_AUDIO_ON
//   reads as no sound (game+0x9ACD90): lights alone.
// Set when the copy's own siren differs from its driver's, at most every 1.5 s (so the game or the copy's driver
// turning it back is mended). Guarded with the rest of applyPolish.
constexpr uint64_t kSetSirenMode = 0x23E82748BCEE97B8ull;
void applySirenState(Copy& c, uint16_t net, const vehstate::State& st, uint64_t now) {
    bool lights = (st.flags & vehstate::kSiren) != 0;
    bool sound = lights && (st.flags2 & vehstate::kSirenAudio) != 0;
    bool on = vh::invoke<BOOL>(0x2BD8340A7E0612F6ull, c.v) != 0;                    // IS_VEHICLE_SIREN_ON
    bool heard = on && vh::invoke<BOOL>(0xC32047AEEAF9E21Bull, c.v) != 0;           // IS_VEHICLE_SIREN_AUDIO_ON
    if ((on == lights && heard == sound) || now - c.sirenAt < 1500) return;
    c.sirenAt = now;
    vh::invoke<void>(0xA8F21F3C1960BF50ull, c.v, lights && !sound ? TRUE : FALSE);  // SET_VEHICLE_HAS_MUTED_SIRENS
    if (on != lights) vh::invoke<void>(kSetSirenMode, c.v, lights ? 1 : 0, 0, 0);
    ++g_polishApplied;
    static int lines = 0;
    if (lines < 40) {
        ++lines;
        logf("veh polish: copy of vehicle %u: siren %s (it had it %s)%s", net, !lights ? "off" : sound ? "on with sound" : "on, lights alone",
             !on ? "off" : heard ? "on with sound" : "on, lights alone", lines == 40 ? " (last siren line)" : "");
    }
}

bool stopHorn(Vehicle v) {
    __try {
        vh::invoke<void>(kStopHorn, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// The copy's roof and dirt, as its driver's (sent only by a client that reads them: kBodyKnown).
void applyBody(Copy& c, uint16_t net, const vehstate::State& st, uint64_t now) {
    if (!(st.flags2 & vehstate::kBodyKnown)) return;
    float want = static_cast<float>(st.dirt) / vehstate::kDirtSteps;
    float have = 0.f;
    if (readDirt(c.v, have) && !(have >= want - 0.5f / vehstate::kDirtSteps && have <= want + 0.5f / vehstate::kDirtSteps)) {
        vh::invoke<void>(kSetDirt, c.v, want);
        ++g_polishApplied;
    }
    // On fire as its driver's: lit here when it is not burning, put out when its driver's is out and the fire is ours.
    bool burn = (st.flags3 & vehstate::kOnFire) != 0;
    bool burning = vh::invoke<BOOL>(kOnFireNow, c.v) != FALSE;
    if (burn && !burning && now - c.fireAt >= 3000) {
        c.fireAt = now;
        c.fireLit = true;
        vh::invoke<void>(kStartFire, c.v, kFireIntensity, -1, 0);
        ++g_polishApplied;
        logf("veh polish: copy of vehicle %u: on fire as its driver's", net);
    } else if (!burn && burning && c.fireLit) {
        c.fireLit = false;
        vh::invoke<void>(kStopFire, c.v, FALSE, FALSE);
        ++g_polishApplied;
        logf("veh polish: copy of vehicle %u: fire out as its driver's", net);
    }
    if (!burn && !burning) c.fireLit = false;
    bool down = (st.flags3 & vehstate::kRoofDown) != 0;
    int roof = vh::invoke<int>(kRoofState, c.v);
    if (down == roofDown(roof) || now - c.roofAt < 2000) return;
    c.roofAt = now;
    BOOL atOnce = now - c.since < 5000 ? TRUE : FALSE;  // a copy just made has it as its driver's at once
    vh::invoke<void>(down ? kLowerRoof : kRaiseRoof, c.v, atOnce);
    ++g_polishApplied;
    static int lines = 0;
    if (lines < 20) {
        ++lines;
        logf("veh polish: copy of vehicle %u: roof %s%s (its state was %d)", net, down ? "lowered" : "raised", atOnce ? " at once" : "", roof);
    }
}

constexpr uint64_t kSetIndicator = 0x1561A233A564614Aull;  // SET_VEHICLE_INDICATOR_LIGHTS (vehicle, left side, on)
void applyPolish(Copy& c, uint16_t net, const vehstate::State& st, uint64_t now) {
    if (g_polishBroken || now - c.since < 1500) return;
    __try {
        // The horn sounds on the copy while its driver presses it. SET_HORN_ENABLED, used before, only allows a horn
        // and sounds none (and turning it off left the copy with no horn at all).
        bool wantHorn = (st.flags2 & vehstate::kHorn) != 0;
        if (wantHorn != c.horn) {
            if (wantHorn) vh::invoke<void>(kHornFor, c.v, -1);
            else vh::invoke<void>(kStopHorn, c.v);
            c.horn = wantHorn;
            ++g_polishApplied;
        }
        applyBody(c, net, st, now);
        // SET_VEHICLE_INDICATOR_LIGHTS (vehicle, side, on) sets one side at a time: side TRUE the left, FALSE the right
        // (its handler, game+0x4A938A0 -> game+0x4A9D340, picks one of two light ids by the first bool and sets it to
        // the second; GTA V's order). It was called with (left, right), which lit the left one for the hazards and
        // never put it out. Both sides are set, and set again every 3 s while one is on (the game may cancel them).
        uint8_t wantInd = st.flags & (vehstate::kIndicatorLeft | vehstate::kIndicatorRight);
        if (wantInd != c.indicators || (wantInd && now - c.indicatorsAt >= 3000)) {
            vh::invoke<void>(kSetIndicator, c.v, TRUE, (wantInd & vehstate::kIndicatorLeft) ? TRUE : FALSE);
            vh::invoke<void>(kSetIndicator, c.v, FALSE, (wantInd & vehstate::kIndicatorRight) ? TRUE : FALSE);
            if (wantInd != c.indicators) {
                static int lines = 0;
                if (lines < 40) {
                    ++lines;
                    logf("veh polish: copy of vehicle %u: indicators %s", net,
                         wantInd == (vehstate::kIndicatorLeft | vehstate::kIndicatorRight) ? "both (hazards)"
                         : wantInd == vehstate::kIndicatorLeft ? "left" : wantInd ? "right" : "off");
                }
                ++g_polishApplied;
            }
            c.indicators = wantInd;
            c.indicatorsAt = now;
        }
        // Traffic with its driver in it runs whatever its state says (an owner before v33 says it only of the car it sits in).
        bool wantEngine = (st.flags2 & vehstate::kEngineOn) != 0 || pedInSeat(c.v, -1).valid();
        if (wantEngine != c.engineOn) {
            vh::invoke<void>(0x3465D18749B305EBull, c.v, wantEngine ? TRUE : FALSE, TRUE, FALSE);  // SET_VEHICLE_ENGINE_ON
            c.engineOn = wantEngine;
            ++g_polishApplied;
        }
        bool wantAud = (st.flags2 & vehstate::kSirenAudio) != 0;
        if (wantAud != c.sirenAudio) {
            vh::invoke<void>(0x4691430DE010F97Cull, c.v, wantAud ? TRUE : FALSE);  // SET_SIREN_WITH_NO_DRIVER
            c.sirenAudio = wantAud;
            ++g_polishApplied;
        }
        applySirenState(c, net, st, now);
        bool wantLock = (st.flags2 & vehstate::kDoorsLocked) != 0;
        if (wantLock != c.locked) {
            vh::invoke<void>(0xF8A2AA2669087595ull, c.v, wantLock ? 2 : 1);  // SET_VEHICLE_DOORS_LOCKED
            c.locked = wantLock;
            ++g_polishApplied;
        }
        if ((st.flags2 & vehstate::kRadioKnown) && st.radioStation != c.radio) {
            c.radio = st.radioStation;
            ++g_polishApplied;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_polishBroken = true;
        ++g_polishErrors;
        logf("veh polish: off: applyPolish failed (guarded)");
    }
}

// We joined again: other entities.
void reset() {
    g_known.clear();
    g_copies.clear();
    g_playerCar.clear();
    g_playerLeft.clear();
}

void onNode(uint16_t net, uint16_t version, const std::vector<uint8_t>& d) {
    vehstate::State st;
    if (!vehstate::read(d, st)) return;
    Known& k = g_known[net];
    if (st.preset && (!k.any || st.preset != k.st.preset)) logf("veh look: vehicle %u preset 0x%08X (its driver's)", net, st.preset);
    k.st = st;
    k.version = version;
    k.any = true;
}

void onList(uint16_t net, uint8_t node, uint16_t version, const std::vector<uint8_t>& d) {
    Known& k = g_known[net];
    k.listVersion = version;
    std::vector<uint32_t> all;
    if (!k.inbox.take(node - vehparts::NODE_VEHPARTS, d, all) || all == k.list) return;
    k.list = std::move(all);
    k.listBase = 0;
    logf("veh fit: vehicle %u: its owner's %zu parts are here", net, k.list.size());
}

void send(uint16_t net, Known& k, const vehstate::State& st) {
    k.st = st;
    k.any = true;
    k.sentAt = nowMs();
    Item it;
    it.kind = ITEM_NODE;
    it.net = net;
    it.node = vehstate::NODE_VEHSTATE;
    // Versions of their own, per vehicle: newer than what its last driver sent, whatever our other counter says.
    it.version = ++k.version;
    it.data = vehstate::data(st);
    g_relSend.push(it);
}

// The vehicles whose pose we report: the one we are in, and those of ours within 300 m (another player may damage one
// we left standing: SIX M, it was 30 m). Sent
// when it changes, and every 15 s while it is not intact.
void ours(Ped me, uint64_t now) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    for (auto& [local, mv] : g_myVehicles) {
        if (!mv.net || !ENTITY::DOES_ENTITY_EXIST(mv.veh)) continue;
        Vector3 c = ENTITY::GET_ENTITY_COORDS(mv.veh, FALSE);
        float dx = c.x - at.x, dy = c.y - at.y, dz = c.z - at.z;
        if (dx * dx + dy * dy + dz * dz > 300.f * 300.f && !PED::IS_PED_IN_VEHICLE(me, mv.veh, FALSE, FALSE, FALSE)) continue;
        Known& k = g_known[mv.net];
        sendList(mv.net, k, mv.veh, mv.handed, now);
        vehstate::State st = k.st;  // what a part that is off or unreadable keeps
        uint32_t preset = 0;
        // A car handed to us keeps the preset it came with: our copy of it may not have taken it.
        if (readPreset(mv.veh, preset) && preset && !(mv.handed && st.preset)) st.preset = preset;
        uint8_t parts[vehstate::kParts];
        if (readParts(mv.veh, parts, st.parts[vehstate::kWindows])) std::memcpy(st.parts, parts, sizeof st.parts);
        bool burning = false;
        if (g_cfg.vehBurnout && !g_burnoutBroken) {
            if (!askBurnout(mv.veh, burning)) burnoutFailed();
        }
        st.flags = burning ? vehstate::kBurnout : 0;
        bool lit = false, high = false;
        if (readLights(mv.veh, lit, high))
            st.flags |= vehstate::kLightsKnown | (lit ? vehstate::kLights : 0) | (high ? vehstate::kHighBeams : 0);
        if (g_paint == 1) {
            uint32_t pri = 0, sec = 0;
            if (readPaint(mv.veh, pri, sec)) {
                st.paintPri = pri;
                st.paintSec = sec;
            }
        }
        st.flags2 = 0;
        st.radioStation = 0;
        bool dead = false;
        if (g_cfg.vehWreck && !g_wreckBroken && isWreck(mv.veh, dead) && dead) st.flags2 |= vehstate::kWrecked;
        readPolish(mv.veh, me, st);
        if (!(k.read == mv.veh)) {
            k.read = mv.veh;
            logf("veh state: ours (vehicle %u) first reading: %s, preset 0x%08X", mv.net, partsText(st).c_str(), st.preset);
        }
        bool changed = vehstate::differs(st, k.st);  // k.st starts intact, with no preset
        bool again = !vehstate::intact(k.st) && k.sentAt && now - k.sentAt >= 15000;
        if (!changed && !again) continue;
        if (st.preset != k.st.preset) logf("veh look: ours (vehicle %u) preset 0x%08X sent", mv.net, st.preset);
        if (changed && now - k.saidAt >= 1000) {
            k.saidAt = now;
            logf("veh state: ours (vehicle %u) sent: %s", mv.net, partsText(st).c_str());
        }
        send(mv.net, k, changed ? st : k.st);
    }
}

// The preset on a copy: from 1.5 s after it was made, at most 3 tries 2 s apart.
// With its parts list known (`listed`) one try does: a preset this game knows is on at once, and any other look is in the list.
void dress(uint16_t net, Copy& c, uint32_t want, bool listed, uint64_t now) {
    if (!want || now - c.since < 1500) return;
    if (c.preset != want) {
        c.preset = want;
        c.tries = 0;
        c.said = false;
    }
    if (c.said || (c.tries && now - c.triedAt < (listed ? 400u : 2000u))) return;
    uint32_t have = 0;
    if (!readPreset(c.v, have)) return;
    if (have == want) {
        if (c.tries) logf("veh look: vehicle %u: preset 0x%08X applied (try %d)", net, want, c.tries);
        c.said = true;
        return;
    }
    if (listed && c.tries) {
        c.said = true;
        logf("veh look: vehicle %u: preset 0x%08X is not one this game has: its parts one by one", net, want);
        return;
    }
    if (c.tries >= 3) {
        c.said = true;
        logf("veh look: vehicle %u: preset 0x%08X refused after 3 tries (it has 0x%08X; another model made here?)", net, want, have);
        return;
    }
    ++c.tries;
    c.triedAt = now;
    // A preset may put parts back: they are read and put on again after it.
    c.haveRead = false;
    c.partsAfter = now + 500;
    logf("veh look: vehicle %u has preset 0x%08X: applying 0x%08X (try %d)", net, have, want, c.tries);
    if (!applyPreset(c.v, want)) {
        g_look = 0;
        logf("veh look: off: _APPLY_VEHICLE_PRESET_BY_HASH failed (guarded)");
    } else deformationsync::invalidate(net, now);
}

// Who gets in or out, for each copy: its doors are the animation's until 3 s after.
void watchBoarding(Ped me, uint64_t now) {
    auto busy = [now](uint16_t net) {
        auto f = g_copies.find(net);
        if (f != g_copies.end()) f->second.busyUntil = now + 3000;
    };
    for (auto& [pid, pr] : g_remotes) {
        if (pr.kind != ENTITY_PLAYER) continue;
        uint16_t& last = g_playerCar[pid];
        if (last != pr.vehNet) {
            if (last) g_playerLeft[pid] = last;
            busy(last);
            busy(pr.vehNet);
            last = pr.vehNet;
        }
        if (pr.board.phase == anim::P_BOARDING) busy(pr.board.veh);
        if (pr.board.phase == anim::P_LEAVING) {
            busy(g_playerLeft[pid]);
            // Still seated there: their copy opens the door as they get out, up to a second before they are. Taken for
            // ours, it went to the car's owner, whose game opened the door too, and the player could stay in the car.
            busy(last);
        }
        if (pr.haveMotion && now - pr.motionAt < 3000 && (pr.motion.bits & anim::MB_ENTERING)) busy(pr.motion.enterNet);
    }
    Vehicle ourTry;
    int seat = -3;
    if (!guardedEntering(me, ourTry, seat)) ourTry = Vehicle{};
    for (auto& [net, c] : g_copies) {
        if (!ENTITY::DOES_ENTITY_EXIST(c.v)) continue;
        bool weIn = PED::IS_PED_IN_VEHICLE(me, c.v, FALSE, FALSE, FALSE) != FALSE;
        bool moved = c.seatsRead && weIn != c.weIn;
        c.weIn = weIn;
        for (int s = -1; s < 3; ++s) {
            Entity sits = pedInSeat(c.v, s);
            if (c.seatsRead && !(sits == c.seats[s + 1])) moved = true;
            c.seats[s + 1] = sits;
        }
        c.seatsRead = true;
        if (moved || (ourTry.valid() && ourTry == c.v)) c.busyUntil = now + 3000;
    }
}

// SIX M: a copy can be hurt here once its owner's game takes our hits (carstate.h), but the one we sit in: only its
// owner's game may end that one. An older server passes no hits on: every copy stays whole but for its owner's state.
bool g_hitsGo = false;
// Crashes are its driver's own game's to judge, always: a copy led by its speed took a bump at 8 m/s for a wreck, its engine
// at 0 and on fire, and that was told to its driver, whose car burned for a bump that cost ours nothing (24-12-2026).
// It still dents. Bullets and blasts go on counting.
constexpr int kProofCrash = 8;
void shield(Copy& c, uint64_t now) {
    if (!c.crashProof && now - c.since >= 1500) {
        c.crashProof = true;
        ENTITY::SET_ENTITY_PROOFS(c.v, kProofCrash, FALSE);
    }
    const bool want = (c.weIn || !g_hitsGo) && now >= c.openUntil;
    if (want == c.shielded || now - c.since < 1500) return;
    c.shielded = want;
    ENTITY::SET_ENTITY_INVINCIBLE(c.v, want ? TRUE : FALSE);
}

// The parts and the burnout on a copy: only what differs from what we last put on it.
void repairAndBreak(uint16_t net, Copy& c, const vehstate::State& want, uint64_t now) {
    if (now - c.since < 1500 || now < c.partsAfter) return;
    if (g_cfg.vehParts && !g_partsBroken) {
        if (!c.haveRead) {
            if (!readParts(c.v, c.have.parts, want.parts[vehstate::kWindows])) return;
            c.haveRead = true;
        }
        uint8_t to[vehstate::kParts];
        std::memcpy(to, want.parts, sizeof to);
        bool busy = now < c.busyUntil;
        if (busy) {  // a repair shuts the doors too: it waits as they do
            to[vehstate::kDoorsOpen] = c.have.parts[vehstate::kDoorsOpen];
            if (vehstate::needsRepair(c.have.parts, to)) std::memcpy(to, c.have.parts, sizeof to);
        }
        if (std::memcmp(to, c.have.parts, sizeof to) != 0) {
            if (c.shielded) {  // opened now, put on at the next look
                c.openUntil = now + 1500;
                c.partsAfter = now + 100;
                return shield(c, now);
            }
            // SIX M: a repair is done at the frame's end and undoes all that is broken in that frame, before or after
            // it: alone in its frame, the rest at the next look.
            const bool repair = vehstate::needsRepair(c.have.parts, to);
            c.baseKnown = false;
            c.baseAt = now + 600;  // the setters do it at the frame's end, a door falls a moment later
            int calls = putParts(c.v, c.have.parts, to);
            if (calls < 0) {
                g_partsBroken = true;
                logf("veh state: parts off: a vehicle setter failed (guarded)");
                return;
            }
            if (repair) deformationsync::invalidate(net, now);
            if (repair) {
                std::memcpy(c.have.parts, vehstate::State{}.parts, sizeof to);
                c.partsAfter = now + 100;
            } else std::memcpy(c.have.parts, to, sizeof to);
            if (calls && now - c.saidAt >= 1000) {
                c.saidAt = now;
                logf("veh state: vehicle %u applied (%d calls): %s%s", net, calls, partsText(want).c_str(),
                     busy ? " (doors left: someone gets in or out)" : "");
            }
        }
    }
    if (g_cfg.vehBurnout && !g_burnoutBroken) {
        // A car no one drives (the server keeps it) burns nothing out, whatever its last driver said.
        auto info = g_vehInfo.find(net);
        bool on = (want.flags & vehstate::kBurnout) && !(info != g_vehInfo.end() && info->second.owner == 0);
        if (on != c.burnout) {
            if (!putBurnout(c.v, on)) return burnoutFailed();
            c.burnout = on;
            logf("veh state: vehicle %u burnout %s", net, on ? "on" : "off");
        }
    }
}

// The headlights and high beams on a copy: what differs from the copy's own reading, at most once a second and 3
// times for the same (if something keeps putting them back, it wins).
void lightUp(uint16_t net, Copy& c, uint8_t flags, uint64_t now) {
    if (!(flags & vehstate::kLightsKnown) || now - c.since < 1500 || now - c.lightsAt < 1000) return;
    bool lit = false, high = false;
    if (!readLights(c.v, lit, high)) return;
    const uint8_t want = flags & (vehstate::kLights | vehstate::kHighBeams);
    const uint8_t have = (lit ? vehstate::kLights : 0) | (high ? vehstate::kHighBeams : 0);
    if (want != c.lightsWant) {
        c.lightsWant = want;
        c.lightsTries = 0;
        if (c.highHeld && !(want & vehstate::kHighBeams))
            logf("veh lights: vehicle %u high beams off again (put back on %d times meanwhile)", net, c.highAgain);
        c.highHeld = false;
    }
    if (want == have) {
        if (now - c.lightsAt >= 10000) c.lightsTries = 0;  // it held: a later change of ours gets its tries
        return;
    }
    if (c.lightsTries > 3) return;
    c.lightsAt = now;
    if (++c.lightsTries > 3) {
        logf("veh lights: vehicle %u keeps lights %d high %d against its driver's %d %d: left as it is", net, (int)lit, (int)high,
             (int)!!(want & vehstate::kLights), (int)!!(want & vehstate::kHighBeams));
        return;
    }
    if (!putLights(c.v, want & vehstate::kLights, want & vehstate::kHighBeams, (want ^ have) & vehstate::kLights,
                   (want ^ have) & vehstate::kHighBeams)) {
        g_lights = 0;
        logf("veh lights: off: SET_VEHICLE_LIGHTS or SET_VEHICLE_FULLBEAM failed (guarded)");
        return;
    }
    // Set and read back at once: they took, and what turns them off later is the game's own dipping.
    bool litNow = false, highNow = false;
    if ((want & vehstate::kHighBeams) && readLights(c.v, litNow, highNow) && highNow) {
        c.highHeld = true;
        c.highAgain = 0;
    }
    if (now - c.lightsSaidAt >= 1000) {
        c.lightsSaidAt = now;
        logf("veh lights: vehicle %u had lights %d high %d: putting %d %d (try %d)", net, (int)lit, (int)high,
             (int)!!(want & vehstate::kLights), (int)!!(want & vehstate::kHighBeams), c.lightsTries);
    }
}

// The game dips the high beams of a car the player does not drive 0.75 to 1.25 s after they come on (its light logic,
// game+0x4EC4230). A copy's were given up on after 3 tries: they are put back on in the frame they go off instead.
void keepHighBeams() {
    if (g_lights != 1) return;
    for (auto& [net, c] : g_copies) {
        if (!c.highHeld) continue;
        auto f = g_remotes.find(net);
        if (f == g_remotes.end() || !f->second.spawned || !(f->second.ped == c.v) || !ENTITY::DOES_ENTITY_EXIST(c.v)) {
            c.highHeld = false;
            continue;
        }
        bool lit = false, high = false;
        if (!readLights(c.v, lit, high) || high) continue;
        ++c.highAgain;
        if (!putLights(c.v, true, true, false, true) || !readLights(c.v, lit, high) || !high) c.highHeld = false;
    }
}

void copies(Ped me, uint64_t now) {
    for (auto& [net, rm] : g_remotes) {
        if (rm.kind != ENTITY_VEHICLE || !rm.spawned || net >= 0xFF00 || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) continue;
        Copy& c = g_copies[net];
        if (!(c.v == rm.ped)) {
            c = Copy{};
            c.v = rm.ped;
            c.since = now;
            c.engineOn = engineRuns(c.v);  // as it is, not as assumed: a running one is then turned off when it should be
        }
    }
    // A copy that became ours (handed over) stops burning out with us at its wheel.
    for (auto& [net, c] : g_copies) {
        if (!c.burnout) continue;
        auto f = g_remotes.find(net);
        if (f != g_remotes.end() && f->second.spawned && f->second.ped == c.v) continue;
        if (ENTITY::DOES_ENTITY_EXIST(c.v)) putBurnout(c.v, false);
        c.burnout = false;
        logf("veh state: vehicle %u burnout off (no longer a copy)", net);
    }
    // Nor does it keep the horn its last driver was pressing.
    for (auto& [net, c] : g_copies) {
        if (!c.horn) continue;
        auto f = g_remotes.find(net);
        if (f != g_remotes.end() && f->second.spawned && f->second.ped == c.v) continue;
        if (ENTITY::DOES_ENTITY_EXIST(c.v)) stopHorn(c.v);
        c.horn = false;
    }
    // Nor does it stay locked because its last driver's was. 12-17 test of 0.3.5-beta.3: a player jacked our car, got
    // out, and we could never get back in. His game sent it locked (its driver's door locked for a moment by G, see
    // g_doorLockHere), our copy was locked to match, and the server gave us the wheel back while it was: ours from then
    // on, nobody unlocked it and we sent it locked to everyone. A car that becomes ours is opened here.
    for (auto& [net, c] : g_copies) {
        if (!c.locked && !c.crashProof) continue;
        auto f = g_remotes.find(net);
        if (f != g_remotes.end() && f->second.spawned && f->second.ped == c.v) continue;
        c.crashProof = false;
        if (!c.locked) continue;
        c.locked = false;
        if (!ENTITY::DOES_ENTITY_EXIST(c.v)) continue;
        vh::invoke<void>(0xF8A2AA2669087595ull, c.v, 1);  // SET_VEHICLE_DOORS_LOCKED, 1: unlocked
        logf("veh polish: vehicle %u is no longer a copy: unlocked (it was locked as its last driver's)", net);
    }
    watchBoarding(me, now);
    for (auto& [net, c] : g_copies) {
        auto f = g_remotes.find(net);
        if (f == g_remotes.end() || !f->second.spawned || !(f->second.ped == c.v) || !ENTITY::DOES_ENTITY_EXIST(c.v)) continue;
        if (!c.wrecked) shield(c, now);  // also one whose owner has not said yet how it looks
        auto k = g_known.find(net);
        if (!c.baseKnown && now - c.since >= 1500 && now >= c.baseAt)
            c.baseKnown = readParts(c.v, c.base, k != g_known.end() ? k->second.st.parts[vehstate::kWindows] : 0);
        if (k == g_known.end() || !k->second.any) continue;
        const bool listed = g_fit == 1 && !k->second.list.empty();
        if (g_look == 1) dress(net, c, k->second.st.preset, listed, now);
        if (listed && now - c.since >= 1500 && (c.said || !k->second.st.preset)) {
            const uint64_t before = k->second.fitAt;
            fitList(net, k->second, c.v, now);
            if (k->second.fitAt != before) {  // new parts are whole: what was broken goes on again after them
                c.haveRead = false;
                c.partsAfter = now + 500;
            }
        }
        const vehstate::State& st = k->second.st;
        if (g_paint == 1 && now - c.since >= 1500 && (st.paintPri || st.paintSec)) {
            uint32_t pri = 0, sec = 0;
            if (!readPaint(c.v, pri, sec) || pri != st.paintPri || sec != st.paintSec) applyPaint(c.v, st.paintPri, st.paintSec);
        }
        if ((st.flags & vehstate::kSiren) && now - c.since >= 1500 && !c.sirenParts) {
            applySiren(c.v);
            c.sirenParts = true;
        }
        bool wreck = (st.flags2 & vehstate::kWrecked) && g_cfg.vehWreck && !g_wreckBroken;
        bool deadHere = false;
        if (wreck && !c.wrecked && isWreck(c.v, deadHere) && deadHere) c.wrecked = true;  // it blew up here first (carstate.h)
        if (wreck && !c.wrecked && now - c.since >= 1500) {
            c.wrecked = true;
            bool quiet = now - c.since < 3000;  // the copy was made of a wreck
            Vector3 at = ENTITY::GET_ENTITY_COORDS(c.v, FALSE);
            boom::theirs(at.x, at.y, at.z, now);  // its explosion here is not ours to tell
            if (!blowUp(c.v, quiet)) {
                g_wreckBroken = true;
                logf("veh state: wrecks off: EXPLODE_VEHICLE failed (guarded)");
            } else {
                logf("veh state: vehicle %u blew up in its driver's game: blown up here%s", net, quiet ? " (quietly: a wreck when made)" : "");
            }
        }
        if (!wreck) c.wrecked = false;
        if (c.wrecked) continue;  // a wreck is left as it is
        repairAndBreak(net, c, k->second.st, now);
        lightUp(net, c, k->second.st.flags, now);
        applyPolish(c, net, k->second.st, now);
    }
    if (now - g_polishLogAt >= 60000) {
        if (g_polishLogAt && (g_polishApplied || g_polishErrors))
            logf("veh polish: applied %u, err %u", g_polishApplied, g_polishErrors);
        g_polishLogAt = now;
    }
}

// Four times a second.
void step(Ped me, uint64_t now) {
    if (g_myId < 0 || !me.valid() || !on()) return;
    keepHighBeams();
    if (now - g_lastStep < 250) return;
    g_lastStep = now;
    ours(me, now);
    copies(me, now);
}

}  // namespace vsync
