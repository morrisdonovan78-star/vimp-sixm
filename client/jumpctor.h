// SIX M: a copy's jump on the spot is the one its player made. Our own button press runs the jump itself (task 437, made
// at game+0x2FDAA70 from 0xC4 bytes of settings: flags 0x10080, a point 1.12 m ahead, 0x200): half a second of winding up,
// then the feet go 0.95 m up and the body 0.15 m, on the spot. An order from a script runs "jump or climb" (439) instead,
// which makes the same jump with settings of its own. Given those, a standing copy hopped 0.3-0.6 m, and only out of the
// walk. So the settings are changed for its player's as the copy's jump is made, known by the point it is ordered to: it
// starts from standing and is the player's own (29-12-2026: feet 1.08 m, body 0.17 m, 0.00 m off its spot).
// MinHook, as blipnames.h. Included by vimp.cpp inside its namespace, before the first use.
#pragma once

namespace jumpctor {

constexpr uint32_t kJump = 0x2FDAA70, kSettings = 0xC4;
constexpr uint8_t kJumpIs[13] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x48};
using MakeJump = void* (__fastcall*)(void* task, void* ref, const uint32_t* settings);
MakeJump g_jump = nullptr;
int g_state = 0;

// The copies told to jump just now: the point each was ordered to, and its player's settings. Any thread makes the jump.
struct Order {
    ULONGLONG until = 0;
    float x = 0, y = 0;
    alignas(16) uint32_t settings[52] = {};
};
Order g_orders[8];
SRWLOCK g_lock = SRWLOCK_INIT;

void* __fastcall onJump(void* task, void* ref, const uint32_t* w) {
    alignas(16) uint32_t mine[52];
    bool swap = false;
    float to[2];
    std::memcpy(to, w + 24, sizeof to);
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&g_lock);
    for (auto& o : g_orders)
        if (w[0] != 0x10080 && now < o.until && std::fabs(o.x - to[0]) < 0.3f && std::fabs(o.y - to[1]) < 0.3f) {
            std::memcpy(mine, o.settings, sizeof mine);
            o.until = 0;
            swap = true;
            break;
        }
    ReleaseSRWLockExclusive(&g_lock);
    return g_jump(task, ref, swap ? mine : w);
}

bool ready() {
    if (g_state) return g_state > 0;
    g_state = -1;
    auto* base = static_cast<uint8_t*>(getGameBase());
    bool same = false;
    __try { same = !std::memcmp(base + kJump, kJumpIs, sizeof kJumpIs); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    const MH_STATUS init = same ? MH_Initialize() : MH_UNKNOWN;
    if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
        MH_CreateHook(base + kJump, reinterpret_cast<void*>(&onJump), reinterpret_cast<void**>(&g_jump)) != MH_OK || MH_EnableHook(base + kJump) != MH_OK) {
        logf("jump: the game's jump is not the one we know: a copy's jump on the spot keeps its old way");
        return false;
    }
    g_state = 1;
    return true;
}

// The copy is about to be ordered to jump to this point: its jump gets its player's settings (within 250 ms).
void expect(Ped p, float x, float y) {
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    const float h = ENTITY::GET_ENTITY_HEADING(p) * 0.017453292f, ahead = 1.12f, foot = c.z - 0.94f;
    const float at[3] = {c.x, c.y, foot}, to[4] = {c.x - std::sin(h) * ahead, c.y + std::cos(h) * ahead, foot, ahead}, far_ = 1e8f, none = -1.0f;
    static_assert(sizeof(Order::settings) >= kSettings);
    AcquireSRWLockExclusive(&g_lock);
    Order* o = &g_orders[0];
    for (auto& k : g_orders)
        if (k.until < o->until) o = &k;  // a free one, else the oldest
    o->x = x;
    o->y = y;
    uint32_t* w = o->settings;
    std::memset(w, 0, sizeof o->settings);
    w[0] = 0x10080;
    w[1] = 0x1FFFF;
    std::memcpy(w + 20, at, sizeof at);
    std::memcpy(w + 24, to, sizeof to);
    w[40] = 0x200;
    std::memcpy(w + 45, &far_, 4);
    std::memcpy(w + 48, &none, 4);
    o->until = GetTickCount64() + 250;
    ReleaseSRWLockExclusive(&g_lock);
}

// Out of the game with us.
void stop() {
    if (g_state > 0) MH_DisableHook(static_cast<uint8_t*>(getGameBase()) + kJump);
    g_state = -1;
}

}  // namespace jumpctor
