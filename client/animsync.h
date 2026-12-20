// Animation sync in the game: the ped guard, getting in and out of vehicles with the animation, the jump, the
// stances (down, ducking, climbing), punches, a remote car's steering and pedals, and the jack guard.
// The decisions that need no game are in anim.h (anim_test.exe checks them). Included by vimp.cpp inside its
// namespace, after the remotes and before drive(); every new thing can be turned off in vimp.ini.
#pragma once

// ---- game functions checked by their first bytes ------------------------------------------------
// Addresses in larp-image-b99f876b74d4a77f (the image this build runs as; preferred base 0x140000000). Each one is
// called only if its first 16 bytes are what the dump (game_scarlett_master.exe) has there.
struct GameFn {
    uint32_t rva;
    uint8_t head[16];
    const char* what;
};

bool headBytes(uintptr_t at, uint8_t (&b)[16]) {
    __try {
        std::memcpy(b, reinterpret_cast<const void*>(at), 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The dump's bytes, or the same function with the layer's jump over its start (headcheck.h) that leads to code.
bool headMatches(uintptr_t base, const GameFn& f) {
    uint8_t b[16];
    if (!headBytes(base + f.rva, b)) return false;
    if (std::memcmp(b, f.head, 16) == 0) return true;
    if (!headcheck::hooked(b, f.head)) return false;
    int32_t rel = 0;
    std::memcpy(&rel, b + 1, 4);
    MEMORY_BASIC_INFORMATION mi{};
    const auto* to = reinterpret_cast<const void*>(base + f.rva + 5 + static_cast<intptr_t>(rel));
    if (!VirtualQuery(to, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        !(mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
    static std::set<uint32_t> said;
    if (said.insert(f.rva).second) logf("the %s at +0x%X is hooked by the layer (a jump to code): used as the game uses it", f.what, f.rva);
    return true;
}

bool readByte(uintptr_t a, uint8_t& v) {
    __try { v = *reinterpret_cast<const uint8_t*>(a); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

std::string headText(uintptr_t base, uint32_t rva) {
    std::string t;
    for (int i = 0; i < 16; ++i) {
        uint8_t b = 0;
        if (!readByte(base + rva + i, b)) return t + "??";
        char h[4];
        std::snprintf(h, sizeof h, "%02X ", b);
        t += h;
    }
    return t;
}

// ---- 1. ped guard --------------------------------------------------------------------------------
// A ped far away is kept in a simplified form without some of its parts (components). Several task natives read
// the part without checking it is there and close the game. The game looks a part up by the ped's id (the u32 at
// the ped's +0x9C; a ped's id has (id & 0x3E0000) == 0x60000): 0 means the ped has none. Before any order to a
// remote ped we look its parts up the same way; none of them: no order this frame.
const GameFn kPedParts[] = {
    {0x4DA10F0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "tasks"},
    {0x4E59150, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "clear tasks"},
    {0x4E371C0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x34, 0x81, 0xE1}, "give task"},
    {0x4EF6280, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "give task 2"},
    {0x4F03110, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x23, 0x81, 0xE1}, "damage"},
    {0x50A16E0, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x34, 0x81, 0xE1}, "clothes"},
};
constexpr int kPedOrderParts = 4;  // the first four: what an order (task, clear, give) reads
int g_pedGuard = -1;               // -1 not checked yet, 0 off, 1 on

uint64_t pedPart(uintptr_t base, int i, uint32_t id) {
    using Fn = uint64_t (*)(uint32_t);
    __try { return reinterpret_cast<Fn>(base + kPedParts[i].rva)(id); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// The ped's id (u32 at its +0x9C), 0 when it does not resolve.
uint32_t pedId(Ped p) {
    uintptr_t e = resolveEntity(&p);
    uint32_t id = 0;
    if (!e || !readU32(e + 0x9C, id)) return 0;
    return id;
}

// Once, with our own ped (which has every part): the functions are the dump's, and the id is a ped's.
void pedGuardInit(Ped me) {
    if (g_pedGuard >= 0) return;
    if (!g_cfg.pedGuard) {
        g_pedGuard = 0;
        logf("ped guard: off (ped_guard=0)");
        return;
    }
    uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!base) { g_pedGuard = 0; logf("ped guard: off (no game image)"); return; }
    for (const GameFn& f : kPedParts)
        if (!headMatches(base, f)) {
            g_pedGuard = 0;
            logf("ped guard: off: the %s lookup at +0x%X is not what the dump has (%s)", f.what, f.rva, headText(base, f.rva).c_str());
            return;
        }
    uint32_t id = pedId(me);
    if ((id & 0x3E0000) != 0x60000) {
        g_pedGuard = 0;
        logf("ped guard: off: our own ped's id 0x%08X is no ped id (+0x9C is not the id in this build?)", id);
        return;
    }
    std::string parts;
    for (int i = 0; i < 6; ++i) {
        uint64_t c = pedPart(base, i, id);
        char b[64];
        std::snprintf(b, sizeof b, " %s %s", kPedParts[i].what, c ? "yes" : "NO");
        parts += b;
        if (i < kPedOrderParts && !c) {
            g_pedGuard = 0;
            logf("ped guard: off: our own ped has no %s part (id 0x%08X)", kPedParts[i].what, id);
            return;
        }
    }
    g_pedGuard = 1;
    logf("ped guard: on (6 lookups match the dump; our ped id 0x%08X:%s)", id, parts.c_str());
}

// true: the ped can take orders (or the guard is off). `why` gets what it lacks.
bool pedOrdersOk(Ped p, const char** why = nullptr) {
    if (g_pedGuard != 1) return true;
    uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    uint32_t id = pedId(p);
    if (!id) { if (why) *why = "it does not resolve"; return false; }
    if ((id & 0x3E0000) != 0x60000) { if (why) *why = "its id is no ped id"; return false; }
    for (int i = 0; i < kPedOrderParts; ++i)
        if (!pedPart(base, i, id)) {
            if (why) *why = kPedParts[i].what;
            return false;
        }
    return true;
}

// A remote ped, once a frame before any order: logged when it changes. Not ok: only placed (an entity call, no
// part read) when far off its pose.
bool remoteOrdersOk(uint16_t id, Remote& rm, uint64_t now) {
    const char* why = "";
    bool ok = pedOrdersOk(rm.ped, &why);
    if (ok == !rm.guardBlocked) return ok;
    rm.guardBlocked = !ok;
    if (!ok) {
        ++rm.guardBlocks;
        logf("ped guard: player %u (%s) cannot take orders (no %s part: simplified, far?): none until it can (time %d)", id,
             rm.name.c_str(), why, rm.guardBlocks);
        bb(id, "guard-block");
    } else {
        logf("ped guard: player %u (%s) takes orders again", id, rm.name.c_str());
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
    }
    (void)now;
    return ok;
}

// ---- 2. getting in and out with the animation -------------------------------------------------
// The network id of a vehicle of this game (a remote's copy, or ours with an id); 0: none.
uint16_t netOfVehicle(Vehicle v) {
    if (!v.valid()) return 0;
    for (auto& [n, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && rm.spawned && rm.ped == v && n < 0xFF00) return n;
    for (auto& [l, mv] : g_myVehicles)
        if (mv.veh == v) return mv.net;
    return 0;
}

float distTo(Entity a, Entity b) {
    Vector3 p = ENTITY::GET_ENTITY_COORDS(a, FALSE), q = ENTITY::GET_ENTITY_COORDS(b, FALSE);
    return std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z));
}

// enter_no_jack: a player at the wheel here (us, or another player's copy). A copy that walks in to a passenger seat
// past such a driver may take the driver's door and pull them out: 12-13 test of 0.2.8-beta.8, Atomik0 pressed G by
// ItsLenny's car, and in ItsLenny's game Atomik0's copy opened the driver's door and ItsLenny was out 929 ms later.
bool playerAt(Ped p) {
    if (!p.valid()) return false;
    if (p == PLAYER::PLAYER_PED_ID()) return true;
    for (auto& [net, r] : g_remotes)
        if (r.kind == ENTITY_PLAYER && r.spawned && r.ped == p) return true;
    return false;
}
int g_noJack = 0;  // copies seated at once, or stopped jacking, for the log

void forcePedUpdate(Ped p);  // below

// Once a frame for a remote player: true while its getting in or out plays (no walk order, no placing, no seating).
bool boardRemote(uint16_t id, Remote& rm, uint64_t now) {
    static const anim::BoardParams k;
    // Just out of a moving car: the car goes on past it. Told each frame that the two do not collide; before, the copy
    // was picked up by the bonnet and carried along (2 of 4 on 2026-12-22).
    static const bool haveNoHit = nativeExists(0x7DDC3C721FC840F9ull) != FALSE;  // SET_ENTITY_NO_COLLISION_ENTITY
    if (haveNoHit && rm.bailedAt && now - rm.bailedAt < 1000 && rm.bailedFrom.valid() && ENTITY::DOES_ENTITY_EXIST(rm.bailedFrom))
        vh::invoke<void>(0x7DDC3C721FC840F9ull, rm.ped, rm.bailedFrom, TRUE);
    anim::BoardIn in;
    in.enabled = g_cfg.enterAnim;
    in.seatedNet = rm.vehNet;
    in.seatedSeat = rm.seat;
    // A MOTION node older than 6 s says nothing about getting in now (its sender may have gone quiet). SIX M: 3 s was less than
    // climbing in takes, and the node comes only when it changes: its copy got out again for a moment.
    bool fresh = rm.haveMotion && now - rm.motionAt < 6000;
    in.entering = fresh && (rm.motion.bits & anim::MB_ENTERING) && rm.motion.enterNet;
    in.leaving = fresh && (rm.motion.bits & anim::MB_LEAVING) && rm.vehNet;
    in.enterNet = rm.motion.enterNet;
    in.enterSeat = rm.motion.enterSeat;
    uint16_t target = rm.board.phase == anim::P_BOARDING ? rm.board.veh : in.entering ? in.enterNet : rm.vehNet;
    Vehicle v = vehicleFor(target);
    in.vehExists = v.valid() && ENTITY::DOES_ENTITY_EXIST(v);
    in.dist = in.vehExists ? distTo(rm.ped, v) : 1e9f;
    // Into a seat on the right from the wheel's side: it goes round with its player first. Told to get in from there it went
    // for the driver's door. Only on foot: one that sat there already (0.4 m right of the middle) was put out and in again, every frame.
    if (in.entering && in.vehExists && rm.board.phase == anim::P_NONE && !PED::IS_PED_IN_ANY_VEHICLE(rm.ped, FALSE, FALSE, TRUE) && in.enterSeat >= 0 && in.enterSeat % 2 == 0 && playerAt(pedInSeat(v, -1))) {
        const Vector3 a = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE), b = ENTITY::GET_ENTITY_COORDS(v, FALSE);
        const float h = ENTITY::GET_ENTITY_HEADING(v);
        if ((a.x - b.x) * std::cos(h) + (a.y - b.y) * std::sin(h) < 0.8f) in.entering = false;
    }
    in.drivesOff = in.vehExists && ENTITY::GET_ENTITY_SPEED(v) > anim::kDrivesOffMps;
    in.inAny = PED::IS_PED_IN_ANY_VEHICLE(rm.ped, FALSE, FALSE, FALSE);
    if (in.inAny) {
        Vehicle mine = vh::invoke<Entity>(0xE5D157829F6B52FEull, rm.ped, FALSE);  // GET_VEHICLE_PED_IS_USING
        in.fast = mine.valid() && anim::carFast(ENTITY::GET_ENTITY_SPEED(mine));
        Pose drawn;
        in.drawnSeated = in.fast && !rm.vehNet && poseAt(rm, renderTime(rm, now), drawn) && (drawn.flags & F_VEHICLE);
    }
    in.inTarget = in.vehExists && PED::IS_PED_IN_VEHICLE(rm.ped, v, FALSE, FALSE, FALSE);
    if (rm.board.phase == anim::P_NONE && !in.entering && !(in.inAny && (!rm.vehNet || in.leaving))) {  // the usual case
        if (!rm.vehNet) rm.board.refused = 0;
        if (!in.inAny) rm.board.leaveGaveUp = false;
        return false;
    }
    // enter_no_jack: a copy walking in that starts to pull a player out is stopped and seated at once.
    if (g_cfg.enterNoJack && rm.board.phase == anim::P_BOARDING && in.vehExists && !in.inTarget &&
        vh::invoke<bool>(0xE2049E25B51B006Eull, rm.ped)) {  // IS_PED_JACKING
        Entity victim = vh::invoke<Entity>(0x6042CBD2AB795862ull, rm.ped);  // GET_JACK_TARGET
        if (playerAt(victim) && rm.board.seat >= 0) {
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
            PED::SET_PED_INTO_VEHICLE(rm.ped, v, rm.board.seat);
            ++g_noJack;
            logf("enter anim: player %u (%s) was pulling a player out of vehicle %u: stopped, seated in seat %d (%d so far)", id,
                 rm.name.c_str(), rm.board.veh, rm.board.seat, g_noJack);
            rm.board = anim::BoardState{};
            rm.board.refused = target;
            return false;
        }
    }
    anim::BoardOut o = anim::boardStep(k, rm.board, in, now);
    if (o.act == anim::A_NONE) return o.hold;
    const char* guardWhy = "";
    bool canOrder = pedOrdersOk(rm.ped, &guardWhy);
    switch (o.act) {
    case anim::A_ENTER: {
        // Someone else sits in that seat here (us, or another copy): the animation would pull them out.
        Entity sitting = pedInSeat(vehicleFor(o.veh), o.seat);
        if (sitting.valid() && sitting != rm.ped) {
            logf("enter anim: player %u (%s) gets into seat %d of vehicle %u, taken here: no animation (seated when its "
                 "VEHICLE node says)", id, rm.name.c_str(), o.seat, o.veh);
            rm.board = anim::BoardState{};
            rm.board.refused = o.veh;
            return false;
        }
        // enter_no_jack: a passenger seat past a player at the wheel here (until v37 seated at once).
        if (g_cfg.enterNoJack && o.seat >= 0 && canOrder && playerAt(pedInSeat(vehicleFor(o.veh), -1))) {
            // SIX M: it climbs in, told to pull no one out; one that starts to is seated at once (above).
            TASK::TASK_ENTER_VEHICLE(rm.ped, vehicleFor(o.veh), 20000, o.seat, 2.0f, anim::kGentleEnter);
            ++g_noJack;
            logf("enter anim: player %u (%s) climbs into seat %d of vehicle %u, a player at its wheel (%d so far)", id, rm.name.c_str(), o.seat,
                 o.veh, g_noJack);
            rm.follow.lastIssued = 0;
            return true;
        }
        if (!canOrder) {
            logf("enter anim: player %u (%s) cannot take orders (no %s part): no animation into vehicle %u", id, rm.name.c_str(),
                 guardWhy, o.veh);
            rm.board = anim::BoardState{};
            rm.board.refused = o.veh;
            return false;
        }
        bb(id, "enter-vehicle", nullptr, static_cast<float>(o.seat));
        TASK::TASK_ENTER_VEHICLE(rm.ped, vehicleFor(o.veh), 20000, o.seat, 2.0f, 1);
        logf("enter anim: player %u (%s) TASK_ENTER_VEHICLE into vehicle %u seat %d, %.1f m away (%s)", id, rm.name.c_str(), o.veh,
             o.seat, in.dist, o.why);
        rm.follow.lastIssued = 0;
        return true;
    }
    case anim::A_SEAT: {
        Vehicle sv = vehicleFor(rm.vehNet);
        // Someone else sits there here: left to the usual seating, which waits for the seat.
        Entity sitting = sv.valid() ? pedInSeat(sv, rm.seat) : Entity{};
        if (sitting.valid() && sitting != rm.ped) {
            logf("enter anim: player %u (%s) gave up the animation (%s): seat %d of vehicle %u is taken here", id, rm.name.c_str(), o.why,
                 rm.seat, rm.vehNet);
            return false;
        }
        if (sv.valid() && canOrder) {
            bb(id, "enter-seat-now", nullptr, static_cast<float>(rm.seat));
            PED::SET_PED_INTO_VEHICLE(rm.ped, sv, rm.seat);
        }
        rm.lastSeatTry = now;
        logf("enter anim: player %u (%s) gave up the animation (%s): put in vehicle %u seat %d", id, rm.name.c_str(), o.why, rm.vehNet,
             rm.seat);
        return false;
    }
    case anim::A_CANCEL:
        if (canOrder) {
            bb(id, "enter-cancel");
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        }
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        logf("enter anim: player %u (%s) stops getting into vehicle %u (%s)", id, rm.name.c_str(), o.veh, o.why);
        return false;
    case anim::A_LEAVE: {
        Vehicle cur = vh::invoke<Entity>(0xE5D157829F6B52FEull, rm.ped, FALSE);  // GET_VEHICLE_PED_IS_USING
        if (!canOrder || !cur.valid()) {
            rm.board.phase = anim::P_NONE;
            rm.board.leaveGaveUp = true;
            logf("leave anim: player %u (%s) cannot be told to get out (%s): the old way", id, rm.name.c_str(),
                 cur.valid() ? guardWhy : "no vehicle");
            return false;
        }
        const float carSpeed = ENTITY::GET_ENTITY_SPEED(cur);
        const int flags = g_cfg.leaveFlags;
        bb(id, "leave-vehicle", nullptr, static_cast<float>(flags));
        TASK::TASK_LEAVE_VEHICLE(rm.ped, cur, flags, Entity{}, 0, 0);
        logf("leave anim: player %u (%s) TASK_LEAVE_VEHICLE flags %d (car at %.1f m/s)", id, rm.name.c_str(), flags, carSpeed);
        return true;
    }
    case anim::A_BAIL: {
        // Its player jumped out: it is put where its player is, with its player's speed. Its player's ragdoll then puts
        // it down (stanceRemote).
        Pose p;
        if (!canOrder || !poseAt(rm, renderTime(rm, now), p)) return false;
        bb(id, "bail");
        Vehicle from = vh::invoke<Entity>(0xE5D157829F6B52FEull, rm.ped, FALSE);  // GET_VEHICLE_PED_IS_USING
        if (haveNoHit && from.valid()) vh::invoke<void>(0x7DDC3C721FC840F9ull, rm.ped, from, TRUE);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(p.vel[0], p.vel[1], p.vel[2]));
        forcePedUpdate(rm.ped);
        rm.bailedAt = now;
        rm.bailedFrom = from;
        rm.leaving = 0;
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        logf("leave anim: player %u (%s) jumped out of a moving car: its copy taken out to its pose (%s)", id, rm.name.c_str(),
             PED::IS_PED_IN_ANY_VEHICLE(rm.ped, FALSE, FALSE, FALSE) ? "still in it this frame" : "out");
        return false;
    }
    case anim::A_LEAVE_FAIL:
        logf("leave anim: player %u (%s) still in after 4 s (flags %d): the old way (TASK_LEAVE_ANY_VEHICLE)", id, rm.name.c_str(),
             g_cfg.leaveFlags);
        rm.leaving = 0;
        return false;
    case anim::A_DONE: {
        Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        Pose p;
        float off = 0;
        if (poseAt(rm, renderTime(rm, now), p)) off = std::hypot(p.pos[0] - c.x, p.pos[1] - c.y);
        logf("%s anim: player %u (%s) %s after %llu ms, %.1f m from its pose", o.why[0] == 'o' ? "leave" : "enter", id,
             rm.name.c_str(), o.why, (unsigned long long)(now - rm.board.since), off);
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        if (std::string(o.why) == "sat down with the animation") rm.lastSeatTry = now;
        return false;
    }
    default:
        return o.hold;
    }
}

// What we are getting into, for our MOTION node: (vehicle net, seat), or false.
bool ourEntering(Ped me, uint16_t& net, int8_t& seat) {
    static bool broken = false;
    if (broken) return false;
    Vehicle v;
    int s = -3;
    if (!guardedEntering(me, v, s)) {
        broken = true;
        logf("motion: GET_VEHICLE_PED_IS_ENTERING failed; getting in is not sent");
        return false;
    }
    if (!v.valid() || s < -1 || s > 14) return false;
    net = netOfVehicle(v);
    seat = static_cast<int8_t>(s);
    return net != 0;
}

// ---- 3 and 4. our motion and jump ---------------------------------------------------------------
anim::JumpDetector g_jump;
anim::MotionNode g_motionSent;
bool g_motionSentOnce = false;
uint64_t g_motionSentAt = 0;

// jump_vz_air: whether the ped is in the air (IS_ENTITY_IN_AIR) and ragdolling; both false when the native is missing.
void airRead(Ped me, bool& inAir, bool& ragdoll) {
    static const bool haveInAir = nativeExists(0xB68DFF497791C813ull) != FALSE;
    if (!haveInAir) return;
    __try {
        inAir = vh::invoke<BOOL>(0xB68DFF497791C813ull, me) != 0;
        ragdoll = PED::IS_PED_RAGDOLL(me) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        inAir = false;
    }
}

// Cover. This build has no "in cover" native: IS_PED_GOING_INTO_COVER and IS_PED_AIMING_FROM_COVER are
// stubs that always answer 0 (game+0x4BD06E0, game+0x4BCFC10). TASK_PUT_PED_DIRECTLY_INTO_COVER, TASK_ENTER_COVER and
// _TASK_PUT_PED_DIRECTLY_INTO_COVER_FROM_COORDS all build task type 0x19D = 413 (ctor game+0x3AD6610, the type at +0xD0
// as the jump task's 439, which GET_IS_TASK_ACTIVE reads). Whether a player's own cover runs that task too is not known
// yet: "cover:" lines and the task probe on the first cover press say so.
constexpr int kCoverTask = 0x19D;
bool g_ourCover = false;  // our ped's cover task runs (sent as motion 9)
bool guardedInCover(Ped p, bool& out) {
    __try {
        out = TASK::GET_IS_TASK_ACTIVE(p, kCoverTask) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Into cover where it stands: no time limit, peeking and firing allowed, no blend, its facing the game's own (from
// the cover it finds), no cover point, no entry animation. The two last arguments, new in this build, are left FALSE.
bool guardedCoverTask(Ped p, const float at[3]) {
    __try {
        TASK::TASK_PUT_PED_DIRECTLY_INTO_COVER(p, vec(at[0], at[1], at[2]), -1, TRUE, 0.0f, FALSE, FALSE, 0, FALSE, FALSE, FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Every pose (20 Hz): the jump (its edge is the EVENT_JUMP), the motion node when it changes (at most 10 a second).
// Returns the pose flags with the jump flag as the detector says.
// Ladders: whether a ped is on one (the ped's own flag, read from the exe: game+0x50E1AC0 tests bit 0x20 at +0xE40,
// next to IS_PED_CLIMBING's bit), and the copy's ladder task. TASK_CLIMB_LADDER's arguments are not documented: p1
// and p4 are floats kept as given, p6 a position; it searches for the ladder from the ped's own position.
bool guardedOnLadder(Ped p, bool& out) {
    __try {
        out = PED::_IS_PED_CLIMBING_LADDER(p) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedLadderTask(Ped p, const float at[3]) {
    __try {
        TASK::TASK_CLIMB_LADDER(p, 1.0f, FALSE, FALSE, 1.0f, FALSE, vec(at[0], at[1], at[2]));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Under water: IS_PED_SWIMMING_UNDER_WATER is the ped's submerged level being 1.0 (read from the exe: game+0x2144910
// compares the level at +0x44 with 1.0), so wholly under, not wading or swimming at the surface.
bool guardedUnderWater(Ped p, bool& out) {
    __try {
        out = PED::IS_PED_SWIMMING_UNDER_WATER(p) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The diving motion states, the joaat of V's names. The game's motion code compares them beside MotionState_Crouch_*
// and MotionState_Walk (game+0x9C4330, +0x9C4AA0), which FORCE_PED_MOTION_STATE already gives copies.
constexpr uint32_t kDiveIdle = 0x4848CDEDu, kDiveSwim = 0x916E828Cu, kTreadWater = 0xD1BF11C7u;

uint8_t ourMotion(Ped me, uint8_t flags, float vz, uint64_t now, bool& jumped) {
    g_jump.vz = g_cfg.jumpVz;
    bool inVeh = (flags & F_VEHICLE) != 0;
    bool native = (flags & F_JUMP) != 0;
    g_jump.vzAir = g_cfg.jumpVzAir;
    const bool swimming = (flags & F_SWIM) != 0;
    bool inAir = false, ragdoll = false;
    if (!swimming && g_jump.needsAirCheck(vz) && !inVeh && me.valid()) airRead(me, inAir, ragdoll);  // jump_vz_air: only in the air
    // Ragdolling (and getting up from it) moves the ped up at once: not a jump until settleMs after (anim.h).
    const bool ragNow = PED::IS_PED_RAGDOLL(me) != 0;
    if (ragNow) g_jump.unsettle(now);
    const int settledBefore = g_jump.settledOut;
    jumped = g_jump.step(now, native, vz, !inVeh, (flags & F_CLIMB) != 0, inAir, ragdoll, swimming);
    if (jumped)
        logf("jump: ours starts (%s, rising %.1f m/s)", native ? "IS_PED_JUMPING" : "rising fast", vz);
    else if (g_jump.settledOut != settledBefore && g_jump.settledOut <= 50)
        logf("jump: ours rises %.1f m/s just out of a vehicle, a ragdoll or a teleport: no jump (%d so far)", vz, g_jump.settledOut);
    flags = static_cast<uint8_t>(g_jump.held ? flags | F_JUMP : flags & ~F_JUMP);
    {
        // Our own falls in the log (seldom seen in tests so far: whether IS_PED_FALLING tells them here).
        static uint64_t fellAt = 0;
        bool falling = PED::IS_PED_FALLING(me);
        if (falling && !fellAt) {
            fellAt = now;
            logf("motion: ours falls (IS_PED_FALLING)");
        } else if (!falling && fellAt) {
            logf("motion: ours lands after %.1f s falling", static_cast<float>(now - fellAt) / 1000.0f);
            fellAt = 0;
        }
    }
    anim::MotionIn s;
    s.dead = ENTITY::IS_ENTITY_DEAD(me);
    s.inVehicle = inVeh;
    s.ragdoll = ragNow;
    s.climbing = (flags & F_CLIMB) != 0;
    s.swimming = swimming;
    s.jumping = g_jump.held;
    s.falling = PED::IS_PED_FALLING(me);
    s.gait = flags & GAIT_MASK;
    if (!inVeh) {
        static bool broken = false;
        bool in = false;
        if (!broken && !guardedInCover(me, in)) {
            broken = true;
            logf("cover: GET_IS_TASK_ACTIVE(413) failed (guarded): cover not sent");
        }
        if (in != g_ourCover) logf("motion: ours %s", in ? "in cover (task 413)" : "out of cover");
        g_ourCover = in;
        s.cover = in;
    } else {
        g_ourCover = false;
    }
    anim::MotionNode m;
    m.motion = anim::motionOf(s);
    if (polishsync::isChuting()) {
        m.motion = anim::M_PARACHUTE;
        if (polishsync::chuteOpen()) m.bits |= anim::MB_CHUTE_OPEN;
    }
    if (flags & F_DUCK) m.bits |= anim::MB_DUCK;
    if (g_cfg.ladderSync && !inVeh) {
        static bool broken = false;
        bool on = false;
        if (!broken && !guardedOnLadder(me, on)) {
            broken = true;
            logf("ladder: _IS_PED_CLIMBING_LADDER failed (guarded): ladders not sent");
        }
        if (on) m.bits |= anim::MB_LADDER;
        static bool was = false;
        if (on != was) logf("motion: ours %s", on ? "on a ladder" : "off the ladder");
        was = on;
    }
    {
        static bool broken = false, was = false;
        bool under = false;
        if (!inVeh && (flags & F_SWIM) && !broken && !guardedUnderWater(me, under)) {
            broken = true;
            logf("dive: IS_PED_SWIMMING_UNDER_WATER failed (guarded): dives not sent");
        }
        if (under) m.bits |= anim::MB_UNDER;
        if (under != was) logf("motion: ours %s", under ? "under water" : "out from under water");
        was = under;
    }
    if (polishsync::isInjured()) m.bits |= anim::MB_INJURED;
    {
        // Getting out, told when the leave key goes down, not when we are out (anim.h LeaveSignal).
        static anim::LeaveSignal leave;
        // F only: E is the horn in a car in GTA V, and a honk must not get the copies out.
        const bool key = (GetAsyncKeyState('F') & 0x8000) != 0;
        const bool forGame = gameInFront() && !ui::g_typing && !ui::g_menuOpen && !ui::g_consoleOpen && !nui::focused();
        const bool was = leave.since != 0;
        if (key && !leave.keyWas && inVeh && !forGame)
            logf("motion: F down while seated, not for the game (front %d, chat %d, menu %d, console %d, page %d): not getting out",
                 gameInFront(), ui::g_typing, ui::g_menuOpen, ui::g_consoleOpen, nui::focused());
        if (leave.step(now, inVeh, key, forGame)) m.bits |= anim::MB_LEAVING;
        if ((leave.since != 0) != was)
            logf("motion: %s", leave.since ? "getting out (the leave key while seated)" : inVeh ? "still seated 5 s after the "
                 "leave key: not getting out" : "out");
    }
    if (!inVeh) {
        uint16_t net = 0;
        int8_t seat = 0;
        if (ourEntering(me, net, seat)) {
            m.bits |= anim::MB_ENTERING;
            m.enterNet = net;
            m.enterSeat = seat;
        }
    }
    static uint8_t loggedMotion = 0;
    if (m.motion != loggedMotion && (m.motion >= anim::M_JUMP || loggedMotion >= anim::M_JUMP)) {
        if (m.motion >= anim::M_JUMP) logf("motion: ours %s", anim::motionName(m.motion));
        loggedMotion = m.motion;
    } else if (m.motion < anim::M_JUMP) {
        loggedMotion = m.motion;
    }
    // Its moment on the shared clock: this pose's (it goes out in the same frame), so a receiver plays it there.
    m.t = sharedNow(now);
    m.hasT = true;
    // At most 10 changes a second, or the server's vimp_motion_hz.
    if (g_myId >= 0 && (!g_motionSentOnce || m != g_motionSent) &&
        static_cast<double>(now - g_motionSentAt) >= g_rates.everyMs(syncrates::kMotion) - 0.5) {
        if ((m.bits & anim::MB_ENTERING) != (g_motionSent.bits & anim::MB_ENTERING) || m.enterNet != g_motionSent.enterNet)
            logf("motion: %s", (m.bits & anim::MB_ENTERING) ? ("getting into vehicle " + std::to_string(m.enterNet) + " seat " +
                                                              std::to_string(m.enterSeat)).c_str()
                                                           : "not getting into a vehicle");
        pushNode(static_cast<uint16_t>(g_myId), anim::NODE_MOTION, anim::motionData(m));
        g_motionSent = m;
        g_motionSentOnce = true;
        g_motionSentAt = now;
    }
    auto mirror = g_remotes.find(kMirrorId);
    if (mirror != g_remotes.end()) {
        mirror->second.motion = m;
        mirror->second.motion.bits &= static_cast<uint8_t>(~anim::MB_ENTERING);  // the mirror's cars are other entities
        mirror->second.haveMotion = true;
        mirror->second.motionAt = now;
        mirror->second.motionShown = mirror->second.motion;  // its own clock: no queue (and no stances: stanceRemote)
        mirror->second.haveMotionShown = true;
    }
    return flags;
}

// The new jump (jump_mode=15): the walk animation at its normal rate and TASK_JUMP(ped, 0), with no clearing first:
// the copy keeps its run (the old ways jumped only while running). Then jump_hold_ms with no walk order or placing.
void jumpWay15(uint16_t id, Remote& rm) {
    if (!pedOrdersOk(rm.ped)) {
        logf("jump: player %u (%s) cannot take orders now: no jump", id, rm.name.c_str());
        return;
    }
    PED::SET_PED_MOVE_RATE_OVERRIDE(rm.ped, 1.0f);
    TASK::TASK_JUMP(rm.ped, FALSE);
}

// ---- 4. stances: down (ragdoll, a long fall), ducking, climbing --------------------------------
// true while a stance plays (no walk order, no placing). Going down is always on; the others are off by default (duck_sync,
// climb_sync; stance_sync=1 all three).
// The state they act on is the one the copy's timeline has reached (motion_timeline, motionStep): the copy goes down,
// ducks or climbs where its player did, not where it is drawn when the node comes.
// The crouched motion states (the joaat of V's names) and which pair crouches a copy in this build:
// 0 MotionState_Crouch_*, 1 MotionState_Stealth_*, 2 neither (TASK_DUCK while still). Learned once a session.
constexpr uint32_t kCrouchIdle = 0x43FB099Eu, kCrouchWalk = 0x08C31A98u, kStealthIdle = 0x422D7A25u, kStealthWalk = 0x042AB6A2u;
int g_crouchWay = 0;
bool g_crouchChecked = false;

// A copy just put somewhere at once: its AI and animation brought up to date in this frame, so it is not drawn a frame at
// the new spot in the pose it had where it was. FORCE_PED_AI_AND_ANIMATION_UPDATE(ped, FALSE, FALSE) (rage.tools,
// corroborated): its handler (game+0x4BC9FF0) calls game+0x4BEC7B0, which only queues the ped for this frame's AI update
// and flags its animation for one (game+0x123D500); no task is cleared, the ped is not moved.
void forcePedUpdate(Ped p) { vh::invoke<void>(0xEDB7D5E5DDF7BC7Full, p, FALSE, FALSE); }

// Whether a copy is in the air or falling itself: IS_ENTITY_IN_AIR, and IS_PED_FALLING (the ped's own flag, read from
// the exe: game+0x2144E40 tests bit 0x40 at +0xE5B).
bool guardedAirborne(Ped p, bool& out) {
    __try {
        out = ENTITY::IS_ENTITY_IN_AIR(p) || PED::IS_PED_FALLING(p);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Whether a copy's head is as high as standing (anim::kUpHeadM). false: no, or it cannot be read.
bool copyHeadUp(Ped p) {
    float off = 0;
    return guardedHeadOffset(p, off) && off >= anim::kUpHeadM;
}
// Whether a copy plays the game's get-up (IS_PED_GETTING_UP). false: no, or it cannot be read.
bool guardedGettingUp(Ped p) {
    static const bool have = nativeExists(0x0D0FF113D58B1E2Aull) != FALSE;
    if (!have) return false;
    __try {
        return vh::invoke<BOOL>(0x0D0FF113D58B1E2Aull, p) != FALSE;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool stanceRemote(uint16_t id, Remote& rm, const Pose& p, uint64_t now) {
    if (!rm.haveMotionShown || id == kMirrorId) return false;
    uint8_t m = rm.motionShown.motion;
    const bool falls = m == anim::M_RAGDOLL || m == anim::M_FALL || rm.stance == 1 || rm.stance == 8 || rm.upAt;
    if (falls || rm.fallProof) fallProof(rm.ped, falls);
    rm.fallProof = falls;
    bool ducking = (rm.motionShown.bits & anim::MB_DUCK) != 0;
    float speed = std::hypot(p.vel[0], p.vel[1]);
    if (m == anim::M_FALL) {
        if (!rm.fallSince) rm.fallSince = now;
    } else {
        rm.fallSince = 0;
    }
    // Down: a ragdoll of 250 ms or more (a stumble is shorter; of 47 timed in 12-15/16 logs, 2 were).
    if (m == anim::M_RAGDOLL) {
        if (!rm.ragdollSince) rm.ragdollSince = now;
    } else {
        rm.ragdollSince = 0;
    }
    // After 0.3.4 a fall alone no longer puts the copy down (it falls and lands itself, below; before, a fall over 1 s
    // knocked it out); its player's ragdoll still does.
    // Just out of a moving car it goes down at once: waiting to tell a stumble, it would stand there first.
    bool downNow = rm.ragdollSince && (now - rm.ragdollSince >= 250 || (rm.bailedAt && now - rm.bailedAt < 1000));
    auto clearTo = [&](uint8_t st, const char* why) {
        logf("stance: player %u (%s) %s", id, rm.name.c_str(), why);
        rm.stance = st;
        rm.stanceAt = now;
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
    };
    // Parachute (parachute_sync): free fall is TASK_SKY_DIVE, the open chute TASK_PARACHUTE and
    // FORCE_PED_TO_OPEN_PARACHUTE (polishsync.h). The task would fly the copy its own way: it is put at its pose every
    // frame while it lasts. Landed (any other motion): its tasks are cleared and it walks again.
    if (m == anim::M_PARACHUTE && rm.stance != 1) {
        uint8_t want = (rm.motionShown.bits & anim::MB_CHUTE_OPEN) ? 2 : 1;
        if (rm.stance != 4 || rm.chute != want) {
            if (!pedOrdersOk(rm.ped)) return false;
            bb(id, want == 2 ? "chute-open" : "sky-dive");
            if (polishsync::chute(rm.ped, want)) {
                if (rm.stance != 4) clearTo(4, want == 2 ? "opens its parachute: TASK_PARACHUTE" : "free falls: TASK_SKY_DIVE");
                else logf("stance: player %u (%s) opens its parachute: TASK_PARACHUTE", id, rm.name.c_str());
                rm.chute = want;
            } else {
                return false;
            }
        }
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        return true;
    }
    if (rm.stance == 4) {
        if (pedOrdersOk(rm.ped)) {
            bb(id, "chute-end");
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        }
        rm.chute = 0;
        clearTo(0, "lands (parachute over)");
        return false;
    }
    // A scenario a resource started on its player (ped_activity_sync, pedactivity.h): the same scenario where it
    // stands, held while its player stays in it and does not move off.
    uint32_t scen = pedactivity::scenarioFor(id);
    if (rm.stance == 5) {
        if (scen && scen == rm.scenario && speed < 1.0f) return true;
        if (pedOrdersOk(rm.ped)) {
            bb(id, "scenario-end");
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        }
        rm.scenario = 0;
        clearTo(0, "scenario over");
        return false;
    }
    if (scen && rm.stance == 0 && m <= anim::M_WALK && speed < 0.5f) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "scenario");
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        if (!pedactivity::start(rm.ped, scen)) return false;
        rm.scenario = scen;
        char why[64];
        std::snprintf(why, sizeof why, "scenario 0x%08X: TASK_START_SCENARIO_IN_PLACE_HASH", scen);
        clearTo(5, why);
        return true;
    }
    // Ladders (ladder_sync, after 0.3.3-beta.10): its player is on a ladder (MB_LADDER). The copy is put where its
    // player got on, facing the same way, and given TASK_CLIMB_LADDER: the game's ladder task finds the ladder nearest
    // the ped (its own search, read from the exe: game+0x44EB3A0) and climbs it with the ladder animation. 300 ms on,
    // if the copy is on the ladder (_IS_PED_CLIMBING_LADDER) it is left to climb, placed only when 1.5 m off its pose;
    // if not, it is put at its pose every frame while its player is on the ladder. Once its player is off, placed at
    // its pose when more than 1 m off. "ladder:" lines say which.
    bool onLadder = g_cfg.ladderSync && (rm.motionShown.bits & anim::MB_LADDER) != 0;
    if (rm.stance == 6) {
        uint64_t held = now - rm.stanceAt;
        if (rm.ladderTook < 0 && held >= 300) {
            bool on = false;
            guardedOnLadder(rm.ped, on);
            rm.ladderTook = on ? 1 : 0;
            static int lines = 0;
            if (lines < 40) {
                ++lines;
                logf("ladder: player %u (%s): the copy %s%s", id, rm.name.c_str(),
                     on ? "is on the ladder (TASK_CLIMB_LADDER took): its animation plays" : "is not on the ladder: put at its pose while its player climbs",
                     lines == 40 ? " (last ladder line)" : "");
            }
        }
        Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        float off = std::sqrt((c.x - p.pos[0]) * (c.x - p.pos[0]) + (c.y - p.pos[1]) * (c.y - p.pos[1]) + (c.z - p.pos[2]) * (c.z - p.pos[2]));
        if (onLadder && held < 60000) {
            if (rm.ladderTook == 0 || off > 1.5f) {
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
                ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
            }
            return true;
        }
        if (off > 1.0f) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
        char why[64];
        std::snprintf(why, sizeof why, "off the ladder, %.1f m off its pose%s", off, off > 1.0f ? ": placed" : "");
        clearTo(0, why);
        return false;
    }
    if (onLadder && (rm.stance == 0 || rm.stance == 3)) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "ladder");
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(0, 0, 0));
        TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        if (!guardedLadderTask(rm.ped, p.pos)) {
            static bool said = false;
            if (!said) logf("ladder: TASK_CLIMB_LADDER failed (guarded): copies follow their pose on ladders");
            said = true;
        }
        rm.ladderTook = -1;
        clearTo(6, "gets on a ladder: placed there, TASK_CLIMB_LADDER");
        return true;
    }
    // Diving (after 0.3.4): its player is wholly under water (MB_UNDER with the swim motion). Left to its
    // swim orders the copy stays at the surface. Instead its tasks are cleared and it is given the game's diving motion
    // state (FORCE_PED_MOTION_STATE: MotionState_Diving_Swim moving, _Idle still), again when it starts or stops moving
    // and every 1.5 s, and it is put at its pose, depth and all, every frame with its player's velocity. 700 ms on, the
    // log says whether the copy is under water itself. Back at the surface: MotionState_Swimming_TreadWater and its
    // swim orders again. "dive:" lines.
    bool diving = m == anim::M_SWIM && (rm.motionShown.bits & anim::MB_UNDER) != 0;
    if (rm.stance == 7) {
        if (diving) {
            bool moving = speed >= 0.3f || std::fabs(p.vel[2]) >= 0.3f;
            uint32_t st = moving ? kDiveSwim : kDiveIdle;
            if ((st != rm.diveState || now - rm.diveAt >= 1500) && pedOrdersOk(rm.ped)) {
                vh::invoke<BOOL>(0xB0A8F2350D769A2Full, rm.ped, st, FALSE, 0, FALSE);  // FORCE_PED_MOTION_STATE
                rm.diveState = st;
                rm.diveAt = now;
            }
            if (rm.diveCheckAt && now >= rm.diveCheckAt) {
                rm.diveCheckAt = 0;
                bool under = false;
                bool read = guardedUnderWater(rm.ped, under);
                float z = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE).z;
                static int lines = 0;
                if (lines < 30) {
                    ++lines;
                    logf("dive: player %u (%s): its copy %s (copy at z %.2f, its pose %.2f)%s", id, rm.name.c_str(),
                         !read ? "could not be read (guarded)" : under ? "is under water, diving" : "is NOT under water 700 ms on",
                         z, p.pos[2], lines == 30 ? " (last dive line)" : "");
                }
            }
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
            ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(p.vel[0], p.vel[1], p.vel[2]));
            return true;
        }
        bool swimming = m == anim::M_SWIM;
        if (swimming && pedOrdersOk(rm.ped)) {
            bb(id, "dive-end");
            vh::invoke<BOOL>(0xB0A8F2350D769A2Full, rm.ped, kTreadWater, FALSE, 0, FALSE);  // FORCE_PED_MOTION_STATE
        }
        rm.diveState = 0;
        rm.diveCheckAt = 0;
        clearTo(0, swimming ? "surfaces: MotionState_Swimming_TreadWater" : "out of the water");
        return false;
    }
    if (diving && rm.stance == 0) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "dive");
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        bool moving = speed >= 0.3f || std::fabs(p.vel[2]) >= 0.3f;
        rm.diveState = moving ? kDiveSwim : kDiveIdle;
        vh::invoke<BOOL>(0xB0A8F2350D769A2Full, rm.ped, rm.diveState, FALSE, 0, FALSE);  // FORCE_PED_MOTION_STATE
        rm.diveAt = now;
        rm.diveCheckAt = now + 700;
        clearTo(7, moving ? "dives: MotionState_Diving_Swim" : "dives: MotionState_Diving_Idle");
        return true;
    }
    // Down.
    if (rm.stance == 1) {
        // Down: 400 ms on, whether the copy went down (the log); while down, put at its pose when 2.5 m off (its player
        // rolled or was thrown), at most once a second; 30 s at most.
        if (downNow && now - rm.stanceAt < 30000) {
            if (rm.downTook < 0 && now - rm.downToldAt >= 250) {
                rm.downTook = PED::IS_PED_RAGDOLL(rm.ped) ? 1 : 0;
                if (!rm.downTook) rm.downAgain = now;  // straight out of a car the first is often not taken: told again at once
                static int lines = 0;
                if (lines < 30)
                    logf("stance: player %u (%s): its copy %s%s", id, rm.name.c_str(),
                         rm.downTook ? "is down (ragdoll)" : "is not in a ragdoll 250 ms after TASK_KNOCKED_OUT", ++lines == 30 ? " (last such line)" : "");
            }
            Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
            float off = std::hypot(c.x - p.pos[0], c.y - p.pos[1]);
            // Its player still slides (out of a car, run over): the speed given with the order is lost while the ragdoll
            // starts, so it is given again, ten times a second (its limbs stay the ragdoll's), and it slides along.
            if (PED::IS_PED_RAGDOLL(rm.ped) && now >= rm.slideAt) {
                Vector3 v;
                if (anim::downSlide(p.pos[0] - c.x, p.pos[1] - c.y, p.vel[0], p.vel[1], v.x, v.y)) {
                    rm.slideAt = now + 100;
                    ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(v.x, v.y, vh::invoke<Vector3>(0x27306B56B7FA2D4Eull, rm.ped, 0).z));
                }
            }
            if (off > 2.5f && now - rm.upAt >= 1000) {
                rm.upAt = now;
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
                // Being put there can end its ragdoll: it then stood there while its player lay (2 of 4 on 2026-12-22).
                rm.downAgain = now + 1;  // the next frame: 100 ms on it was seen standing
            }
            if (rm.downAgain && now >= rm.downAgain) {
                rm.downAgain = 0;
                if (!PED::IS_PED_RAGDOLL(rm.ped) && pedOrdersOk(rm.ped)) {
                    TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
                    PED::SET_PED_CAN_RAGDOLL(rm.ped, TRUE);
                    TASK::TASK_KNOCKED_OUT(rm.ped, anim::kKnockedMs, FALSE);
                    if (speed > anim::kDownThrowMps) ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(p.vel[0], p.vel[1], p.vel[2]));
                    rm.downToldAt = now;
                    rm.downTook = -1;
                    logf("stance: player %u (%s): its copy stands while its player lies: down again", id, rm.name.c_str());
                }
            }
            return true;
        }
        rm.downTook = -1;
        rm.downAgain = 0;
        rm.upAt = now;
        rm.getUp.start(now, p.pos[0], p.pos[1]);
        // Only its time ends here: the task then gets it up. Clearing the task takes that get-up away, and turning the
        // ragdoll off stands a lying ped up in that frame (game+0x4BE1B40), so both wait until it is up (below).
        // It is told to lie down once more just before that: without it a ped's first time never gets it up (anim::kAgainMs).
        rm.downEndAt = 0;
        if (pedOrdersOk(rm.ped)) {
            bb(id, "get-up");
            rm.downEndAt = now + anim::kAgainMs;
            TASK::TASK_KNOCKED_OUT(rm.ped, anim::kKnockedMs, FALSE);
        }
        clearTo(0, "gets up (knocked out ended)");
        return true;
    }
    // Falling (after 0.3.4): its player falls (off a roof, a ledge, a long drop). Until now a fall over 1 s
    // knocked the copy out (TASK_KNOCKED_OUT), so it lay down even when its player landed on its feet or rolled. Now the
    // copy falls by itself: if it is not in the air already, it is put at its pose with its player's speed, and then it
    // gets no walk orders and is not placed (the game's own fall and landing play), unless it drifts 3 m off its pose
    // (put there again, at most twice a second). Its player lands: placed only when more than 1.5 m off, so the
    // landing it plays is not cut. A ragdoll of its player still puts it down. "fall:" lines.
    bool fallingNow = m == anim::M_FALL;
    if (rm.stance == 8) {
        uint64_t held = now - rm.stanceAt;
        Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        float off = std::sqrt((c.x - p.pos[0]) * (c.x - p.pos[0]) + (c.y - p.pos[1]) * (c.y - p.pos[1]) + (c.z - p.pos[2]) * (c.z - p.pos[2]));
        if (fallingNow && held < 15000) {
            if (rm.fallTook < 0 && held >= 250) {
                bool air = false;
                bool read = guardedAirborne(rm.ped, air);
                rm.fallTook = air ? 1 : 0;
                static int lines = 0;
                if (lines < 30) {
                    ++lines;
                    logf("fall: player %u (%s): its copy %s 250 ms on (%.1f m off its pose)%s", id, rm.name.c_str(),
                         !read ? "could not be read (guarded)" : air ? "falls itself" : "is NOT in the air", off,
                         lines == 30 ? " (last fall line)" : "");
                }
            }
            if (off > 3.0f && now - rm.fallPlacedAt >= 500 && pedOrdersOk(rm.ped)) {
                rm.fallPlacedAt = now;
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
                ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
                ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(p.vel[0], p.vel[1], p.vel[2]));
                forcePedUpdate(rm.ped);
            }
            return true;
        }
        if (off > 1.5f && pedOrdersOk(rm.ped)) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            forcePedUpdate(rm.ped);  // lands where its player did, already in its landing pose
        }
        char why[96];
        std::snprintf(why, sizeof why, "lands (%.1f s falling), %.1f m off its pose%s", static_cast<float>(held) / 1000.0f, off,
                      off > 1.5f ? ": placed" : "");
        clearTo(0, why);
        return false;
    }
    if (fallingNow && rm.stance == 0) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "fall");
        bool air = false;
        guardedAirborne(rm.ped, air);
        if (!air) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
            ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(p.vel[0], p.vel[1], p.vel[2]));
            forcePedUpdate(rm.ped);
        }
        rm.fallTook = -1;
        rm.fallPlacedAt = now;
        clearTo(8, air ? "falls (in the air already): left to fall and land" : "falls: put at its pose with its player's speed");
        return true;
    }
    // Up again: once its get-up is over (anim::GetUp) the ragdoll is off again and its tasks are cleared at once. Without
    // this it often stood there with no task at all and took no walk order until it was placed: 5 s, 6 m behind its player.
    if (rm.stance == 0 && rm.upAt && !downNow && now > rm.upAt) {
        if (rm.downEndAt) {
            if (now < rm.downEndAt) return true;
            rm.downEndAt = 0;
            if (pedOrdersOk(rm.ped)) vh::invoke<void>(0x1E908484004ADF5Cull, rm.ped, 0);  // _TASK_KNOCKED_OUT_SET_DURATION
        }
        const anim::GetUp::Do up = rm.getUp.step(now, PED::IS_PED_RAGDOLL(rm.ped) != FALSE, guardedGettingUp(rm.ped), copyHeadUp(rm.ped),
                                                   p.pos[0], p.pos[1]);
        if (up == anim::GetUp::WAIT) return true;
        if (pedOrdersOk(rm.ped)) PED::SET_PED_CAN_RAGDOLL(rm.ped, FALSE);
        if (now - rm.upAt < anim::kUpMaxMs + 1500 && pedOrdersOk(rm.ped)) {
            bb(id, "up");
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
            rm.psAt = 0;
            rm.follow.lastIssued = 0;
            rm.follow.lastTask = 0;
            static int lines = 0;
            if (lines < 60)
                logf("stance: player %u (%s): its copy %s (%llu ms)%s", id, rm.name.c_str(), anim::getUpText(up),
                     (unsigned long long)(now - rm.upAt), ++lines == 60 ? " (last such line)" : "");
        }
        rm.upAt = 0;
    }
    if (downNow && rm.stance == 0) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "knocked-out");
        // Where and how fast its player goes down: the copy starts there, with that speed (anim::downStart).
        Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        const float off = std::sqrt((c.x - p.pos[0]) * (c.x - p.pos[0]) + (c.y - p.pos[1]) * (c.y - p.pos[1]) +
                                    (c.z - p.pos[2]) * (c.z - p.pos[2]));
        const float speed3 = std::sqrt(speed * speed + p.vel[2] * p.vel[2]);
        const anim::DownStart ds = anim::downStart(off, speed3);
        if (ds.place) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
            forcePedUpdate(rm.ped);
        }
        PED::SET_PED_CAN_RAGDOLL(rm.ped, TRUE);
        TASK::TASK_KNOCKED_OUT(rm.ped, anim::kKnockedMs, FALSE);
        rm.downToldAt = now;
        if (ds.thrown) ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(p.vel[0], p.vel[1], p.vel[2]));
        char why[128];
        std::snprintf(why, sizeof why, "%s: TASK_KNOCKED_OUT (%.1f m off%s, %.1f m/s%s)",
                      m == anim::M_RAGDOLL ? "goes down (ragdoll)" : "goes down (falling over 1 s)", off,
                      ds.place ? ": placed" : "", speed3, ds.thrown ? ": thrown with it" : "");
        clearTo(1, why);
        return true;
    }
    // Cover (motion 9, stance 9): its player's cover task runs. The copy is put where its player took cover, facing
    // the same way, and given TASK_PUT_PED_DIRECTLY_INTO_COVER (the same task, 413), which finds the cover there. 400
    // ms on, "cover:" says whether it took. While its player stays in cover: no walk order; put into cover again where
    // its player is when 1.5 m off (it moved along the cover), at most once a second. Out of cover: its tasks cleared.
    bool inCover = m == anim::M_COVER;
    if (rm.stance == 9) {
        uint64_t held = now - rm.stanceAt;
        if (rm.coverTook < 0 && held >= 400) {
            bool in = false;
            guardedInCover(rm.ped, in);
            rm.coverTook = in ? 1 : 0;
            static int lines = 0;
            if (lines < 40) {
                ++lines;
                logf("cover: player %u (%s): the copy %s%s", id, rm.name.c_str(),
                     in ? "is in cover (TASK_PUT_PED_DIRECTLY_INTO_COVER took)" : "is not in cover 400 ms after TASK_PUT_PED_DIRECTLY_INTO_COVER",
                     lines == 40 ? " (last such line)" : "");
            }
        }
        if (inCover && held < 300000) {
            Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
            if (std::hypot(c.x - p.pos[0], c.y - p.pos[1]) > 1.5f && now - rm.coverPutAt >= 1000 && pedOrdersOk(rm.ped)) {
                rm.coverPutAt = now;
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
                ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
                guardedCoverTask(rm.ped, p.pos);
            }
            return true;
        }
        if (pedOrdersOk(rm.ped)) {
            bb(id, "cover-end");
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        }
        clearTo(0, "leaves cover");
        return false;
    }
    if (inCover && rm.stance == 0) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "cover");
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        if (!guardedCoverTask(rm.ped, p.pos)) {
            static bool said = false;
            if (!said) logf("cover: TASK_PUT_PED_DIRECTLY_INTO_COVER failed (guarded): copies are not put into cover");
            said = true;
            return false;
        }
        rm.coverTook = -1;
        rm.coverPutAt = now;
        clearTo(9, "takes cover: placed there, TASK_PUT_PED_DIRECTLY_INTO_COVER");
        return true;
    }
    // Climbing (a wall climbed or jumped over): TASK_CLIMB on its start, facing the way its player went.
    // - climb_follow=anim (default): placed at its player's take-off spot (the drawn pose as the climb starts) first, so
    //   the wall is in front of it. 250 ms on, if the copy climbs or vaults (IS_PED_CLIMBING / IS_PED_VAULTING) its
    //   animation is left to play (0.3.3-beta.8 put it at its pose every frame, which stopped the animation: players saw
    //   it slide up the wall); at the end it is placed at its pose only if more than 1 m off. If it does not climb, it
    //   is put at its pose every frame while its player climbs, as climb_follow=pose.
    // - climb_follow=pose: put at its pose every frame while its player climbs (0.6 to 3 s).
    // - climb_follow=0: left alone 1.5 s.
    if (rm.stance == 3) {
        uint64_t held = now - rm.stanceAt;
        if (held > 250 && (m == anim::M_RAGDOLL || m == anim::M_FALL)) {
            // Its player lost his hold: so does the copy, there and now (it climbed on for 1.5 s, SIX M 24-12-2026).
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            clearTo(0, "climb cut off: its player fell");
            return false;
        }
        bool climbing = (m == anim::M_CLIMB || held < 600) && held < 3000;
        if (g_cfg.climbFollow == 2 && rm.climbTook < 0 && held >= 250) {
            bool c = PED::IS_PED_CLIMBING(rm.ped) || PED::IS_PED_VAULTING(rm.ped);
            rm.climbTook = c ? 1 : 0;
            static int lines = 0;
            if (lines < 40) {
                ++lines;
                logf("climb: player %u (%s): the copy %s%s", id, rm.name.c_str(),
                     c ? "climbs (TASK_CLIMB took): its animation plays" : "does not climb: put at its pose while its player climbs",
                     lines == 40 ? " (last climb line)" : "");
            }
        }
        bool follow = g_cfg.climbFollow == 1 || (g_cfg.climbFollow == 2 && rm.climbTook == 0);
        if (follow && climbing) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
            return true;
        }
        if (g_cfg.climbFollow == 2 && rm.climbTook != 0) {
            // Its own animation: until its player is over and the copy no longer climbs (3 s at most).
            bool still = PED::IS_PED_CLIMBING(rm.ped) || PED::IS_PED_VAULTING(rm.ped);
            if ((climbing || still) && held < 3000) return true;
            Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
            float off = std::sqrt((c.x - p.pos[0]) * (c.x - p.pos[0]) + (c.y - p.pos[1]) * (c.y - p.pos[1]) + (c.z - p.pos[2]) * (c.z - p.pos[2]));
            if (off > 1.0f) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            char why[80];
            std::snprintf(why, sizeof why, "climb done, %.1f m off its pose%s", off, off > 1.0f ? ": placed" : "");
            clearTo(0, why);
            return false;
        }
        if (g_cfg.climbFollow == 0 && held < 1500) return true;
        if (climbing && g_cfg.climbFollow == 2) return true;
        clearTo(0, "climb done");
        return false;
    }
    if (g_cfg.climbSync && m == anim::M_CLIMB && rm.prevMotion != anim::M_CLIMB && !onLadder) {
        rm.prevMotion = m;
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "climb");
        if (g_cfg.climbFollow == 2) {
            // At its player's take-off spot, facing the wall.
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0], p.pos[1], p.pos[2]), FALSE, FALSE, FALSE, -1.0f);
            ENTITY::SET_ENTITY_VELOCITY(rm.ped, vec(0, 0, 0));
        }
        ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
        TASK::TASK_CLIMB(rm.ped, FALSE);
        rm.climbTook = -1;
        clearTo(3, g_cfg.climbFollow == 2 ? "climbs: placed at take-off, TASK_CLIMB" :
                   g_cfg.climbFollow == 1 ? "climbs: TASK_CLIMB, put at its pose while it climbs" : "climbs: TASK_CLIMB");
        return true;
    }
    rm.prevMotion = m;
    // A crouched player's copy is given the game's crouched motion state
    // (FORCE_PED_MOTION_STATE, the hashes of V's names, as MotionState_Walk already answers for the jump): crouched idle
    // still, crouched walk moving, so it crouches standing and walking and keeps its walk orders (no TASK_DUCK, no
    // slide). Given again when it starts or stops moving and every 1.5 s; the normal idle or walk once it stands up.
    // Which states crouch a copy in this build is told by its head, 700 ms after the first: MotionState_Crouch_* first,
    // then MotionState_Stealth_*; if neither lowers it, TASK_DUCK while still, as before ("duck:" in the log).
    // SIX M (24-12-2026): the game's own stance (stance.h), kept through walking, aiming, shooting and reloading.
    if (g_cfg.duckSync && stance::asked(rm.ped) >= 0) {
        const int want = ducking && m <= anim::M_SPRINT ? 1 : 0, has = stance::asked(rm.ped);
        // Not so 0.6 s after it was asked for (orders in quick succession swallow the change): at once.
        const int is = stance::of(rm.ped);
        if (is == want || !pedOrdersOk(rm.ped)) rm.crouchAt = now;
        const bool late = now - rm.crouchAt > 600;
        if (late) rm.crouchAt = now;
        // Asked for every frame, as the game does for a player: an order given to a copy asks for standing, and the mark
        // that keeps it down (set with it) is there for the frame.
        if ((has != want || want || late) && (has == 0 || has == 1) && pedOrdersOk(rm.ped)) {
            // Down, and an order just asked it to rise (a reload does): put back at once, or it stays half up.
            stance::set(rm.ped, want, late || (want && !has && is == 1));
            const bool news = static_cast<int>(rm.crouchState) != want;
            rm.crouchState = static_cast<uint32_t>(want);
            static int lines = 0;
            if (news && ++lines <= 40) logf("duck: player %u (%s) %s%s", id, rm.name.c_str(), want ? "crouches" : "stands up", lines == 40 ? " (last such line)" : "");
        }
        return false;
    }
    if (g_cfg.duckSync && g_crouchWay < 2) {
        if (rm.stance == 2) {  // the old way had it (a stance before the check gave up on it)
            clearTo(0, "stands up (crouched motion from here)");
        }
        bool want = ducking && m <= anim::M_WALK && speed < 3.0f;
        bool moving = speed >= 0.3f;
        uint32_t st = 0;
        // SIX M (24-12-2026): crouched while it stands. No state keeps a walking copy down in this build (the walk order ends
        // it at once), and asked for one it was taken for "does not crouch" and the whole way given up for everybody.
        if (want && !moving) st = g_crouchWay == 0 ? kCrouchIdle : kStealthIdle;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        const float away = std::hypot(p.pos[0] - at.x, p.pos[1] - at.y);
        if (st && away > 1.0f) st = 0;  // it still has to get there
        // The renewal every 1.5 s only for a copy the game stood up: given again on a copy still crouched, the state
        // starts its crouched walk over, and its legs were seen jumping back to the start of the stride every ~1.5 s
        // (synctest 19-12, crouch lane: a "crouch-motion" every 1.5 s through a 25 s crouched walk). Its head tells:
        // still within 0.2 m of where the crouch put it, it is left alone. With no head bone, renewed every 6 s.
        bool renew = st && st == rm.crouchState && now - rm.crouchAt >= 1500;
        if (renew && g_crouchChecked) {
            float head = 0;
            if (rm.crouchHeadBefore > 0 && guardedHeadOffset(rm.ped, head)) {
                if (rm.crouchHeadBefore - head >= 0.2f) {
                    renew = false;
                    rm.crouchAt = now;
                }
            } else if (now - rm.crouchAt < 6000) {
                renew = false;
            }
        }
        if (st != rm.crouchState || renew) {
            if (!pedOrdersOk(rm.ped)) return false;
            if (st && !rm.crouchState) {
                rm.crouchHeadBefore = 0;
                guardedHeadOffset(rm.ped, rm.crouchHeadBefore);
                rm.crouchCheckAt = g_crouchChecked ? 0 : now + 700;
                logf("duck: player %u (%s) crouches: %s", id, rm.name.c_str(), g_crouchWay == 0 ? "MotionState_Crouch" : "MotionState_Stealth");
            }
            uint32_t give = st ? st : (moving ? 0xD827C3DBu : 0x9072A713u);  // up again: MotionState_Walk / _Idle
            if (st || rm.crouchState) {
                bb(id, st ? "crouch-motion" : "crouch-end");
                vh::invoke<BOOL>(0xB0A8F2350D769A2Full, rm.ped, give, FALSE, 0, FALSE);  // FORCE_PED_MOTION_STATE
            }
            if (!st && rm.crouchState) logf("duck: player %u (%s) stands up", id, rm.name.c_str());
            rm.crouchState = st;
            rm.crouchAt = now;
        }
        if (rm.crouchCheckAt && now >= rm.crouchCheckAt) {
            rm.crouchCheckAt = 0;
            float after = 0;
            if (rm.crouchHeadBefore > 0 && guardedHeadOffset(rm.ped, after)) {
                bool low = rm.crouchHeadBefore - after >= 0.2f;
                if (!low && ++rm.crouchTries < 3) {
                    rm.crouchState = 0;  // the same again: something else had it that moment
                    return true;
                }
                rm.crouchTries = 0;
                logf("duck: player %u (%s): %s %s its copy's head (%.2f m over it before, %.2f after)%s", id, rm.name.c_str(),
                     g_crouchWay == 0 ? "MotionState_Crouch" : "MotionState_Stealth", low ? "lowered" : "did NOT lower",
                     rm.crouchHeadBefore, after,
                     low ? "" : g_crouchWay == 0 ? ": MotionState_Stealth next" : ": TASK_DUCK while still from here");
                if (low) g_crouchChecked = true;
                else {
                    ++g_crouchWay;
                    rm.crouchState = 0;  // given again at once with the next way
                }
            }
        }
        if (rm.crouchState && st == rm.crouchState) {
            // No order while it is down: any walk order stands it up. What is left of the way it slides.
            rm.psAt = 0;
            rm.psStopping = false;
            rm.follow.lastIssued = 0;
            if (away > 0.05f) {
                const float k = std::fmin(1.0f, 0.6f * std::clamp(vh::invoke<float>(0xEB31C3C7A18DFDD6ull), 0.0f, 0.1f) / away);
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(at.x + (p.pos[0] - at.x) * k, at.y + (p.pos[1] - at.y) * k, at.z), FALSE, FALSE,
                                                    FALSE, -1.0f);
            }
            return true;
        }
        return false;
    }
    // Ducking while still: TASK_DUCK 2.6 s, renewed every 2 s; cleared when it stands up or moves.
    // Only while still (when the crouched motion states did not lower the copy).
    bool duckStill = ducking && m <= anim::M_WALK && speed < 0.3f;
    if (rm.stance == 2) {
        if (!duckStill) {
            if (pedOrdersOk(rm.ped)) {
                bb(id, "duck-end");
                TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
            }
            clearTo(0, "stands up");
            return false;
        }
        if (now >= rm.duckRenew && pedOrdersOk(rm.ped)) {
            TASK::TASK_DUCK(rm.ped, 2600);
            rm.duckRenew = now + 2000;
        }
        // Whether TASK_DUCK crouches a copy in this build: its head, 800 ms after the first one, against before.
        if (rm.duckCheckAt && now >= rm.duckCheckAt) {
            rm.duckCheckAt = 0;
            float after = 0;
            if (rm.duckHeadBefore > 0 && guardedHeadOffset(rm.ped, after)) {
                static int said = 0;
                if (said++ < 20)
                    logf("duck: player %u (%s): TASK_DUCK %s its copy's head (%.2f m over it before, %.2f after)", id,
                         rm.name.c_str(), rm.duckHeadBefore - after >= 0.2f ? "lowered" : "did NOT lower", rm.duckHeadBefore, after);
            }
        }
        return true;
    }
    if (g_cfg.duckSync && duckStill) {
        if (!pedOrdersOk(rm.ped)) return false;
        bb(id, "duck");
        rm.duckHeadBefore = 0;
        guardedHeadOffset(rm.ped, rm.duckHeadBefore);
        rm.duckCheckAt = now + 800;
        TASK::TASK_DUCK(rm.ped, 2600);
        rm.duckRenew = now + 2000;
        clearTo(2, "ducks: TASK_DUCK 2600 ms");
        return true;
    }
    return false;
}

