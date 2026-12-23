// SIX M: a copy that fell behind its player walks and runs faster, legs included, until it is back.
//
// SET_PED_MOVE_RATE_OVERRIDE(ped, rate) does nothing above 1.15 in build 1.0.2.1 (game+0x4BE35C0: 0 <= rate <= 1.15, then
// component(id of the ped) + 0x1D1C = rate and + 0x1D20 = 1). Measured on 2026-12-23 with the synctest lanes: a copy
// 2-4 m behind gained 0.2 m a second at most, so it stayed behind for a whole leg. Up to 1.15 the game's own native is
// used; above it the native runs with 1.15 and then its two values are written the way it writes them. The function
// is checked byte for byte first: on any other build the native's limit stays.
//
// Included by vimp.cpp inside its namespace, after blipnames.h (same()) and animsync.h (pedId). Log lines: "move rate:".
#pragma once

namespace moverate {

constexpr uint32_t kNative = 0x4BE35C0, kComponent = 0x4D9F7C0;
constexpr uint32_t kRate = 0x1D1C, kOn = 0x1D20;
constexpr float kGameMax = 1.15f;
constexpr uint8_t kNativeIs[] = {
    0x48, 0x83, 0xEC, 0x48, 0xC5, 0xF8, 0x29, 0x7C, 0x24, 0x30, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x20, 0xC5, 0xF8, 0x57, 0xC0,
    0xC5, 0xF8, 0x2E, 0xC8, 0x72, 0x47, 0xC5, 0xFA, 0x10, 0x3D, 0x6A, 0xF0, 0x57, 0x01, 0xC5, 0xF8, 0x28, 0xF1, 0xC5, 0xF8,
    0x2E, 0xF9, 0x72, 0x35, 0x48, 0x85, 0xC9, 0x74, 0x30, 0x8B, 0x89, 0x9C, 0x00, 0x00, 0x00, 0xE8, 0xC4, 0xC1, 0x1B, 0x00,
    0x48, 0x85, 0xC0, 0x74, 0x20, 0xC5, 0xF0, 0x57, 0xC9, 0xC5, 0xC2, 0x5D, 0xC6, 0xC6, 0x80, 0x20, 0x1D, 0x00, 0x00, 0x01,
    0xC5, 0xCA, 0xC2, 0xC9, 0x01, 0xC5, 0xF0, 0x55, 0xC0, 0xC5, 0xFA, 0x11, 0x80, 0x1C, 0x1D, 0x00, 0x00};
using Component = uint8_t* (*)(uint32_t id);

// False: not this build, or the ped has no such component now.
bool write(uint32_t id, float rate) {
    static int state = 0;  // 0 not looked at, 1 this build, -1 not
    auto* base = static_cast<uint8_t*>(getGameBase());
    if (!state) {
        state = base && blipnames::same(base + kNative, kNativeIs, sizeof kNativeIs) ? 1 : -1;
        logf("move rate: %s", state > 0 ? "a copy that is behind may go faster than the game's 1.15" : "the game's 1.15 stays the most (another build)");
    }
    if (state < 0 || !id) return false;
    __try {
        uint8_t* c = reinterpret_cast<Component>(base + kComponent)(id);
        if (!c || c[kOn] != 1) return false;  // the native has just set it
        *reinterpret_cast<float*>(c + kRate) = rate;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        state = -1;
        logf("move rate: off after a fault");
        return false;
    }
}

void set(Entity ped, float rate) {
    if (!std::isfinite(rate)) return;
    PED::SET_PED_MOVE_RATE_OVERRIDE(ped, std::clamp(rate, 0.0f, kGameMax));
    if (rate > kGameMax) write(pedId(ped), std::fmin(rate, 1.4f));
}

}  // namespace moverate
