// C9, C10: a grenade, molotov, sticky bomb or rocket another player throws or fires is seen flying. The decisions only,
// with no game (throwsync_test.exe checks them); the game side is polishsync.h (the thrower's launch, the stand-in).
//
// The thrower's game: _GET_PROJECTILE_LAUNCHED_BY_PED (rage.tools; its handler at game+0x4A857D0 looks through the
// projectiles for the one whose owner is the ped and whose launch frame is the last one, game+0x2568890) is asked
// every frame. A projectile found is read at once (where, how fast, its model) and again kMeasureMs later (how fast
// it falls: a thrown grenade falls, a rocket does not), and sent as EVENT_PROJECTILE at the moment it was launched.
//
// The other games: a stand-in of the same model, with no collision, no physics and nothing that can go off, flies
// from that point on the same curve (its starting speed, and the fall measured), comes to rest on the ground, and is
// removed when an explosion is shown near it (the blast itself comes as EVENT_EXPLOSION, boom.h) or after
// kFlyMaxMs / kRestMaxMs. So nothing is hurt or blown up twice.
//
// A copy never keeps a projectile of its own: one it launches here (a copy firing its weapon for its player's shot
// with a grenade or a launcher in hand) is removed in the next frame with _REMOVE_ALL_PROJECTILES_OWNED_BY_PED.
//
// EVENT_PROJECTILE (9) was in the protocol already (S30) with u32 weapon, f32 x, y, z, f32 vx, vy, vz: 28 bytes, that
// older games sent for any projectile near them, with their own position and no speed, and only counted. The model
// (u64) and the fall (f32) are added at the end (40 bytes); a message without them is counted and not shown.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace throwsync {

constexpr size_t kOldSize = 28, kSize = 40, kSeqSize = 44;
constexpr uint64_t kMeasureMs = 150;    // the second look at the projectile, for its fall
constexpr float kGravityMin = -20.0f;   // a fall faster than this is a bad read (a bounce in those 150 ms)
constexpr float kMaxSpeed = 250.0f;     // m/s: faster is not a projectile
constexpr uint64_t kFlyMaxMs = 8000;    // a stand-in still flying this long is removed
constexpr uint64_t kRestMaxMs = 15000;  // one that came to rest (a sticky bomb waits for its player): removed then
constexpr float kBoomRadius = 6.0f;     // an explosion shown this near a stand-in ends it
constexpr float kRestAbove = 0.05f;     // a stand-in at rest sits this far over the ground
constexpr int kMaxFlights = 16;         // stand-ins shown at once; more are counted and not shown

struct Launch {
    uint32_t weapon = 0;
    float pos[3] = {0, 0, 0};
    float vel[3] = {0, 0, 0};
    uint64_t model = 0;
    float az = 0;  // m/s2, the measured fall (0: none, a rocket)
    uint32_t seq = 0;  // SIX M: the thrower's number for it: the Where messages after it name it (0: none follow)
};

inline std::vector<uint8_t> encode(const Launch& l) {
    std::vector<uint8_t> d(l.seq ? kSeqSize : kSize, 0);
    if (l.seq) std::memcpy(d.data() + 40, &l.seq, 4);
    std::memcpy(d.data(), &l.weapon, 4);
    std::memcpy(d.data() + 4, l.pos, 12);
    std::memcpy(d.data() + 16, l.vel, 12);
    std::memcpy(d.data() + 28, &l.model, 8);
    std::memcpy(d.data() + 36, &l.az, 4);
    return d;
}

// false for the older 28-byte message (no model) and for values that are not a projectile's.
inline bool decode(const std::vector<uint8_t>& d, Launch& l) {
    if (d.size() < kSize) return false;
    std::memcpy(&l.weapon, d.data(), 4);
    std::memcpy(l.pos, d.data() + 4, 12);
    std::memcpy(l.vel, d.data() + 16, 12);
    std::memcpy(&l.model, d.data() + 28, 8);
    std::memcpy(&l.az, d.data() + 36, 4);
    l.seq = 0;
    if (d.size() >= kSeqSize) std::memcpy(&l.seq, d.data() + 40, 4);
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(l.pos[i]) || !std::isfinite(l.vel[i])) return false;
    if (!std::isfinite(l.az) || l.az > 0 || l.az < kGravityMin) return false;
    if (std::sqrt(l.vel[0] * l.vel[0] + l.vel[1] * l.vel[1] + l.vel[2] * l.vel[2]) > kMaxSpeed) return false;
    return l.model != 0;
}

// The fall between two reads of the up speed dtMs apart, kept between kGravityMin and 0.
inline float gravityFrom(float vz0, float vz1, uint64_t dtMs) {
    if (dtMs == 0) return 0;
    float a = (vz1 - vz0) * 1000.0f / static_cast<float>(dtMs);
    if (!std::isfinite(a) || a > 0) return 0;
    return a < kGravityMin ? kGravityMin : a;
}

