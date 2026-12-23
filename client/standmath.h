// SIX M: where on a vehicle a player stands, over time, with no game: oneworld_test.exe (standon.h uses it).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

namespace standmath {

constexpr uint8_t NODE_STAND = 26;  // on a player: u16 vehicle (0: none), u32 t, i16 x y z (1/256 m, the vehicle's axes), u16 heading

struct Place {
    float off[3] = {};
    float heading = 0;  // rad, less the vehicle's
};
struct Node {
    uint16_t net = 0;
    uint32_t t = 0;  // the shared clock, as a pose's
    Place at;
};

inline std::vector<uint8_t> write(const Node& n) {
    std::vector<uint8_t> d(n.net ? 14 : 2);
    std::memcpy(d.data(), &n.net, 2);
    if (!n.net) return d;
    std::memcpy(d.data() + 2, &n.t, 4);
    for (int k = 0; k < 3; ++k) {
        const int16_t v = static_cast<int16_t>(std::lround(std::fmin(127.0f, std::fmax(-127.0f, n.at.off[k])) * 256.0f));
        std::memcpy(d.data() + 6 + 2 * k, &v, 2);
    }
    float h = std::fmod(n.at.heading, 6.2831853f);
    if (h < 0) h += 6.2831853f;
    const uint16_t hv = static_cast<uint16_t>(static_cast<uint32_t>(std::lround(h / 6.2831853f * 65536.0f)) & 0xFFFF);
    std::memcpy(d.data() + 12, &hv, 2);
    return d;
}
inline bool read(const std::vector<uint8_t>& d, Node& n) {
    if (d.size() < 2) return false;
    std::memcpy(&n.net, d.data(), 2);
    if (!n.net) return true;
    if (d.size() < 14) return false;
    std::memcpy(&n.t, d.data() + 2, 4);
    for (int k = 0; k < 3; ++k) {
        int16_t v = 0;
        std::memcpy(&v, d.data() + 6 + 2 * k, 2);
        n.at.off[k] = v / 256.0f;
    }
    uint16_t hv = 0;
    std::memcpy(&hv, d.data() + 12, 2);
    n.at.heading = hv / 65536.0f * 6.2831853f;
    return true;
}

constexpr int32_t kStepMs = 100;  // places are sent at most this often, and only while they change

inline bool changed(const Place& a, const Place& b) {
    const float dx = a.off[0] - b.off[0], dy = a.off[1] - b.off[1], dz = a.off[2] - b.off[2];
    return dx * dx + dy * dy + dz * dz > 0.03f * 0.03f || std::fabs(std::remainder(a.heading - b.heading, 6.2831853f)) > 0.05f;
}

struct Track {
    std::deque<std::pair<uint32_t, Place>> at;
    void add(uint32_t t, const Place& p) {
        // Nothing came while it stood still: it stood there until just before this one.
        if (!at.empty()) {
            const int32_t gap = static_cast<int32_t>(t - at.back().first);
            if (gap <= 0) return;
            if (gap > 2 * kStepMs) at.push_back({t - kStepMs, at.back().second});
        }
        at.push_back({t, p});
        while (at.size() > 24) at.pop_front();
    }
    // Where it stood at t, and how fast it went over the vehicle then (m/s, the vehicle's axes).
    bool sample(uint32_t t, Place& out, float vel[3]) const {
        vel[0] = vel[1] = vel[2] = 0;
        if (at.empty()) return false;
        if (static_cast<int32_t>(t - at.front().first) <= 0) {
            out = at.front().second;
            return true;
        }
        for (size_t i = at.size() - 1; i > 0; --i) {
            const auto &a = at[i - 1], &b = at[i];
            if (static_cast<int32_t>(t - a.first) < 0 || static_cast<int32_t>(t - b.first) >= 0) continue;
            const float span = static_cast<float>(static_cast<int32_t>(b.first - a.first)), f = static_cast<float>(static_cast<int32_t>(t - a.first)) / span;
            for (int k = 0; k < 3; ++k) {
                out.off[k] = a.second.off[k] + (b.second.off[k] - a.second.off[k]) * f;
                vel[k] = (b.second.off[k] - a.second.off[k]) * 1000.0f / span;
            }
            out.heading = a.second.heading + std::remainder(b.second.heading - a.second.heading, 6.2831853f) * f;
            return true;
        }
        out = at.back().second;
        return true;
    }
};

}  // namespace standmath
