// SIX M: standing and walking on a vehicle that moves: a truck's bed, a boat's deck, a roof (F17, X6).
//
// A player's pose is a place in the world. The vehicle under them is drawn at another moment on every screen (its driver
// sees it now, the others a little later), so at 20 m/s a player in a truck's bed stood metres behind it, or in the
// air. Now the game of the one who stands says on which vehicle and where on it (NODE_STAND, standmath.h: ten times a
// second at most, nothing while they stand still), and every other game puts its copy there on its own vehicle. The
// game itself carries a person along with what is under them, so the copy only gets the small rest. While the vehicle
// stands, the world's place is used as before. vimp.log: "stand:" lines.
#pragma once

namespace standon {

constexpr uint64_t kOnVehicle = 0x8671A054988DD514ull;   // IS_PED_ON_VEHICLE(ped, bool)
constexpr uint64_t kOnThis = 0xA650C44D13A0991Bull;      // IS_PED_ON_SPECIFIC_VEHICLE(ped, vehicle)
constexpr uint64_t kToLocal = 0xD3651963B68394E5ull;     // GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS
constexpr uint64_t kToWorld = 0x4F1ED7B7E7660CD7ull;     // GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS
constexpr uint64_t kVelocity = 0x27306B56B7FA2D4Eull;    // GET_ENTITY_VELOCITY(entity, 0)
constexpr float kMovingMps = 0.3f;
constexpr uint64_t kMovingMs = 1500;  // it counts as moving this long after it last did
constexpr uint64_t kOffMs = 300;      // off it this long before we say so: a hop over a bump is not getting off

struct Ours {
    uint16_t net = 0, sent = 0;
    Vehicle on;
    standmath::Place last, prev;
    uint64_t checkedAt = 0, seenAt = 0, sentAt = 0, prevAt = 0;
    float vel[3] = {};  // over the vehicle
    uint32_t said = 0;
    bool broken = false;
} g;
struct Theirs {
    uint16_t net = 0;
    standmath::Track track;
    uint64_t movedAt = 0, checkedAt = 0, saidAt = 0, settledAt = 0;
    bool placed = false;
    float afterSum = 0, alongSum = 0, alongLast = 0;
    uint32_t afterN = 0, alongN = 0;
    Vehicle on;
    bool active = false;
    float vel[3] = {};  // the vehicle's, world
    float errMax = 0;
    uint32_t put = 0, frames = 0;
};
std::unordered_map<uint16_t, Theirs> g_theirs;

inline void hello() {
    g.sent = 0;
    g_theirs.clear();
}

bool guardedOn(Ped me, bool& out) {
    __try {
        out = vh::invoke<BOOL>(kOnVehicle, me, FALSE) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedOnThis(Ped me, Vehicle v) {
    __try {
        return vh::invoke<BOOL>(kOnThis, me, v) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// A vehicle by its number: a copy, one of ours, or one of our game's shared ones.
Vehicle byNet(uint16_t net) {
    Vehicle v = vehicleFor(net);
    if (v.valid()) return v;
    for (auto& [_, sv] : trafficsync::g.mine)
        if (sv.net == net) return sv.ref;
    return Vehicle{};
}
bool findUnder(Ped me, const Vector3& at, uint16_t& net, Vehicle& v) {
    if (g.net && g.on.valid() && ENTITY::DOES_ENTITY_EXIST(g.on) && guardedOnThis(me, g.on)) {
        net = g.net;
        v = g.on;
        return true;
    }
    auto test = [&](uint16_t n, Vehicle e) {
        if (!n || n >= 0xFF00 || !e.valid() || !ENTITY::DOES_ENTITY_EXIST(e)) return false;
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        if ((c.x - at.x) * (c.x - at.x) + (c.y - at.y) * (c.y - at.y) > 60.0f * 60.0f || !guardedOnThis(me, e)) return false;
        net = n;
        v = e;
        return true;
    };
    for (auto& [n, rm] : g_remotes)
        if (rm.kind == ENTITY_VEHICLE && rm.spawned && test(n, rm.ped)) return true;
    for (auto& [_, mv] : g_myVehicles)
        if (test(mv.net, mv.veh)) return true;
    for (auto& [_, sv] : trafficsync::g.mine)
        if (test(sv.net, sv.ref)) return true;
    return false;
}

void sendOurs(const standmath::Node& n) {
    Item it;
    it.kind = ITEM_NODE;
    it.net = static_cast<uint16_t>(g_myId);
    it.node = standmath::NODE_STAND;
    it.version = ++g_nodeVersion;
    it.data = standmath::write(n);
    g_relSend.push(it);
}

void step(Ped me, uint64_t now) {
    if (g.broken || g_myId < 0 || !me.valid() || now - g.checkedAt < static_cast<uint64_t>(standmath::kStepMs)) return;
    g.checkedAt = now;
    bool on = false;
    if (!PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) && !guardedOn(me, on)) {
        g.broken = true;
        logf("stand: IS_PED_ON_VEHICLE failed (guarded): where we stand on a vehicle is not said");
        return;
    }
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    uint16_t net = 0;
    Vehicle v;
    if (on && findUnder(me, at, net, v)) {
        if (net != g.net) g.prevAt = 0;
        g.net = net;
        g.on = v;
        g.seenAt = now;
        const Vector3 o = vh::invoke<Vector3>(kToLocal, v, at);
        standmath::Node n;
        n.net = net;
        n.t = sharedNow(now);
        n.at.off[0] = o.x, n.at.off[1] = o.y, n.at.off[2] = o.z;
        n.at.heading = ENTITY::GET_ENTITY_HEADING(me) - ENTITY::GET_ENTITY_HEADING(v);
        if (g.prevAt && now > g.prevAt)
            for (int k = 0; k < 3; ++k) g.vel[k] = (n.at.off[k] - g.prev.off[k]) * 1000.0f / static_cast<float>(now - g.prevAt);
        g.prev = n.at;
        g.prevAt = now;
        if (g.sent != net || standmath::changed(n.at, g.last)) {
            if (g.sent != net && g.said++ < 60)
                logf("stand: we stand on vehicle %u at %.2f %.2f %.2f of it: said", net, o.x, o.y, o.z);
            sendOurs(n);
            g.last = n.at;
            g.sent = net;
            g.sentAt = now;
        }
    } else if (g.net && now - g.seenAt > kOffMs) {
        if (g.sent) {
            sendOurs({});
            if (g.said++ < 60) logf("stand: off vehicle %u: said", g.sent);
        }
        g.net = g.sent = 0;
        g.on = Vehicle{};
        g.prevAt = 0;
        g.vel[0] = g.vel[1] = g.vel[2] = 0;
    }
}
// Our own speed as our legs make it: over the vehicle we stand on, not over the ground (gait, jump).
bool ownSpeed(uint64_t now, float vel[3]) {
    if (!g.net || now - g.seenAt > kOffMs) return false;
    std::memcpy(vel, g.vel, sizeof g.vel);
    return true;
}

bool onNode(uint16_t from, const std::vector<uint8_t>& d) {
    standmath::Node n;
    if (!standmath::read(d, n)) return true;
    if (!n.net) {
        auto it = g_theirs.find(from);
        if (it != g_theirs.end() && it->second.active) logf("stand: player %u is off vehicle %u", from, it->second.net);
        if (it != g_theirs.end()) g_theirs.erase(it);
        return true;
    }
    Theirs& t = g_theirs[from];
    if (t.net != n.net) t = {}, t.net = n.net;
    t.track.add(n.t, n.at);
    return true;
}

// Looked at once a frame for each copy: does its player stand on a vehicle that moves, which we have?
bool update(uint16_t id, const Remote& rm, uint64_t now) {
    auto it = g_theirs.find(id);
    if (it == g_theirs.end()) return false;
    Theirs& t = it->second;
    if (t.checkedAt == now) return t.active;
    t.checkedAt = now;
    const bool was = t.active;
    t.active = false;
    t.on = rm.vehNet ? Vehicle{} : byNet(t.net);
    if (t.on.valid() && ENTITY::DOES_ENTITY_EXIST(t.on)) {
        const Vector3 v = vh::invoke<Vector3>(kVelocity, t.on, 0);
        t.vel[0] = v.x, t.vel[1] = v.y, t.vel[2] = v.z;
        if (v.x * v.x + v.y * v.y + v.z * v.z > kMovingMps * kMovingMps) t.movedAt = now;
        t.active = t.movedAt && now - t.movedAt < kMovingMs;
    }
    if (was != t.active)
        logf("stand: player %u %s vehicle %u", id, t.active ? "rides standing on" : "stands on the ground's terms again, off or on a still", t.net);
    return t.active;
}

// Its pose, on our vehicle as it is now: place and heading from there, the speed over it.
void place(uint16_t id, uint32_t at, Pose& p) {
    auto it = g_theirs.find(id);
    if (it == g_theirs.end() || !it->second.active) return;
    standmath::Place q;
    float v[3];
    if (!it->second.track.sample(at, q, v)) return;
    const Vector3 w = vh::invoke<Vector3>(kToWorld, it->second.on, vec(q.off[0], q.off[1], q.off[2]));
    const float h = ENTITY::GET_ENTITY_HEADING(it->second.on), c = std::cos(h), s = std::sin(h);
    p.pos[0] = w.x, p.pos[1] = w.y, p.pos[2] = w.z;
    p.vel[0] = v[0] * c - v[1] * s, p.vel[1] = v[0] * s + v[1] * c, p.vel[2] = v[2];
    p.heading = q.heading + h;
}

// How fast a copy goes by its own legs.
float legSpeed(uint16_t id, Ped ped) {
    auto it = g_theirs.find(id);
    if (it == g_theirs.end() || !it->second.active) return ENTITY::GET_ENTITY_SPEED(ped);
    const Vector3 v = vh::invoke<Vector3>(kVelocity, ped, 0);
    const float* c = it->second.vel;
    return std::sqrt((v.x - c[0]) * (v.x - c[0]) + (v.y - c[1]) * (v.y - c[1]) + (v.z - c[2]) * (v.z - c[2]));
}

// The rest the game's own carrying leaves.
void settle(uint16_t id, Remote& rm, const Pose& p, uint64_t now) {
    Theirs& t = g_theirs[id];
    const float dt = t.settledAt && now - t.settledAt < 200 ? static_cast<float>(now - t.settledAt) / 1000.0f : 0.016f;
    t.settledAt = now;
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE);
    const float d[3] = {p.pos[0] - c.x, p.pos[1] - c.y, p.pos[2] - c.z};
    const float err = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    ++t.frames;
    t.errMax = std::max(t.errMax, err);
    // Put there whole, or not at all: a ped that is moved every frame is never carried by the game, and trails behind.
    // The vehicle goes on this frame before the ped is drawn: the place is where it will be.
    const float speed = std::sqrt(p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1]);
    // After a placing: which way it is off the next frame, along the vehicle's way (+: behind), for the log.
    const float vv = std::sqrt(t.vel[0] * t.vel[0] + t.vel[1] * t.vel[1]);
    if (vv > 1.0f) {
        const float along = (d[0] * t.vel[0] + d[1] * t.vel[1]) / vv;
        if (t.placed) t.afterSum += along, ++t.afterN;
        else t.alongSum += along - t.alongLast, ++t.alongN;
        t.alongLast = along;
    }
    t.placed = false;
    if (err > (speed > 0.3f ? 0.25f : 0.05f)) {
        t.placed = true;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(rm.ped, vec(p.pos[0] + t.vel[0] * dt, p.pos[1] + t.vel[1] * dt, p.pos[2]), FALSE, FALSE, FALSE, 0.0f);
        ++t.put;
    }
    if (std::fabs(std::remainder(ENTITY::GET_ENTITY_HEADING(rm.ped) - p.heading, 6.2831853f)) > 0.06f) ENTITY::SET_ENTITY_HEADING(rm.ped, p.heading);
    if (now - t.saidAt >= 2000) {
        if (t.saidAt)
            logf("stand: player %u on vehicle %u at %.1f m/s: off its place %.2f m at most, helped along in %u of %u frames; behind by %.3f m the frame after, and %.3f m more each other frame", id, t.net,
                 std::sqrt(t.vel[0] * t.vel[0] + t.vel[1] * t.vel[1]), t.errMax, t.put, t.frames, t.afterN ? t.afterSum / t.afterN : 0.0f, t.alongN ? t.alongSum / t.alongN : 0.0f);
        t.afterSum = t.alongSum = 0;
        t.afterN = t.alongN = 0;
        t.saidAt = now;
        t.errMax = 0;
        t.put = t.frames = 0;
    }
}

}  // namespace standon
