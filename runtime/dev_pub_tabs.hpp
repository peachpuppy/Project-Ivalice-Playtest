#pragma once
// The tabs over the Pub's quest lists: "New", "Recent" and "Other" of Quest Roster, "Accepted" and "Dispatched" of
// Current Quests, with the arrow at each end. They are copied from the bar on the DS lower screen. Until that bar has
// come in they are written here, so our board never comes in without them.
#include <array>
#include <string>

#include "dev_message_text.hpp"
#include "dev_pub_drawing.hpp"
#include "dev_pub_memory.hpp"

namespace viewer_pub_cards {

// The tab bar is a little see-through: its reds change with the room behind it, and are no part of the words and
// arrows.
inline bool is_bar_ground(uint32_t pixel) {
    const uint32_t red = pixel >> 16 & 255;
    const uint32_t green = pixel >> 8 & 255;
    const uint32_t blue = pixel & 255;
    return pixel == outside ||
           (red >= 0x60 && red < 0x9c && green >= 0x24 && green < 0x54 && blue >= 0x18 && blue < 0x3c);
}

// The words of the open list's tabs, from the texts that the game has loaded, and which of them is lit.
struct TabWords {
    std::array<std::string, 3> words{}; // in the game's font codes; empty: no such tab, or its text is not loaded
    int lit = -1; // -1: not known
};

// The Pub's texts: "New", "Recent" and "Other" of Quest Roster, then "Accepted" and "Dispatched" of Current Quests.
constexpr int pub_texts = 17;
constexpr int first_roster_tab = 6;
constexpr int first_current_tab = 9;

inline TabWords read_tab_words(const uint8_t* ram, const Board& board) {
    TabWords tabs;
    tabs.lit = board.tab;
    if (board.list == QuestList::none || board.tab < 0) {
        return tabs;
    }
    const viewer_shop::Ram memory{ram};
    const uint32_t texts = viewer_message::group_data(memory, pub_texts);
    const bool is_current = board.list == QuestList::current;
    const int first = is_current ? first_current_tab : first_roster_tab;
    const int tab_count = is_current ? 2 : 3;
    if (!texts || first + tab_count > memory.u16(texts)) {
        return tabs;
    }
    constexpr uint32_t longest_word = 24;
    for (int i = 0; i < tab_count; ++i) {
        const uint32_t entry = texts + 2 + 10u * static_cast<uint32_t>(first + i);
        const uint32_t length = memory.u32(entry);
        const uint32_t text = texts + memory.u32(entry + 4);
        if (length > longest_word || !memory.ok(text, length)) {
            continue;
        }
        std::string& word = tabs.words[static_cast<size_t>(i)];
        for (uint32_t k = 0; k < length && memory.u8(text + k); ++k) {
            word += static_cast<char>(memory.u8(text + k));
        }
    }
    return tabs;
}

// The arrow with the control pad at the left end of the bar, newly drawn in the shape and the place that the game's has
// while it moves to and fro. The one at the right end is its mirror picture. `put` takes a column and a row of the
// piece, which begins at DS column 2.
template <class Put>
inline void draw_tab_arrow(Put put) {
    constexpr uint32_t outline = 0x000000, light = 0xffffef, middle = 0x455545, pressed = 0xf76524;
    constexpr uint32_t gold = 0xe7a634, shine = 0xffcf55, shade = 0xae5d14;
    const auto box = [&](int x, int y, int w, int h, uint32_t colour) {
        for (int row = y; row < y + h; ++row) {
            for (int column = x; column < x + w; ++column) {
                put(column, row, colour);
            }
        }
    };
    constexpr int back = 5; // the arrow's straight side; its point is seven rows below the top
    for (int y = 1; y <= 14; ++y) {
        const bool is_upper_half = y <= 7;
        const int edge = is_upper_half ? 4 - y : y - 11;
        box(edge, y, back - edge, 1, gold);
        put(edge, y, outline);
        if (is_upper_half) {
            put(edge + 1, y, shine);
        } else {
            put(edge - 1, y, outline);
            put(edge + 1, y, shade);
        }
        put(back, y, outline);
    }
    box(3, 1, 3, 1, outline);
    box(3, 13, 2, 1, shade);
    box(2, 14, 4, 1, outline);

    box(7, 0, 5, 14, outline); // the control pad
    box(3, 4, 13, 6, outline);
    box(8, 1, 3, 11, light);
    box(4, 5, 11, 3, light);
    box(4, 5, 3, 3, pressed);
    box(7, 5, 1, 3, gold);
    box(8, 5, 3, 3, middle);
}

// Words and arrows of the tab bar at their settled places on the board. On the DS the bar comes down over the screen's
// upper edge, the words 10 rows and the arrows 7 rows below its own. Words and arrows come in the same picture, the
// first one with whole words. Up to three rows are missing at the top of the arrows there, on the DS as well: an arrow
// that was read whole before stays whole. A piece stays as it was read until the next time.
//
// Our board is in the picture before the first of these words is on the DS screen. Until then they are written here:
// write() puts the game's own words, in its font and at the places the bar has them, on the board that comes in.
//
// The game's arrows move to and fro, and the bar comes to rest while they are anywhere on their way. So the arrows of
// the board that came in stand still until the game's are in the very same place, and move with them from there.
struct Tabs {
    struct Piece {
        Rect ds_place;
        int x; // the column on our card
        int first_ink_row;
        int word;      // which tab's name stands here; -1: an arrow, or nothing
        int word_ds_x; // where the first letter's cell begins on the DS
    };

