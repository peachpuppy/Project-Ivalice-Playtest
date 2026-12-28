// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The Config page of the System menu in 16:9: its help box spans the wide frame, and the help text runs over the new
// width. The rules are in dev_ui_system.hpp.
#pragma once

#include "GPU3D.h"
#include "dev_geometry_pieces.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_system.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace dev_geometry {

inline unsigned config_frames; // pictures whose help box was laid out anew

// ---- The boxes

constexpr int box_corner_size = 6;
constexpr unsigned pieces_of_a_box = 9; // corners, sides and the middle

// Pieces cut from one picture at one depth. The game draws a box of nine such pieces.
struct BoxPieces {
    uint32_t texture = 0;
    uint32_t palette = 0;
    int32_t depth = 0;
    dev_ui_system::Box box{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    unsigned count = 0;
    bool has_corner = false;

    bool has_drawn(const melonDS::Polygon& piece) const {
        return texture == piece.TexParam && palette == piece.TexPalette && depth == nearest_depth(piece);
    }

    bool is_box() const {
        return count == pieces_of_a_box && has_corner;
    }

    bool looks_like(const BoxPieces& other) const {
        return texture == other.texture && palette == other.palette;
    }

    void add(const dev_ui::Card& card) {
        box.x0 = std::min(box.x0, card.x0);
        box.y0 = std::min(box.y0, card.y0);
        box.x1 = std::max(box.x1, card.x1);
        box.y1 = std::max(box.y1, card.y1);
        ++count;
        has_corner |= dev_ui::width_of(card) == box_corner_size && dev_ui::height_of(card) == box_corner_size;
    }
};

struct BoxList {
    std::array<BoxPieces, 64> boxes;
    unsigned count = 0;

    // The box that this piece belongs to, a new one if it is the first piece of it. Null when there are too many.
    BoxPieces* box_of(const melonDS::Polygon& piece, int32_t depth) {
        for (unsigned i = 0; i < count; ++i) {
            const BoxPieces& box = boxes[i];
            if (box.texture == piece.TexParam && box.palette == piece.TexPalette && box.depth == depth) {
                return &boxes[i];
            }
        }
        if (count == boxes.size()) {
            return nullptr;
        }
        boxes[count] = BoxPieces{piece.TexParam, piece.TexPalette, depth};
        return &boxes[count++];
    }
};

inline void read_boxes(const melonDS::GPU3D& gpu, int extra, BoxList& list) {
    list.count = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        const bool has_texture = ((piece->TexParam >> 26) & 7u) != 0;
        if (piece->Degenerate || piece->NumVertices != 4 || piece->PerspectiveProjection || !has_texture) {
            continue;
        }
        const int32_t depth = nearest_depth(*piece);
        if (depth >= ui_layer_depth) {
            continue;
        }
        if (BoxPieces* box = list.box_of(*piece, depth)) {
            box->add(card_of(piece, extra));
        }
    }
}

// The help box is known by the CONFIG MENU box above it, which is drawn from the same picture.
inline const BoxPieces* find_help_box(const BoxList& list) {
    for (unsigned i = 0; i < list.count; ++i) {
        const BoxPieces& help = list.boxes[i];
        if (!help.is_box() || !dev_ui_system::help_box(help.box)) {
            continue;
        }
        for (unsigned j = 0; j < list.count; ++j) {
            const BoxPieces& menu = list.boxes[j];
            if (j != i && menu.is_box() && menu.looks_like(help) && dev_ui_system::config_page(help.box, menu.box)) {
                return &help;
            }
        }
    }
    return nullptr;
}

// The left pieces go to the new left end, the right ones to the new right end, and those between are drawn out.
inline void widen_help_box(melonDS::GPU3D& gpu, int extra, const BoxPieces& help, const dev_ui_system::Box& new_box) {
    const int old_left = help.box.x0 + extra;
    const int old_right = help.box.x1 + 1 + extra;
    const int new_left = new_box.x0 + extra;
    const int new_right = new_box.x1 + 1 + extra;
    const auto new_column = [&](int x) {
        const bool is_left_piece = x == old_left || x == old_left + box_corner_size;
        const bool is_right_piece = x == old_right || x == old_right - box_corner_size;
        return is_left_piece ? x - old_left + new_left : is_right_piece ? x - old_right + new_right : x;
    };
    MovedCorners<64> moved;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || !help.has_drawn(*piece)) {
            continue;
        }
        for (unsigned corner = 0; corner < 4; ++corner) {
            melonDS::Vertex& vertex = *piece->Vertices[corner];
            if (moved.is_first_time(&vertex)) {
                set_corner_column(vertex, new_column(vertex.FinalPosition[0]));
            }
        }
        update_end_columns(*piece);
    }
}

// ---- The text

constexpr int max_help_items = 192;

// Letters and small pictures such as the + pad, each in a cell of 16 by 16.
struct HelpText {
    std::array<melonDS::Polygon*, max_help_items> pieces;
    std::array<dev_ui_system::Item, max_help_items> items;
    std::array<bool, max_help_items> is_letter;
    std::array<std::array<int, 2>, max_help_items> places; // the new corner of each cell
    int count = 0;

    void sort() {
        sort_for_reading(items, count, [this](size_t a, size_t b) {
            std::swap(items[a], items[b]);
            std::swap(pieces[a], pieces[b]);
            std::swap(is_letter[a], is_letter[b]);
        });
    }

    bool ends_row(int i) const {
        return i + 1 == count || items[static_cast<size_t>(i + 1)].y != items[static_cast<size_t>(i)].y;
    }

    void move_to_places(int extra) const {
        for (int i = 0; i < count; ++i) {
            const size_t at = static_cast<size_t>(i);
            place_letter(pieces[at], places[at][0], places[at][1], extra);
        }
    }
};