// ---- 5. punches ---------------------------------------------------------------------------------
// Ours: when we start or stop a melee fight (IS_PED_IN_MELEE_COMBAT) or change whom we fight, an EVENT_MELEE with
// the target's net id (0: no one we know), our weapon and where we are. Checked 10 times a second.
// While a fight lasts, it is said again every 4 s: a receiver ends a fight it heard nothing of for 8 s, and a hold of
// 9 s was ended there before its real end came (12-12, 11:34).
struct OurMelee {
    bool on = false;
    uint16_t target = 0;
    uint64_t last = 0;
    bool broken = false;
    int sent = 0;
    uint64_t saidAt = 0;
    uint32_t move = 0;  // the move (melee action hash) last seen on our ped, 0 between moves
    int moves = 0;      // moves sent, for the log
    uint32_t theirs = 0;  // the last move of the one we hold, sent with ours
    uint64_t waitAt = 0, relAt = 0;
    float rel[3] = {0, 0, 0};  // where the one we hold is to us, as last sent
    uint64_t task = 0, movedAt = 0;  // the task of the last move and when it went
    int air = 0;               // moves thrown with no fight on (nobody near), for the log
} g_melee;

// The move a ped is playing in a melee fight: the game's melee action hash, as IS_PED_PERFORMING_MELEE_ACTION
// compares it. Read the way that native's handler does (0x4BD1300 -> 0x4BE73C0): the ped's id (+0x9C), its tasks
// part (kPedParts[0]), the task of type 0x8B in it (a jump stub to the task finder), the action at the task's +0x128
// and its hash, a u32 at the action's +0x10. Checked in the game on 17-12 (a test plugin, not VI:MP): 102 different
// hashes read during fights, all of them in the game's table of 4,362 actions, and the native said yes to each one.
// 0 between moves. Off for the session (no move is sent) if a function does not match the dump or a read fails.
const GameFn kMeleeTaskFn = {
    0x52F0240, {0xBA, 0x8B, 0x00, 0x00, 0x00, 0xE9, 0xF6, 0xE7, 0xC4, 0xFF, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}, "melee task finder"};
