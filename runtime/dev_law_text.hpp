#pragma once
// The game's text bytes as the characters our panels use, and those as letters of the game's font.
#include <cstddef>
#include <cstdint>

#include "dev_window_shop.hpp"

namespace viewer_law {

using viewer_shop::Ram;

// Panel characters beyond ASCII: arrows and comparison signs as control bytes,
// inline element icons as 0x10 + element (1 fire .. 8 dark, the shop's order).
constexpr char ch_up = viewer_shop::symbol_up;
constexpr char ch_down = viewer_shop::symbol_down;
constexpr char ch_le = viewer_shop::symbol_le;
constexpr char ch_ge = viewer_shop::symbol_ge;

// Game text bytes -> panel characters. CB nn = inline icon (1x = element x),
// C0 = new line (a space here), other C1+ codes take one argument byte.
inline void decode(const Ram& ram, uint32_t charset, const uint8_t* text, size_t length, char* out, int capacity) {
    int count = 0;
    for (size_t i = 0; i < length && count < capacity - 1; ++i) {
        const uint8_t code = text[i];
        if (!code) {
            break;
        }
        if (code >= 0xC0) {
            const uint8_t argument = i + 1 < length ? text[i + 1] : 0;
            ++i;
            if (code == 0xC0) {
                out[count++] = ' ';
            } else if (code == 0xCB && argument >= 0x11 && argument <= 0x18) {
                out[count++] = static_cast<char>(argument); // icon 0x11..0x18 = element 1..8
            }
            continue;
        }
        out[count++] = viewer_shop::charset_char(ram, charset, code);
    }
    while (count > 0 && out[count - 1] == ' ') {
        --count;
    }
    out[count] = 0;
}

inline bool is_icon(char letter) {
    return letter >= 0x11 && letter <= 0x18;
}

// A panel character in the game's font (which has the percent sign and the angle brackets only in their wide form).
inline uint32_t codepoint(char letter) {
    const uint8_t byte = static_cast<uint8_t>(letter);
    for (const viewer_shop::PanelByte& known : viewer_shop::panel_bytes) {
        if (known.byte == byte) {
            return known.cp;
        }
    }
    return byte;
}

} // namespace viewer_law
