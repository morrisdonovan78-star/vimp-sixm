// SIX M: the phone in a player's hand (L10). While our player looks at a phone, the game's own or one of the SIX M
// pages that open from it, our NODE_ACTIVITY says so (kind 2, pedactivity.h); every other game gives its copy the
// game's own phone to hold and look at. Not in a vehicle, with a gun out, or down. vimp.log: "phonehand:" lines.
//
// _CREATE_MOBILE_PHONE_FOR_PED with what the game's scripts leave on our own ped when d-pad up opens the phone
// (1.0.2.1): state 9, model 0x69B198F4. Our own ped gets none: the game's scripts put it away again within seconds.
#pragma once

namespace phonehand {

constexpr uint64_t kCreate = 0x2EFDEBB5CEDC5AA1ull;   // _CREATE_MOBILE_PHONE_FOR_PED(ped, bool, state, float, bool, model, bool)
constexpr uint64_t kDestroy = 0x90BBF18029130F9Dull;  // _DESTROY_MOBILE_PHONE_FOR_PED(ped, bool, bool)
constexpr uint32_t kModel = 0x69B198F4u;
constexpr int kLooking = 9;

struct Hand {
    bool held = false;
    uint64_t askedAt = 0;
};
std::unordered_map<uint16_t, Hand> g_hands;
bool g_broken = false;
uint64_t g_at = 0;
uint32_t g_said = 0;

bool guardedCreate(Ped p) {
    __try {
        vh::invoke<void>(kCreate, p, FALSE, kLooking, 2000.0f, FALSE, kModel, FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedDestroy(Ped p) {
    __try {
        vh::invoke<void>(kDestroy, p, FALSE, FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void step(uint64_t now) {
    if (g_broken || now - g_at < 200) return;
    g_at = now;
    for (auto it = g_hands.begin(); it != g_hands.end();) it = g_remotes.count(it->first) ? std::next(it) : g_hands.erase(it);
    for (auto& [id, rm] : g_remotes) {
        if (rm.kind != ENTITY_PLAYER) continue;
        const bool wants = pedactivity::onPhone(id);
        auto h = g_hands.find(id);
        if (!wants && h == g_hands.end()) continue;
        if (!rm.spawned || !rm.ped.valid() || !ENTITY::DOES_ENTITY_EXIST(rm.ped)) {
            if (h != g_hands.end()) g_hands.erase(h);  // the next copy starts with empty hands
            continue;
        }
        Hand& hand = g_hands[id];
        const bool can = wants && !rm.vehNet && !rm.dead && !rm.aiming && arm::normalize(rm.weapon) == 0 && pedOrdersOk(rm.ped);
        const bool has = PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(rm.ped, FALSE) != 0;
        if (can && !has && now - hand.askedAt > 1500) {
            hand.askedAt = now;
            if (!hand.held && g_said++ < 40) logf("phonehand: player %u (%s) looks at the phone: given to the copy", id, rm.name.c_str());
            hand.held = true;
            if (!guardedCreate(rm.ped)) g_broken = true;
        } else if (!can && hand.held) {
            if (g_said++ < 40) logf("phonehand: player %u (%s): the phone is put away", id, rm.name.c_str());
            if (has && !guardedDestroy(rm.ped)) g_broken = true;
            hand.held = false;
        }
        if (!wants && !hand.held) g_hands.erase(id);
        if (g_broken) {
            logf("phonehand: off: the game's phone call failed (guarded)");
            return;
        }
    }
}

}  // namespace phonehand