    static constexpr int first_word_row = 10; // the bar's first row with words on the DS
    static constexpr int card_y = 36;         // where the pieces stand on our card
    using Pieces = std::array<Piece, 5>;
    static constexpr Pieces roster_pieces{{{{2, 7, 19, 15}, 18, 7, -1, 0},
                                           {{24, 7, 46, 15}, 43, 10, 0, 24},
                                           {{86, 7, 44, 15}, 93, 10, 1, 86},
                                           {{150, 7, 50, 15}, 151, 10, 2, 150},
                                           {{235, 7, 19, 15}, 205, 7, -1, 0}}};
    // Current Quests has two tabs with longer words: the arrows are the same, and one place is empty.
    static constexpr Pieces current_pieces{{{{2, 7, 19, 15}, 18, 7, -1, 0},
                                            {{24, 7, 46, 15}, 43, 10, 0, 24},
                                            {{0, 0, 0, 0}, 0, 10, -1, 0},
                                            {{148, 7, 64, 15}, 138, 10, 1, 150},
                                            {{235, 7, 19, 15}, 205, 7, -1, 0}}};
    const Pieces* pieces = &roster_pieces;
    Canvas layer;
    std::array<bool, 5> was_read{};
    // Read with all its rows, also on an earlier visit (arrows only).
    std::array<bool, 5> was_read_whole{};
    std::array<bool, 5> is_waiting{}; // an arrow that stands still until the game's looks the same
    int waited = 0;
    int lit = 0;

    bool is_written = false; // by write(), so nothing has to be read while the bar is moving

    void forget() {
        was_read = {};
        is_written = false;
        is_waiting = {};
        waited = 0;
    }

    void use(bool is_current) {
        const Pieces* wanted = is_current ? &current_pieces : &roster_pieces;
        if (pieces != wanted) {
            pieces = wanted;
            forget();
        }
    }

    void write(const viewer_law::Font* font, const TabWords& tabs) {
        const bool is_there = was_read[1] && lit == tabs.lit;
        lit = tabs.lit;
        if (is_there || !font || !font->ok() || tabs.words[0].empty()) {
            return;
        }
        make_layer();
        is_written = true;
        for (size_t i = 0; i < pieces->size(); ++i) {
            const auto& piece = (*pieces)[i];
            const bool is_new = !was_read[i];
            was_read[i] = true;
            if (piece.word >= 0) {
                clear_piece(piece);
                write_word(*font, piece, tabs.words[static_cast<size_t>(piece.word)], piece.word == tabs.lit);
                continue;
            }
            const bool is_arrow = piece.ds_place.w > 0;
            is_waiting[i] = is_arrow && (is_new || is_waiting[i]);
            if (!is_arrow || was_read_whole[i]) {
                continue; // the arrow of an earlier visit is still there, and it is the same for every list
            }
            clear_piece(piece);
            const bool points_right = i > 0;
            draw_tab_arrow([&](int x, int y, uint32_t colour) {
                put(piece, points_right ? piece.ds_place.w - 1 - x : x, y, colour);
            });
            was_read_whole[i] = true;
        }
    }

