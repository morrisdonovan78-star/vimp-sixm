// A game function's first 16 bytes against the dump's, with no game: headcheck_test.exe.
#pragma once
#include <cstdint>
#include <cstring>

namespace headcheck {

// SIX M: the function as the layer hooked it. larp puts a jump (E9 rel32) over the first instructions of some of the
// game's functions, int 3 or nop up to the next whole one, and the rest stays. The game itself calls it that way, so
// we may too. The check only knew the untouched bytes, and clothes and steering were off in every game.
// true: a jump, only padding after it, then at least 3 bytes that are the dump's.
inline bool hooked(const uint8_t now[16], const uint8_t dump[16]) {
    if (now[0] != 0xE9 || dump[0] == 0xE9) return false;
    int k = 5;
    while (k < 16 && (now[k] == 0xCC || now[k] == 0x90)) ++k;
    return k <= 13 && std::memcmp(now + k, dump + k, static_cast<size_t>(16 - k)) == 0;
}

}  // namespace headcheck