// False: something else is in the box, so the page stays as the game draws it.
inline bool read_help_text(const melonDS::GPU3D& gpu, int extra, const BoxPieces& help, TextureCopy& texture,
                           HelpText& text) {
    text.count = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons && text.count < max_help_items; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || nearest_depth(*piece) >= help.depth) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (!dev_ui_system::help_piece(help.box, {card.x0, card.y0, card.x1, card.y1})) {
            continue;
        }
        if (dev_ui::width_of(card) != dev_ui::letter_side || dev_ui::height_of(card) != dev_ui::letter_side) {
            return false;
        }
        const bool is_letter = is_letter_cell(piece, card);
        const bool is_blank = is_letter && is_blank_letter(piece, texture.read());
        const int width_at_row_end = is_letter ? 0 : dev_ui::letter_side; // a letter's is measured later
        const size_t at = static_cast<size_t>(text.count++);
        text.pieces[at] = piece;
        text.is_letter[at] = is_letter;
        text.items[at] = {card.x0, card.y0, width_at_row_end, is_blank};
    }
    return true;
}

inline int measure_letter_gap(const HelpText& text, const uint8_t* texture_memory) {
    LetterGap gap;
    for (int i = 0; i < text.count; ++i) {
        const size_t at = static_cast<size_t>(i);
        if (!text.is_letter[at] || text.items[at].blank || text.ends_row(i)) {
            continue;
        }
        const int ink = last_inked_column(text.pieces[at], texture_memory);
        if (ink >= 0) {
            gap.add(text.items[at + 1].x - text.items[at].x - ink);
        }
    }
    return gap.most_common();
}

// The last letter of a row has no neighbour that would tell how wide it is. Its ink does, and the usual gap.
inline void measure_row_ends(HelpText& text, const uint8_t* texture_memory) {
    const int gap = measure_letter_gap(text, texture_memory);
    for (int i = 0; i < text.count; ++i) {
        const size_t at = static_cast<size_t>(i);
        if (!text.is_letter[at] || text.items[at].blank || !text.ends_row(i)) {
            continue;
        }
        const int ink = last_inked_column(text.pieces[at], texture_memory);
        if (ink >= 0) {
            text.items[at].end_adv = ink + gap;
        }
    }
}

// Where the text begins on the DS, and how far apart its rows are.
struct HelpRows {
    int first_x = INT32_MAX;
    int first_y = INT32_MAX;
    int pitch = dev_ui::letter_side; // of a text with one row
};

inline HelpRows measure_help_rows(const HelpText& text) {
    HelpRows rows;
    rows.first_y = text.items[0].y;
    for (int i = 0; i < text.count; ++i) {
        rows.first_x = std::min(rows.first_x, text.items[static_cast<size_t>(i)].x);
    }
    for (int i = 0; i < text.count; ++i) {
        const int y = text.items[static_cast<size_t>(i)].y;
        if (y > rows.first_y) {
            rows.pitch = y - rows.first_y;
            break;
        }
    }
    return rows;
}

// Gives each letter its place in the wide box. Not ok: the text does not fit.
inline dev_ui_system::Flow flow_help_text(HelpText& text, const dev_ui_system::Box& old_box,
                                          const dev_ui_system::Box& new_box) {
    const HelpRows rows = measure_help_rows(text);
    const int inset = rows.first_x - old_box.x0;
    const int capacity = dev_ui_system::capacity(old_box, rows.first_y - old_box.y0, rows.pitch);
    return dev_ui_system::flow_help(text.items.data(), text.count, dev_ui_system::text_origin(new_box, inset),
                                    dev_ui_system::text_right(new_box, inset), rows.first_y, rows.pitch, capacity,
                                    text.places);
}

// For IVALICE_DEV_POLY_DUMP.
inline void print_help_text(const HelpText& text, const dev_ui_system::Box& old_box, const dev_ui_system::Box& new_box,
                            int rows) {
    std::fprintf(stderr, "DEV_CONFIG_HELP box=%d..%d,%d..%d to=%d..%d rows=%d items=%d\n", old_box.x0, old_box.x1,
                 old_box.y0, old_box.y1, new_box.x0, new_box.x1, rows, text.count);
    for (int i = 0; i < text.count; ++i) {
        const size_t at = static_cast<size_t>(i);
        std::fprintf(stderr, "DEV_CONFIG_ITEM %d ds=%d,%d to=%d,%d blank=%d icon=%d\n", i, text.items[at].x,
                     text.items[at].y, text.places[at][0], text.places[at][1], text.items[at].blank ? 1 : 0,
                     text.is_letter[at] ? 0 : 1);
    }
}

// After the displays have moved, and only while the frame that this page shares with the area map is widened.
inline void lay_out_config_help(melonDS::GPU3D& gpu, int extra) {
    static BoxList boxes;
    read_boxes(gpu, extra, boxes);
    const BoxPieces* help = find_help_box(boxes);
    if (!help) {
        return;
    }
    static HelpText text;
    static TextureCopy texture;
    texture.forget();
    if (!read_help_text(gpu, extra, *help, texture, text) || !text.count) {
        return;
    }
    text.sort();
    measure_row_ends(text, texture.read());

    const dev_ui_system::Box new_box = dev_ui_system::wide_help_box(help->box, extra);
    const dev_ui_system::Flow flow = flow_help_text(text, help->box, new_box);
    if (!flow.ok) {
        return;
    }
    widen_help_box(gpu, extra, *help, new_box);
    text.move_to_places(extra);
    if (is_dumping_pieces) {
        print_help_text(text, help->box, new_box, flow.rows);
    }
    ++config_frames;
}

} // namespace dev_geometry
