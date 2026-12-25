// SIX M: a mission's objective, for the friends who are with the player that does it: the line of text and the yellow
// markers on the map. The people and cars of a mission go as scripted.h has them; the friend saw those and not what to do.
//
// Ours, twice a second: the objective our game shows (the text the game keeps for it) and its objective markers, as two
// nodes on our player. Theirs: shown while we are with that player (in one car, or within kJoinM for 8 s; until kLeaveM),
// and never over
// an objective of our own game. Both end with the mission.
//
// The walk over the game's marker pool is after LuzLink's (plugin/safe_ecs.h, scanActiveBlipsSafe): MIT License,
// Copyright (c) 2026 acuteflower (LuzLink). See THIRD_PARTY.md. Log lines: "mission:".
// Included by vimp.cpp inside its namespace, after blips.h.
#pragma once

namespace missionshare {

// Free since vehparts.h 33. A client that does not know them ignores them, the server passes them on.
constexpr uint8_t NODE_MARKS = 34, NODE_TEXT = 35;
constexpr int kMaxMarks = 8;
constexpr size_t kMaxText = 190;
constexpr uint32_t kObjectiveStyle = 0x1857A152u;  // joaat "blip_style_objective"
constexpr float kJoinM = 60.0f, kLeaveM = 1500.0f;
constexpr uint64_t kJoinMs = 8000;
constexpr uint64_t kClearObjective = 0xD884BE07200F2BE8ull, kPrintObjective = 0x2138E9FF1666FAADull;
// The game's "this is the objective now" (its native's own function): the keeper of the objective, and the text.
constexpr GameFn kSetObjective{0x1504870, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x44, 0x24, 0x20, 0x48, 0x8D, 0xB9, 0x30, 0x01}, "objective text"};
constexpr uint32_t kKeeper = 0x9E24DE8, kKeeperText = 0x130, kBlipPool = 0x7BC6828;

struct Mark { float x = 0, y = 0, z = 0; };
struct Theirs {
    std::vector<Mark> marks;
    std::string text;
    bool with = false;
    uint64_t nearAt = 0;
    bool any() const { return !marks.empty() || !text.empty(); }
};
std::map<uint16_t, Theirs> g_theirs;
std::vector<uint8_t> g_saidMarks;
std::string g_saidText, g_shownText;
std::vector<int> g_blips;
std::vector<Mark> g_blipAt;
uint64_t g_at = 0;
int g_ok = -1, g_lines = 0;

std::vector<uint8_t> writeMarks(const std::vector<Mark>& m) {
    std::vector<uint8_t> d{static_cast<uint8_t>(m.size())};
    for (const Mark& k : m) {
        uint8_t b[12];
        std::memcpy(b, &k, 12);
        d.insert(d.end(), b, b + 12);
    }
    return d;
}
bool readMarks(const std::vector<uint8_t>& d, std::vector<Mark>& m) {
    m.clear();
    if (d.empty() || d[0] > kMaxMarks || d.size() != 1 + 12u * d[0]) return false;
    for (int i = 0; i < d[0]; ++i) {
        Mark k;
        std::memcpy(&k, d.data() + 1 + 12 * i, 12);
        if (!std::isfinite(k.x) || !std::isfinite(k.y) || !std::isfinite(k.z) || std::fabs(k.x) > 20000 || std::fabs(k.y) > 20000) return m.clear(), false;
        m.push_back(k);
    }
    return true;
}

void onNode(uint16_t net, uint8_t node, const std::vector<uint8_t>& d) {
    if (net == g_myId) return;
    Theirs& t = g_theirs[net];
    if (node == NODE_MARKS) readMarks(d, t.marks);
    else {
        t.text.assign(d.begin(), d.begin() + std::min(d.size(), kMaxText));
        t.text.erase(std::remove_if(t.text.begin(), t.text.end(), [](char c) { return static_cast<unsigned char>(c) < 32; }), t.text.end());
    }
    if (g_lines++ < 60) logf("mission: player %u: %zu markers, objective \"%s\"", net, t.marks.size(), t.text.c_str());
}

