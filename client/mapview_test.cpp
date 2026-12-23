// mapview.h against what was measured on the game's own map (see its header). Prints each failure; exit 1 on any.
#include "mapview.h"
#include <cstdio>

static int g_bad = 0;
static void check(bool ok, const char* what, double got = 0) { if (!ok) { ++g_bad; std::printf("FAIL %s (%.3f)\n", what, got); } }

int main() {
    using namespace mapview;
    // The players' markers in pictures of the map: the world place, and the marker's pixel (picture 1765 x 993 at 77, 31).
    struct Dot { float x, y, z, px, py; };
    // zoom 0.3001 = 991.3 / the 3303 m measured for this picture (44.8 degrees), looking at -895, 1177.9.
    const View v{-895.f, 1177.9f, 0.3001f, false};
    const Dot dots[] = {{-1500, 1500, 10, 266, 259}, {-1100, 1500, 10, 725, 259}, {-600, 1500, 20, 1297, 251},
                        {-1500, 700, 10, 131, 979},  {-600, 900, 10, 1345, 774},  {-700, 1200, 10, 1198, 499}};
    for (const Dot& d : dots) {
        float sx = 0, sy = 0;
        check(project(v, 1765.f / 993.f, d.x, d.y, d.z, sx, sy), "in front of the camera");
        const double off = std::hypot(77 + sx * 1765 - d.px, 31 + sy * 993 - d.py);
        check(off < 6, "a marker within 6 pixels of where it was seen", off);
    }
    float sx = 0, sy = 0;
    check(project({5, 6, 0.3f, false}, 1.78f, 5, 6, 0, sx, sy) && std::fabs(sx - .5f) < 1e-5f && std::fabs(sy - .5f) < 1e-5f, "the point looked at is the middle");
    check(project({0, 0, 0.5f, true}, 1.78f, 0, 100, 500, sx, sy) && std::fabs(sx - .5f) < 1e-5f && sy < .5f, "2D: north is up, height does not lean");
    check(!project({0, 0, -1, false}, 1.78f, 0, 0, 0, sx, sy), "zoom -1 (the map is closed): nothing");
    check(!project({0, 0, NAN, false}, 1.78f, 0, 0, 0, sx, sy) && !project({1e9f, 0, 1, false}, 1.78f, 0, 0, 0, sx, sy), "nonsense: nothing");
    for (float z = 0.05f, last = 91; z < 2.f; z += 0.001f) { const float t = tiltDegrees({0, 0, z, false}); check(t <= last && t >= 24.9f, "the tilt only falls as the map comes closer", z); last = t; }
    Box taken[4] = {{0, 100, 50, 20}, {10, 78, 50, 20}, {200, 100, 50, 20}, {0, 0, 0, 0}};
    const Box p = place({5, 95, 50, 20}, taken, 3, 2);
    for (int i = 0; i < 3; ++i) check(!(p.x < taken[i].x + taken[i].w && taken[i].x < p.x + p.w && p.y < taken[i].y + taken[i].h && taken[i].y < p.y + p.h), "no label on another", p.y);
    check(place({400, 5, 50, 20}, taken, 3, 2).y == 5, "a free label stays");
    std::puts(g_bad ? "mapview_test: failed" : "mapview_test: ok");
    return g_bad ? 1 : 0;
}
