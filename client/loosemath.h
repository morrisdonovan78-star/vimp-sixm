// W6: a loose object (a cone, a bin, a box) somebody knocked about, as KIND_OBJ_MOVED carries it (docs/PROTOCOL.md).
// The map puts the same objects at the same places in every game, so an object is known by its model and the place it
// had there (home). Numbers only, for oneworld_test.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace loosemath {

constexpr uint8_t KIND_OBJ_MOVED = 63;
constexpr uint8_t REST = 1;           // it lies still there
constexpr uint8_t DOOR = 2;           // a door (doors.h): it stays at home, and the turn's x is how far it stands open, -1..1
constexpr size_t kSize = 37;          // u32 model, f32 home[3], f32 pos[3], i16 quat[4], u8 flags
constexpr float kSameHomeM = 0.5f;

struct V {
    float x = 0, y = 0, z = 0;
};
struct Q {
    float x = 0, y = 0, z = 0, w = 1;
};
// The 15 balls and the cue ball of a pool table (prop_am_pool_ball_*): where they lie is a game two people play.
inline bool isBall(uint32_t m) {
    constexpr uint32_t k[] = {0xF4E69C85, 0xC986176D, 0xDABD8377, 0xEBE4A9FA, 0xFC36806E, 0x175B3AA7, 0xFFB24B03, 0xD104C203,
                              0xD8A44491, 0x974FA23F, 0xDE529694, 0x3201AA98, 0x02E3DA86, 0x0FC14FE5, 0x7D9CEEEE, 0x4FEB602C};
    for (uint32_t b : k)
        if (b == m) return true;
    return false;
}
// Whose shot rolls on a table: the game that hit first tells of every ball until they lie still; the others follow it.
constexpr uint64_t kShotMs = 700;
struct Table {
    V at;
    uint64_t theirs = 0, ours = 0;  // when another game last told of a ball here, and ours (ms; 0: never)
};
enum class Ball { Tell, Wait, Back };
// A ball of ours stirs that we are not telling of: tell of it, wait (theirs roll), or put it back (theirs lie still, and it
// was only pushed by one of theirs going by).
inline Ball stirred(const Table& t, uint64_t now) {
    if (!t.theirs || (t.ours && t.ours >= t.theirs)) return Ball::Tell;
    if (now - t.theirs < kShotMs) return Ball::Wait;
    return now - t.theirs < kShotMs + 1000 ? Ball::Back : Ball::Tell;
}
struct Moved {
    uint32_t model = 0;
    V home, pos;
    Q rot;
    uint8_t flags = 0;
};
inline float dist(const V& a, const V& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

// One found at v: does it lie where it was knocked to already? Not if it stands at its first place, a hand's width off.
inline bool liesThere(const Moved& m, const V& v) { return dist(m.pos, v) < 0.3f && dist(m.pos, v) < dist(m.home, v); }

// The game gives the memory of an object that is gone to another one, often within the same moment: what then "moved" from
// one place to the other is two objects. Nothing a car or a shot sends off goes faster than this.
constexpr float kFastestMs = 45.0f;
// (After a hitch the game goes on where it was, a frame further: the time it took is no time to fly in.)
constexpr uint64_t kLongestMs = 250;
inline bool anotherOne(const V& was, const V& is, uint64_t ms) {
    return dist(was, is) > 1.0f + kFastestMs * static_cast<float>(ms < kLongestMs ? ms : kLongestMs) / 1000.0f;
}
// It stood still a moment ago and is a good way off now: one that was sent off still moves, another one lies there.
inline bool lyingThere(float jumpM, float speedMs) { return jumpM > 0.4f && speedMs < 0.2f; }

// Our game's objects by model and home, to find the one another game means without going through all of them.
struct Index {
    struct One {
        V home;
        uintptr_t p;
    };
    std::unordered_map<uint32_t, std::vector<One>> by;
    void clear() { by.clear(); }
    void add(uint32_t model, const V& home, uintptr_t p) { by[model].push_back({home, p}); }
    uintptr_t find(uint32_t model, const V& home) const {  // the nearest of them; 0: none here
        const auto it = by.find(model);
        if (it == by.end()) return 0;
        uintptr_t p = 0;
        float best = kSameHomeM;
        for (const One& o : it->second)
            if (const float d = dist(o.home, home); d < best) best = d, p = o.p;
        return p;
    }
};

// The game's rotation (order 2, radians): turned about y (roll), then x (pitch), then z (yaw).
inline Q mul(const Q& a, const Q& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline V turn(const Q& q, const V& v) {
    const Q r = mul(mul(q, {v.x, v.y, v.z, 0}), {-q.x, -q.y, -q.z, q.w});
    return {r.x, r.y, r.z};
}
inline Q fromEuler(const V& r) {
    const Q x{std::sin(r.x / 2), 0, 0, std::cos(r.x / 2)}, y{0, std::sin(r.y / 2), 0, std::cos(r.y / 2)}, z{0, 0, std::sin(r.z / 2), std::cos(r.z / 2)};
    return mul(z, mul(x, y));
}
inline V toEuler(const Q& q) {
    const float s = std::fmax(-1.0f, std::fmin(1.0f, 2 * (q.y * q.z + q.w * q.x)));  // the matrix's (2,1): sin(pitch)
    V r;
    r.x = std::asin(s);
    if (std::fabs(s) > 0.9999f) {  // straight up or down: all of the turn as yaw
        r.z = std::atan2(2 * (q.x * q.y + q.w * q.z), 1 - 2 * (q.y * q.y + q.z * q.z));
        return r;
    }
    r.y = std::atan2(-2 * (q.x * q.z - q.w * q.y), 1 - 2 * (q.x * q.x + q.y * q.y));
    r.z = std::atan2(-2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z));
    return r;
}
// From a matrix whose rows are where the x, y and z axes point.
inline bool fromRows(const float m[3][3], Q& q) {
    for (int r = 0; r < 3; ++r) {
        const float n = m[r][0] * m[r][0] + m[r][1] * m[r][1] + m[r][2] * m[r][2];
        if (!(n > 0.9f && n < 1.1f)) return false;
    }
    const float t = m[0][0] + m[1][1] + m[2][2];
    if (t > 0) {
        const float s = std::sqrt(t + 1) * 2;
        q = {(m[1][2] - m[2][1]) / s, (m[2][0] - m[0][2]) / s, (m[0][1] - m[1][0]) / s, s / 4};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const float s = std::sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q = {s / 4, (m[1][0] + m[0][1]) / s, (m[2][0] + m[0][2]) / s, (m[1][2] - m[2][1]) / s};
    } else if (m[1][1] > m[2][2]) {
        const float s = std::sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q = {(m[1][0] + m[0][1]) / s, s / 4, (m[2][1] + m[1][2]) / s, (m[2][0] - m[0][2]) / s};
    } else {
        const float s = std::sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q = {(m[2][0] + m[0][2]) / s, (m[2][1] + m[1][2]) / s, s / 4, (m[0][1] - m[1][0]) / s};
    }
    return true;
}
inline float dot(const Q& a, const Q& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
inline float angle(const Q& a, const Q& b) { return 2 * std::acos(std::fmin(1.0f, std::fabs(dot(a, b)))); }
inline Q mix(const Q& a, const Q& b, float f) {
    const float s = dot(a, b) < 0 ? -1.0f : 1.0f;
    Q q{a.x + (s * b.x - a.x) * f, a.y + (s * b.y - a.y) * f, a.z + (s * b.z - a.z) * f, a.w + (s * b.w - a.w) * f};
    const float n = std::sqrt(dot(q, q));
    if (n < 1e-4f) return b;
    return {q.x / n, q.y / n, q.z / n, q.w / n};
}
inline V mix(const V& a, const V& b, float f) { return {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f}; }

inline std::vector<uint8_t> write(const Moved& m) {
    std::vector<uint8_t> d(kSize);
    std::memcpy(d.data(), &m.model, 4);
    std::memcpy(d.data() + 4, &m.home, 12);
    std::memcpy(d.data() + 16, &m.pos, 12);
    const float q[4] = {m.rot.x, m.rot.y, m.rot.z, m.rot.w};
    for (int i = 0; i < 4; ++i) {
        const int16_t v = static_cast<int16_t>(std::lround(std::fmax(-1.0f, std::fmin(1.0f, q[i])) * 32767));
        std::memcpy(d.data() + 28 + 2 * i, &v, 2);
    }
    d[36] = m.flags;
    return d;
}
inline bool read(const std::vector<uint8_t>& d, Moved& m) {
    if (d.size() < kSize) return false;
    std::memcpy(&m.model, d.data(), 4);
    std::memcpy(&m.home, d.data() + 4, 12);
    std::memcpy(&m.pos, d.data() + 16, 12);
    float q[4];
    for (int i = 0; i < 4; ++i) {
        int16_t v;
        std::memcpy(&v, d.data() + 28 + 2 * i, 2);
        q[i] = v / 32767.0f;
    }
    m.flags = d[36];
    if (m.flags & DOOR) m.rot = Q{q[0], 0, 0, 0};  // a ratio, not a turn
    else m.rot = mix(Q{q[0], q[1], q[2], q[3]}, Q{q[0], q[1], q[2], q[3]}, 0);
    const float* f = &m.home.x;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(f[i]) || !std::isfinite((&m.pos.x)[i])) return false;
    return m.model != 0 && dist(m.home, m.pos) < 400.0f;
}

}  // namespace loosemath
