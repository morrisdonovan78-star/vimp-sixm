// slframe.cpp: see slframe.h. Only a function that begins with the very instructions we know is touched.
#include "slframe.h"

#include <windows.h>
#include <d3d12.h>

#include <cstdio>
#include <cstring>

#include "nui_surface.h"

namespace slframe {
namespace {
SRWLOCK g_lock = SRWLOCK_INIT;
Given g_last;
struct Cam {
    uint32_t frame = 0;
    float jitter[2], toClip[16], pos[3], up[3], right[3], ahead[3];
};
Cam g_cams[8];         // of the last frames, by their number
uint32_t g_nCam = 0;
using TagFn = int (*)(const void* frame, const void* view, const uint8_t* tags, uint32_t count, void* list);
using CamFn = int (*)(const uint8_t* values, const void* frame, const void* view);
TagFn g_tag = nullptr;
CamFn g_cam = nullptr;

uint32_t number(const void* token) {
    if (!token) return 0;
    using Fn = uint32_t (*)(const void*);
    return (**static_cast<const Fn* const*>(token))(token);
}

int onTag(const void* frame, const void* view, const uint8_t* tags, uint32_t count, void* list) {
    __try {
        // sl::ResourceTag, 64 bytes: a head of 32, the resource, its kind (0: depth), how long it is good, the part of it (top,
        // left, width, height). sl::Resource: a head of 32, its type, the D3D12 resource at 40, its state at 64.
        for (uint32_t i = 0; tags && i < count && i < 32; ++i) {
            const uint8_t* t = tags + size_t(i) * 64;
            // Good until it is shown: what frame generation gets, just before that. (The upscaler's is written over earlier.)
            if (*reinterpret_cast<const uint32_t*>(t + 40) != 0 || *reinterpret_cast<const uint32_t*>(t + 44) != 1) continue;
            const uint8_t* res = *reinterpret_cast<const uint8_t* const*>(t + 32);
            ID3D12Resource* d = res && res[32] == 0 ? *reinterpret_cast<ID3D12Resource* const*>(res + 40) : nullptr;
            const uint32_t n = number(frame);
            AcquireSRWLockExclusive(&g_lock);
            g_last.depth = d;
            g_last.state = d ? *reinterpret_cast<const uint32_t*>(res + 64) : 0;
            std::memcpy(&g_last.top, t + 48, 4), std::memcpy(&g_last.left, t + 52, 4);
            std::memcpy(&g_last.width, t + 56, 4), std::memcpy(&g_last.height, t + 60, 4);
            g_last.frame = n;
            ReleaseSRWLockExclusive(&g_lock);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return g_tag(frame, view, tags, count, list);
}
int onCam(const uint8_t* v, const void* frame, const void* view) {
    __try {
        // sl::Constants: a head of 32, five matrices (view to clip first), jitter, scale of the motion, pinhole, then the
        // camera: place, up, right, ahead. It is told twice for a frame: first with its place in the world, which is kept,
        // then, for frame generation, with its place from the last frame's.
        const uint32_t n = number(frame);
        AcquireSRWLockExclusive(&g_lock);
        bool known = false;
        for (const Cam& k : g_cams) known |= k.frame == n && n;
        if (!known) {
            Cam& k = g_cams[g_nCam++ % 8];
            k.frame = n;
            std::memcpy(k.toClip, v + 0x20, 64), std::memcpy(k.jitter, v + 0x160, 8);
            std::memcpy(k.pos, v + 0x178, 12), std::memcpy(k.up, v + 0x184, 12);
            std::memcpy(k.right, v + 0x190, 12), std::memcpy(k.ahead, v + 0x19C, 12);
        }
        ReleaseSRWLockExclusive(&g_lock);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return g_cam(v, frame, view);
}

bool take_(HMODULE sl, const char* name, const void* mine, void** real) {
    auto* at = reinterpret_cast<uint8_t*>(GetProcAddress(sl, name));
    static const uint8_t known[7] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89};  // mov [rsp+8],rbx; mov [rsp+..
    if (!at || (reinterpret_cast<uintptr_t>(at) & 7) || std::memcmp(at, known, sizeof known)) return false;
    // A page within reach of a short jump: the way to ours, and the function's first instruction with the way back.
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const uintptr_t g = si.dwAllocationGranularity, base = reinterpret_cast<uintptr_t>(at) & ~(g - 1);
    uint8_t* page = nullptr;
    for (uintptr_t d = g; d < 0x70000000 && !page && d < base; d += g)
        page = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(base - d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!page) return false;
    const auto jump = [](uint8_t* p, const void* to) {
        const uint8_t j[6] = {0xFF, 0x25, 0, 0, 0, 0};
        std::memcpy(p, j, 6);
        std::memcpy(p + 6, &to, 8);
    };
    jump(page, mine);
    std::memcpy(page + 32, at, 5);
    jump(page + 37, at + 5);
    DWORD old = 0;
    if (!VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &old)) return false;
    *real = page + 32;
    MemoryBarrier();
    LONG64 had, want;
    std::memcpy(&had, at, 8);
    uint8_t now[8];
    std::memcpy(now, &had, 8);
    const int32_t rel = static_cast<int32_t>(page - (at + 5));
    now[0] = 0xE9;
    std::memcpy(now + 1, &rel, 4);
    std::memcpy(&want, now, 8);
    if (!VirtualProtect(at, 8, PAGE_EXECUTE_READWRITE, &old)) return false;
    InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at), want, had);
    DWORD ignored = 0;
    VirtualProtect(at, 8, old, &ignored);
    FlushInstructionCache(GetCurrentProcess(), at, 8);
    return true;
}
}  // namespace

void hook() {
    static bool tried = false;
    if (tried) return;
    const HMODULE sl = GetModuleHandleW(L"sl.interposer.dll");
    if (!sl) return;
    tried = true;
    const bool a = take_(sl, "slSetTagForFrame", reinterpret_cast<const void*>(&onTag), reinterpret_cast<void**>(&g_tag));
    const bool b = a && take_(sl, "slSetConstants", reinterpret_cast<const void*>(&onCam), reinterpret_cast<void**>(&g_cam));
    nuisurf::note(b ? "solid things: the picture's own depth and camera are read" : "solid things: no depth of the picture (a library we do not know)");
}
Given take() {
    AcquireSRWLockExclusive(&g_lock);
    Given g = g_last;
    g_last.depth = nullptr;  // good once
    for (const Cam& k : g_cams)
        if (g.depth && k.frame == g.frame) {
            g.hasCam = true;
            std::memcpy(g.jitter, k.jitter, 8);
            std::memcpy(g.toClip, k.toClip, 64), std::memcpy(g.pos, k.pos, 12), std::memcpy(g.up, k.up, 12);
            std::memcpy(g.right, k.right, 12), std::memcpy(g.ahead, k.ahead, 12);
        }
    ReleaseSRWLockExclusive(&g_lock);
    return g;
}
}  // namespace slframe
