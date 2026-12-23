// SIX M: where a place in the world is on the game's full map, with no game: mapview_test.exe.
//
// The map is a 3D picture: a camera looks north at a point on the ground (`atX`, `atY`), through a 14 degree lens, from
// kReach / zoom metres away. Close up it looks along the ground at 25 degrees, far out straight down, and in the 2D view
// always straight down. Measured on 2026-12-23 in game build 1.0.2.1 from players standing at known places: 25 views,
// each within a pixel of a camera like that. kTilt is what those views had.
#pragma once
#include <algorithm>
#include <cmath>
#include <iterator>

namespace mapview {

constexpr float kReach = 991.3f, kHalfLens = 0.12279f;  // kHalfLens: tan of half the lens, top to bottom
struct Tilt { float zoom, degrees; };
constexpr Tilt kTilt[] = {{0.1545f, 90.f},    {0.171646f, 82.91f}, {0.175512f, 81.30f}, {0.191335f, 75.11f}, {0.201968f, 71.06f},
                          {0.219259f, 65.26f}, {0.250256f, 56.13f}, {0.281756f, 48.53f}, {0.315557f, 42.02f}, {0.329402f, 39.76f},
                          {0.350363f, 36.80f}, {0.384897f, 32.94f}, {0.404876f, 31.18f}, {0.426692f, 29.47f}, {0.478501f, 27.11f},
                          {0.542573f, 25.44f}, {0.71f, 24.95f}};

struct View {
    float atX = 0, atY = 0, zoom = 0;
    bool flat = false;  // the 2D view
    float atZ = 0;      // how high the ground at atX, atY is: the camera's distance counts from there
};

inline bool sane(const View& v) {
    return std::isfinite(v.atX) && std::isfinite(v.atY) && std::fabs(v.atX) < 30000.f && std::fabs(v.atY) < 30000.f &&
           std::isfinite(v.zoom) && v.zoom > 0.01f && v.zoom < 20.f && std::isfinite(v.atZ) && std::fabs(v.atZ) < 5000.f;
}

inline float tiltDegrees(const View& v) {
    if (v.flat || v.zoom <= kTilt[0].zoom) return 90.f;
    for (size_t i = 1; i < std::size(kTilt); ++i)
        if (v.zoom <= kTilt[i].zoom) {
            const Tilt &a = kTilt[i - 1], &b = kTilt[i];
            return a.degrees + (b.degrees - a.degrees) * (v.zoom - a.zoom) / (b.zoom - a.zoom);
        }
    return kTilt[std::size(kTilt) - 1].degrees;
}

// The place on the picture, 0..1 from its left and top edges (outside that: off the picture). False: behind the camera.
inline bool project(const View& v, float aspect, float x, float y, float z, float& sx, float& sy) {
    if (!sane(v)) return false;
    const float t = tiltDegrees(v) * 0.01745329252f, c = std::cos(t), s = std::sin(t), far_ = kReach / v.zoom;
    const float dx = x - v.atX, dy = y - v.atY;
    z -= v.atZ;
    const float deep = far_ + dy * c - z * s, up = dy * s + z * c;
    if (deep < 1.f) return false;
    sx = 0.5f + dx / deep / kHalfLens / aspect * 0.5f;
    sy = 0.5f - up / deep / kHalfLens * 0.5f;
    return true;
}

// Names never lie on each other: a label that would touch one already placed goes up above it.
struct Box { float x, y, w, h; };
inline Box place(Box b, const Box* taken, size_t n, float gap) {
    for (size_t tries = 0; tries <= n; ++tries) {
        bool moved = false;
        for (size_t i = 0; i < n; ++i) {
            const Box& o = taken[i];
            if (b.x < o.x + o.w && o.x < b.x + b.w && b.y < o.y + o.h && o.y < b.y + b.h) {
                b.y = o.y - b.h - gap;
                moved = true;
            }
        }
        if (!moved) break;
    }
    return b;
}

}  // namespace mapview
