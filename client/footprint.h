// SIX M: do two vehicles stand on one spot, told by their size, with no game: oneworld_test.exe.
//
// Two games fill the same parking space, but not always with the same model: a lorry in one is a trailer in the other,
// and on an airport stand one makes a small jet and the other an airliner. Their centres are then metres apart, so the
// rule by centres (oneworld::kSameCarM) kept both: one inside the other, thrown into the air and burning on that screen
// alone (found 2026-12-23). Here the ground each covers is compared: when half of the smaller one lies within the
// other, it is one spot. Cars side by side, nose to tail or after a crash cover next to nothing of each other; a lorry
// covers about a third of the trailer's end it pulls.
#pragma once
#include <algorithm>
#include <cmath>

namespace footprint {

struct Size {  // of a model, from its origin (GET_MODEL_DIMENSIONS); known: false until the game has the model
    float lo[3] = {}, hi[3] = {};
    bool known = false;
    float length() const { return hi[1] - lo[1]; }
};
struct Body {
    float pos[3] = {};
    float heading = 0;  // rad, 0 north, as the game counts
    Size size;
};

constexpr float kCovered = 0.5f;   // of the smaller one
constexpr float kPlaneM = 20.0f;   // longer than any lorry: vehicles that serve it stand under it
constexpr float kServesIt = 2.5f;  // ... and are this many times shorter
constexpr float kReachM = 60.0f;   // centres further apart are never compared

// An aircraft's box is as wide as its wings: its body is about an eighth of its length.
inline void across(const Size& s, float& lo, float& hi) {
    lo = s.lo[0];
    hi = s.hi[0];
    const float most = std::max(4.5f, 0.12f * s.length());
    if (hi - lo <= most) return;
    const float mid = (lo + hi) / 2;
    lo = mid - most / 2;
    hi = mid + most / 2;
}

struct Corners {
    float p[12][2];
    int n = 0;
};
inline Corners corners(const Body& b) {
    float x0, x1;
    across(b.size, x0, x1);
    const float y0 = b.size.lo[1], y1 = b.size.hi[1], c = std::cos(b.heading), s = std::sin(b.heading);
    const float local[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    Corners out;
    for (auto& l : local) {
        out.p[out.n][0] = b.pos[0] + l[0] * c - l[1] * s;
        out.p[out.n++][1] = b.pos[1] + l[0] * s + l[1] * c;
    }
    return out;
}
inline float area(const Corners& a) {
    float sum = 0;
    for (int i = 0; i < a.n; ++i) {
        const int j = (i + 1) % a.n;
        sum += a.p[i][0] * a.p[j][1] - a.p[j][0] * a.p[i][1];
    }
    return std::fabs(sum) / 2;
}
// What of `a` lies within `b` (both counter-clockwise).
inline float shared(Corners a, const Corners& b) {
    for (int e = 0; e < b.n && a.n; ++e) {
        const float *p = b.p[e], *q = b.p[(e + 1) % b.n];
        auto side = [&](const float* v) { return (q[0] - p[0]) * (v[1] - p[1]) - (q[1] - p[1]) * (v[0] - p[0]); };
        Corners out;
        for (int i = 0; i < a.n && out.n < 11; ++i) {
            const float *u = a.p[i], *v = a.p[(i + 1) % a.n];
            const float su = side(u), sv = side(v);
            if (su >= 0) {
                out.p[out.n][0] = u[0];
                out.p[out.n++][1] = u[1];
            }
            if ((su >= 0) != (sv >= 0) && out.n < 12) {
                const float t = su / (su - sv);
                out.p[out.n][0] = u[0] + (v[0] - u[0]) * t;
                out.p[out.n++][1] = u[1] + (v[1] - u[1]) * t;
            }
        }
        a = out;
    }
    return a.n < 3 ? 0 : area(a);
}

inline bool sameSpot(const Body& a, const Body& b) {
    if (!a.size.known || !b.size.known) return false;
    const float dx = a.pos[0] - b.pos[0], dy = a.pos[1] - b.pos[1];
    if (dx * dx + dy * dy > kReachM * kReachM) return false;
    // one over the other (a car park's floors, a car on a lorry's deck) is two places
    const float top = std::min(a.pos[2] + a.size.hi[2], b.pos[2] + b.size.hi[2]);
    const float bottom = std::max(a.pos[2] + a.size.lo[2], b.pos[2] + b.size.lo[2]);
    if (top - bottom < 0.5f) return false;
    const float la = a.size.length(), lb = b.size.length(), longer = std::max(la, lb), shorter = std::min(la, lb);
    if (shorter < 0.5f || (longer > kPlaneM && longer > kServesIt * shorter)) return false;
    const Corners ca = corners(a), cb = corners(b);
    const float least = std::min(area(ca), area(cb));
    return least > 0.1f && shared(ca, cb) >= kCovered * least;
}

}  // namespace footprint
