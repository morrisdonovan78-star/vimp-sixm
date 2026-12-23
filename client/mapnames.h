// SIX M: every player's name beside their marker on the full map, all the time (blipnames.h puts it on the game's own
// label too, which only shows for the marker under the cursor). mapview.h knows where a place is on the map's picture;
// the point the map looks at, its zoom, the 2D switch and whether the map tab is open are read from the game's map
// object, found on 2026-12-23 in build 1.0.2.1. On any other build nothing is read or drawn (blipnames::ready).
//
// kLook is the ground under the map's cursor, which a mouse can take away from the middle of the picture. The middle is
// in the map camera's record, reached through kWays (of 3467 chains of pointers found in one run, the ones that still
// led there in the next, with the map moved, zoomed, flat, closed and opened again). A record counts only while its zoom is the
// map's zoom; without one, kLook is used, right while the cursor is in the middle (always, with a controller).
//
// Included by vimp.cpp inside its namespace, after ui.h and blips.h.
#pragma once

namespace mapnames {

constexpr uintptr_t kZoom = 0x74E08D4, kLook = 0x74E1780, kTabOpen = 0x74E175D, kFlat = 0x74F5218;

struct Way { uintptr_t at; uint16_t step[4]; int steps; };
constexpr Way kWays[] = {{0x74DE018, {0x10, 0x8, 0x50}, 3}, {0x74F5B90, {0x8, 0xB8, 0x10, 0xA8}, 4}};

// The camera's record: x, y, z of the middle, 0, z, zoom, zoom. Called inside read's guard.
bool middle(const uint8_t* base, mapview::View& v) {
    for (const Way& w : kWays) {
        uintptr_t p = reinterpret_cast<uintptr_t>(base) + w.at;
        bool ok = true;
        for (int i = 0; i < w.steps && ok; ++i) {
            const uintptr_t q = *reinterpret_cast<const volatile uintptr_t*>(p);
            ok = q > 0x10000 && q < 0x7FFFFFFF0000ull && !(q & 7);
            p = q + w.step[i];
        }
        if (!ok) continue;
        const volatile float* r = reinterpret_cast<const volatile float*>(p);
        const float x = r[0], y = r[1], z = r[2], zoom = r[5];
        if (std::fabs(zoom - v.zoom) > 0.02f * v.zoom || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
        v.atX = x, v.atY = y, v.atZ = z;
        return true;
    }
    return false;
}

bool read(mapview::View& v) {
    static uint8_t* const base = static_cast<uint8_t*>(getGameBase());
    if (!base) return false;
    __try {
        if (base[kTabOpen] != 1) return false;
        v.zoom = *reinterpret_cast<const volatile float*>(base + kZoom);
        v.atX = *reinterpret_cast<const volatile float*>(base + kLook);
        v.atY = *reinterpret_cast<const volatile float*>(base + kLook + 4);
        v.atZ = *reinterpret_cast<const volatile float*>(base + kLook + 8);
        v.flat = base[kFlat] & 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    __try { middle(base, v); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return mapview::sane(v);
}

// With the pause menu up and the server's player blips on. The game's bar and buttons keep their places.
void draw() {
    if (pblips::g_on != 1 || !blipnames::ready()) return;
    mapview::View v;
    if (!read(v)) return;
    struct Mark { float x, y; std::string name; };
    std::vector<Mark> marks;
    auto add = [&](const std::string& name, Vector3 at) {
        float sx, sy;
        if (name.empty() || !mapview::project(v, static_cast<float>(kit::W) / static_cast<float>(kit::H), at.x, at.y, at.z, sx, sy)) return;
        if (sx < 0.005f || sx > 0.995f || sy < 0.10f || sy > 0.99f || (sx < 0.055f && sy < 0.60f)) return;
        marks.push_back({sx * kit::W, sy * kit::H, name});
    };
    for (const auto& [id, rm] : g_remotes)
        if (rm.blip && id != kMirrorId && pblips::liveRemote(id)) add(rm.name, ENTITY::GET_ENTITY_COORDS(rm.ped, FALSE));
    for (const auto& [id, b] : pblips::g_coordBlips) add(b.name, b.pos);
    std::sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.y != b.y ? a.y > b.y : a.x < b.x; });
    std::vector<mapview::Box> taken;
    const float size = kit::u(19), h = std::round(size * 1.4f), pad = std::round(size * 0.5f), edge = kit::u(4);
    for (const Mark& m : marks) {
        const float w = kit::measure(m.name, size, kit::BOLD) + 2 * pad + edge;
        const mapview::Box b = mapview::place({std::round(m.x - w / 2), std::round(m.y - kit::u(12) - h), w, h}, taken.data(), taken.size(), kit::u(2));
        if (b.y < kit::H * 0.09f) continue;
        taken.push_back(b);
        kit::rect(b.x, b.y, b.w, b.h, kit::kNight0, 0.86f);
        kit::rect(b.x, b.y, edge, b.h, kit::kAqua);
        kit::text(m.name, b.x + edge + pad, b.y + (h - size * 1.2f) / 2, size, kit::BOLD, kit::kSand);
    }
    // The log: where the names point, each time the map has come to rest (30 times a run at most).
    static mapview::View last;
    static ULONGLONG since = 0;
    static int said = 0;
    const ULONGLONG now = GetTickCount64();
    if (v.atX != last.atX || v.atY != last.atY || v.zoom != last.zoom || v.flat != last.flat) last = v, since = now;
    else if (since && now - since > 700 && said < 30 && !marks.empty()) {
        since = 0, ++said;
        std::string at;
        for (const Mark& m : marks) at += " " + m.name + "=" + std::to_string(std::lround(m.x)) + "," + std::to_string(std::lround(m.y));
        logf("blips: names on the full map at %.1f %.1f zoom %.3f%s, picture %.0fx%.0f:%s", v.atX, v.atY, v.zoom, v.flat ? " 2D" : "",
             static_cast<double>(kit::W), static_cast<double>(kit::H), at.c_str());
    }
}

}  // namespace mapnames