uintptr_t keeper() {
    uint64_t k = 0;
    return readU64(reinterpret_cast<uintptr_t>(getGameBase()) + kKeeper, k) ? static_cast<uintptr_t>(k) : 0;
}
std::string ourText() {
    char b[0x200] = {};
    const uintptr_t k = keeper();
    if (!k || !readBytes(k + kKeeperText, b, sizeof b - 1)) return {};
    return std::string(b, strnlen(b, sizeof b - 1));
}
bool guardedSetText(const char* s) {
    const uintptr_t k = keeper();
    if (!k) return false;
    __try {
        reinterpret_cast<void (*)(uintptr_t, const char*)>(reinterpret_cast<uintptr_t>(getGameBase()) + kSetObjective.rva)(k, s);
        vh::invoke<void>(kPrintObjective, 7500);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedClearText() {
    __try { return vh::invoke<void>(kClearObjective), true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedBlipAt(int blip, Vector3& out) {
    __try { return out = vh::invoke<Vector3>(0x684259FCDFE3CE68ull, blip), true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedMark(const Mark& m, int& out) {
    __try { return out = MAP::BLIP_ADD_FOR_COORDS(static_cast<Hash>(kObjectiveStyle), vec(m.x, m.y, m.z)), true; } __except (EXCEPTION_EXECUTE_HANDLER) { return out = 0, false; }
}

// The objective markers our game has on its map, without those we put there.
std::vector<Mark> ourMarks() {
    std::vector<Mark> out;
    uint64_t pool = 0, items = 0, flags = 0;
    uint32_t stride = 0, cap = 0, mask = 0;
    if (!readU64(reinterpret_cast<uintptr_t>(getGameBase()) + kBlipPool, pool) || !pool || !readU64(pool, items) || !readU32(pool + 8, stride) ||
        !readU32(pool + 0xC, cap) || !readU64(pool + 0x28, flags) || !readU32(pool + 0x30, mask)) return out;
    if (!items || !flags || stride < 0x150 || stride > 0x2000 || !cap || cap > 4096) return out;
    for (uint32_t i = 0; i < cap && out.size() < kMaxMarks; ++i) {
        uint32_t f = 0, handle = 0, n = 0, style = 0;
        uint64_t list = 0;
        uint8_t gone = 1;
        if (!readU32(flags + 4ull * i, f) || (~f & mask)) continue;
        const uintptr_t b = items + static_cast<uint64_t>(i) * stride;
        if (!readBytes(b + 0x14A, &gone, 1) || gone || !readU32(b + 0x140, handle) || (handle >> 8) != i || (handle & 0x7F) != ((f >> 24) & 0x7F)) continue;
        if (!readU32(b + 0x44, n) || !n || n > 64 || !readU64(b + 0x48, list) || !list || !readU32(list, style) || style != kObjectiveStyle) continue;
        if (std::find(g_blips.begin(), g_blips.end(), static_cast<int>(handle)) != g_blips.end()) continue;
        Vector3 c{};
        if (!guardedBlipAt(static_cast<int>(handle), c) || !std::isfinite(c.x) || !std::isfinite(c.y) || (std::fabs(c.x) < 0.1f && std::fabs(c.y) < 0.1f)) continue;
        out.push_back(Mark{c.x, c.y, c.z});
    }
    return out;
}

void showMarks(const std::vector<Mark>& want) {
    while (g_blips.size() > want.size()) pblips::guardedRemove(g_blips.back()), g_blips.pop_back(), g_blipAt.pop_back();
    for (size_t i = 0; i < want.size(); ++i) {
        const Mark& w = want[i];
        if (i < g_blips.size()) {
            bool there = false, moved = false;
            pblips::guardedExists(g_blips[i], there);
            if (there && std::hypot(w.x - g_blipAt[i].x, w.y - g_blipAt[i].y) < 0.5f) continue;
            if (there && pblips::guardedSetCoords(g_blips[i], vec(w.x, w.y, w.z), moved) && moved) { g_blipAt[i] = w; continue; }
            pblips::guardedRemove(g_blips[i]);
            guardedMark(w, g_blips[i]);
            g_blipAt[i] = w;
        } else {
            int h = 0;
            if (!guardedMark(w, h) || !h) return;
            g_blips.push_back(h), g_blipAt.push_back(w);
        }
    }
}

void reset() {
    showMarks({});
    if (!g_shownText.empty() && ourText() == g_shownText) guardedClearText();
    g_shownText.clear();
    g_theirs.clear();
    g_saidMarks.clear();
    g_saidText.clear();
}

void step(Ped me, uint64_t now) {
    if (g_myId < 0 || g_ok == 0 || now - g_at < 500) return;
    g_at = now;
    if (g_ok < 0) {
        g_ok = headMatches(reinterpret_cast<uintptr_t>(getGameBase()), kSetObjective) && nativeExists(kClearObjective) && nativeExists(kPrintObjective) ? 1 : 0;
        logf("mission: %s", g_ok ? "on (a mission's objective and markers go to the friends who are along)" : "off (not the game code we know)");
        if (!g_ok) return;
    }
    static int tried = 0;
    if (g_cfg.missionTry != tried) {  // dev: an objective of our own, without a mission
        tried = g_cfg.missionTry;
        tried ? guardedSetText("Take the car to the docks") : guardedClearText();
    }
    std::string text = ourText();
    const bool ownText = !text.empty() && text != g_shownText;
    if (!ownText) text.clear();
    if (text.size() > kMaxText) text.resize(kMaxText);
    std::vector<Mark> marks = ourMarks();
    std::vector<uint8_t> m = writeMarks(marks);
    if (g_saidMarks.empty()) g_saidMarks = writeMarks({});
    if (m != g_saidMarks) {
        pushNode(static_cast<uint16_t>(g_myId), NODE_MARKS, m);
        if (m.size() != g_saidMarks.size() && g_lines++ < 60) logf("mission: ours: %zu markers", marks.size());
        g_saidMarks = m;
    }
    if (text != g_saidText) {
        pushNode(static_cast<uint16_t>(g_myId), NODE_TEXT, std::vector<uint8_t>(text.begin(), text.end()));
        g_saidText = text;
        if (g_lines++ < 60) logf("mission: ours: %zu markers, objective \"%s\"", marks.size(), text.c_str());
    }

    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const Theirs* show = nullptr;
    float best = 1e9f;
    for (const auto& [net, r] : g_remotes)  // how long each player has been near counts from before their mission
        if (!r.left && ui::g_roster.count(net)) g_theirs[net];
    for (auto it = g_theirs.begin(); it != g_theirs.end();) {
        auto r = g_remotes.find(it->first);
        if (r == g_remotes.end() || r->second.left) {
            // Too far to be sent here: still in the mission with us as long as the server has them.
            if (!ui::g_roster.count(it->first)) { it = g_theirs.erase(it); continue; }
            if (it->second.with && it->second.any() && best > kLeaveM) show = &it->second, best = kLeaveM;
            ++it;
            continue;
        }
        if (r->second.spawned && ENTITY::DOES_ENTITY_EXIST(r->second.ped)) {
            const Vector3 p = ENTITY::GET_ENTITY_COORDS(r->second.ped, FALSE);
            const float d = std::hypot(p.x - c.x, p.y - c.y);
            // Along: they stay together a while, or sit in one car; someone passing by is not.
            const bool oneCar = PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) && PED::IS_PED_IN_ANY_VEHICLE(r->second.ped, FALSE, FALSE, FALSE) && d < 4.0f;
            if (d > kJoinM) it->second.nearAt = 0;
            else if (!it->second.nearAt) it->second.nearAt = now;
            if (!it->second.with && it->second.nearAt && (oneCar || now - it->second.nearAt > kJoinMs)) {
                it->second.with = true;
                logf("mission: with player %u in theirs", it->first);
            } else if (d > kLeaveM) it->second.with = false;
            if (it->second.with && it->second.any() && d < best) show = &it->second, best = d;
        }
        ++it;
    }
    const bool busy = ownText || !marks.empty();  // in one of our own
    if (busy) show = nullptr;
    const size_t had = g_blips.size();
    showMarks(show ? show->marks : std::vector<Mark>{});
    if (had != g_blips.size() && g_lines++ < 60) logf("mission: %zu of their markers on our map", g_blips.size());
    const std::string want = show ? show->text : std::string();
    if (want != g_shownText) {
        const bool stillOurs = !g_shownText.empty() && !ownText;
        g_shownText = want;
        const bool ok = want.empty() ? (!stillOurs || guardedClearText()) : guardedSetText(want.c_str());
        if (!ok) {
            g_ok = 0;
            logf("mission: the game's objective call failed (guarded): off");
        } else if (g_lines++ < 60) logf("mission: shown here: \"%s\", %zu markers", want.c_str(), show ? show->marks.size() : size_t(0));
    }
}

}  // namespace missionshare
