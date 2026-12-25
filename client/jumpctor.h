// SIX M: a copy's jump on the spot is the one its player made. Our own button press runs the jump itself (task 437, made
// at game+0x2FDAA70 from 0xC4 bytes of settings: flags 0x10080, a point 1.12 m ahead, 0x200). Every order a script can
// give (TASK_JUMP and the others) runs "jump or climb" (439, made at game+0x1934B20) instead, which on a copy that stands
// never starts the jump; got going from the walk it was a hop of 0.3-0.6 m where the player's feet go 0.95 m up
// (25-12-2026). So our order to a copy has the jump itself made where the game would make the other: one pool, one way of
// giving it to the person. Off until it is right (jump_mode 24, vimp_jump_style 24): it goes 0.64-0.92 m up, but stays up
// 1.0 s where its player does 0.64 s and lands 1.6 m ahead; the settings the task reads for that are still to be found.
// MinHook, as blipnames.h. Included by vimp.cpp inside its namespace, before the first use.
#pragma once

namespace jumpctor {

constexpr uint32_t kOuter = 0x1934B20, kJump = 0x2FDAA70, kShared = 0x1D245A0;
constexpr uint8_t kOuterIs[16] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC7, 0x89, 0xD3, 0x48, 0x89};
constexpr uint8_t kSharedIs[16] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x83, 0x79, 0x50, 0x00, 0x75, 0x5E, 0x48, 0x89};
constexpr uint8_t kJumpIs[13] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x48};
using MakeJump = void* (__fastcall*)(void* task, void* ref, const uint32_t* settings);
void* (__fastcall* g_outer)(void*, uint32_t, uint32_t) = nullptr;
int g_state = 0, g_lines = 0;
const uint32_t* g_for = nullptr;  // the settings, for the length of our order (the script thread; no other order in between)
DWORD g_thread = 0;

void* __fastcall onOuter(void* task, uint32_t mode, uint32_t flags) {
    if (g_for && GetCurrentThreadId() == g_thread) {
        // The shared object a jump keeps (+0x448; without one it crashes), made as the game makes it before its own.
        uint64_t holder[0x60 / 8] = {};
        const auto base = reinterpret_cast<uintptr_t>(getGameBase());
        reinterpret_cast<void (__fastcall*)(void*)>(base + kShared)(holder);
        if (!holder[10] || !holder[11]) return g_for = nullptr, g_outer(task, mode, flags);
        reinterpret_cast<MakeJump>(base + kJump)(task, holder + 10, g_for);
        InterlockedDecrement(reinterpret_cast<volatile LONG*>(holder[11] + 8));  // ours; the task holds its own
        g_for = nullptr;
        return task;
    }
    return g_outer(task, mode, flags);
}

bool ready() {
    if (g_state) return g_state > 0;
    g_state = -1;
    auto* base = static_cast<uint8_t*>(getGameBase());
    bool same = false;
    __try { same = !std::memcmp(base + kOuter, kOuterIs, sizeof kOuterIs) && !std::memcmp(base + kJump, kJumpIs, sizeof kJumpIs) && !std::memcmp(base + kShared, kSharedIs, sizeof kSharedIs); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    const MH_STATUS init = same ? MH_Initialize() : MH_UNKNOWN;
    if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
        MH_CreateHook(base + kOuter, reinterpret_cast<void*>(&onOuter), reinterpret_cast<void**>(&g_outer)) != MH_OK || MH_EnableHook(base + kOuter) != MH_OK) {
        logf("jump: the game's jump is not the one we know: a copy's jump on the spot keeps its old way");
        return false;
    }
    g_state = 1;
    return true;
}

// The game's own order to jump (native 0xD55E176AFBCE32A7) to a copy that stands, with its player's jump in it.
void give(Ped p) {
    __try {
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(p, FALSE);
        const float h = ENTITY::GET_ENTITY_HEADING(p) * 0.017453292f, ahead = 1.12f, foot = c.z - 0.94f;
        const float at[3] = {c.x, c.y, foot}, to[4] = {c.x - std::sin(h) * ahead, c.y + std::cos(h) * ahead, foot, ahead}, far_ = 1e8f, none = -1.0f;
        alignas(16) uint32_t w[52] = {};
        w[0] = 0x10080;
        w[1] = 0x1FFFF;
        std::memcpy(w + 20, at, sizeof at);
        std::memcpy(w + 24, to, sizeof to);
        w[40] = 0x200;
        std::memcpy(w + 45, &far_, 4);
        std::memcpy(w + 48, &none, 4);
        g_thread = GetCurrentThreadId();
        g_for = g_state > 0 ? w : nullptr;
        vh::invoke<void>(0xD55E176AFBCE32A7ull, p);
        g_for = nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_for = nullptr;
        if (g_lines++ < 5) logf("jump: the order failed (guarded)");
    }
}

// Out of the game with us.
void stop() {
    if (g_state > 0) MH_DisableHook(static_cast<uint8_t*>(getGameBase()) + kOuter);
    g_state = -1;
}

}  // namespace jumpctor
