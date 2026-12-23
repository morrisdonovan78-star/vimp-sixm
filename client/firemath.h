// SIX M: whose fires burn where (firesync.h), with no game: oneworld_test.exe.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

namespace firemath {

constexpr uint8_t NODE_FIRES = 27;  // on a player: u8 n, then (n > 0) f32 x y z and n times i16 x y z (1/32 m from there)
constexpr size_t kMost = 40;
constexpr float kNearM = 3.0f;    // a new fire this near to another player's is theirs, spread here
constexpr float kSameM = 1.2f;    // theirs burns here already
constexpr uint64_t kOldMs = 400;  // a flash is not a fire
constexpr uint64_t kGoneMs = 1500;

struct P {
    float x = 0, y = 0, z = 0;
};
inline float dist(const P& a, const P& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
// The game puts a fire on the ground it finds under or over the place asked for: the height counts less.
inline bool at(const P& a, const P& b, float m) {
    return std::hypot(a.x - b.x, a.y - b.y) < m && std::fabs(a.z - b.z) < 2.5f;
}
inline std::vector<uint8_t> write(const std::vector<P>& f) {
    std::vector<uint8_t> d{static_cast<uint8_t>(std::min(f.size(), kMost))};
    if (f.empty()) return d;
    d.resize(13 + 6 * d[0]);
    std::memcpy(&d[1], &f[0], 12);
    for (size_t i = 0; i < d[0]; ++i) {
        const float o[3] = {f[i].x - f[0].x, f[i].y - f[0].y, f[i].z - f[0].z};
        for (int k = 0; k < 3; ++k) {
            const int16_t v = static_cast<int16_t>(std::lround(std::fmin(1000.0f, std::fmax(-1000.0f, o[k])) * 32.0f));
            std::memcpy(&d[13 + 6 * i + 2 * k], &v, 2);
        }
    }
    return d;
}
inline bool read(const std::vector<uint8_t>& d, std::vector<P>& f) {
    f.clear();
    if (d.empty() || d[0] > kMost) return false;
    if (!d[0]) return true;
    if (d.size() < 13u + 6u * d[0]) return false;
    P b;
    std::memcpy(&b, &d[1], 12);
    if (!std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.z)) return false;
    for (size_t i = 0; i < d[0]; ++i) {
        int16_t v[3];
        std::memcpy(v, &d[13 + 6 * i], 6);
        f.push_back({b.x + v[0] / 32.0f, b.y + v[1] / 32.0f, b.z + v[2] / 32.0f});
    }
    return true;
}

// The fires on the ground here, by their place in the game's list, and whose each is.
struct Here {
    P p;
    uint64_t since = 0, wantedAt = 0;
    bool theirs = false;
};
struct Seen {
    uint32_t slot;
    P p;
};
struct Books {
    std::map<uint32_t, Here> here;

    static bool isNear(const std::vector<P>& l, const P& p, float m) {
        for (auto& q : l)
            if (at(q, p, m)) return true;
        return false;
    }
    // Our game's list as it is now; `others`: every fire other players say burns; `blasts`: where an explosion of
    // theirs was shown here just now (its fire is here before they tell of it).
    void look(const std::vector<Seen>& now_, const std::vector<P>& others, uint64_t now, const std::vector<P>& blasts = {}) {
        std::map<uint32_t, Here> next;
        for (auto& s : now_) {
            auto it = here.find(s.slot);
            if (it != here.end() && dist(it->second.p, s.p) < 1.0f) {
                next[s.slot] = it->second;
                continue;
            }
            Here h;
            h.p = s.p;
            h.since = h.wantedAt = now;
            h.theirs = isNear(others, s.p, kNearM) || isNear(blasts, s.p, kNearM);  // what we lit for them is there too
            for (auto& [_, o] : here) h.theirs = h.theirs || (o.theirs && at(o.p, s.p, kNearM));
            next[s.slot] = h;
        }
        here.swap(next);
        for (auto& [_, h] : here)
            if (h.theirs && isNear(others, h.p, kNearM)) h.wantedAt = now;
    }
    std::vector<P> ours(uint64_t now) const {
        std::vector<P> f;
        for (auto& [_, h] : here)
            if (!h.theirs && now - h.since >= kOldMs && f.size() < kMost && !isNear(f, h.p, 0.4f)) f.push_back(h.p);
        return f;
    }
    // Others' fires that do not burn here.
    std::vector<P> missing(const std::vector<P>& others) const {
        std::vector<P> f;
        for (auto& p : others) {
            bool has = isNear(f, p, 0.4f);
            for (auto& [_, h] : here) has = has || at(h.p, p, kSameM);
            if (!has) f.push_back(p);
        }
        return f;
    }
    // Theirs, still burning here though they say it is out.
    std::vector<P> over(uint64_t now) const {
        std::vector<P> f;
        for (auto& [_, h] : here)
            if (h.theirs && now - h.wantedAt > kGoneMs) f.push_back(h.p);
        return f;
    }
};

}  // namespace firemath
