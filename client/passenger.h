// Getting into a car as a passenger (passenger_key, G by default; none: off).
//
// The game's own key gets into the driver's seat, and pulls whoever sits there out (another player too: jack_sync).
// To ride along with someone, press passenger_key near a car: our ped walks to the nearest car within 7 m that has a
// free passenger seat and gets into the first one (front first), with the game's animation. From then on it is any
// getting in: seatStep asks the server for that seat, the others see us get in (enter_anim) and sit there (the
// VEHICLE node carries the seat), and the jack guard stays out of it (the seat is free).
// Not while typing, in the settings menu, dead or already in a car. vimp.log: "passenger:" lines.
//
// From the 12-12 test of 0.2.8-beta.3 (passenger_seats, passenger_stay):
// - Two players pressed G by a car whose driver's seat was empty in their game (its driver was still getting in
//   there) and were seen in the driver's seat 1.5 s after sitting down: the game moves a passenger over to an empty
//   driver's seat by itself. passenger_stay=1 puts us back in the seat we asked for while we sit (and sets the ped
//   flag that stops that move, 51 in this game, passenger_flag; 0 sets none). 0: the game's move, as in beta.3.
// From the test of 0.2.8-beta.4 (passenger_stay, reworked):
// - In an empty car the game moved us to the wheel every 1.3 s and we put ourselves back each time (23 times in a
//   row, seen as a loop). Now an empty car is left to the game: it seats us at the wheel and we drive.
// - Each of those moments at the wheel was sent, and the server gave us the wheel of a car another player drove (the
//   driver was pulled out). While we ride by G, the wheel another player holds is never claimed: our seat is sent as
//   the one we asked for.
// - The driver's copy sat down here 8.5 s after its player: meanwhile the game moved us to the empty wheel, and its
//   copy, seated at last, threw us out of the car. Now a driver the server knows is seated here as we get in.
// - A car of two seats took three people (seats -1, 0 and 6). passenger_seats=model counts the seats of the car's
//   model (GET_VEHICLE_MODEL_NUMBER_OF_SEATS) and takes none past them, counting the people sitting in it here and
//   the players the server says sit in it. max: the seats GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS gives, as in beta.3.
// - Getting out again (paxleave.h): the order to get out is repeated until we are out, and the game's move to the wheel
//   is ended meanwhile, not left to take the order's place. Dead, or in a wrecked car, we are not held in the seat.
#pragma once
#include "paxleave.h"

