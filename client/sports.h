// SIX M: balls and what is played with (basketball, volleyball, footballs, the flying disc, the racket). They are weapon
// items, but this build's GET_CURRENT_PED_WEAPON says "nothing" while one is in hand: other games showed empty hands,
// and a throw was sent as one with fists. Which one it is, is read from the object in the hand (measured in game,
// 1.0.2.1: item and model of each, given and drawn one after the other).
// Included by vimp.cpp inside its namespace, before weaponsync.h.
#pragma once
namespace sports {
struct Thing {
    uint32_t item;
    uint64_t model;
    bool thrown;  // it leaves the hand, and whoever is there can take it
};
constexpr Thing kThings[] = {
    {0x665A20B5u, 0x70B94FF95D5EF213ull, true},   // basketball
    {0xC35C9BF1u, 0xFDC1F0FEA0040BD2ull, true},   // volleyball
    {0x300AEA9Fu, 0x3CF78DE81FCC6496ull, true},   // american football
    {0xB77A8708u, 0x13968B24889E6353ull, true},   //   egg
    {0x9BFBEA47u, 0xC070638079135086ull, true},   //   mini
    {0x48281305u, 0x09988C074D0943B4ull, true},   // flying disc
    {0x7B806ACEu, 0x45B51F114EA5ED55ull, false},  // tennis racket
};
inline const Thing* ofModel(uint64_t model) {
    for (const Thing& t : kThings)
        if (t.model == model) return &t;
    return nullptr;
}
inline const Thing* ofItem(uint32_t item) {
    for (const Thing& t : kThings)
        if (t.item == item) return &t;
    return nullptr;
}
inline bool guardedInHand(Ped p, Entity& out) {
    // Not GET_WEAPON_OBJECT_FROM_PED (0x4BFA2EE339598764): that one takes it out of the hand. Asked every frame, nothing
    // could be drawn any more while a thrown ball lay about (2026-12-23).
    __try { out = vh::invoke<Entity>(0x650F4A03C4C6F56Cull, p, 0); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }  // GET_CURRENT_PED_WEAPON_ENTITY_INDEX
}
// The one in p's hand, as its item (0: none of these).
inline uint32_t inHand(Ped p) {
    static bool broken = false;
    Entity e{};
    if (broken || !p.valid()) return 0;
    if (!guardedInHand(p, e)) {
        broken = true;
        return 0;
    }
    if (!e.valid() || !ENTITY::DOES_ENTITY_EXIST(e)) return 0;
    const Thing* t = ofModel(modelKeyOf(e));
    return t ? t->item : 0;
}

// Close enough to take a ball: beside it, from the ground to over the head (`me` is the middle of the body).
inline bool inReach(const float me[3], const float ball[3]) {
    const float dx = ball[0] - me[0], dy = ball[1] - me[1], dz = ball[2] - me[2];
    return dx * dx + dy * dy < 1.1f * 1.1f && dz > -1.4f && dz < 1.3f;
}
}  // namespace sports
