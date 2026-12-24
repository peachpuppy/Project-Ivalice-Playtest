#pragma once
// Change Equipment with the game's Help box open: which pieces of the 3D picture are the box, and which lie under it.
// The box covers the first two slots of the list. The game still lays them out under it, so that part of the picture can
// be drawn once more without the box (render_page_under_help in dev_geometry.cpp) and our card can show the whole list.
// A drawing is dear, so it is done only when the fingerprint of the covered pieces has changed.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace page_under_help {

// A piece's first and last column and row on the DS screen.
struct Place {
    int x0, y0, x1, y1;
};

struct Window {
    int x = 0, y = 0, columns = 0, rows = 0;
    bool is_open() const { return columns > 0 && rows > 0; }
    bool contains(int at_x, int at_y) const {
        return at_x >= x && at_x < x + columns && at_y >= y && at_y < y + rows;
    }
    bool touches(const Place& piece) const {
        return piece.x0 < x + columns && piece.x1 >= x && piece.y0 < y + rows && piece.y1 >= y;
    }
};

// The first two slots, as far as the box covers them. Our card takes nothing else from the second drawing.
constexpr Window covered_slots{122, 48, 134, 28};
// What is drawn: a little more, so that the seam can be compared with the game's own picture.
constexpr int seam = 6;
constexpr Window drawn_part{covered_slots.x - seam, covered_slots.y - seam, 256 - (covered_slots.x - seam),
                            covered_slots.rows + 2 * seam};

// Nothing else on the page lies as near as the box's letters and the box itself; the list begins at about 290,000.
constexpr int letter_depth = 1536, box_depth = 5632;

// A letter is a square of 16 columns and may reach past the window's edge, so only where a piece begins counts.
inline bool is_help_piece(const Place& piece, int depth, const Window& help) {
    return (depth == letter_depth || depth == box_depth) && help.is_open() && help.contains(piece.x0, piece.y0);
}

// One number for everything a drawing is made from. The same number means the same picture.
class Fingerprint {
public:
    uint64_t value = 0xcbf29ce484222325ull;

    void add(uint64_t word) {
        value = (value ^ word) * 0x100000001b3ull;
        value ^= value >> 32;
    }

    void add_bytes(const void* bytes, size_t count) {
        const uint8_t* from = static_cast<const uint8_t*>(bytes);
        for (; count >= 8; from += 8, count -= 8) {
            uint64_t word;
            std::memcpy(&word, from, 8);
            add(word);
        }
        for (; count; ++from, --count) {
            add(*from);
        }
    }
};

// The DS's texture formats: bits of a texel and bytes of the colours it can use. Format 5 (blocks of 4x4 texels) spreads
// its data over three places and is not read here.
struct TextureFormat {
    unsigned texel_bits, colour_bytes, colour_address_shift;
};
constexpr TextureFormat texture_formats[8] = {{0, 0, 0},  {8, 64, 4}, {2, 8, 3},  {4, 32, 4},
                                              {8, 512, 4}, {0, 0, 0}, {8, 16, 4}, {16, 0, 0}};
constexpr unsigned block_format = 5;
constexpr size_t texture_memory = 0x80000, colour_memory = 0x20000;

inline void add_texture(Fingerprint& print, uint32_t texture, uint32_t colours, const uint8_t* texels,
                        const uint8_t* palettes) {
    const TextureFormat& format = texture_formats[(texture >> 26) & 7u];
    const size_t width = size_t{8} << ((texture >> 20) & 7u), height = size_t{8} << ((texture >> 23) & 7u);
    // The two largest sizes in the richest formats need more than there is: 1024x1024 with 16 bits would be 2 MB.
    const size_t bytes = std::min(width * height * format.texel_bits / 8, texture_memory);
    const size_t address = (texture & 0xffffu) << 3;
    const size_t before_the_end = bytes < texture_memory - address ? bytes : texture_memory - address;
    print.add_bytes(texels + address, before_the_end);
    print.add_bytes(texels, bytes - before_the_end);

    const size_t colour_address = (size_t{colours & 0x1fffu} << format.colour_address_shift) % colour_memory;
    for (size_t i = 0; i < format.colour_bytes; ++i) {
        print.add(palettes[(colour_address + i) % colour_memory]);
    }
}

// Adds a piece of the polygon list with the texture it shows. False: this piece cannot be compared.
template<class Polygon>
bool add_piece(Fingerprint& print, const Polygon& piece, const uint8_t* texels, const uint8_t* palettes) {
    print.add(uint64_t{piece.Attr} << 32 | piece.TexParam);
    print.add(uint64_t{piece.TexPalette} << 32 | piece.NumVertices << 2 | piece.WBuffer << 1 | piece.Translucent);
    for (unsigned i = 0; i < piece.NumVertices; ++i) {
        const auto& corner = *piece.Vertices[i];
        print.add_bytes(corner.FinalPosition, sizeof corner.FinalPosition);
        print.add_bytes(corner.FinalColor, sizeof corner.FinalColor);
        print.add_bytes(corner.TexCoords, sizeof corner.TexCoords);
        print.add_bytes(&piece.FinalZ[i], sizeof piece.FinalZ[i]);
        print.add_bytes(&piece.FinalW[i], sizeof piece.FinalW[i]);
    }
    if (((piece.TexParam >> 26) & 7u) == block_format) {
        return false;
    }
    add_texture(print, piece.TexParam, piece.TexPalette, texels, palettes);
    return true;
}

} // namespace page_under_help
