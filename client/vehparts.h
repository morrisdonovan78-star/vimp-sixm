// SIX M: every part fitted on a vehicle, as it goes between games (NODE_VEHPARTS). No game here (wire_test.cpp checks
// it); the game side is vehsync.h.
//
// A vehicle's look went as one number, its preset (vehstate.h). That is enough for a car as the game made it. One built
// in a garage has a preset no other game knows: `veh look: vehicle 3: preset 0x33A36A69 refused after 3 tries`, 25 Dec,
// and a friend saw a plain car and, once at its wheel, had no nitro (it is a part too). So the list itself goes: each
// part's item hash, about 110 of them a car, in up to kChunks nodes, sent once and again when a part changes.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace vehparts {

// Free since anim.h 6 .. workoutmath.h 29. A client that does not know them ignores them, the server passes them on.
constexpr uint8_t NODE_VEHPARTS = 30;  // .. 33: one node a chunk
constexpr int kChunks = 4;
constexpr size_t kHead = 5, kPerChunk = 48;  // u32 sum of the whole list, u8 how many it has; then u32 each (197 of 200 bytes)
constexpr size_t kMax = kChunks * kPerChunk;

inline bool isNode(uint8_t node) { return node >= NODE_VEHPARTS && node < NODE_VEHPARTS + kChunks; }

// Sorted, each once, without the empty ones: the same parts are the same list in every game.
inline void tidy(std::vector<uint32_t>& p) {
    p.erase(std::remove_if(p.begin(), p.end(), [](uint32_t h) { return h == 0 || h == 0xFFFFFFFFu; }), p.end());
    std::sort(p.begin(), p.end());
    p.erase(std::unique(p.begin(), p.end()), p.end());
}

inline uint32_t sum(const std::vector<uint32_t>& p) {
    uint32_t h = 2166136261u;
    for (uint32_t v : p)
        for (int i = 0; i < 4; ++i) h = (h ^ ((v >> (8 * i)) & 0xFF)) * 16777619u;
    return h;
}

inline void put32(std::vector<uint8_t>& d, uint32_t v) {
    for (int i = 0; i < 4; ++i) d.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
inline uint32_t get32(const uint8_t* b) {
    return b[0] | static_cast<uint32_t>(b[1]) << 8 | static_cast<uint32_t>(b[2]) << 16 | static_cast<uint32_t>(b[3]) << 24;
}

// The nodes' data, one a chunk. Empty: nothing to say (no part, or more than fit: then the preset alone goes, as before).
inline std::vector<std::vector<uint8_t>> chunks(const std::vector<uint32_t>& tidied) {
    std::vector<std::vector<uint8_t>> out;
    if (tidied.empty() || tidied.size() > kMax) return out;
    const uint32_t s = sum(tidied);
    for (size_t at = 0; at < tidied.size(); at += kPerChunk) {
        std::vector<uint8_t> d;
        put32(d, s);
        d.push_back(static_cast<uint8_t>(tidied.size()));
        for (size_t i = at; i < tidied.size() && i < at + kPerChunk; ++i) put32(d, tidied[i]);
        out.push_back(std::move(d));
    }
    return out;
}

// Puts the chunks together again. They may come in any order, and those of an older list may still be among them.
struct Inbox {
    struct Chunk {
        uint32_t sum = 0;
        uint8_t total = 0;
        std::vector<uint32_t> items;
    };
    Chunk got[kChunks];

    // True: `out` is a whole list, all of its chunks of one sum.
    bool take(int chunk, const std::vector<uint8_t>& d, std::vector<uint32_t>& out) {
        if (chunk < 0 || chunk >= kChunks || d.size() < kHead + 4 || (d.size() - kHead) % 4) return false;
        Chunk& c = got[chunk];
        c.sum = get32(d.data());
        c.total = d[4];
        c.items.clear();
        for (size_t i = kHead; i + 4 <= d.size(); i += 4) c.items.push_back(get32(d.data() + i));
        std::vector<uint32_t> all;
        for (int i = 0; i < kChunks && all.size() < c.total; ++i) {
            if (got[i].sum != c.sum || got[i].total != c.total) return false;
            all.insert(all.end(), got[i].items.begin(), got[i].items.end());
        }
        if (all.size() != c.total || sum(all) != c.sum) return false;
        out = std::move(all);
        return true;
    }
};

// What a car with `have` lacks of `want`, and has beyond it. Both tidied.
struct Diff {
    std::vector<uint32_t> add, drop;
    bool none() const { return add.empty() && drop.empty(); }
};
inline Diff diff(const std::vector<uint32_t>& have, const std::vector<uint32_t>& want) {
    Diff d;
    std::set_difference(want.begin(), want.end(), have.begin(), have.end(), std::back_inserter(d.add));
    std::set_difference(have.begin(), have.end(), want.begin(), want.end(), std::back_inserter(d.drop));
    return d;
}

}  // namespace vehparts