    void read(const DsPicture& ds, Offset bar) {
        if (!bar.on || bar.dx || bar.dy < -first_word_row) {
            return;
        }
        // On the way the DS's words can stand a row higher or lower in the bar than at rest.
        if (is_written && !bar.rest()) {
            return;
        }
        make_layer();
        constexpr int longest_wait = 90; // pictures; the arrows need fewer for their way there and back
        waited = std::min(waited + 1, longest_wait);
        for (size_t i = 0; i < pieces->size(); ++i) {
            const auto& piece = (*pieces)[i];
            is_waiting[i] = is_waiting[i] && waited < longest_wait && !looks_the_same(ds, piece);
            if (is_waiting[i]) {
                continue;
            }
            was_read[i] = true;
            const bool has_all_rows = piece.first_ink_row + bar.dy >= 0;
            if (!has_all_rows && was_read_whole[i]) {
                continue;
            }
            if (piece.first_ink_row < first_word_row) {
                was_read_whole[i] = has_all_rows;
            }
            clear_piece(piece);
            const Rect source{piece.ds_place.x, piece.ds_place.y + bar.dy, piece.ds_place.w, piece.ds_place.h};
            copy_pixels(ds, layer, source, piece.x, card_y, [](uint32_t pixel) { return !is_bar_ground(pixel); });
        }
    }

    void draw(Canvas& canvas, int down_by) const {
        for (size_t i = 0; i < pieces->size(); ++i) {
            if (was_read[i]) {
                draw_piece(canvas, (*pieces)[i], down_by);
            }
        }
    }

private:
    void make_layer() {
        if (layer.empty()) {
            layer.assign(static_cast<size_t>(width) * height, clear);
        }
    }

    // Does the piece on the DS, whose bar is at rest, look like the one on our layer?
    bool looks_the_same(const DsPicture& ds, const Piece& piece) const {
        for (int y = 0; y < piece.ds_place.h; ++y) {
            for (int x = 0; x < piece.ds_place.w; ++x) {
                const uint32_t pixel = ds.at(piece.ds_place.x + x, piece.ds_place.y + y);
                const uint32_t ours = layer[static_cast<size_t>(card_y + y) * width + piece.x + x];
                if ((is_bar_ground(pixel) ? clear : pixel) != ours) {
                    return false;
                }
            }
        }
        return true;
    }

    void clear_piece(const Piece& piece) {
        fill_rect(layer, piece.x, card_y, piece.ds_place.w, piece.ds_place.h, clear);
    }

    // A pixel of a piece; what lies beyond its edges is left out, as the DS leaves out what is beyond the screen's.
    void put(const Piece& piece, int x, int y, uint32_t colour) {
        if (x >= 0 && y >= 0 && x < piece.ds_place.w && y < piece.ds_place.h) {
            layer[static_cast<size_t>(card_y + y) * width + piece.x + x] = colour;
        }
    }

    void write_word(const viewer_law::Font& font, const Piece& piece, const std::string& word, bool is_lit) {
        const uint32_t outline = is_lit ? 0x3c1c1c : 0x1c0c0c;
        const uint32_t ink = is_lit ? 0xdfd7cf : 0x6d6965;
        for (int layer_of_letters = 1; layer_of_letters <= 3; ++layer_of_letters) {
            int letter_x = piece.word_ds_x - piece.ds_place.x;
            for (const char letter : word) {
                const int glyph = static_cast<unsigned char>(letter) - 1;
                for (int y = 0; y < 16; ++y) {
                    for (int x = 0; x < 16; ++x) {
                        if (font.level(glyph, x, y) == layer_of_letters) {
                            put(piece, letter_x + x, y, layer_of_letters == 3 ? ink : outline);
                        }
                    }
                }
                letter_x += font.advance(glyph);
            }
        }
    }

    void draw_piece(Canvas& canvas, const Piece& piece, int down_by) const {
        for (int y = card_y; y < card_y + piece.ds_place.h; ++y) {
            if (y + down_by < 0 || y + down_by >= height) {
                continue;
            }
            for (int x = piece.x; x < piece.x + piece.ds_place.w; ++x) {
                const uint32_t pixel = layer[static_cast<size_t>(y) * width + x];
                if (pixel != clear) {
                    canvas[static_cast<size_t>(y + down_by) * width + x] = pixel;
                }
            }
        }
    }
};

} // namespace viewer_pub_cards