// The thrower's side: one launch read now, measured again kMeasureMs later.
struct Measure {
    bool on = false;
    uint64_t at = 0;  // when it was launched
    float vz0 = 0;
    Launch l;

    void start(const Launch& launch, uint64_t now) {
        on = true;
        at = now;
        l = launch;
        vz0 = launch.vel[2];
    }
    bool due(uint64_t now) const { return on && now - at >= kMeasureMs; }
    // alive: the projectile is still there (a rocket that hit something within kMeasureMs is not: no fall then).
    Launch finish(bool alive, float vz1, uint64_t now) {
        on = false;
        l.az = alive ? gravityFrom(vz0, vz1, now - at) : 0;
        return l;
    }
};

// SIX M: where it really goes (EVENT_FLIGHT, 11). The curve above knows nothing of what is in the way: a basketball went
// through the board and the hoop, stopped dead where it first met the ground, and was gone after 15 s, while in its
// thrower's game it bounced, rolled and lay there. So as long as the thrown thing exists, its thrower's game says where
// it is: every kSayMs while it moves, at once when it bounces, and every kSayRestMs while it lies still. The others
// show it kBehindMs late, between two of those. The launch message still shows it from the first moment.
constexpr size_t kWhereSize = 53;
constexpr uint64_t kSayMs = 50, kSayRestMs = 2000, kBehindMs = 110, kSilentMs = 7000;
constexpr float kStillMps = 0.05f, kBounceMps = 1.2f;
constexpr uint8_t kResting = 1, kGone = 2, kTaken = 4;

// Another player takes a thrown ball (EVENT_TAKE, 12): its thrower's number and the ball's. The thrower's game has the
// ball, so it decides: the first to ask gets it, its own ball goes, and everyone is told who has it (kGone | kTaken, the
// model field then being the item and the taker).
constexpr size_t kTakeSize = 6;
inline std::vector<uint8_t> encodeTake(uint16_t thrower, uint32_t seq) {
    std::vector<uint8_t> d(kTakeSize, 0);
    std::memcpy(d.data(), &thrower, 2);
    std::memcpy(d.data() + 2, &seq, 4);
    return d;
}
inline bool decodeTake(const std::vector<uint8_t>& d, uint16_t& thrower, uint32_t& seq) {
    if (d.size() != kTakeSize) return false;
    std::memcpy(&thrower, d.data(), 2);
    std::memcpy(&seq, d.data() + 2, 4);
    return seq != 0;
}
inline uint64_t takenBy(uint32_t item, uint16_t taker) { return static_cast<uint64_t>(item) << 16 | taker; }

struct Where {
    uint32_t seq = 0, ms = 0;  // ms: the thrower's own clock
    uint64_t model = 0;
    float pos[3] = {0, 0, 0}, vel[3] = {0, 0, 0}, rot[3] = {0, 0, 0};
    uint8_t flags = 0;
};
inline std::vector<uint8_t> encodeWhere(const Where& w) {
    std::vector<uint8_t> d(kWhereSize, 0);
    std::memcpy(d.data(), &w.seq, 4);
    std::memcpy(d.data() + 4, &w.ms, 4);
    std::memcpy(d.data() + 8, &w.model, 8);
    std::memcpy(d.data() + 16, w.pos, 12);
    std::memcpy(d.data() + 28, w.vel, 12);
    std::memcpy(d.data() + 40, w.rot, 12);
    d[52] = w.flags;
    return d;
}
inline bool decodeWhere(const std::vector<uint8_t>& d, Where& w) {
    if (d.size() < kWhereSize) return false;
    std::memcpy(&w.seq, d.data(), 4);
    std::memcpy(&w.ms, d.data() + 4, 4);
    std::memcpy(&w.model, d.data() + 8, 8);
    std::memcpy(w.pos, d.data() + 16, 12);
    std::memcpy(w.vel, d.data() + 28, 12);
    std::memcpy(w.rot, d.data() + 40, 12);
    w.flags = d[52];
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(w.pos[i]) || !std::isfinite(w.vel[i]) || !std::isfinite(w.rot[i])) return false;
    return w.seq != 0 && w.model != 0;
}

// The thrower's side: whether to say it now.
struct Teller {
    uint64_t saidAt = 0;
    float vel[3] = {0, 0, 0};
    uint64_t velAt = 0;
    bool rested = false;

    // vel: its speed now; az: how fast it falls. A bounce: the speed is not what falling alone would have made of it.
    bool due(const float v[3], float az, uint64_t now) {
        const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        const bool still = speed < kStillMps;
        bool bounced = false;
        if (velAt && !still) {
            const float dt = static_cast<float>(now - velAt) / 1000.0f;
            const float dx = v[0] - vel[0], dy = v[1] - vel[1], dz = v[2] - (vel[2] + az * dt);
            bounced = std::sqrt(dx * dx + dy * dy + dz * dz) > kBounceMps;
        }
        std::memcpy(vel, v, sizeof vel);
        velAt = now;
        const bool say = !saidAt || bounced || still != rested || now - saidAt >= (still ? kSayRestMs : kSayMs);
        if (say) {
            saidAt = now;
            rested = still;
        }
        return say;
    }
};