int g_meleeMoves = -1;  // -1 not checked, 0 off, 1 on

uint64_t g_meleeTask = 0;  // the task the last move was read from: another one is another blow, the same move or not
bool guardedMeleeMove(uintptr_t base, uint32_t id, uint32_t& move) {
    __try {
        move = 0;
        g_meleeTask = 0;
        uint64_t tasks = reinterpret_cast<uint64_t (*)(uint32_t)>(base + kPedParts[0].rva)(id);
        if (!tasks) return true;
        uint64_t mgr = *reinterpret_cast<const uint64_t*>(tasks + 0x650);
        if (!mgr) return true;
        uint64_t task = reinterpret_cast<uint64_t (*)(uint64_t)>(base + kMeleeTaskFn.rva)(mgr);
        if (!task) return true;
        uint64_t action = *reinterpret_cast<const uint64_t*>(task + 0x128);
        if (action) move = *reinterpret_cast<const uint32_t*>(action + 0x10), g_meleeTask = task;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint32_t meleeMove(Ped p) {
    uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    if (g_meleeMoves < 0) {
        g_meleeMoves = 0;
        if (!base) { logf("melee: moves: off (no game image)"); return 0; }
        for (const GameFn* f : {&kPedParts[0], &kMeleeTaskFn})
            if (!headMatches(base, *f)) {
                logf("melee: moves: off: the %s at +0x%X is not what the dump has (%s); our moves are not sent", f->what, f->rva,
                     headText(base, f->rva).c_str());
                return 0;
            }
        g_meleeMoves = 1;
        logf("melee: moves: on (the 2 functions match the dump): each move we start in a fight is sent");
    }
    if (g_meleeMoves != 1) return 0;
    uint32_t id = pedId(p), move = 0;
    if ((id & 0x3E0000) != 0x60000) return 0;
    if (!guardedMeleeMove(base, id, move)) {
        g_meleeMoves = 0;
        logf("melee: moves: reading our move failed (guarded): off for this session");
        return 0;
    }
    return move;
}

// A copy told to play a move: _SET_PED_MELEE_ACTION (0xC8E38BF83B750BDF; true when the game has that hash, which in
// a fight is almost always), then, a little later, IS_PED_PERFORMING_MELEE_ACTION says whether it really plays it.
// In the 17-12 test only 2 of 14 moves played this way (perhaps a move must fit what the ped does at that moment;
// not checked): the lines below gather which ones do. A copy that does not play it goes on as before.
constexpr uint64_t kSetPedMeleeAction = 0xC8E38BF83B750BDFull, kIsPedPerformingMeleeAction = 0x0667F0282335E6E2ull;
constexpr uint64_t kMoveCheckMs = 150, kMoveWantMs = 600, kBlowStartMs = 900;
constexpr int kProofBlows = 16;
constexpr float kBlowOffM = 0.5f;
struct MoveStats { int tried = 0, refused = 0, played = 0, notPlayed = 0, lines = 0; bool broken = false; } g_moveStats;

bool guardedSetMove(Ped p, uint32_t move, bool& took) {
    __try {
        took = vh::invoke<BOOL>(kSetPedMeleeAction, p, static_cast<Hash>(move)) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// One melee move at a target, now. Its argument is a form the game copies out (0x1437C0750): who +0x00, at whom
// +0x10, three switches +0x20..0x22, the move's hash +0x24, +0x28..0x43 left at 0.
// TASK_PUT_PED_DIRECTLY_INTO_MELEE: TASK_MELEE has the same form, but its ped waits its turn, up to 0.9 s.
constexpr uint64_t kPutIntoMelee = 0x789001C6E3932EB5ull;
constexpr uint32_t kCivGroup = 0xE884F9B9u;  // joaat "CIV", the group copies are put in (combatsync.h kCivilians)
struct MeleeGuard { bool on = false; Ped who{}; uint64_t until = 0; bool broken = false; int grabs = 0, lines = 0; } g_meleeGuard;
bool meleeGuardFor(Remote& rm, uint64_t now);
void softFists(uint64_t now, uint64_t until);
void meleeGuard(Ped me, uint64_t now);
constexpr uint64_t kPutIntoGrapple = 0x776285A45FA0C0DFull;  // TASK_PUT_PED_DIRECTLY_INTO_GRAPPLE: the same form
bool guardedTaskMelee(Ped p, Entity target, uint32_t move, uint8_t a = 0, uint8_t b = 0, uint8_t c = 0, uint64_t native = kPutIntoMelee) {
    alignas(16) static uint8_t form[0x60];
    static_assert(sizeof(Entity) == 16);
    std::memset(form, 0, sizeof form);
    std::memcpy(form, &p, 16), std::memcpy(form + 0x10, &target, 16), std::memcpy(form + 0x24, &move, 4);
    form[0x20] = a, form[0x21] = b, form[0x22] = c;
    __try {
        vh::invoke<void>(native, reinterpret_cast<Any>(form));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Holds (SIX M). A grab is two moves at once, the holder's and the held one's; the game starts the second itself only for
// a grab begun in its own machine. So the holder's game sends both, and every other game gives both: the copy's as
// TASK_PUT_PED_DIRECTLY_INTO_GRAPPLE, the held one's as a melee move (25-12-2026: the same states as a real hold).
// Between its moves a hold has none; it lasts while the holder grapples. Whoever's end comes first ends it for both.
bool holdState(Ped p, bool& holds, bool& held) {
    holds = held = false;
    __try {
        holds = PED::GET_PED_IS_GRAPPLING(p) != 0;
        held = PED::GET_PED_IS_BEING_GRAPPLED(p) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// A copy somebody holds here is moved by the hold alone. Followed to its pose it was pulled out of it (the drag, 1.9 s).
bool heldRemote(Remote& rm, uint64_t now) {
    bool holds, held;
    if (now >= rm.heldUntil && (!holdState(rm.ped, holds, held) || !held)) return false;
    rm.follow.lastIssued = 0;
    rm.follow.lastTask = 0;
    rm.follow.standing = false;
    return true;
}
bool guardedPlaysMove(Ped p, uint32_t move, bool& plays) {
    __try {
        plays = vh::invoke<BOOL>(kIsPedPerformingMeleeAction, p, 0, static_cast<Hash>(move)) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool guardedFists(Ped p, bool up) {
    __try {
        vh::invoke<void>(0x1F04AC9828A5330Aull, p, up ? TRUE : FALSE, -1);  // SET_PED_USING_ACTION_MODE
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void moveLine(uint16_t id, const Remote& rm, uint32_t move, const char* what) {
    MoveStats& s = g_moveStats;
    if (s.lines >= 300) return;
    ++s.lines;
    logf("melee: player %u (%s) move 0x%08X: %s (%d tried: %d played, %d taken but not played, %d refused)", id, rm.name.c_str(),
         move, what, s.tried, s.played, s.notPlayed, s.refused);
}

Entity meleeTarget(const Remote& rm, bool& person);
constexpr float kHoldReachM = 3.0f;
struct Held { uint32_t move = 0; uint64_t until = 0; int taps = 0; bool told = false; } g_held;  // the move we were given as the one held
constexpr int kFreeTaps = 12;
const uint32_t kHoldDicts[2][2] = {{gear::joaat("gameplay@grapple@unarmed@front_beatdown_pt1@loco_victim"), gear::joaat("gameplay@grapple@unarmed@front_beatdown_pt1@loco_attacker")},
                                     {gear::joaat("gameplay@grapple@unarmed@back@loco_victim"), gear::joaat("gameplay@grapple@unarmed@back@loco_attacker")}};
const uint32_t kHoldIdle = gear::joaat("idle");
const char* const kHeldOff[] = {"INPUT_ATTACK", "INPUT_AIM", "INPUT_JUMP", "INPUT_ENTER", "INPUT_COVER", "INPUT_DUCK", "INPUT_SPRINT", "INPUT_MOVE_LR", "INPUT_MOVE_UD",
                                   "INPUT_MELEE_ATTACK_LIGHT", "INPUT_MELEE_ATTACK_HEAVY", "INPUT_MELEE_ATTACK_ALTERNATE", "INPUT_MELEE_BLOCK", "INPUT_ATTACK2", "INPUT_RELOAD", "INPUT_SELECT_WEAPON"};
const Hash kHeldTaps[] = {gear::joaat("INPUT_FRONTEND_ACCEPT"), gear::joaat("INPUT_FRONTEND_X")};
// The game's own loops of a hold. A copy's grapple ends by itself as its first move does (1.0 s): only a player's goes on.
void holdLoop(Ped p, uint32_t kind, bool holder) {
    const uint32_t dict = kHoldDicts[kind == anim::kHoldBack][holder];
    __try {
        if (!vh::invoke<BOOL>(gear::kDictLoaded, static_cast<Hash>(dict))) return vh::invoke<void>(gear::kRequestDict, static_cast<Hash>(dict), FALSE);
        if (vh::invoke<BOOL>(gear::kPlayingAnim, p, static_cast<Hash>(dict), static_cast<Hash>(kHoldIdle), 1)) return;
        alignas(16) static uint8_t b[gear::kPointBlock];
        gear::pointParams(b, dict, kHoldIdle);
        const float zero = 0.0f, one = 1.0f, blend = 0.25f;
        const uint32_t none = 0;
        const uint64_t loop = 1, no = 0;
        std::memcpy(b + 0x10, &zero, 4), std::memcpy(b + 0x14, &one, 4), std::memcpy(b + 0x1C, &none, 4), std::memcpy(b + 0x20, &blend, 4), std::memcpy(b + 0x24, &blend, 4);
        std::memcpy(b + 0x38, &loop, 8), std::memcpy(b + 0x40, &no, 8), std::memcpy(b + 0x48, &no, 8);
        b[0x89] = 0;
        vh::invoke<void>(gear::kPlayScripted, p, reinterpret_cast<Any>(b));
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// We are held: only the camera, and the way out: a button tapped again and again.
bool heldControls() {
    bool tapped = false;
    __try {
        // Asked of the menus' group: a button switched off below is never "just pressed" in the game's own.
        for (const Hash h : kHeldTaps) tapped = tapped || PAD::IS_CONTROL_JUST_PRESSED(2, h);
        static bool space = false;
        const bool down = gameInFront() && !ui::g_typing && (GetAsyncKeyState(VK_SPACE) & 0x8000);
        tapped = tapped || (down && !space);
        space = down;
        for (const char* k : kHeldOff) PAD::DISABLE_CONTROL_ACTION(0, static_cast<Hash>(gear::joaat(k)), TRUE);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return tapped;
}
void pushFree(uint16_t holder, uint64_t now) {
    anim::Melee f;
    f.phase = anim::kMeleeFree;
    f.target = holder;
    pushEvent(anim::EVENT_MELEE, anim::meleeData(f), now);
}
void holdMoveRemote(uint16_t id, Remote& rm, uint32_t move, uint32_t theirs, uint64_t now) {
    bool person = false;
    const Entity at = meleeTarget(rm, person);
    const Ped me = PLAYER::PLAYER_PED_ID();
    const bool us = at.valid() && at == me;
    if (move == anim::kHoldFront || move == anim::kHoldBack) {  // between the moves
        if (!rm.holdAt) {  // held on after a knee, or its beginning was missed; not just after they got out
            if (now - rm.freeAt < 1500 || !at.valid() || person || !ENTITY::DOES_ENTITY_EXIST(at) || ENTITY::IS_ENTITY_DEAD(at) || PED::IS_PED_IN_ANY_VEHICLE(at, FALSE, FALSE, FALSE)) return;
            const Vector3 a = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE), b = ENTITY::GET_ENTITY_COORDS(at, FALSE);
            if (std::hypot(a.x - b.x, a.y - b.y) > kHoldReachM) return;
            rm.holdAt = now, rm.holdFirst = false;
        }
        rm.holdKind = move, rm.holdSeen = now;
        std::memcpy(rm.holdRel, rm.melee.pos, sizeof rm.holdRel);
        return;
    }
    bool ok = at.valid() && !person && ENTITY::DOES_ENTITY_EXIST(at) && !ENTITY::IS_ENTITY_DEAD(at) && !PED::IS_PED_IN_ANY_VEHICLE(at, FALSE, FALSE, FALSE);
    const float* from = rm.melee.pos;
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE), t = ok ? ENTITY::GET_ENTITY_COORDS(at, FALSE) : c;
    const float gap = std::hypot(t.x - from[0], t.y - from[1]);
    if (!rm.holdAt && gap > kHoldReachM) ok = false;
    rm.holdFirst = !rm.holdAt;
    if (ok && !rm.holdAt) {
        if (arm::normalize(rm.weapon) == 0) guardedSetWeapon(rm.ped, arm::kUnarmed);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(from[0], from[1], c.z), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(rm.ped, std::atan2(-(t.x - from[0]), t.y - from[1]));
    }
    if (ok && rm.holdKind) {  // the loops would be gone on with: 0.25 s of the move, then the loop again
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(at, FALSE, FALSE);
    }
    ok = ok && guardedTaskMelee(rm.ped, at, move, 0, 0, 1, kPutIntoGrapple) && guardedTaskMelee(at, rm.ped, theirs, 0, 0, 1);
    logf("melee: player %u (%s) %s %s: 0x%08X with 0x%08X, %.2f m%s", id, rm.name.c_str(), rm.holdAt ? "holding" : "takes hold of", us ? "us" : "a copy", move,
         theirs, gap, ok ? "" : ": not here, let go");
    if (us && ok) {
        if (!rm.holdAt) g_held.taps = 0, g_held.told = false;
        g_held.move = theirs, g_held.until = now + 4000;
        softFists(now, now + 1000);
    }
    if (!ok) {
        if (us) pushFree(id, now);
        rm.holdAt = 0;
        return;
    }
    rm.holdAt = rm.holdSeen = now;
    rm.holdKind = 0;
}
// While its copy holds someone: true, and no order for it. The end: it holds no more, its player says so, or we got out.
bool holdRemote(uint16_t id, Remote& rm, uint64_t now) {
    if (!rm.holdAt) return false;
    bool person = false, holds = false, held = false, x = false;
    const Entity at = meleeTarget(rm, person);
    const bool there = at.valid() && ENTITY::DOES_ENTITY_EXIST(at);
    const bool us = there && at == PLAYER::PLAYER_PED_ID();
    holdState(rm.ped, holds, x);
    if (there) holdState(at, x, held);
    if (us) softFists(now, now + 300);
    const Vector3 a = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
    if (there && rm.meleeOn && !rm.holdKind) {
        if (holds) rm.holdSeen = now;
        else if (now - rm.holdAt > 300 && now - rm.holdAt < 2500 && meleeMove(rm.ped) == 0 && rm.holdFirst) {
            // The grab is over: held on in the headlock, where a hold is after its first second (9 of 10; else its player's
            // game says so a moment later).
            rm.holdRel[0] = 0, rm.holdRel[1] = 0.25f, rm.holdRel[2] = 0;
            rm.holdKind = anim::kHoldBack;
            rm.holdSeen = now;
        }
    }
    // Between the moves its player's game says every second that it still holds.
    const char* why = !rm.meleeOn ? "its player let go" : !there || ENTITY::IS_ENTITY_DEAD(at) ? "nobody there" : now > rm.holdSeen + (rm.holdKind ? 2500 : rm.holdFirst || now - rm.holdAt < 500 ? 400 : 0) ? "over" : now - rm.holdAt > 60000 ? "60 s" : nullptr;
    if (us && !why) {
        if (heldControls()) ++g_held.taps;
        if (rm.holdKind && !g_held.told) g_held.told = true, ui::notice(rm.name, " is holding you. Tap A (Space) fast to break free.", 0xFFFFFFFFu);
        if (g_held.taps >= kFreeTaps) why = "we got out", rm.freeAt = now, pushFree(id, now);
    }
    Pose drawn;
    if (!why && rm.holdKind && poseAt(rm, renderTime(rm, now), drawn)) {
        const float k = std::fmin(1.0f, 10.0f * std::clamp(vh::invoke<float>(0xEB31C3C7A18DFDD6ull), 0.0f, 0.1f));
        const float z = std::fabs(drawn.pos[2] - a.z) > 0.4f ? drawn.pos[2] : a.z;
        const Vector3 at0 = vec(a.x + (drawn.pos[0] - a.x) * k, a.y + (drawn.pos[1] - a.y) * k, z);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, at0, FALSE, FALSE, FALSE, -1.0f);
        const float h = drawn.heading, c = std::cos(h), s = std::sin(h);
        auto turn = [k](Entity e, float to) {
            const float is = ENTITY::GET_ENTITY_HEADING(e);
            ENTITY::SET_ENTITY_HEADING(e, is + std::remainder(to - is, 6.2831853f) * k);
        };
        turn(rm.ped, h);
        const Vector3 b = ENTITY::GET_ENTITY_COORDS(at, FALSE);
        const float wx = at0.x + rm.holdRel[0] * c - rm.holdRel[1] * s, wy = at0.y + rm.holdRel[0] * s + rm.holdRel[1] * c;
        const float vz = std::fabs(z - b.z) > 0.4f ? z : b.z;
        if (std::hypot(wx - b.x, wy - b.y) < 6.0f) {
            ENTITY::SET_ENTITY_COORDS_NO_OFFSET(at, vec(b.x + (wx - b.x) * k, b.y + (wy - b.y) * k, vz), FALSE, FALSE, FALSE, -1.0f);
            turn(at, h + rm.holdRel[2]);
        } else why = "too far apart";
        holdLoop(rm.ped, rm.holdKind, true);
        holdLoop(at, rm.holdKind, false);
    }
    if (!us && there) for (auto& [n, o] : g_remotes) if (o.ped == at && &o != &rm) o.heldUntil = now + 200;
    if (!why) return true;
    // Left alone, the copy's own mind went on with the fight (25-12-2026: 4 blows in 7 s that its player never threw).
    TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
    if (there && (rm.holdKind || held)) TASK::CLEAR_PED_TASKS(at, FALSE, FALSE);
    rm.holdKind = 0;
    logf("melee: player %u (%s)'s hold ends after %llu ms: %s", id, rm.name.c_str(), (unsigned long long)(now - rm.holdAt), why);
    rm.holdAt = 0;
    rm.follow.lastIssued = 0;
    rm.follow.lastTask = 0;
    rm.follow.standing = false;
    return false;
}
void meleeMoveRemote(uint16_t id, Remote& rm, uint32_t move, uint64_t now) {
    if (g_moveStats.broken || !move || !rm.spawned || !ENTITY::DOES_ENTITY_EXIST(rm.ped) || !pedOrdersOk(rm.ped)) return;
    if (rm.melee.theirs) {
        rm.moveWant = 0;
        rm.blow = 0;
        holdMoveRemote(id, rm, move, rm.melee.theirs, now);
        return;
    }
    if (rm.holdAt) rm.meleeOn = false, holdRemote(id, rm, now), rm.meleeOn = true;  // a move with nobody held: it let go
    bool took = true, person = false;
    const Entity at = meleeTarget(rm, person);
    if (arm::normalize(rm.melee.weapon) == 0 && arm::normalize(rm.weapon) == 0) guardedSetWeapon(rm.ped, arm::kUnarmed);
    rm.blow = move;
    rm.blowAt = now;
    rm.blowSeen = 0;
    rm.blowSlid = 0;
    softFists(now, now + 3200);
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
    // Thrown from where its player threw it, or it would hit the air beside its target.
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
    const float* from = rm.melee.pos;
    const float off = std::hypot(c.x - from[0], c.y - from[1]);
    if (off > kBlowOffM && off < 12.0f && std::fabs(c.z - from[2]) < 2.0f)
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(from[0], from[1], c.z), FALSE, FALSE, FALSE, -1.0f);
    if (at.valid() && ENTITY::DOES_ENTITY_EXIST(at)) {
        const Vector3 t = ENTITY::GET_ENTITY_COORDS(at, FALSE), n = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        ENTITY::SET_ENTITY_HEADING(rm.ped, std::atan2(-(t.x - n.x), t.y - n.y));
    }
    // A blow at nobody (25-12-2026: the usual order with no target is taken and never played).
    if (!at.valid()) {
        static int turn = 0;
        rm.airWay = g_cfg.airStyle == 9 ? turn++ % 7 : g_cfg.airStyle;
        logf("melee: player %u (%s) blow 0x%08X at nobody, way %d", id, rm.name.c_str(), move, rm.airWay);
    }
    const int way = at.valid() ? 0 : rm.airWay;
    if (way == 5) guardedFists(rm.ped, true);
    if (way != 6 && !guardedTaskMelee(rm.ped, way == 1 ? rm.ped : at, move, way == 3 ? 1 : 0, way == 4 ? 1 : 0, way == 2 ? 0 : 1, way == 5 ? 0x4C72E4F5B7D3662Full : kPutIntoMelee)) {
        rm.blow = 0;
        g_moveStats.broken = true;
        logf("melee: TASK_MELEE failed (guarded): the others' moves are not played for this session");
        return;
    }
    if (!took && now < rm.moveWantUntil) return;  // its copy is only just starting to fight: again next frame
    rm.moveWant = 0;
    ++g_moveStats.tried;
    if (!took) {
        ++g_moveStats.refused;
        rm.moveCheck = 0;
        moveLine(id, rm, move, "refused (its copy is not fighting here)");
        return;
    }
    rm.moveCheck = move;
    rm.moveCheckAt = now + kMoveCheckMs;
}

// Every frame for each remote: whether the move given a moment ago plays.
// While a copy's blow plays, the blows of all but the player do no damage here (SET_AI_MELEE_WEAPON_DAMAGE_MODIFIER 0): its
// player's real ones come as HURT. copy_hit_guard gives back what one still takes, but could not undo a death.
// That is a frame too late for one nearly dead, so our ped is proof against blows meanwhile: only HURT can finish us.
uint64_t g_softUntil = 0;
Ped g_blowProof{};
void blowProof(Ped me, bool on) {
    if (on == g_blowProof.valid() && (!on || g_blowProof == me)) return;
    __try {
        if (g_blowProof.valid()) vh::invoke<void>(0x9076F4470511F663ull, g_blowProof, 0, FALSE);  // SET_ENTITY_PROOFS
        g_blowProof = {};
        if (on) vh::invoke<void>(0x9076F4470511F663ull, me, kProofBlows, TRUE), g_blowProof = me;
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_blowProof = {}; }
}
void softFists(uint64_t now, uint64_t until) {
    static bool soft = false;
    if (until > g_softUntil) g_softUntil = until;
    if (now < g_softUntil) g_meleeGuard.until = 0;  // no blow begins at a target that cannot be hurt
    const bool want = now < g_softUntil;
    const Ped me = PLAYER::PLAYER_PED_ID();
    blowProof(me, want && me.valid() && !ENTITY::IS_ENTITY_DEAD(me));
    if (want == soft) return;
    soft = want;
    __try {
        if (want) vh::invoke<void>(0x22BE8DAB99B9F212ull, 0.0f);
        else vh::invoke<void>(0x2E29C3C0B91A9583ull);  // RESET_AI_MELEE_WEAPON_DAMAGE_MODIFIER
    } __except (EXCEPTION_EXECUTE_HANDLER) { logf("melee: the copies' blows could not be made harmless (guarded)"); }
}

void meleeMoveCheck(uint16_t id, Remote& rm, uint64_t now) {
    if (rm.moveWant && rm.meleeOn) meleeMoveRemote(id, rm, rm.moveWant, now);
    if (!rm.moveCheck || now < rm.moveCheckAt) return;
    uint32_t move = rm.moveCheck;
    rm.moveCheck = 0;
    bool plays = false;
    if (!ENTITY::DOES_ENTITY_EXIST(rm.ped)) return;
    if (!guardedPlaysMove(rm.ped, move, plays)) {
        g_moveStats.broken = true;
        logf("melee: IS_PED_PERFORMING_MELEE_ACTION failed (guarded): the others' moves are not played for this session");
        return;
    }
    ++(plays ? g_moveStats.played : g_moveStats.notPlayed);
    moveLine(id, rm, move, plays ? "its copy plays it" : "taken, but its copy does not play it");
}

bool guardedMelee(Ped me, bool& in, Entity& target) {
    __try {
        in = PED::IS_PED_IN_MELEE_COMBAT(me) != FALSE;
        target = in ? PED::GET_MELEE_TARGET_FOR_PED(me) : Entity{};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint16_t netOfPed(Entity e) {
    if (!e.valid()) return 0;
    if (e == PLAYER::PLAYER_PED_ID()) return g_myId >= 0 ? static_cast<uint16_t>(g_myId) : 0;
    for (auto& [n, rm] : g_remotes)
        if (rm.kind == ENTITY_PLAYER && rm.spawned && rm.ped == e && n != kMirrorId) return n;
    // melee_npc=1: a shared person too (12-12 test: fights with people went out as "target none", and nobody else saw
    // the blows, only the person falling dead): a copy of another's, or one of ours.
    if (g_cfg.meleeNpc) {
        for (auto& [n, rm] : g_remotes)
            if (rm.kind == ENTITY_PED && rm.spawned && rm.ped == e) return n;
        if (uint16_t n = npcsync::netOf(e)) return n;
    }
    return 0;
}

void meleeOurs(Ped me, uint64_t now) {
    if (g_melee.broken || g_myId < 0 || now - g_melee.last < 30) return;
    g_melee.last = now;
    bool in = false;
    Entity t{};
    if (!guardedMelee(me, in, t)) {
        g_melee.broken = true;
        logf("melee: IS_PED_IN_MELEE_COMBAT / GET_MELEE_TARGET_FOR_PED failed (guarded): punches are not sent");
        return;
    }
    // SIX M: a blow at nobody is no "melee combat" to the game, and was never sent: read whatever it says.
    uint32_t move = meleeMove(me);
    const uint64_t task = move ? g_meleeTask : 0;
    if (move && !in) {
        in = true;
        if (move != g_melee.move) ++g_melee.air;
    }
    uint16_t target = in ? netOfPed(t) : 0;
    // A new move of ours in the fight (the hash changes from what we saw last; 0 between moves) goes out at once.
    // The same move twice, with the moment between them missed (43 ms a pass), is told by its task.
    bool newMove = move && (move != g_melee.move || (task != g_melee.task && now - g_melee.movedAt >= 350));
    uint32_t theirs = 0;
    bool holds = false, held = false;
    holdState(me, holds, held);
    if (held) g_held.until = now + 4000;
    if (move && move == g_held.move && now < g_held.until) newMove = false;  // the one held: its holder's game says so
    if (holds && !move && target && t.valid()) {  // between the moves of a hold of ours: how they are to us
        const Vector3 a = ENTITY::GET_ENTITY_COORDS(me, FALSE), b = ENTITY::GET_ENTITY_COORDS(t, FALSE);
        const float h = ENTITY::GET_ENTITY_HEADING(me), dx = b.x - a.x, dy = b.y - a.y;
        const float r[3] = {dx * std::cos(h) + dy * std::sin(h), -dx * std::sin(h) + dy * std::cos(h), std::remainder(ENTITY::GET_ENTITY_HEADING(t) - h, 6.2831853f)};
        const float off = std::hypot(r[0] - g_melee.rel[0], r[1] - g_melee.rel[1]) + 0.3f * std::fabs(std::remainder(r[2] - g_melee.rel[2], 6.2831853f));
        if (now - g_melee.relAt >= 1000 || (off > 0.1f && now - g_melee.relAt >= 200)) {
            g_melee.relAt = now;
            std::memcpy(g_melee.rel, r, sizeof r);
            anim::Melee m;
            m.phase = 1, m.target = target, m.weapon = currentWeapon(me), m.theirs = 1;
            m.action = std::cos(r[2]) < 0 ? anim::kHoldFront : anim::kHoldBack;
            std::memcpy(m.pos, r, sizeof r);
            pushEvent(anim::EVENT_MELEE, anim::meleeData(m), now);
            g_melee.saidAt = now;
        }
    } else g_melee.relAt = 0;
    if (!holds) g_melee.theirs = 0;
    else if (newMove && target) {  // we hold someone: their move goes with ours; the game starts it a frame later
        theirs = meleeMove(t);
        if (!g_melee.waitAt) g_melee.waitAt = now;
        if ((!theirs || theirs == g_melee.theirs) && now - g_melee.waitAt < 120) return;
        if (theirs) g_melee.theirs = theirs;
    }
    g_melee.waitAt = 0;
    g_melee.move = move;
    g_melee.task = task;
    if (newMove) g_melee.movedAt = now;
    bool again = in && g_melee.on && target == g_melee.target && (now - g_melee.saidAt >= 4000 || newMove);
    if (!again && in == g_melee.on && (!in || target == g_melee.target)) return;
    g_melee.saidAt = now;
    anim::Melee m;
    m.phase = in ? 1 : 0;
    m.target = target;
    m.action = newMove ? move : 0;
    m.theirs = theirs;
    m.weapon = currentWeapon(me);
    Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    m.pos[0] = c.x;
    m.pos[1] = c.y;
    m.pos[2] = c.z;
    pushEvent(anim::EVENT_MELEE, anim::meleeData(m), now);
    ++g_melee.sent;
    if (m.action && ++g_melee.moves <= 100) logf("melee: ours move 0x%08X (%d sent, %d at nobody)", m.action, g_melee.moves, g_melee.air);
    if (again) return;  // the same fight, said again (or a new move): no other line
    logf("melee: ours %s, target %s (entity %s), weapon 0x%llX", in ? (g_melee.on ? "changes target" : "starts") : "ends",
         target ? ("#" + std::to_string(target)).c_str() : "none", t.valid() ? "known" : "none", (unsigned long long)m.weapon);
    g_melee.on = in;
    g_melee.target = target;
}

// A remote's EVENT_MELEE (played on its timeline).
void meleeEvent(uint16_t id, Remote& rm, const std::vector<uint8_t>& d, uint64_t now) {
    if (rm.kind != ENTITY_PLAYER) return;  // the world's people fight as their owner's game has them (npcsync.h)
    anim::Melee m;
    if (!anim::readMelee(d, m)) return;
    if (m.phase == anim::kMeleeFree) {  // whom we hold got out in their own game
        bool holds, held;
        if (m.target == g_myId && rm.spawned && ENTITY::DOES_ENTITY_EXIST(rm.ped) && holdState(rm.ped, holds, held) && held) {
            // Cleared softly the copy stayed held (25-12-2026: 3 s on); without the held one ours lets go by itself, too late.
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
            TASK::CLEAR_PED_TASKS(PLAYER::PLAYER_PED_ID(), FALSE, FALSE);
            logf("melee: player %u (%s) got out of our hold", id, rm.name.c_str());
        }
        return;
    }
    if (m.target == id) m.target = 0;  // named as its own rival: its copy would be told to strike itself (VI-MP 9227fbc9)
    if (rm.meleeOn && m.phase && m.target == rm.melee.target) {  // the same fight, said again (every 4 s) or a move
        rm.meleeAt = now;
        std::memcpy(rm.melee.pos, m.pos, sizeof m.pos);
        if (m.action) rm.moveWant = m.action, rm.moveWantUntil = now + kMoveWantMs, rm.melee.theirs = m.theirs;
        meleeMoveRemote(id, rm, m.action, now);
        return;
    }
    rm.meleeFacedSaid = false;
    logf("melee: player %u (%s) %s, target %s, weapon 0x%llX", id, rm.name.c_str(), m.phase ? "fights" : "stops fighting",
         m.target ? ("#" + std::to_string(m.target) + (m.target == g_myId ? " (us)" : "")).c_str() : "none",
         (unsigned long long)m.weapon);
    bool was = rm.meleeOn;
    rm.melee = m;
    rm.meleeOn = m.phase != 0;
    rm.meleeAt = now;
    if (rm.meleeOn && m.target && m.target != g_myId) npcsync::fightTaken(m.target, id, now);
    // Its first move comes with the fight's start, before its copy has the fighting task: refused then every time
    // (23-12-2026: 5 of 5). Asked for again until it takes.
    rm.moveWant = rm.meleeOn ? m.action : 0;
    rm.moveWantUntil = now + kMoveWantMs;
    if (rm.meleeOn) meleeMoveRemote(id, rm, m.action, now);
    if (!rm.meleeOn && rm.fistsAt) guardedFists(rm.ped, false), rm.fistsAt = 0;
    if (was && !rm.meleeOn && rm.meleeTasked) {
        if (pedOrdersOk(rm.ped)) {
            bb(id, "melee-end");
            TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        }
        rm.meleeTasked = 0;
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        logf("melee: player %u (%s) tasks cleared: it follows its pose again", id, rm.name.c_str());
    }
    if (!rm.meleeOn) rm.meleeTasked = 0;
}

// melee_guarded (off by default; a server turns it on with vimp_melee_guarded on): a copy fighting us gets the game's
// fighting AI, as melee_at_us=1, so we see its blows, with two guards for what went wrong on 12-12 (a copy's AI grabbed
// a player and killed him for real):
// - while one fights us, our ped cannot be damaged by the civilians' group (SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_
//   GROUP), the group copies are put in; its player's real blows still come as HURT, which this does not touch. It is
//   lifted 2.5 s after the last such fight (civilians can hurt us again).
// - if we are grabbed meanwhile (GET_PED_IS_BEING_GRAPPLED), every copy fighting us is stopped at once and gets no
//   fighting AI for 5 s (it faces us, as melee_at_us=0).
// copy_hit_guard still gives back what a copy's blow takes. "melee: guard" lines say when it is on and what it did.

bool guardedImmune(Ped me, bool immune) {
    __try {
        ENTITY::SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP(me, immune ? FALSE : TRUE, kCivGroup);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedGrabbed(Ped me, bool& out) {
    __try {
        out = PED::GET_PED_IS_BEING_GRAPPLED(me) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}


// Whether a copy fighting us may get the fighting AI now, guarded. Renews the guard (on at once).
bool meleeGuardFor(Remote& rm, uint64_t now) {
    if (!g_cfg.meleeGuarded || g_meleeGuard.broken || now < rm.meleeHoldUntil) return false;
    g_meleeGuard.until = now + 2500;
    meleeGuard(PLAYER::PLAYER_PED_ID(), now);
    return g_meleeGuard.on;
}

void meleeGuard(Ped me, uint64_t now) {
    MeleeGuard& g = g_meleeGuard;
    if (g.on && me != g.who) g.on = false;  // a new ped of ours (respawned): set again
    bool want = !g.broken && now < g.until && me.valid() && !ENTITY::IS_ENTITY_DEAD(me);
    if (want != g.on && me.valid()) {
        if (!guardedImmune(me, want)) {
            g.broken = true;
            g.until = 0;
            logf("melee: guard: SET_ENTITY_CAN_BE_DAMAGED_BY_RELATIONSHIP_GROUP failed (guarded): copies fighting us only face us");
            return;
        }
        g.on = want;
        g.who = me;
        if (g.lines < 20) {
            ++g.lines;
            logf("melee: guard %s", want ? "on: a copy fights us or fires its own weapon; its blows and bullets cannot hurt us here"
                                        : "off: civilians can hurt us again");
        }
    }
    if (!g.on) return;
    bool grabbed = false;
    if (!guardedGrabbed(me, grabbed)) {
        g.broken = true;
        logf("melee: guard: GET_PED_IS_BEING_GRAPPLED failed (guarded): copies fighting us only face us");
        grabbed = true;  // stop them now
    }
    if (!grabbed) return;
    for (auto& [id, rm] : g_remotes) {
        if (!rm.meleeTasked || rm.melee.target != g_myId || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) continue;
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(rm.ped, FALSE, FALSE);
        rm.meleeTasked = 0;
        rm.meleeHoldUntil = now + 5000;
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
        logf("melee: guard: we are grabbed while player %u (%s)'s copy fights us: it is stopped, no fighting AI for 5 s (%d so far)",
             id, rm.name.c_str(), ++g.grabs);
    }
}

// SIX M: a copy given the fighting AI walked off its player's spot to reach its target (synctest 19-12, melee lane: up
// to 5.25 m off while its player stood still), so its blows landed where its player was not: "he seen me kicking the
// bike he was standing on". The AI is told to fight where it stands (SET_PED_COMBAT_MOVEMENT 0, stationary), and a
// copy still more than kMeleeLeashM from its player's pose is taken off the AI and follows its pose back for
// kMeleeLeashMs before it fights again.
constexpr uint64_t kSetPedCombatMovement = 0x65042FA8B2635EFFull;  // SET_PED_COMBAT_MOVEMENT (this build's hash, vicehook natives.h)
constexpr float kMeleeLeashM = 2.0f;
constexpr uint64_t kMeleeLeashMs = 700;
int g_meleeLeashed = 0;
bool guardedStationary(Ped p) {
    __try {
        vh::invoke<void>(kSetPedCombatMovement, p, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Whom a remote fights: us, another copy, or a person of the street (person).
Entity meleeTarget(const Remote& rm, bool& person) {
    person = false;
    if (!rm.melee.target) return {};
    if (rm.melee.target == g_myId) return PLAYER::PLAYER_PED_ID();
    auto f = g_remotes.find(rm.melee.target);
    if (f != g_remotes.end() && (f->second.kind == ENTITY_PLAYER || (g_cfg.meleeNpc && f->second.kind == ENTITY_PED)) && f->second.spawned) {
        person = f->second.kind == ENTITY_PED;
        return f->second.ped;
    }
    Entity t{};
    if (g_cfg.meleeNpc && (t = npcsync::refOf(rm.melee.target)).valid()) person = true;
    return t;
}

// While a remote fights a player we know: TASK_COMBAT_PED at that player, renewed every 2 s at most; no walk order
// meanwhile. It is the game's own fighting, which may hurt for real (see melee_at_us and the guard above).
// A fighting copy goes back to its player's place, a little every pass (fightslide.h). During a blow only as long as that
// is seen not to end the blow: one that stops within two passes of the first slide switches it off for the session.
int g_blowSlide = 0;  // -1: a slide ended a blow
void fightSlide(Remote& rm, const Vector3& want, bool atUs) {
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
    const float from[2] = {c.x, c.y}, to[2] = {want.x, want.y};
    float out[2], other[2];
    if (atUs) {
        const Vector3 o = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE);
        other[0] = o.x, other[1] = o.y;
    }
    if (std::fabs(want.z - c.z) > 1.5f || !fightslide::step(from, to, atUs ? other : nullptr, static_cast<float>(g_jumpPace.ms), out)) return;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(out[0], out[1], c.z), FALSE, FALSE, FALSE, -1.0f);
    if (rm.blow) ++rm.blowSlid;
}

bool meleeRemote(uint16_t id, Remote& rm, const Vector3& want, uint64_t now) {
    meleeMoveCheck(id, rm, now);
    if (holdRemote(id, rm, now)) return true;
    if (rm.blow) {
        bool plays = false;
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        const float off = std::hypot(c.x - want.x, c.y - want.y);
        guardedPlaysMove(rm.ped, rm.blow, plays);
        static std::string seen;
        static uint32_t lastSeen = 1;
        if (g_cfg.carProbe) {
            if (now == rm.blowAt || seen.empty()) lastSeen = 1;
            const uint32_t is = meleeMove(rm.ped);
            if (is != lastSeen && seen.size() < 300) {
                char t[48];
                std::snprintf(t, sizeof t, " %llu:%08X", (unsigned long long)(now - rm.blowAt), is);
                seen += t, lastSeen = is;
            }
        }
        if (plays && !rm.blowSeen) rm.blowSeen = now;
        // 24-12: left alone it began up to 2 s late (a standing copy thinks seldom), or with a move of the AI's own first.
        // Its old orders cleared, woken, and told the move again each frame until it plays: 0.08-0.12 s, 10 of 10.
        if (!rm.blowSeen) {
            bool took = false;
            forcePedUpdate(rm.ped);
            guardedSetMove(rm.ped, rm.blow, took);
        }
        const bool wait = !rm.blowSeen && now - rm.blowAt < kBlowStartMs;  // it takes a moment to begin
        if (rm.blowSeen && !plays && rm.blowSlid > 0 && rm.blowSlid <= 2 && now - rm.blowSeen < 400 && g_blowSlide >= 0) {
            g_blowSlide = -1;
            logf("melee: a blow ended as its copy was moved: copies are moved between blows only");
        }
        if ((plays || wait) && now - rm.blowAt < 3000 && off < kMeleeLeashM) {
            if (plays && g_blowSlide >= 0) fightSlide(rm, want, rm.melee.target == g_myId);
            return true;
        }
        // Always: left to itself its own mind fought on (25-12-2026: 5 more blows in 11 s, its player had thrown 3).
        TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        rm.fistsAt = 0;
        if (g_moveStats.lines < 300) logf("melee: player %u (%s) blow 0x%08X: began after %lld ms, over after %llu ms, %.2f m from its player", id, rm.name.c_str(), rm.blow, rm.blowSeen ? (long long)(rm.blowSeen - rm.blowAt) : -1ll, (unsigned long long)(now - rm.blowAt), off);
        if (!seen.empty()) logf("dev: blow seen:%s", seen.c_str()), seen.clear();
        rm.blow = 0;
        rm.follow.lastIssued = 0;
        rm.follow.lastTask = 0;
        rm.follow.standing = false;
    }
    if (!rm.meleeOn || !rm.melee.target) return false;
    if (now - rm.meleeAt > 8000) {  // no news for 8 s: its end was lost (or it left)
        rm.meleeOn = false;
        if (rm.meleeTasked && pedOrdersOk(rm.ped)) TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        rm.meleeTasked = 0;
        rm.follow.lastIssued = 0;
        logf("melee: player %u (%s) no news for 8 s: stops fighting here", id, rm.name.c_str());
        return false;
    }
    bool person = false;
    const Entity target = meleeTarget(rm, person);
    // A person (ours or a copy) fought by another player's copy: the copy's fighting AI plays the blows here, and the
    // person is shielded from them meanwhile (the real hits come as NPC_HURT and its owner's health, as before).
    if (person) npcsync::shield(rm.melee.target, now + 2500);
    // SIX M: its blows are its player's own, each played as it is thrown (meleeMoveRemote). In between its fists are up and
    // it follows its player's pose. The game's fighting AI (below) threw blows of its own and none of its player's.
    if (!g_moveStats.broken) {
        if (now - rm.fistsAt >= 1000) guardedFists(rm.ped, true), rm.fistsAt = now;
        fightSlide(rm, want, rm.melee.target == g_myId);
        return false;
    }
    if (!target.valid() || !ENTITY::DOES_ENTITY_EXIST(target)) return false;
    // melee_at_us=0 (default): a copy fighting us is not given the game's fighting AI. In a session of 12-12 (11:33)
    // such an AI grabbed a player and killed him for real, while its player was only holding him; copy_hit_guard
    // gives health back but cannot undo a death. Their real blows still come as HURT. The copy faces us and goes on
    // following its pose. A fight between two copies is still played (it hurts no one real). 1: the AI, as before.
    if (rm.melee.target == g_myId && !g_cfg.meleeAtUs && !meleeGuardFor(rm, now)) {
        if (rm.meleeTasked && pedOrdersOk(rm.ped)) TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
        rm.meleeTasked = 0;
        Vector3 a = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE), b = ENTITY::GET_ENTITY_COORDS(target, FALSE);
        if (std::hypot(b.x - a.x, b.y - a.y) < 4.0f)
            ENTITY::SET_ENTITY_HEADING(rm.ped, std::atan2(-(b.x - a.x), b.y - a.y));  // radians in this build
        if (!rm.meleeFacedSaid) {
            rm.meleeFacedSaid = true;
            logf("melee: player %u (%s) fights us: its copy faces us, no fighting AI here (melee_at_us=0); its hits come as HURT",
                 id, rm.name.c_str());
        }
        return false;
    }
    if (rm.meleeTasked) {
        Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
        float off = std::hypot(c.x - want.x, c.y - want.y);
        if (off > kMeleeLeashM) {
            if (pedOrdersOk(rm.ped)) TASK::CLEAR_PED_TASKS(rm.ped, FALSE, FALSE);
            rm.meleeTasked = 0;
            rm.meleeLeashUntil = now + kMeleeLeashMs;
            rm.follow.lastIssued = 0;
            if (++g_meleeLeashed <= 8 || (g_meleeLeashed & (g_meleeLeashed - 1)) == 0)
                logf("melee: player %u (%s)'s copy is %.1f m from its player while fighting: off the AI, back to its spot (%d so far)",
                     id, rm.name.c_str(), off, g_meleeLeashed);
            return false;
        }
    }
    if (now < rm.meleeLeashUntil) return false;
    if (rm.meleeTasked && now - rm.meleeTasked < 2000) return true;
    if (!pedOrdersOk(rm.ped)) return false;
    bb(id, "combat", nullptr, static_cast<float>(rm.melee.target));
    static int stationary = -1;  // -1 not looked up, 0 off, 1 on
    if (stationary < 0) {
        stationary = nativeExists(kSetPedCombatMovement) ? 1 : 0;
        logf("melee: a fighting copy %s", stationary ? "fights where it stands (SET_PED_COMBAT_MOVEMENT 0)"
                                                      : "may walk to its target (no SET_PED_COMBAT_MOVEMENT here): kept within 2 m");
    }
    if (stationary == 1 && !guardedStationary(rm.ped)) {
        stationary = 0;
        logf("melee: SET_PED_COMBAT_MOVEMENT faulted (guarded): fighting copies are only kept within 2 m");
    }
    if (rm.melee.target == g_myId && !g_cfg.meleeAtUs) PED::SET_PED_RELATIONSHIP_GROUP_HASH(rm.ped, static_cast<Hash>(kCivGroup));
    // A player fighting with fists: its copy's fists in hand before the fighting AI starts (and at each renewal). Left
    // to itself the AI drew a pistol the copy had and shot its target (synctest 19-12, melee lane against shoot).
    if (arm::normalize(rm.melee.weapon) == 0 && arm::normalize(rm.weapon) == 0) guardedSetWeapon(rm.ped, arm::kUnarmed);
    TASK::TASK_COMBAT_PED(rm.ped, target, 0, 0, 0, 0);
    logf("melee: player %u (%s) TASK_COMBAT_PED at #%u%s (%s)", id, rm.name.c_str(), rm.melee.target,
         rm.melee.target == g_myId ? " (us)" : "", rm.meleeTasked ? "renewed" : "first");
    rm.meleeTasked = now;
    return true;
}

// ---- 6. a remote car's steering and pedals ----------------------------------------------------
// The game keeps a vehicle's controls in a store, looked up by the vehicle's id (u32 at its +0x9C). With the
// script lock held: the vehicle object from its reference, its store, and a float per control key (a joaat << 32).
// Ours are read and sent; the others' are written into their cars' copies, so a copy's wheels turn as its driver's
// do and its pedals and gearbox go the way its velocity does (until 0.3.5 they were not written by default: a copy
// kept its wheels turned wherever its physics left them and fought its velocity backing up). Always on; off for the
// session only if a function does not match the dump or a call fails.
const GameFn kCarFns[] = {
    {0x4B40, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48}, "script lock"},
    {0x4D9DAB0, {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75, 0x2A, 0x49, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF}, "script unlock"},
    {0xD35050, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74, 0x1E, 0x48}, "vehicle from reference"},
    {0x4EC2D10, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1}, "controls store"},
    {0x54943E0, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xCF, 0x8B, 0x49, 0x1C, 0x48, 0xBE, 0x00}, "read steering"},
    {0x4EC2DA0, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xD6, 0x4C, 0x89, 0xC2, 0x4C}, "read control"},
    {0x5299A50, {0x48, 0x83, 0xEC, 0x38, 0x8B, 0x44, 0x24, 0x60, 0x4D, 0x8B, 0x10, 0x4C, 0x8D, 0x44, 0x24, 0x30}, "write control"},
};
constexpr uint32_t kScriptLockRva = 0xAAD44E0;
constexpr uint64_t kKeySteer = 0x74D5E091ull << 32, kKeyThrottle = 0xEA0151DCull << 32, kKeyBrake = 0x0E83633Cull << 32,
                   kKeyHandbrake = 0x281E61A5ull << 32;
int g_carFns = -1;  // -1 not checked, 0 off, 1 ready
uintptr_t g_carBase = 0;
struct CtlVal { float v; uint32_t tag; };

bool carFnsReady() {
    if (g_carFns >= 0) return g_carFns == 1;
    g_carFns = 0;
    g_carBase = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_carBase) { logf("car controls: off (no game image)"); return false; }
    for (const GameFn& f : kCarFns)
        if (!headMatches(g_carBase, f)) {
            logf("car controls: off: the %s at +0x%X is not what the dump has (%s); nothing is called", f.what, f.rva,
                 headText(g_carBase, f.rva).c_str());
            return false;
        }
    g_carFns = 1;
    logf("car controls: the 7 functions match the dump");
    return true;
}

template <typename T> T carFn(int i) { return reinterpret_cast<T>(g_carBase + kCarFns[i].rva); }

bool scriptLock() {
    __try { carFn<void (*)(void*)>(0)(reinterpret_cast<void*>(g_carBase + kScriptLockRva)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void scriptUnlock() {
    __try { carFn<void (*)(void*)>(1)(reinterpret_cast<void*>(g_carBase + kScriptLockRva)); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// The vehicle's controls store (0: none), with the lock held.
uint64_t carStore(Vehicle v) {
    __try {
        uintptr_t obj = carFn<uintptr_t (*)(const void*)>(2)(&v);
        if (!obj) return 0;
        uint32_t id = *reinterpret_cast<const uint32_t*>(obj + 0x9C);
        return carFn<uint64_t (*)(uint32_t)>(3)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return ~0ull;
    }
}

bool carRead(uint64_t store, anim::Controls& c) {
    __try {
        c.steer = carFn<float (*)(uint64_t)>(4)(store);
        auto rd = carFn<void (*)(uint64_t, CtlVal*, uint64_t)>(5);
        CtlVal t{0, 1}, b{0, 1}, h{0, 1};
        rd(store, &t, kKeyThrottle);
        rd(store, &b, kKeyBrake);
        rd(store, &h, kKeyHandbrake);
        c.throttle = t.tag == 0 ? t.v : 0;
        c.brake = b.tag == 0 ? b.v : 0;
        c.handbrake = h.tag == 0 ? h.v : 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool carWrite(uint64_t store, const anim::Controls& c) {
    __try {
        auto wr = carFn<void (*)(uint64_t, uint64_t, const CtlVal*, uint32_t, uint32_t)>(6);
        CtlVal s{c.steer, 0}, t{c.throttle, 0}, b{c.brake, 0}, h{c.handbrake, 0};
        wr(store, kKeySteer, &s, 1, 0);
        wr(store, kKeyThrottle, &t, 1, 0);
        wr(store, kKeyBrake, &b, 1, 0);
        wr(store, kKeyHandbrake, &h, 1, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void carControlsBroken(const char* what) {
    g_carFns = 0;
    logf("car controls: %s failed (guarded): off for this session", what);
}

// Ours, as the driver of a car with a network id: read 10 times a second, sent when they change and once a second
// besides (NODE_CONTROLS; a copy takes them for 2 s).
void carControlsOurs(Ped me, uint64_t now) {
    static uint64_t lastSent = 0, lastLog = 0;
    static std::vector<uint8_t> sent;
    static uint16_t sentFor = 0;
    static int said = 0, slow = 0;
    if (!said) {
        said = 1;
        if (carFnsReady()) logf("car controls: on (sending ours, writing the others' into their copies)");
    }
    static double next = 0;
    // 10 a second, or the server's vimp_controls_hz.
    if (!g_cfg.carControlsSend || g_myId < 0 || !syncrates::due(next, now, g_rates.everyMs(syncrates::kControls))) return;
    if (!PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return;
    Vehicle v = vh::invoke<Entity>(0xE5D157829F6B52FEull, me, FALSE);  // GET_VEHICLE_PED_IS_USING
    if (!v.valid() || pedInSeat(v, -1) != me) return;
    uint16_t net = 0;
    for (auto& [l, mv] : g_myVehicles)
        if (mv.veh == v) net = mv.net;
    if (!net || !carFnsReady()) return;
    uint64_t began = nowMs();
    if (!scriptLock()) return carControlsBroken("the script lock");
    uint64_t store = carStore(v);
    anim::Controls c;
    bool ok = store && store != ~0ull && carRead(store, c);
    scriptUnlock();
    // A read that holds the game up is worse than wheels that do not turn on the copies.
    slow = nowMs() - began > 50 ? slow + 1 : 0;
    if (slow >= 3) {
        g_cfg.carControlsSend = false;
        logf("car controls: sending off for this session: reading ours took over 50 ms 3 times in a row");
        return;
    }
    if (store == ~0ull) return carControlsBroken("the vehicle's store lookup");
    if (!ok) {
        if (store) carControlsBroken("reading our controls");
        return;
    }
    std::vector<uint8_t> d = anim::controlsData(c);
    if (net != sentFor || anim::controlsChanged(d, sent) || now - lastSent >= 1000) {
        pushControls(net, d);
        sent = d;
        sentFor = net;
        lastSent = now;
    }
    if (now - lastLog >= 1000) {
        lastLog = now;
        logf("car controls: ours (vehicle %u) steer %.2f throttle %.2f brake %.2f handbrake %.2f", net, c.steer, c.throttle, c.brake,
             c.handbrake);
    }
}

// A remote car's copy, every frame: its driver's controls while they are fresh (2 s).
void carControlsRemote(uint16_t id, Remote& rm, uint64_t now) {
    if (!rm.controlsAt || now - rm.controlsAt > 2000 || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) return;
    static uint64_t lastLog = 0;
    bool log = now - lastLog >= 1000;
    if (!carFnsReady()) return;
    if (!scriptLock()) return carControlsBroken("the script lock");
    uint64_t store = carStore(rm.ped);
    bool ok = store && store != ~0ull && carWrite(store, rm.controls);
    anim::Controls back;
    bool readBack = ok && log && carRead(store, back);
    scriptUnlock();
    if (store == ~0ull) return carControlsBroken("the vehicle's store lookup");
    if (store && !ok) return carControlsBroken("writing a copy's controls");
    if (log) {
        lastLog = now;
        if (!store) logf("car controls: vehicle %u has no controls store", id);
        else
            logf("car controls: vehicle %u written steer %.2f throttle %.2f brake %.2f handbrake %.2f%s", id, rm.controls.steer,
                 rm.controls.throttle, rm.controls.brake, rm.controls.handbrake,
                 readBack ? (" | read back steer " + std::to_string(back.steer)).c_str() : "");
    }
}

// ---- 7. jack guard ----------------------------------------------------------------------------
// 4 times a second: getting into a seat where another player's copy sits would pull them out (here; they would
// pop back in, and we would sit in their seat). We stop, and go for the first free seat instead: with a server that
// checks seats, by getting in again with the animation (seatStep asks the server for that seat as usual); with an
// older one, put straight in. No free seat: we only stop. Once per try.
struct JackTry { Vehicle veh; int seat = -3; uint64_t at = 0; } g_jack;

// Checked every frame, before seatStep, so the server is never asked for the taken seat; true for 600 ms after we
// acted: seatStep waits (the game may still name the taken seat a frame or two), then asks for the new one.
bool jackGuard(Ped me, uint64_t now) {
    static bool broken = false;
    if (!g_cfg.jackGuard || broken || !me.valid()) return false;
    if (g_jack.at && now - g_jack.at < 600) return true;
    Vehicle v;
    int seat = -3;
    if (!guardedEntering(me, v, seat)) {
        broken = true;
        logf("jack guard: GET_VEHICLE_PED_IS_ENTERING failed: off");
        return false;
    }
    if (!v.valid() || seat < -1 || seat > 14) {
        g_jack = JackTry{};
        return false;
    }
    bool jackRefusedNow = g_jackRefused.veh == v && g_jackRefused.seat == seat && now < g_jackRefused.until;
    if (jackRefusedNow && g_jack.veh == v && g_jack.seat == seat && g_jack.at < g_jackRefused.until - 5000)
        g_jack = JackTry{};  // our jack of this seat was refused after it: the old way now
    if (g_jack.veh == v && g_jack.seat == seat && now - g_jack.at < 5000) return false;  // this try is handled
    Entity in = pedInSeat(v, seat);
    if (in == me) return false;
    uint16_t who = 0;
    if (in.valid())
        for (auto& [n, rm] : g_remotes)
            if (rm.kind == ENTITY_PLAYER && rm.spawned && rm.ped == in) who = n;
    // Another player at the wheel: we ride along (no carjacking among players).
    if (!g_cfg.jackSync) {
        if (const uint16_t other = seat == -1 ? carOfOther(netOfVehicle(v)) : 0) who = other;
        if (!who) return false;
        g_jack = JackTry{v, seat, now};
        if (!passenger::rideInstead(me, v, who, now) && pedOrdersOk(me)) TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        return true;
    }
    if (!who) return false;  // a ped of the game's: the game's own way
    g_jack = JackTry{v, seat, now};
    // jack_sync: the server is asked for the seat as a jack and the game pulls the copy out, as it does to anyone;
    // the player in it is told and gets out in their game. Refused (jacking off, an older server): seatStep sets
    // g_jackRefused and we go on below, the old way, on the next try.
    uint16_t jnet = netOfVehicle(v);
    bool refusedHere = g_jackRefused.veh == v && g_jackRefused.seat == seat && now < g_jackRefused.until;
    if (g_cfg.jackSync && g_srvVehicles && jnet && !refusedHere) {
        g_seatAsk = SeatAsk{jnet, static_cast<int8_t>(seat), now, false, 0, true};
        g_jackHold = JackHold{jnet, static_cast<int8_t>(seat), who, now + 6000};
        std::vector<uint8_t> body{static_cast<uint8_t>(jnet & 0xFF), static_cast<uint8_t>(jnet >> 8),
                                  static_cast<uint8_t>(static_cast<int8_t>(seat)), 2};
        sendBlob(12, body);  // KIND_SEAT_REQUEST, SEAT_REQUEST_JACK
        logf("jack: seat %d of vehicle %u is #%u's: we ask the server to take it (the game pulls them out)", seat, jnet, who);
        return true;
    }
    int max = vh::invoke<int>(0xEA19D1F9563AA0E3ull, v);  // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS
    if (max < 0 || max > 15) max = 3;
    std::vector<bool> occupied(static_cast<size_t>(max + 1));
    for (int s = -1; s < max; ++s) {
        BOOL free = vh::invoke<BOOL>(0x355B131B1FAD3E4Eull, v, s);  // IS_VEHICLE_SEAT_FREE
        occupied[static_cast<size_t>(s + 1)] = !free || pedInSeat(v, s).valid();
    }
    int to = anim::firstFreeSeat(occupied);
    uint16_t net = netOfVehicle(v);
    if (to < -1) {
        if (pedOrdersOk(me)) TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        noteEnterStop("jack guard: the seat is another player's and the car is full");
        logf("jack guard: seat %d of vehicle %u is #%u's and no seat is free (of %d): we stop getting in", seat, net, who, max + 1);
        kit::chatNote("seat", "that seat is taken and the car is full", kit::kSun);
        return true;
    }
    if (g_srvVehicles && net) {
        TASK::TASK_ENTER_VEHICLE(me, v, 20000, to, 1.0f, 1);
        logf("jack guard: seat %d of vehicle %u is #%u's: we get into free seat %d instead (the server is asked for it)", seat, net,
             who, to);
    } else {
        PED::SET_PED_INTO_VEHICLE(me, v, to);
        logf("jack guard: seat %d of vehicle %u is #%u's: put in free seat %d", seat, net, who, to);
    }
    g_jack.seat = to;  // the new try is ours
    return true;
}
