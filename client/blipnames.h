// SIX M: every player's name on their marker on the map (blips.h makes the markers).
//
// The game takes a marker's name as the hash of one of its own texts (_SET_BLIP_LABEL_KEY), so a player's name needs a
// text of its own. The two functions that give the text for a hash are hooked: for the hashes kept here (kFirst + a
// slot) they answer with the player's name, for every other hash the game's own function runs as before.
//
// Found and proven in game by LuzLink (plugin/gxt_hook.cpp), Copyright (c) 2026 acuteflower, MIT: the two functions of
// build 1.0.2.1 and the label native. Changed: only our own hashes, no locks (the texts stay where they are for as
// long as the game runs), and both functions checked byte for byte first; any other build and nothing is touched.
//
// Included by vimp.cpp inside its namespace, before blips.h. MinHook is in third_party/minhook. Log lines: "blips:".
#pragma once

namespace blipnames {

constexpr uint64_t kSetLabel = 0xDDBB343E2839E45Eull;  // _SET_BLIP_LABEL_KEY(int blip, int textHash)
constexpr uint32_t kGetText = 0x15047C0, kLookup = 0x375D280;
constexpr uint8_t kGetTextIs[16] = {0x56, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xD3, 0x48, 0x89, 0xCE, 0xE8, 0xB0, 0xAB, 0x73, 0xFF};
constexpr uint8_t kLookupIs[16] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x45, 0x31, 0xC9, 0x31, 0xF6, 0xE8, 0x3F, 0xAE, 0xFF};
constexpr uint32_t kFirst = 0x7A4E0000, kSlots = 1024;
constexpr size_t kLen = 40;

using GetText = const char*(__fastcall*)(void* text, uint8_t emptyIfNone);
using Lookup = const char*(__fastcall*)(void* ctx, uint32_t hash, uint8_t flag);
GetText g_getText = nullptr;
Lookup g_lookup = nullptr;
char g_text[kSlots][kLen] = {};           // slot 0 stays empty; never freed: the game may hold on to a pointer
std::map<std::string, uint32_t> g_slotOf;  // a name keeps its slot, so a slot's text never changes
uint32_t g_used = 1;
int g_state = 0;  // 0 not tried, 1 on, -1 not here

const char* ours(uint32_t hash) {
    const uint32_t i = hash - kFirst;
    return i < kSlots && g_text[i][0] ? g_text[i] : nullptr;
}

const char* __fastcall onGetText(void* text, uint8_t emptyIfNone) {
    __try {
        if (text)
            if (const char* t = ours(*reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(text) + 0x28))) return t;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return g_getText(text, emptyIfNone);
}

const char* __fastcall onLookup(void* ctx, uint32_t hash, uint8_t flag) {
    if (const char* t = ours(hash)) return t;
    return g_lookup(ctx, hash, flag);
}

bool same(const uint8_t* at, const uint8_t* want, size_t n) {
    __try {
        return std::memcmp(at, want, n) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// larp 0.9 turns this one to its own code with a jump over its first bytes; ours then goes in front of that jump.
bool taken(const uint8_t* at) {
    __try {
        return at[0] == 0xE9 && std::memcmp(at + 5, kLookupIs + 5, sizeof kLookupIs - 5) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool ready() {
    if (g_state) return g_state > 0;
    g_state = -1;
    auto* base = static_cast<uint8_t*>(getGameBase());
    if (!base || !nativeExists(kSetLabel) || !same(base + kGetText, kGetTextIs, sizeof kGetTextIs) ||
        !(same(base + kLookup, kLookupIs, sizeof kLookupIs) || taken(base + kLookup))) {
        logf("blips: no names on the map: this game build's text code is not the one we know");
        return false;
    }
    const MH_STATUS init = MH_Initialize();
    void *a = base + kGetText, *b = base + kLookup;
    if ((init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) ||
        MH_CreateHook(a, reinterpret_cast<void*>(&onGetText), reinterpret_cast<void**>(&g_getText)) != MH_OK ||
        MH_CreateHook(b, reinterpret_cast<void*>(&onLookup), reinterpret_cast<void**>(&g_lookup)) != MH_OK ||
        MH_QueueEnableHook(a) != MH_OK || MH_QueueEnableHook(b) != MH_OK || MH_ApplyQueued() != MH_OK) {
        MH_DisableHook(a), MH_DisableHook(b);
        logf("blips: no names on the map: the game's text functions could not be hooked");
        return false;
    }
    g_state = 1;
    logf("blips: players' names go on their markers on the map");
    return true;
}

// Out of the game with us (before our code goes).
void stop() {
    if (g_state <= 0) return;
    auto* base = static_cast<uint8_t*>(getGameBase());
    MH_DisableHook(base + kGetText), MH_DisableHook(base + kLookup);
    g_state = -1;
}

// The text hash for a name; 0: none (no name, or more names than slots in one session).
uint32_t hashOf(const std::string& name) {
    if (name.empty()) return 0;
    auto it = g_slotOf.find(name);
    if (it != g_slotOf.end()) return kFirst + it->second;
    if (g_used >= kSlots) return 0;
    const uint32_t i = g_used++;
    size_t n = std::min(name.size(), kLen - 1);
    while (n < name.size() && n > 0 && (static_cast<uint8_t>(name[n]) & 0xC0) == 0x80) --n;  // whole UTF-8 letters
    std::memcpy(g_text[i] + 1, name.c_str() + 1, n ? n - 1 : 0);
    MemoryBarrier();
    g_text[i][0] = name[0];  // last: only now is the slot answered with
    g_slotOf.emplace(name, i);
    return kFirst + i;
}

bool guardedLabel(int blip, uint32_t hash) {
    __try {
        vh::invoke<void>(kSetLabel, blip, static_cast<int>(hash));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void put(int blip, const std::string& name) {
    if (!blip || !ready()) return;
    if (const uint32_t h = hashOf(name))
        if (!guardedLabel(blip, h)) {
            g_state = -1;
            logf("blips: naming a marker faulted: no more names on the map");
        }
}

}  // namespace blipnames