// The other games' side: where it is, from what was said.
struct Track {
    std::vector<Where> said;  // the last ones, oldest first
    int64_t offset = 0;       // our clock less the thrower's, by the quickest message
    uint64_t heardAt = 0;
    bool gone = false;

    bool any() const { return !said.empty(); }
    void hear(const Where& w, uint64_t now) {
        const int64_t off = static_cast<int64_t>(now) - static_cast<int64_t>(w.ms);
        if (said.empty() || off < offset) offset = off;
        heardAt = now;
        if (w.flags & kGone) {
            gone = true;
            return;
        }
        if (!said.empty() && static_cast<int32_t>(w.ms - said.back().ms) <= 0) return;  // late: a newer one is here
        said.push_back(w);
        if (said.size() > 32) said.erase(said.begin());
    }
    // now can be a moment before heardAt: the frame's clock is read before its messages are.
    bool ended(uint64_t now) const { return gone || (heardAt && now > heardAt && now - heardAt > kSilentMs); }
    // True: out and rot are where it is shown now. False: nothing said for that moment yet (the launch's curve shows it).
    bool where(uint64_t now, float out[3], float rot[3]) const {
        if (said.empty()) return false;
        const int64_t t = static_cast<int64_t>(now) - offset - static_cast<int64_t>(kBehindMs);
        if (t < static_cast<int64_t>(said.front().ms)) return false;
        size_t i = said.size() - 1;
        while (i > 0 && t < static_cast<int64_t>(said[i].ms)) --i;
        const Where& a = said[i];
        std::memcpy(rot, a.rot, 12);
        if (i + 1 < said.size()) {
            const Where& b = said[i + 1];
            const float k = static_cast<float>(t - static_cast<int64_t>(a.ms)) / static_cast<float>(b.ms - a.ms);
            for (int j = 0; j < 3; ++j) {
                out[j] = a.pos[j] + (b.pos[j] - a.pos[j]) * k;
                float d = std::remainder(b.rot[j] - a.rot[j], 6.2831853f);
                rot[j] = a.rot[j] + d * k;
            }
            return true;
        }
        // Past the last one said: on with its speed for a moment, then it waits there.
        const float ahead = (a.flags & kResting) ? 0.0f : std::fmin(static_cast<float>(t - static_cast<int64_t>(a.ms)) / 1000.0f, 0.15f);
        for (int j = 0; j < 3; ++j) out[j] = a.pos[j] + a.vel[j] * ahead;
        return true;
    }
};

// The other games' side: where a stand-in is, from its launch.
struct Flight {
    Launch l;
    uint64_t start = 0;  // when it was shown first
    bool resting = false;
    uint64_t restAt = 0;
    float rest[3] = {0, 0, 0};

    float seconds(uint64_t now) const { return now > start ? static_cast<float>(now - start) / 1000.0f : 0; }
    void where(uint64_t now, float out[3]) const {
        if (resting) {
            std::memcpy(out, rest, sizeof rest);
            return;
        }
        float t = seconds(now);
        out[0] = l.pos[0] + l.vel[0] * t;
        out[1] = l.pos[1] + l.vel[1] * t;
        out[2] = l.pos[2] + l.vel[2] * t + 0.5f * l.az * t * t;
    }
    void velocity(uint64_t now, float out[3]) const {
        float t = resting ? 0 : seconds(now);
        out[0] = resting ? 0 : l.vel[0];
        out[1] = resting ? 0 : l.vel[1];
        out[2] = resting ? 0 : l.vel[2] + l.az * t;
    }
    // ground: the ground's height under where it is now (known: it was read). Falling to it, it rests there.
    void land(uint64_t now, bool known, float ground) {
        if (resting || !known) return;
        float p[3], v[3];
        where(now, p);
        velocity(now, v);
        if (v[2] < 0 && p[2] <= ground + kRestAbove) {
            resting = true;
            restAt = now;
            rest[0] = p[0];
            rest[1] = p[1];
            rest[2] = ground + kRestAbove;
        }
    }
    bool expired(uint64_t now) const {
        return resting ? now - restAt >= kRestMaxMs : now - start >= kFlyMaxMs;
    }
    bool nearBoom(const float boom[3], uint64_t now) const {
        float p[3];
        where(now, p);
        float dx = p[0] - boom[0], dy = p[1] - boom[1], dz = p[2] - boom[2];
        return dx * dx + dy * dy + dz * dz <= kBoomRadius * kBoomRadius;
    }
};

// Its heading and pitch along its way, radians, as SET_ENTITY_ROTATION takes them here (order 2): a rocket points
// where it flies. Heading as the game's: 0 along +y, growing to the left.
inline void facing(const float v[3], float& pitch, float& heading) {
    float flat = std::sqrt(v[0] * v[0] + v[1] * v[1]);
    heading = std::atan2(-v[0], v[1]);
    pitch = std::atan2(v[2], flat);
}

}  // namespace throwsync