namespace passenger {

constexpr float kReachM = 7.0f;
constexpr uint64_t kClimbMs = 5000;  // a car that rolls: seated when we are not in it by then
inline bool inFront();

// How G gets us in (the dev bench, paxtest.h, tries others): the game's walk and animation (TASK_ENTER_VEHICLE with
// these flags, speed and timeout) or a warp into the seat (SET_PED_INTO_VEHICLE); waitDriver: a driver the server
// knows is seated in our game first, and we start walking only once its copy sits at the wheel (2 s at most).
struct EnterOpts {
    bool warp = false;
    int flags = anim::kGentleEnter;
    float speed = 2.0f;  // SIX M: at a jog, as the game's own way in (1: a stroll round the car, 6 s)
    int timeoutMs = 10000;
    bool waitDriver = false;
    // A car moving faster than this (m/s) is put into at once, not walked to (-1: never). 12-15 bench in VODKA, the bot's
    // car going back and forth at 1.5 m/s: walking to it, the car left our ped behind and it gave up (CANCEL). SIX M: with
    // kGentleEnter it runs along and climbs in, at 2 and at 4 m/s, 3 times of 3 (25-12-2026); seated if it does not get there.
    float warpAbove = 4.5f;
};

struct State {
    bool keyDown = false;
    uint64_t pressedAt = 0;
    int tries = 0;
    // passenger_stay: the car and seat we got in by G
    Vehicle car;
    int seat = -3;
    uint64_t since = 0, leavingUntil = 0;
    paxleave::Leave leave;  // getting out, while leavingUntil is ahead of us
    bool sat = false, flagSet = false, saidOurs = false, saidKept = false;
    int putBack = 0, driversSeated = 0;
    bool armed = false;  // the way-out button was let go since we set off: the press that gets us in is no order to get out
    int jackStops = 0;  // the guard: times we started pulling the driver out from our seat and were put back
    // enter_lock_door: the driver's door locked here while we get in past a player at the wheel, and how it was.
    Vehicle lockedCar;
    int doorWas = 0, carWas = 1;  // the driver's door's lock status, and the car's (GET_VEHICLE_DOOR_LOCK_STATUS)
    uint64_t lockedAt = 0;
    // waitDriver: the car and seat we walk to once the driver's copy sits, and until when we wait for it.
    Vehicle pendCar;
    int pendSeat = -3;
    uint64_t pendUntil = 0;
    EnterOpts pendOpts;
} g;

// enter_lock_door (12-13 test of 0.2.9-beta.1): getting in by G past bcortezf at the wheel, our ped went for the
// driver's door and started to pull his copy out (93 ms in); seated at once in our seat, we were thrown out 3.3 s later
// when his copy was put back at the wheel. With that door locked here (only in our game) the way in is the passenger's.
void lockDriverDoor(Vehicle v, uint64_t now) {
    if (!g_cfg.enterLockDoor || !v.valid()) return;
    g.doorWas = vh::invoke<int>(0xE972168150B97EF6ull, v, 0);  // GET_VEHICLE_INDIVIDUAL_DOOR_LOCK_STATUS
    g.carWas = vh::invoke<int>(0xB0DB962C379802EBull, v);      // GET_VEHICLE_DOOR_LOCK_STATUS
    vh::invoke<void>(0x6A33BF09560E28AEull, v, 0, 2);          // SET_VEHICLE_INDIVIDUAL_DOORS_LOCKED: locked
    g.lockedCar = v;
    g.lockedAt = now;
    vsync::g_doorLockHere = v, vsync::g_doorLockWas = g.carWas;  // not sent as locked while we own it
    logf("passenger: the driver's door of vehicle %u locked here while we get in (it was %d)", netOfVehicle(v), g.doorWas);
}
void unlockDriverDoor(const char* why) {
    if (!g.lockedCar.valid()) return;
    int now = -1;
    if (ENTITY::DOES_ENTITY_EXIST(g.lockedCar)) {
        vh::invoke<void>(0x6A33BF09560E28AEull, g.lockedCar, 0, g.doorWas < 0 ? 0 : g.doorWas);
        now = vh::invoke<int>(0xB0DB962C379802EBull, g.lockedCar);  // GET_VEHICLE_DOOR_LOCK_STATUS
        // The door back as it was may leave the car's own status at 11 (one door locked): the car as it was too.
        if (now != g.carWas && g.carWas >= 0 && g.carWas <= 1) {
            vh::invoke<void>(0xF8A2AA2669087595ull, g.lockedCar, 1);  // SET_VEHICLE_DOORS_LOCKED, 1: unlocked
            now = vh::invoke<int>(0xB0DB962C379802EBull, g.lockedCar);
        }
    }
    logf("passenger: the driver's door of vehicle %u back as it was (%s; lock status %d, was %d)", netOfVehicle(g.lockedCar), why,
         now, g.carWas);
    g.lockedCar = Vehicle{};
    vsync::g_doorLockHere = Vehicle{};
}

bool seatFree(Vehicle v, int seat) {
    return vh::invoke<BOOL>(0x355B131B1FAD3E4Eull, v, seat) && !pedInSeat(v, seat).valid();  // IS_VEHICLE_SEAT_FREE
}

// The seats the server says players sit in, for a car it knows.
const std::map<int8_t, uint16_t>* serverSeats(Vehicle v) {
    uint16_t net = netOfVehicle(v);
    if (!net) return nullptr;
    auto f = g_vehInfo.find(net);
    return f == g_vehInfo.end() ? nullptr : &f->second.seats;
}

// A free passenger seat of a car (0 the front one), or -3; why in `why` when none.
int freeSeat(Vehicle v, std::string& why) {
    int max = vh::invoke<int>(0xEA19D1F9563AA0E3ull, v);  // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS
    const auto* srv = serverSeats(v);
    auto takenBySrv = [&](int s) {
        if (!srv) return false;
        auto f = srv->find(static_cast<int8_t>(s));
        return f != srv->end() && f->second != static_cast<uint16_t>(g_myId);
    };
    if (g_cfg.passengerSeats == 1) {  // model: no more people than the model has seats
        int seats = vh::invoke<int>(0x00C5E83C65A878C9ull, modelOf(v));  // GET_VEHICLE_MODEL_NUMBER_OF_SEATS
        std::set<int> taken;
        for (int s = -1; s < 16; ++s)
            if (pedInSeat(v, s).valid() || takenBySrv(s)) taken.insert(s);
        if (srv)
            for (auto& [s, who] : *srv)
                if (who != static_cast<uint16_t>(g_myId)) taken.insert(s);
        if (seats > 0 && static_cast<int>(taken.size()) >= seats) {
            why = std::to_string(seats) + " seats, " + std::to_string(taken.size()) + " taken";
            return -3;
        }
        if (seats > 0 && max > seats - 1) max = seats - 1;
        if (seats <= 0 && (max <= 0 || max > 15)) max = 1;  // the model said nothing: the front one only
    }
    if (max <= 0 || max > 15) {
        why = "no passenger seat";
        return -3;
    }
    for (int s = 0; s < max; ++s)
        if (seatFree(v, s) && !takenBySrv(s)) return s;
    why = "its passenger seats are taken";
    return -3;
}

// The player the server says holds the wheel of a car, when it is not us (0: none).
uint16_t driverOther(Vehicle v) {
    const auto* srv = serverSeats(v);
    if (!srv) return 0;
    auto f = srv->find(static_cast<int8_t>(-1));
    if (f == srv->end() || f->second == static_cast<uint16_t>(g_myId)) return 0;
    return f->second;
}

// The seat we send in our VEHICLE node (sendStage2): while we ride by G, never the wheel another player holds.
int reportSeat(Vehicle v, int seat) {
    if (!g_cfg.passengerStay || seat != -1 || !g.car.valid() || v != g.car || g.seat < 0 || !driverOther(v)) return seat;
    if (!g.saidKept) {
        g.saidKept = true;
        logf("passenger: the game has us at the wheel #%u holds: seat %d sent, not the wheel", driverOther(v), g.seat);
    }
    return g.seat;
}

void setFlag(Ped me, bool on) {
    if (!g_cfg.passengerFlag || g.flagSet == on) return;
    PED::SET_PED_CONFIG_FLAG(me, g_cfg.passengerFlag, on ? TRUE : FALSE);
    g.flagSet = on;
}

// How the guard stops the pull (the dev bench, paxtest.h, tries others): 1 put back in our seat with
// SET_PED_INTO_VEHICLE; 2 our tasks cleared at once first. 12-15 bench in VODKA (parked bot car, 5 tries each, a try
// good when we sit 10 s in our seat with the driver's copy at the wheel): none 0/5, 1 alone 0/5 (the pull goes on),
// 1+2 5/5. What did not keep the pull from starting, 0 of 5 or 3 each: the copy in our ped group, our seat as seat
// preference (AITRANSPORT), the seat shuffle, enter or driving controls disabled (none of them is down when it
// starts: the game starts it by itself). The copy in our relationship group changed nothing (5/5 with 1+2).
constexpr int kGuardBack = 1, kGuardClear = 2, kGuardTask161 = 4;
// 24-12-2026 (SIX M): task 161 is on whenever we sit, driver or not, so 4 put us back in our seat every frame: the man
// shook in his seat. What the game does to move us is ended by ped flag 51 instead (passenger_flag), held from before we
// sit: 700 flags tried in an empty car, 1.3 s to the wheel without it, 12 s in the seat with it. 4 is off.
int g_guardMode = kGuardBack | kGuardClear;
// What the guard does to the driver's copy while we sit (the dev bench tries others): 1 the copy's flag 26
// (DontDragMeOutCar in GTA V) each frame; 2 its being-pulled-out task cleared softly (CLEAR_PED_TASKS) when it starts;
// 4 the copy, pulled or off the wheel, cleared at once and put back at the wheel in the same frame as we sit back.
// 8: the copy the car's only driver (SET_VEHICLE_EXCLUSIVE_DRIVER, index 0) from G on, so the game leaves the wheel to
// it; cleared (CLEAR_VEHICLE_EXCLUSIVE_DRIVERS) when we no longer hold the seat. 12-16 bench in VODKA (20 s seated,
// parked and moving bot car, 2 tries each): with 8 our ped never starts pulling the driver (0 pulls, the guard never
// fires; without it the guard stops a pull about 20 times a second) and 8 alone, guard 0, holds too (4/4). On by
// default; the guard stays as a backstop.
constexpr int kCopyFlag = 1, kCopySoft = 2, kCopyHard = 4, kCopyExclusive = 8;
int g_copyMode = kCopyExclusive;
Vehicle g_exclusiveCar;  // the car whose exclusive driver we set
Ped g_exclusiveCopy;     // ... and the copy we set (its ped can change: the player gets out and in, or its copy is made again)
uint64_t g_exclusiveAt = 0;  // when it was last set; asked for again every kExclusiveEveryMs, undone after kExclusiveStaleMs
// The game drops an exclusive driver on its own now and then (its driver's ped is replaced, the car is streamed out
// and in), so it is set again every 2 s while we hold the seat (sixm's ride.rs does the same), and when the driver's
// copy is another ped; with no refresh for 5 s (no copy to name, we are out) it is cleared.
constexpr uint64_t kExclusiveEveryMs = 2000, kExclusiveStaleMs = 5000;
int g_copyFixes = 0;

// The driver's copy in the car we ride (a player the server says holds the wheel), or none.
Ped driverCopy(Vehicle v) {
    uint16_t d = driverOther(v);
    if (!d) return Ped{};
    auto r = g_remotes.find(d);
    if (r == g_remotes.end() || r->second.kind != ENTITY_PLAYER || !r->second.spawned || !ENTITY::DOES_ENTITY_EXIST(r->second.ped)) return Ped{};
    return r->second.ped;
}

void clearExclusive();
void setExclusive(Vehicle v, Ped copy, uint64_t now) {
    bool same = g_exclusiveCar == v && g_exclusiveCopy == copy;
    if (g_exclusiveCar.valid() && g_exclusiveCar != v) clearExclusive();
    __try {
        vh::invoke<void>(0xC46B9C49394640EDull, v, copy, 0);  // SET_VEHICLE_EXCLUSIVE_DRIVER
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
    g_exclusiveCar = v;
    g_exclusiveCopy = copy;
    g_exclusiveAt = now;
    if (!same) logf("passenger: vehicle %u: the driver's copy is its only driver", netOfVehicle(v));
}

void clearExclusive() {
    if (!g_exclusiveCar.valid()) return;
    __try {
        // No exclusive driver: SET_VEHICLE_EXCLUSIVE_DRIVER with no ped (its handler passes a null ped on). The native
        // called here before, 0xD7D7C7A6864E6652, is CLEAR_VEHICLE_PETROLTANK_FIRE_CULPRIT (rage.tools) and left the
        // copy the car's only driver.
        if (ENTITY::DOES_ENTITY_EXIST(g_exclusiveCar)) vh::invoke<void>(0xC46B9C49394640EDull, g_exclusiveCar, Ped{}, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_exclusiveCar = Vehicle{};
    g_exclusiveCopy = Ped{};
}

void guardCopy(Ped me, uint64_t now) {
    if (!g_copyMode) return;
    Ped copy = driverCopy(g.car);
    if (!copy.valid() || copy == me) return;
    if ((g_copyMode & kCopyExclusive) &&
        (g_exclusiveCar != g.car || g_exclusiveCopy != copy || now - g_exclusiveAt >= kExclusiveEveryMs))
        setExclusive(g.car, copy, now);
    if (g_copyMode & kCopyFlag) PED::SET_PED_CONFIG_FLAG(copy, 26, TRUE);
    bool pulled = vh::invoke<BOOL>(0x20E676EC65B6801Dull, copy);  // IS_PED_BEING_JACKED
    bool atWheel = pedInSeat(g.car, -1) == copy;
    if (!pulled && atWheel) return;
    if (pedInSeat(g.car, -1).valid() && !atWheel) return;  // someone else at the wheel: seatPed / stay decide
    if (g_copyMode & kCopyHard) {
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(copy, FALSE, FALSE);
        vh::invoke<void>(0x61E3F9C208A4F29Dull, copy, g.car, -1);  // SET_PED_INTO_VEHICLE: back at the wheel
    } else if ((g_copyMode & kCopySoft) && pulled) {
        TASK::CLEAR_PED_TASKS(copy, FALSE, FALSE);
    } else {
        return;
    }
    ++g_copyFixes;
    if (g_copyFixes <= 3 || g_copyFixes % 20 == 0)
        logf("passenger: the driver's copy in vehicle %u %s: %s (%d so far, copy %d)", netOfVehicle(g.car), pulled ? "was being pulled out" : "was off the wheel",
             (g_copyMode & kCopyHard) ? "cleared and back at the wheel" : "its task cleared", g_copyFixes, g_copyMode);
}

// passenger_stay, every frame while we sit in the car we got in by G: 1.6 s after
// sitting down our ped starts pulling the driver's copy out from our seat to take the wheel; our code seats the
// copy back and that throws us out. As FiveM's servers did with a loop: the flag again each frame, and the moment the
// pull starts it is ended and we sit in our seat, the copy at the wheel.
void guard(Ped me, uint64_t now) {
    if (g_cfg.passengerFlag) PED::SET_PED_CONFIG_FLAG(me, g_cfg.passengerFlag, TRUE);
    // IS_PED_JACKING: the pull of the driver (with the game's tasks 156 159 161 192 in this build, 12-15 trace; 156
    // stays on after the pull is stopped, so it is no sign of one). It starts again about every frame while we sit:
    // each time it is ended at once.
    bool jacking = vh::invoke<bool>(0xE2049E25B51B006Eull, me);  // IS_PED_JACKING
    // 4: the game's task 161 on us is stopped too. 12-15 trace: it starts a moment before the driver's copy leaves the
    // wheel (7-10 s after sitting, IS_PED_JACKING false then); seatPed / seatDriver put the copy back at the wheel and
    // that threw us out 0.7 s later. Bench (VODKA, 20 s seated with the copy at the wheel): without it 0/4 in a moving
    // car; with it 2/2 moving and 2/2 parked.
    if (!jacking && (g_guardMode & kGuardTask161) && TASK::GET_IS_TASK_ACTIVE(me, 161)) jacking = true;
    if (!jacking || !(g_guardMode & (kGuardBack | kGuardClear))) return guardCopy(me, now);
    Entity at = pedInSeat(g.car, g.seat);
    if (at.valid() && at != me) return;  // our seat is someone else's now: stay() decides
    if (g_guardMode & kGuardClear) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
    vh::invoke<void>(0x61E3F9C208A4F29Dull, me, g.car, g.seat);  // SET_PED_INTO_VEHICLE: the pull ends, we sit
    ++g.jackStops;
    if (g.jackStops <= 3 || (driverOther(g.car) ? g.jackStops % 20 == 0 : g.jackStops % 200 == 0))
        logf("passenger: %s in vehicle %u from seat %d: stopped, back in our seat (%d so far, guard %d)",
             driverOther(g.car) ? "we started pulling the driver" : "the game tried to move us to the wheel",
             netOfVehicle(g.car), g.seat, g.jackStops, g_guardMode);
    guardCopy(me, now);
}

// The seat is let go and we get out (leaveStep, each frame until we are). ordered: whoever calls gives the first order.
// The flag that stops the game's move to the wheel stays on: that move is what took the order's place.
void beginLeave(uint64_t now, const char* why, bool ordered) {
    if (!g.car.valid() || g.leavingUntil > now) return;
    g.leavingUntil = now + paxleave::kGiveUpMs + 1000;  // leaveStep ends it
    g.leave.begin(now);
    if (ordered) g.leave.orders = 1, g.leave.orderedAt = now;
    logf("passenger: leaving vehicle %u (%s)", netOfVehicle(g.car), why);
}

void noteLeaving(Ped me, uint64_t now, const char* why) {
    (void)me;
    beginLeave(now, why, true);
}

// The car and seat we got in by G are no longer ours to hold.
void forget(Ped me) {
    clearExclusive();
    setFlag(me, false);
    g.jackStops = 0;
    g.leavingUntil = 0;
    g.leave = paxleave::Leave{};
    g.car = Vehicle{};
    g.seat = -3;
    g.sat = false;
    g.putBack = 0;
    g.saidOurs = g.saidKept = false;
}

// Getting out, each frame while we still sit in the car.
void leaveStep(Ped me, uint64_t now) {
    bool pulling = vh::invoke<bool>(0xE2049E25B51B006Eull, me) || TASK::GET_IS_TASK_ACTIVE(me, 161);  // as guard()
    float speed = ENTITY::GET_ENTITY_SPEED(g.car);
    paxleave::Step s = g.leave.step(true, pulling, speed, now);
    if (s.act == paxleave::Act::Wait) return;
    if (s.act == paxleave::Act::GiveUp) {
        g.leavingUntil = 0;
        logf("passenger: still in vehicle %u after %d order(s) to get out: our seat is kept again", netOfVehicle(g.car), g.leave.orders);
        return;
    }
    if (s.act == paxleave::Act::StopAndOrder) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
    if (PED::IS_PED_IN_VEHICLE(me, g.car, FALSE, FALSE, FALSE)) TASK::TASK_LEAVE_VEHICLE(me, g.car, s.flags, Entity{}, 0, 0);
    logf("passenger: getting out of vehicle %u: order %d, flags %d, %.1f m/s%s", netOfVehicle(g.car), g.leave.orders, s.flags, speed,
         pulling ? ", the game's move to the wheel ended first" : "");
}

// Stop walking to the passenger door when the player cancels (F / Y or pressing G again).
void cancelEnter(Ped me, const char* why) {
    if (!g.car.valid() && !g.pendCar.valid()) return;
    uint16_t net = g.car.valid() ? netOfVehicle(g.car) : netOfVehicle(g.pendCar);
    TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
    clearExclusive();
    setFlag(me, false);
    g.pendCar = Vehicle{};
    g.car = Vehicle{};
    g.seat = -3;
    g.sat = false;
    g.leavingUntil = 0;
    g.leave = paxleave::Leave{};
    g.jackStops = 0;
    g.putBack = 0;
    g.saidOurs = g.saidKept = false;
    unlockDriverDoor(why);
    logf("passenger: cancelled getting into vehicle %u (%s)", net, why);
}

// The way-out button, pressed after it was let go once since we set off for the seat.
bool exitPressed(uint64_t now) {
    static const Hash kExit = static_cast<Hash>(joaatName("INPUT_VEH_EXIT")), kIn = static_cast<Hash>(joaatName("INPUT_ENTER"));
    const bool down = PAD::IS_CONTROL_PRESSED(0, kExit) || PAD::IS_CONTROL_JUST_PRESSED(0, kExit);
    if (!down && !PAD::IS_CONTROL_PRESSED(0, kIn) && now - g.since > 400) g.armed = true;
    return down && g.armed;
}

// passenger_stay: while we sit in the car we got in by G, in the seat we asked for.
void stay(Ped me, uint64_t now) {
    // enter_lock_door: the door back as it was once we sit, give up, or after 12 s.
    if (g.lockedCar.valid()) {
        if (!g.car.valid() || g.car != g.lockedCar) unlockDriverDoor("no longer getting in");
        else if (PED::IS_PED_IN_VEHICLE(me, g.car, FALSE, FALSE, FALSE)) unlockDriverDoor("we sit");
        else if (now - g.lockedAt > 12000) unlockDriverDoor("12 s passed");
    }
    if (!g.car.valid()) return;
    bool exists = ENTITY::DOES_ENTITY_EXIST(g.car);
    // Dead, or the car a wreck: the guard would clear our tasks and put us back in the seat about every frame.
    if (ENTITY::IS_ENTITY_DEAD(me) || (exists && ENTITY::IS_ENTITY_DEAD(g.car))) {
        logf("passenger: %s: vehicle %u, seat %d no longer held", ENTITY::IS_ENTITY_DEAD(me) ? "we died" : "the car is wrecked",
             netOfVehicle(g.car), g.seat);
        unlockDriverDoor("no longer getting in");
        forget(me);
        return;
    }
    bool inIt = exists && PED::IS_PED_IN_VEHICLE(me, g.car, FALSE, FALSE, FALSE);
    if (!inIt) {
        // enter_no_jack: getting in past another player's copy at the wheel, our ped took the driver's door and pulled
        // it out; seated again, it threw us out (12-13 test of 0.2.8-beta.8, H4CKER's car). Caught as it starts: we sit
        // down in our seat at once.
        if (g_cfg.enterNoJack && !g.sat && exists && g.seat >= 0 && vh::invoke<bool>(0xE2049E25B51B006Eull, me)) {  // IS_PED_JACKING
            Entity victim = vh::invoke<Entity>(0x6042CBD2AB795862ull, me);  // GET_JACK_TARGET
            const char* whom = nullptr;
            for (auto& [net, r] : g_remotes)
                if (r.kind == ENTITY_PLAYER && r.spawned && r.ped == victim) whom = r.name.c_str();
            if (whom && seatFree(g.car, g.seat)) {
                TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
                vh::invoke<void>(0x61E3F9C208A4F29Dull, me, g.car, g.seat);  // SET_PED_INTO_VEHICLE
                // Its copy back at the wheel at once: an empty wheel is where the game moves us, and seating it there
                // later threw us out (12-13 test).
                if (!pedInSeat(g.car, -1).valid()) vh::invoke<void>(0x61E3F9C208A4F29Dull, victim, g.car, -1);
                logf("passenger: getting in, we were pulling %s out of the wheel: stopped, seated in seat %d, %s back at the wheel", whom,
                     g.seat, whom);
                return;
            }
        }
        if (!g.sat && exists && exitPressed(now) && gameInFront() && !ui::g_typing && !ui::g_menuOpen) {
            cancelEnter(me, "exit control");
            return;
        }
        // It rolls away from us, or we do not get in: seated, as before it was climbed into.
        if (!g.sat && exists && g.seat >= 0 && now - g.since > 400 && seatFree(g.car, g.seat)) {
            const float sp = ENTITY::GET_ENTITY_SPEED(g.car);
            const Vector3 a = ENTITY::GET_ENTITY_COORDS(me, FALSE), b = ENTITY::GET_ENTITY_COORDS(g.car, FALSE);
            const float off = std::hypot(b.x - a.x, b.y - a.y);
            if (sp > 1.0f && off < 15.0f && (sp > 6.0f || off > kReachM + 1.0f || now - g.since > kClimbMs)) {
                TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
                vh::invoke<void>(0x61E3F9C208A4F29Dull, me, g.car, g.seat);  // SET_PED_INTO_VEHICLE
                logf("passenger: vehicle %u rolls at %.1f m/s, %.1f m away after %llu ms: put in seat %d", netOfVehicle(g.car), sp, off,
                     static_cast<unsigned long long>(now - g.since), g.seat);
                return;
            }
        }
        // The stick pushed on the way there: we changed our mind, as in the game's own way in.
        static const Hash kLR = static_cast<Hash>(joaatName("INPUT_MOVE_LR")), kUD = static_cast<Hash>(joaatName("INPUT_MOVE_UD"));
        static uint64_t pushedAt = 0;
        if (g.sat || now - g.since < 500 || ui::g_typing || std::hypot(PAD::GET_CONTROL_NORMAL(0, kLR), PAD::GET_CONTROL_NORMAL(0, kUD)) < 0.6f) pushedAt = 0;
        else if (!pushedAt) pushedAt = now;
        else if (now - pushedAt > 250 && !vh::invoke<Entity>(0xE5D157829F6B52FEull, me, FALSE).valid()) {  // GET_VEHICLE_PED_IS_USING: not at the door yet
            pushedAt = 0;
            cancelEnter(me, "walked off");
            return;
        }
        // Not in it yet (still getting in, 12 s at most), or out of it: done.
        if (g.sat || !exists || now - g.since > 12000) {
            if (g.leave.on)
                logf("passenger: out of vehicle %u %llu ms after the exit control, %d order(s)", netOfVehicle(g.car),
                     (unsigned long long)(now - g.leave.since), g.leave.orders);
            if (g.putBack || g.jackStops)
                logf("passenger: out of the car; put back in our seat %d time(s), a pull of the driver stopped %d time(s)", g.putBack,
                     g.jackStops);
            forget(me);
        }
        return;
    }
    if (!g.sat) {
        g.sat = true;
        logf("passenger: sitting in vehicle %u, seat %d", netOfVehicle(g.car), g.seat);
    }
    if (g.seat >= 0 && g.leavingUntil <= now && exitPressed(now) && gameInFront() && !ui::g_typing && !ui::g_menuOpen) {
        beginLeave(now, "exit control", false);
    }
    if (g.leavingUntil > now) return leaveStep(me, now);
    g.leavingUntil = 0;
    if (!g_cfg.passengerStay || g.seat < 0) return;
    // The wheel is free and we press the gas: over to it, the game's own way (flag 51 let go).
    static const Hash kGas = static_cast<Hash>(joaatName("INPUT_VEH_ACCELERATE"));
    if (!driverOther(g.car) && !pedInSeat(g.car, -1).valid() && !ui::g_typing && !ui::g_menuOpen &&
        PAD::GET_CONTROL_NORMAL(0, kGas) > 0.5f) {
        logf("passenger: vehicle %u has no driver and we press the gas: over to the wheel", netOfVehicle(g.car));
        forget(me);
        return;
    }
    guard(me, now);
    uint16_t driver = driverOther(g.car);
    if (pedInSeat(g.car, -1) == me && pedInSeat(g.car, g.seat) != me) {
        if (!seatFree(g.car, g.seat) || g.putBack >= 5) {
            if (!driver) {
                logf("passenger: vehicle %u has no driver: the game put us at the wheel, we drive (%d put back before)", netOfVehicle(g.car),
                     g.putBack);
                g.seat = -1;
                return;
            }
            logf("passenger: at #%u's wheel here and seat %d %s: we stay, sending seat %d", driver, g.seat,
                 g.putBack >= 5 ? "was given back 5 times" : "is taken now", g.seat);
            return;  // reportSeat still sends our seat, not the wheel
        }
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        vh::invoke<void>(0x61E3F9C208A4F29Dull, me, g.car, g.seat);  // SET_PED_INTO_VEHICLE
        ++g.putBack;
        logf("passenger: the game moved us to %s's wheel: back in seat %d (%d so far)",
             driver ? ("#" + std::to_string(driver)).c_str() : "an empty car", g.seat, g.putBack);
    }
}

// As we get in by G: a driver the server knows, whose copy is not at the wheel here yet, is seated there now (its
// copy sat down 8.5 s late in the beta.4 test, and the game moved us to the empty wheel meanwhile).
void seatDriver(uint64_t now) {
    static uint64_t lastTry = 0;
    if (now - lastTry < 500) return;  // once in half a second at most
    if (!g_cfg.passengerStay || !g.car.valid() || g.seat < 0 || g.leavingUntil > now || !ENTITY::DOES_ENTITY_EXIST(g.car)) return;
    uint16_t driver = driverOther(g.car);
    if (!driver) return;
    auto r = g_remotes.find(driver);
    if (r == g_remotes.end() || r->second.kind != ENTITY_PLAYER || !r->second.spawned || !ENTITY::DOES_ENTITY_EXIST(r->second.ped)) return;
    Ped copy = r->second.ped;
    if (pedInSeat(g.car, -1) == copy || pedInSeat(g.car, -1).valid()) return;
    lastTry = now;
    vh::invoke<void>(0x61E3F9C208A4F29Dull, copy, g.car, -1);  // SET_PED_INTO_VEHICLE
    ++g.driversSeated;
    logf("passenger: #%u (%s) holds the wheel of vehicle %u but its copy was not there yet: seated it (%d so far)", driver,
         r->second.name.c_str(), netOfVehicle(g.car), g.driversSeated);
}

// The walk (or warp) into seat `seat` of `v` (G, the bench), with the door lock and the bookkeeping of a getting in.
void issue(Ped me, Vehicle v, int seat, const EnterOpts& o, uint64_t now) {
    if (seat >= 0) lockDriverDoor(v, now);
    float carSpeed = ENTITY::GET_ENTITY_SPEED(v);
    bool warp = o.warp || (o.warpAbove >= 0.0f && carSpeed > o.warpAbove);
    if (warp && !o.warp) logf("passenger: vehicle %u moves at %.1f m/s: put in seat %d at once, no walk", netOfVehicle(v), carSpeed, seat);
    if (warp) vh::invoke<void>(0x61E3F9C208A4F29Dull, me, v, seat);  // SET_PED_INTO_VEHICLE
    else TASK::TASK_ENTER_VEHICLE(me, v, o.timeoutMs, seat, o.speed, o.flags);
    if ((g_copyMode & kCopyExclusive) && seat >= 0) {
        Ped copy = driverCopy(v);
        if (copy.valid() && copy != me) setExclusive(v, copy, now);
    }
    g.car = v;
    g.seat = seat;
    g.since = now;
    g.armed = false;
    g.leavingUntil = 0;
    g.leave = paxleave::Leave{};
    g.sat = false;
    g.putBack = 0;
}

// The driver's copy, when waitDriver holds the walk: seated (seatDriver), then we go; 2 s at most.
void pendingStep(Ped me, uint64_t now) {
    if (!g.pendCar.valid()) return;
    Vehicle v = g.pendCar;
    if (!ENTITY::DOES_ENTITY_EXIST(v) || PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) {
        logf("passenger: no longer waiting for the driver's copy (the car is gone, or we sit)");
        g.pendCar = Vehicle{};
        return;
    }
    bool seated = pedInSeat(v, -1).valid();
    if (!seated && now < g.pendUntil) return;
    logf("passenger: the driver's copy %s: walking to seat %d now", seated ? "sits at the wheel" : "is not seated after 2 s", g.pendSeat);
    g.pendCar = Vehicle{};
    issue(me, v, g.pendSeat, g.pendOpts, now);
}

// Into the nearest car's free passenger seat (G, and the dev bench by the same way): true when we go for one.
bool enterNearest(Ped me, uint64_t now, const EnterOpts& o) {
    // Where an entity keeps its position is looked for by NPC sharing and the world sweep; on a server with neither
    // (Riviera, 12-14: npc sharing off) nobody had, and every car read as far away: "no car" next to one.
    if (population::g.posAt == -1) population::findPos(me);
    if (population::g.posAt < 0) {
        logf("passenger: cannot tell where the cars are (an entity's position was not found)");
        kit::chatNote("seat", "cannot find the cars near you in this game build", kit::kSun);
        return false;
    }
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    std::vector<std::pair<float, uintptr_t>> close;
    for (uintptr_t p : poolEntries(2)) {
        float x = 0, y = 0, z = 0;
        if (!population::entityPos(p, x, y, z)) continue;
        float d2 = (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z);
        if (d2 <= kReachM * kReachM) close.push_back({d2, p});
    }
    std::sort(close.begin(), close.end());
    bool sawCar = false;
    std::string why;
    for (auto& [d2, p] : close) {
        Entity ref;
        if (!clearworld::refOf(p, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
        Vehicle v = ref;
        sawCar = true;
        std::string no;
        int seat = freeSeat(v, no);
        uint16_t net = netOfVehicle(v);
        std::string name = net ? "vehicle " + std::to_string(net) : "a car of the game's";
        if (seat < 0) {
            logf("passenger: %s %.1f m away: %s", name.c_str(), std::sqrt(d2), no.c_str());
            if (why.empty()) why = no;
            continue;
        }
        setFlag(me, true);
        ++g.tries;
        logf("passenger: getting into seat %d of %s %.1f m away (model seats %d, max passengers %d; %d so far; %s)", seat, name.c_str(),
             std::sqrt(d2), vh::invoke<int>(0x00C5E83C65A878C9ull, modelOf(v)), vh::invoke<int>(0xEA19D1F9563AA0E3ull, v), g.tries,
             o.warp ? "warp" : ("walk, flags " + std::to_string(o.flags)).c_str());
        uint16_t driver = driverOther(v);
        if (o.waitDriver && driver && !pedInSeat(v, -1).valid()) {
            g.pendCar = v;
            g.pendSeat = seat;
            g.pendUntil = now + 2000;
            g.pendOpts = o;
            g.car = v;  // seatDriver seats its copy meanwhile
            g.seat = seat;
            g.since = now;
            g.sat = false;
            logf("passenger: #%u holds the wheel but its copy is not seated here: waiting for it", driver);
            return true;
        }
        issue(me, v, seat, o, now);
        return true;
    }
    logf("passenger: no car with a free passenger seat within %.0f m%s", kReachM, sawCar ? " (the near ones are full)" : "");
    kit::chatNote("seat", sawCar ? (why.empty() ? "no free passenger seat" : "no free seat: " + why).c_str() : "no car near", kit::kSun);
    return false;
}

// SIX M: the d-pad's left held 0.4 s does what passenger_key does. A helper program beside the game sent it as a key
// press until now: only from an Xbox kind of controller, and only when it held no page open. ViceHook reads every
// controller the game sees, PlayStation ones too. passenger_pad=0: off. True once per hold.
constexpr uint64_t kPadHoldMs = 400;
// The game is the window in front; a test game (car_probe=1) runs behind the others.
inline bool inFront() { return gameInFront() || g_cfg.carProbe; }

bool padHeld(Ped me, uint64_t now) {
    using PadFn = BOOL (*)(VhPad*);
    static const PadFn pads = reinterpret_cast<PadFn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState"));
    static uint64_t since = 0;
    static bool done = false, said = false;
    if (!said) {
        said = true;
        logf("passenger: d-pad left held: %s", !g_cfg.passengerPad ? "off (passenger_pad=0)" : pads ? "gets us in" : "not read (this ViceHook has no getPadState)");
    }
    VhPad p{};
    if (!g_cfg.passengerPad || !pads || !pads(&p) || !(p.buttons & 0x0004)) {  // XINPUT_GAMEPAD_DPAD_LEFT
        since = 0;
        done = false;
        return false;
    }
    if (!since) since = now;
    if (done || now - since < kPadHoldMs) return false;
    done = true;
    // Not asked whether the game's window is in front: larp reads the controller behind other windows too, so the player
    // walks and drives there, and only this button did nothing (a friend beside the car, 25 Dec).
    const char* why = nui::focused()      ? "a page is open"
                      : ui::g_typing      ? "typing"
                      : ui::g_menuOpen    ? "the settings menu is open"
                      : ENTITY::IS_ENTITY_DEAD(me) ? "dead"
                      : PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) ? "already in a car"
                                                                           : nullptr;
    logf("passenger: d-pad left held%s%s%s", why ? ", not for a seat: " : "", why ? why : "", gameInFront() ? "" : " (another window is in front)");
    return !why;
}

// Another player at the wheel: we get in beside them, or not at all.
bool rideInstead(Ped me, Vehicle v, uint16_t who, uint64_t now) {
    auto r = g_remotes.find(who);
    const std::string name = r != g_remotes.end() && !r->second.name.empty() ? r->second.name : "#" + std::to_string(who);
    std::string why;
    const int seat = freeSeat(v, why);
    if (seat < 0) {
        noteEnterStop("another player's car, and it is full");
        logf("passenger: vehicle %u is %s's: we do not get in (%s)", netOfVehicle(v), name.c_str(), why.c_str());
        kit::chatNote("seat", "that is " + name + "'s car and it is full", kit::kSun);
        return false;
    }
    if (g.car.valid() && g.car == v && !g.sat && now - g.since < 1200) return true;  // on our way there already
    setFlag(me, true);
    logf("passenger: vehicle %u is %s's: seat %d, not the wheel", netOfVehicle(v), name.c_str(), seat);
    issue(me, v, seat, EnterOpts{}, now);
    return true;
}

// The wheel of the other players' car nearest us is kept for them, on foot by it or riding in it, whatever key gets us
// in: the game pulls no one out of a car whose only driver they are. And a pull that starts anyway, from any door, is
// ended in the same frame: we sit beside them, they stay at the wheel.
constexpr float kKeepM = 12.0f;
// The enter button by their car is ours, not the game's: the game's own way in goes for the wheel from either side and
// pulls them out, or does nothing when it may not. Told by the pad's Y and the F key (a disabled control reads as up).
constexpr float kDoorM = 5.0f;
bool nearestIsTheirs(Vehicle v, float d2, const Vector3& at) {
    if (population::g.posAt < 0) return true;
    uintptr_t best = 0;
    for (uintptr_t p : poolEntries(2)) {
        float x = 0, y = 0, z = 0;
        if (!population::entityPos(p, x, y, z)) continue;
        const float e2 = (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z);
        if (e2 < d2 - 0.25f) d2 = e2, best = p;
    }
    Entity ref;
    return !best || !clearworld::refOf(best, ref) || !ENTITY::DOES_ENTITY_EXIST(ref) || ref == v;
}
void ourDoor(Ped me, Vehicle v, uint16_t who, uint64_t now) {
    static const Hash kEnter = static_cast<Hash>(joaatName("INPUT_ENTER"));
    using PadFn = BOOL (*)(VhPad*);
    static const PadFn pads = reinterpret_cast<PadFn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState"));
    static bool was = true;
    VhPad p{};
    const bool may = !nui::focused() && !ui::g_typing && !ui::g_menuOpen;  // the controller works behind other windows; F does not
    const bool down = may && ((pads && pads(&p) && (p.buttons & 0x8000)) || (gameInFront() && (GetAsyncKeyState('F') & 0x8000)));
    const bool pressed = down && !was;
    was = down;
    for (int group = 0; group < 3; ++group) PAD::DISABLE_CONTROL_ACTION(group, kEnter, TRUE);
    if (!pressed || (g.car.valid() && !g.sat && now - g.since < 1200)) return;  // later: once more from where we stand
    logf("passenger: enter pressed by vehicle %u", netOfVehicle(v));
    rideInstead(me, v, who, now);
}
int g_pullsStopped = 0;
void keepTheirs(Ped me, uint64_t now) {
    if (g_cfg.jackSync) return;
    if (g_exclusiveCar.valid() && !carOfOther(netOfVehicle(g_exclusiveCar))) clearExclusive();  // they got out: anyone's
    static uint64_t looked = 0;
    static Vehicle theirs;
    static uint16_t whose = 0;
    static bool atDoor = false;
    if (now - looked > 200) {
        looked = now;
        theirs = Vehicle{};
        whose = 0;
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        float best = kKeepM * kKeepM;
        auto look = [&](uint16_t n, Vehicle v) {
            const uint16_t who = carOfOther(n);
            if (!who || !ENTITY::DOES_ENTITY_EXIST(v)) return;
            const Vector3 c = ENTITY::GET_ENTITY_COORDS(v, FALSE);
            const float d2 = (c.x - at.x) * (c.x - at.x) + (c.y - at.y) * (c.y - at.y) + (c.z - at.z) * (c.z - at.z);
            if (d2 < best) best = d2, theirs = v, whose = who;
        };
        for (auto& [n, r] : g_remotes)
            if (r.kind == ENTITY_VEHICLE && r.spawned) look(n, r.ped);
        for (auto& [l, mv] : g_myVehicles)  // ours until the server says they drive it
            if (mv.net) look(mv.net, mv.veh);
        atDoor = theirs.valid() && best < kDoorM * kDoorM && nearestIsTheirs(theirs, best, at);
    }
    if (atDoor && theirs.valid() && ENTITY::DOES_ENTITY_EXIST(theirs) && !ENTITY::IS_ENTITY_DEAD(me) &&
        !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE))
        ourDoor(me, theirs, whose, now);
    if (theirs.valid() && ENTITY::DOES_ENTITY_EXIST(theirs)) {
        auto r = g_remotes.find(whose);
        const bool here = r != g_remotes.end() && r->second.spawned && ENTITY::DOES_ENTITY_EXIST(r->second.ped);
        if (here && (g_exclusiveCar != theirs || g_exclusiveCopy != r->second.ped || now - g_exclusiveAt >= 500))
            setExclusive(theirs, r->second.ped, now);
    }
    if (!vh::invoke<bool>(0xE2049E25B51B006Eull, me)) return;  // IS_PED_JACKING
    const Entity victim = vh::invoke<Entity>(0x6042CBD2AB795862ull, me);  // GET_JACK_TARGET
    for (auto& [n, r] : g_remotes) {
        if (r.kind != ENTITY_PLAYER || !r.spawned || r.ped != victim) continue;
        const Vehicle v = r.vehNet ? vehicleFor(r.vehNet) : theirs;
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        ++g_pullsStopped;
        std::string why;
        int seat = -3;
        if (v.valid() && ENTITY::DOES_ENTITY_EXIST(v)) {
            if (r.vehNet && !pedInSeat(v, r.seat).valid()) vh::invoke<void>(0x61E3F9C208A4F29Dull, r.ped, v, r.seat);
            seat = g.car == v && g.seat >= 0 && seatFree(v, g.seat) ? g.seat : freeSeat(v, why);
            EnterOpts o;
            o.warp = true;
            if (seat >= 0) setFlag(me, true), issue(me, v, seat, o, now);
        }
        logf("passenger: we were pulling %s out of vehicle %u: stopped, %s (%d so far)", r.name.c_str(), r.vehNet,
             seat >= 0 ? ("seated in seat " + std::to_string(seat)).c_str() : "left standing by it", g_pullsStopped);
        return;
    }
}

void step(Ped me, uint64_t now) {
    if (!me.valid()) return;
    keepTheirs(me, now);
    if (g_exclusiveCar.valid() && now - g_exclusiveAt > kExclusiveStaleMs) clearExclusive();  // nothing refreshed it
    seatDriver(now);
    pendingStep(me, now);
    stay(me, now);
    const bool held = padHeld(me, now);
    if (!g_cfg.passengerKey && !g_cfg.passengerPad) return;
    bool may = inFront() && !ui::g_typing && !ui::g_menuOpen && !ENTITY::IS_ENTITY_DEAD(me) &&
               !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE);
    bool down = g_cfg.passengerKey && gameInFront() && (GetAsyncKeyState(g_cfg.passengerKey) & 0x8000) != 0;
    bool pressed = may && ((down && !g.keyDown) || held) && now - g.pressedAt > 300;
    g.keyDown = down;
    if (!pressed) return;
    if (g.car.valid() && !g.sat) {
        // Pressed again because nothing seemed to happen yet, it called the getting in off (23-12-2026: 0.9 s after
        // the first). Only a press well after the first means "no, leave it".
        if (now - g.pressedAt < 3000) return;
        g.pressedAt = now;
        cancelEnter(me, "passenger key");
        return;
    }
    if (now - g.pressedAt <= 1000) return;  // one press, one try (beta.3: two in 0.2 s)
    g.pressedAt = now;
    enterNearest(me, now, EnterOpts{});
}

}  // namespace passenger
