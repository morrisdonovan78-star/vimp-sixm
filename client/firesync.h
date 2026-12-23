// SIX M: fires on the ground (W2). A molotov burned eight seconds for the one who threw it and one second for everyone
// else: the explosion is told (boom.h), but one that harms nothing leaves nothing burning (boom.h kFireHarm). And each
// game spread its fires its own way. Now a game tells the fires that began in it (NODE_FIRES, firemath.h), and the
// others light the ones they miss and put out the ones that are over. Fires on a vehicle or a person are not among
// them: those go with it (vehsync.h). They burn whoever stands in them, in each player's own game, as its own do.
// vimp.log: "fires:" lines.
#pragma once

namespace firesync {

// The game's list of fires (1.0.2.1), as GET_NUMBER_OF_FIRES_IN_RANGE walks it (game+0x3A115F0): entries of 0x250
// bytes, a bitmap of the used ones, their number; an entry burns when bit 0 of +0x124 is set, and is at +0x20. Seen on
// 2026-12-23: +0x90 what burns (0x1FFFF: the ground), +0xC4 the kind (0 a fire, 5 a splash of one second, 6 a script's, and a molotov's first flame).
constexpr uintptr_t kPool = 0xAB83ED0;
constexpr size_t kEntry = 0x250, kFlag = 0x124, kPos = 0x20, kOn = 0x90, kKind = 0xC4;
constexpr uint32_t kGround = 0x1FFFF, kSplash = 5;
constexpr uint64_t kMaxEntries = 4096;
// START_SCRIPT_FIRE(pos, seconds, managed string: 0 only, float, int). The seconds are counted down at +0x190: a friend's
// fire is lit once with a long life and put out when they say it is over.
constexpr uint64_t kStart = 0xFBAFC777947C9E81ull;
constexpr float kLifeS = 120.0f;
constexpr uint64_t kStop = 0x42BDE8F724C70DB8ull;   // STOP_FIRE_IN_RANGE(pos, float)
constexpr float kFarM = 150.0f;

struct Raw {
    uint32_t slot, on, kind, id;
    firemath::P p;
};
firemath::Books g_books;
std::unordered_map<uint16_t, std::vector<firemath::P>> g_others;
std::vector<firemath::P> g_told;
std::vector<std::pair<firemath::P, uint64_t>> g_lit;
bool g_broken = false;
uint64_t g_at = 0, g_toldAt = 0;
uint32_t g_said = 0;

int readAll(uintptr_t base, Raw* out, int cap) {
    __try {
        const uint8_t* entries = *reinterpret_cast<uint8_t* const*>(base + kPool);
        const uint32_t* used = *reinterpret_cast<uint32_t* const*>(base + kPool + 8);
        const uint64_t n = *reinterpret_cast<const uint64_t*>(base + kPool + 0x20);
        if (!n) return 0;
        if (!entries || !used || n > kMaxEntries) return -1;
        int c = 0;
        for (uint32_t i = 0; i < n && c < cap; ++i) {
            if (!(used[i / 32] >> (i % 32) & 1)) continue;
            const uint8_t* e = entries + i * kEntry;
            if (!(e[kFlag] & 1)) continue;
            out[c].slot = i;
            std::memcpy(&out[c].on, e + kOn, 4);
            std::memcpy(&out[c].kind, e + kKind, 4);
            std::memcpy(&out[c].id, e + pedburn::kId, 4);
            std::memcpy(&out[c].p, e + kPos, 12);
            ++c;
        }
        return c;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
bool guardedLight(const Vector3& at) {
    __try {
        vh::invoke<int>(kStart, at, kLifeS, 0ull, 20.0f, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedStop(const Vector3& at) {
    __try {
        vh::invoke<void>(kStop, at, 1.0f);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void hello() {
    g_others.clear();
    g_told.clear();
}
void onNode(uint16_t from, const std::vector<uint8_t>& d) {
    std::vector<firemath::P> f;
    if (firemath::read(d, f)) g_others[from] = std::move(f);
}
bool sameList(const std::vector<firemath::P>& a, const std::vector<firemath::P>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (firemath::dist(a[i], b[i]) > 0.3f) return false;
    return true;
}

void step(Ped me, uint64_t now) {
    if (g_broken || g_myId < 0 || now - g_at < 200) return;
    g_at = now;
    static Raw raw[512];
    const int n = readAll(reinterpret_cast<uintptr_t>(getGameBase()), raw, 512);
    if (n < 0) {
        g_broken = true;
        logf("fires: off: the game's list was not read");
        return;
    }
    for (auto it = g_others.begin(); it != g_others.end();) it = g_remotes.count(it->first) ? std::next(it) : g_others.erase(it);
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const firemath::P mine{c.x, c.y, c.z};
    std::vector<firemath::P> others;
    for (auto& [_, l] : g_others)
        for (auto& p : l)
            if (firemath::dist(p, mine) < kFarM) others.push_back(p);
    std::vector<firemath::Seen> ground;
    for (int i = 0; i < n; ++i)
        if (raw[i].on == kGround && raw[i].kind != kSplash && !pedburn::isFlame(raw[i].id)) ground.push_back({raw[i].slot, raw[i].p});
    if (ground.empty() && others.empty() && g_told.empty() && g_books.here.empty()) return;
    g_books.look(ground, others, now, boom::theirBlasts(now));
    const auto ours = g_books.ours(now);
    if (!sameList(ours, g_told) && (now - g_toldAt >= 400 || ours.empty())) {
        if (g_said++ < 60) logf("fires: ours: %zu burning, told", ours.size());
        g_told = ours;
        g_toldAt = now;
        Item it;
        it.kind = ITEM_NODE;
        it.net = static_cast<uint16_t>(g_myId);
        it.node = firemath::NODE_FIRES;
        it.version = ++g_nodeVersion;
        it.data = firemath::write(ours);
        g_relSend.push(it);
    }
    g_lit.erase(std::remove_if(g_lit.begin(), g_lit.end(), [now](auto& l) { return now - l.second > 700; }), g_lit.end());
    int budget = 6;
    for (auto& p : g_books.missing(others)) {
        bool just = false;  // asked a moment ago: it is not in the list yet
        for (auto& [q, _] : g_lit) just = just || firemath::dist(p, q) < 0.5f;
        if (just || budget-- <= 0) continue;
        g_lit.push_back({p, now});
        if (g_said++ < 60) logf("fires: another player's at %.1f %.1f %.1f: lit here", p.x, p.y, p.z);
        if (!guardedLight(vec(p.x, p.y, p.z))) g_broken = true;
    }
    for (auto& p : g_books.over(now)) {
        bool onThing = false;  // a car burning right there stays alight
        for (int i = 0; i < n; ++i) onThing = onThing || (raw[i].on != kGround && firemath::dist(raw[i].p, p) < 2.0f);
        if (onThing || budget-- <= 0) continue;
        if (g_said++ < 60) logf("fires: another player's at %.1f %.1f %.1f is out: put out here", p.x, p.y, p.z);
        if (!guardedStop(vec(p.x, p.y, p.z))) g_broken = true;
    }
    if (g_broken) logf("fires: off: a call failed (guarded)");
}

}  // namespace firesync
