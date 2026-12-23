// SIX M: the player's pocket money, for giving some to a friend (GetVimpWallet and AddVimpWallet of client scripts).
//
// Only by the game's own payments, so that its display, its limits and its save all know: an award pays out, a fee
// takes. Seen in 1.0.2.1: both go to and from the pocket (the green number), never the phone account; done about a
// frame later; a fee larger than what is there is refused whole; the pocket holds 20,000 and an award fills it only up
// to that, so more than fits is refused here.
//
// The request layouts are from the community's native documentation (rage.tools). Log lines: "cash:".
#pragma once

namespace storycash {

constexpr uint32_t kCash = 0x7C407083;  // currency_cash
constexpr int64_t kPocketHolds = 20000;

int inventory() {
    __try {
        return vh::invoke<int>(0x5C09919CEC2DCB5Dull, PLAYER::PLAYER_PED_ID());  // _INVENTORY_GET_INVENTORY_ID_FROM_PED
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int count(int inv) {
    __try {
        return vh::invoke<BOOL>(0x966C9177B27F5C85ull, inv)                                          // is it valid
                   ? vh::invoke<int>(0x0368842118780FA2ull, inv, static_cast<int>(kCash), TRUE)  // ..._ITEM_QUANTITY_WITH_ITEMID
                   : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// Script objects of our own: the handlers read only their type's hash at +0x10 and these fields.
struct Type {
    uint64_t pad[2] = {};
    uint64_t hash = 0;
    uint64_t more[14] = {};
};
int pay(int inv, int dollars) {
    static Type type, listType;
    type.hash = 0xC2C570759322BA5Bull;
    struct Item { uint32_t key; float value; uint32_t flag; };
    alignas(16) struct {
        const Type* type;
        uint32_t count, pad0, size, pad1;
        uint64_t pad2[2];
        Item item;  // so many dollars
        uint32_t pad3;
    } list = {&listType, 1, 0, sizeof(Item), 0, {}, {0x64C35A35, static_cast<float>(dollars), 0}, 0};
    static_assert(offsetof(decltype(list), item) == 0x28);
    alignas(16) struct {
        const Type* type;
        uint32_t reason, zero, currency, award;
        const void* modifiers;
        const void* values;
    } what = {&type, 0x43B7248B /* awards */, 0, 0, 0x4E18E5E7 /* dollars */, &list, nullptr};
    __try {
        return vh::invoke<int>(0xD164F9540BA81328ull, inv, &what);  // _INVENTORY_GRANT_AWARD
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int charge(int inv, int dollars) {
    static Type type;
    type.hash = 0x23D1470118D0F6ADull;
    alignas(16) struct {
        const Type* type;
        uint32_t reason, zero, currency, item;
        int32_t count;
        uint32_t how;
        const void* list;
    } what = {&type, 0x931119C0 /* given */, 0, 0x69E6CD7E /* cash */, 0x8F09CCF8 /* a fee of 1 */, dollars, 0x039094F0, nullptr};
    __try {
        return vh::invoke<int>(0xC18C6FA3D796192Aull, inv, &what);  // _INVENTORY_SPEND_ITEM
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

bool pocket(int64_t& now) {
    const int n = count(inventory());
    now = n;
    return n >= 0;
}
// Asks for AMOUNT more (or less, below zero). True: asked; it is there when pocket() says so, about a frame later.
bool add(int64_t amount) {
    int64_t have = 0;
    if (!amount || amount > kPocketHolds || amount < -kPocketHolds || !pocket(have)) return false;
    if (have + amount < 0 || have + amount > kPocketHolds) return false;
    const int inv = inventory(), n = static_cast<int>(amount), id = n > 0 ? pay(inv, n) : charge(inv, -n);
    logf("cash: %lld in the pocket, %+d asked (%d)", have, n, id);
    return id != 0 && id != -1;
}

}  // namespace storycash
