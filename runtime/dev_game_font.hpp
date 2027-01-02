#pragma once
// The game's own text font, for everything we draw in the game's letters. It comes from the private file with the
// player's assets (dev_widescreen_assets.hpp).
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace viewer_law {

// Sections 'FNTI' / 'FNTC' / 'FNTW' of the file, made from the player's cartridge at Setup; layout in
// tools/make_widescreen_assets.py. 16-row cells, 2 bits per pixel: 1 outline, 2 shadow, 3 ink. The law header's text is
// this font (fitted pixel for pixel).
struct Font {
    std::vector<uint8_t> image;
    std::vector<uint8_t> width;
    std::vector<uint32_t> chars;

    bool ok() const { return !chars.empty(); }

    unsigned read_u32(size_t offset) const {
        return offset + 4 <= image.size()
                   ? static_cast<unsigned>(image[offset] | image[offset + 1] << 8 | image[offset + 2] << 16 |
                                           static_cast<unsigned>(image[offset + 3]) << 24)
                   : 0u;
    }

    void clear() {
        image.clear();
        width.clear();
        chars.clear();
    }

    // The three sections of the file. False, and no font: they do not fit together.
    bool set(const uint8_t* glyph_data, size_t glyph_size, const uint8_t* letter_list, size_t letter_list_size,
             const uint8_t* width_data, size_t width_size) {
        clear();
        if (!glyph_data || !letter_list || !width_data || glyph_size < 2 || width_size < 2 || letter_list_size < 3) {
            return false;
        }
        const unsigned count = static_cast<unsigned>(glyph_data[0] | glyph_data[1] << 8);
        if (!count || glyph_size < 2 + 4u * count || width_size < 2u + count) {
            return false;
        }
        std::vector<uint32_t> letters;
        if (!read_letter_list(letter_list, letter_list_size, letters) || letters.size() < count) {
            return false;
        }
        image.assign(glyph_data, glyph_data + glyph_size);
        width.assign(width_data + 2, width_data + 2 + count);
        letters.resize(count);
        chars = std::move(letters);
        if (!has_every_glyph()) {
            clear();
            return false;
        }
        return true;
    }

    int index(uint32_t letter) const {
        for (size_t i = 0; i < chars.size(); ++i) {
            if (chars[i] == letter) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int advance(int glyph) const {
        return glyph >= 0 && glyph < static_cast<int>(width.size()) ? width[static_cast<size_t>(glyph)] : 0;
    }

    // Pixel level (0 none, 1 outline, 2 shadow, 3 ink) of this glyph at (x, y) in its 16x16 cell.
    int level(int glyph, int x, int y) const {
        if (glyph < 0 || glyph >= static_cast<int>(chars.size()) || x < 0 || x >= 16 || y < 0) {
            return 0;
        }
        const unsigned offset = read_u32(2 + 4u * static_cast<unsigned>(glyph));
        const unsigned top = image[offset + 1] >> 4;
        const unsigned rows = (image[offset] - 4u) / 4u;
        if (static_cast<unsigned>(y) < top || static_cast<unsigned>(y) >= top + rows) {
            return 0;
        }
        return static_cast<int>(read_u32(offset + 4 + 4 * (static_cast<unsigned>(y) - top)) >> (2 * x)) & 3;
    }

private:
    // The letters of the font in its order, as UTF-8 text of up to three bytes for a letter.
    static bool read_letter_list(const uint8_t* text, size_t size, std::vector<uint32_t>& letters) {
        const bool has_byte_order_mark = text[0] == 0xEF && text[1] == 0xBB && text[2] == 0xBF;
        for (size_t at = has_byte_order_mark ? 3 : 0; at < size;) {
            const uint8_t first_byte = text[at];
            const size_t byte_count = first_byte < 0x80         ? 1
                                      : (first_byte >> 5) == 6  ? 2
                                      : (first_byte >> 4) == 14 ? 3
                                                                : 0;
            if (!byte_count || at + byte_count > size) {
                return false;
            }
            uint32_t letter = byte_count == 1 ? first_byte : byte_count == 2 ? first_byte & 0x1Fu : first_byte & 0x0Fu;
            for (size_t i = 1; i < byte_count; ++i) {
                letter = letter << 6 | (text[at + i] & 0x3Fu);
            }
            letters.push_back(letter);
            at += byte_count;
        }
        return true;
    }

    // Is every glyph the list at the beginning names inside the image?
    bool has_every_glyph() const {
        for (unsigned i = 0; i < chars.size(); ++i) {
            const size_t offset = read_u32(2 + 4u * i);
            if (offset + 4 > image.size() || offset + image[offset] > image.size() || image[offset] < 4) {
                return false;
            }
        }
        return true;
    }
};

} // namespace viewer_law
