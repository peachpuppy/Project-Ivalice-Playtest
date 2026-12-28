// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The panel at the bottom of the area map, with the place's name and its description, over the whole width of the 16:9
// picture. Finds its letters and its ground in the picture's list, lets dev_area_map_panel.hpp decide where each goes,
// and makes the panel higher where the text needs it.
#pragma once

#include "GPU3D.h"
#include "dev_area_map_panel.hpp"
#include "dev_geometry_added_pieces.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_ui_card.hpp"
#include "vram.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace dev_geometry {

inline int area_panel_top = -1;    // its first DS row in this picture, -1 without one
inline unsigned area_panel_frames; // pictures with the panel laid out anew

// The picture that the area map's frame and the panel's ground are cut from.
struct MapFrame {
    uint32_t texture;
    uint32_t palette;

    bool has_drawn(const melonDS::Polygon& piece) const {
        return piece.TexParam == texture && piece.TexPalette == palette;
    }

    bool has_drawn_flat(const melonDS::Polygon& piece) const {
        return !piece.Degenerate && piece.NumVertices == 4 && has_drawn(piece);
    }
};

constexpr int panel_lowest_row = 190; // the panel's ground reaches down to here at least

// The panel's first DS row: the top of the frame's parchment at the bottom of the picture. INT32_MAX: no panel.
inline int find_panel_top(const melonDS::GPU3D& gpu, int extra, const MapFrame& frame) {
    int top = INT32_MAX;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!frame.has_drawn_flat(*piece)) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (card.y1 >= panel_lowest_row && card.y0 >= 100 && dev_ui::height_of(card) >= 40) {
            top = std::min(top, card.y0);
        }
    }
    return top;
}

// ---- The letters

constexpr int max_panel_letters = 256;

// The name or the description: the pieces of its letters, what dev_area_map_panel.hpp needs to know of each, and the
// place it gives them.
struct PanelLetters {
    std::array<melonDS::Polygon*, max_panel_letters> pieces;
    std::array<dev_ui::PanelGlyph, max_panel_letters> glyphs;
    dev_ui::PanelPlaces<max_panel_letters> places;
    int count = 0;

    bool has_room() const {
        return count < max_panel_letters;
    }

    void add(melonDS::Polygon* piece, const dev_ui::PanelGlyph& glyph) {
        const size_t at = static_cast<size_t>(count++);
        pieces[at] = piece;
        glyphs[at] = glyph;
    }

    void sort() {
        sort_for_reading(glyphs, count, [this](size_t a, size_t b) {
            std::swap(glyphs[a], glyphs[b]);
            std::swap(pieces[a], pieces[b]);
        });
    }

    bool ends_row(int i) const {
        return i + 1 == count || glyphs[static_cast<size_t>(i + 1)].y != glyphs[static_cast<size_t>(i)].y;
    }

    int first_column() const {
        int first = INT32_MAX;
        for (int i = 0; i < count; ++i) {
            first = std::min(first, glyphs[static_cast<size_t>(i)].x);
        }
        return first;
    }

    void move_to_places(int extra) const {
        for (int i = 0; i < count; ++i) {
            const size_t at = static_cast<size_t>(i);
            place_letter(pieces[at], places[at][0], places[at][1], extra);
        }
    }
};

// The name stands in a strip of its own above the panel.
inline void read_panel_letters(const melonDS::GPU3D& gpu, int extra, int top, TextureCopy& texture, PanelLetters& name,
                               PanelLetters& description) {
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!is_letter(piece)) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (!dev_ui::is_panel_text_cell(card)) {
            continue;
        }
        const bool is_in_name = card.y0 >= top - 16 && card.y0 <= top - 8;
        const bool is_in_description = card.y0 >= top && card.y0 < 192;
        if (is_in_name && name.has_room()) {
            name.add(piece, {card.x0, card.y0, false});
        } else if (is_in_description && description.has_room()) {
            description.add(piece, {card.x0, card.y0, is_blank_letter(piece, texture.read())});
        }
    }
}

inline int measure_letter_gap(const PanelLetters& text, const uint8_t* texture_memory) {
    LetterGap gap;
    for (int i = 0; i < text.count; ++i) {
        const size_t at = static_cast<size_t>(i);
        if (text.glyphs[at].space || text.ends_row(i)) {
            continue;
        }
        const int ink = last_inked_column(text.pieces[at], texture_memory);
        if (ink >= 0) {
            gap.add(text.glyphs[at + 1].x - text.glyphs[at].x - ink);
        }
    }
    return gap.most_common();
}

// The last letter of a row has no neighbour that would tell how wide it is. Its ink does, and the usual gap.
inline void measure_row_ends(PanelLetters& name, PanelLetters& description, const uint8_t* texture_memory) {
    constexpr int widest_mark = 2; // the last inked column of a full stop: one pixel and its shadow
    const int gap = measure_letter_gap(description, texture_memory);
    for (int i = 0; i < description.count; ++i) {
        dev_ui::PanelGlyph& glyph = description.glyphs[static_cast<size_t>(i)];
        if (glyph.space || !description.ends_row(i)) {
            continue;
        }
        const int ink = last_inked_column(description.pieces[static_cast<size_t>(i)], texture_memory);
        if (ink >= 0) {
            glyph.advance = ink + gap;
            glyph.mark = ink <= widest_mark;
        }
    }
    if (name.count) {
        const size_t last = static_cast<size_t>(name.count - 1);
        const int ink = last_inked_column(name.pieces[last], texture_memory);
        if (ink >= 0) {
            name.glyphs[last].advance = ink + gap;
        }
    }
}

// For IVALICE_DEV_POLY_DUMP: where each letter was on the DS, and its new place in columns of the wide picture.
inline void print_panel_letters(const char* kind, const PanelLetters& text) {
    for (int i = 0; i < text.count; ++i) {
        const size_t at = static_cast<size_t>(i);
        const FlatPiece place(*text.pieces[at]);
        std::fprintf(stderr, "DEV_AREA_GLYPH %s %d ds=%d,%d to=%d..%d,%d space=%d\n", kind, i, text.glyphs[at].x,
                     text.glyphs[at].y, place.x0, place.x1, place.y0, text.glyphs[at].space ? 1 : 0);
    }
}

// ---- The ground

struct PanelGround {
    std::array<melonDS::Polygon*, 8> pieces;
    unsigned count = 0;
};

// The picture of the place stays at the panel's upper edge.
inline void raise_place_picture(const melonDS::GPU3D& gpu, int extra, int top, int added_height) {
    melonDS::Polygon* picture = nullptr;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (dev_ui::width_of(card) == 32 && dev_ui::height_of(card) == 48 && card.y0 >= top && card.y0 <= top + 4) {
            picture = piece;
        }
    }
    if (picture) {
        move_piece(picture, 0, -added_height);
    }
}

// The name has moved into the panel, so its strip goes.
inline void hide_name_strip(const melonDS::GPU3D& gpu, int extra, const MapFrame& frame, int top) {
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!frame.has_drawn_flat(*piece)) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        const int rows = dev_ui::height_of(card);
        if (card.y1 == top - 1 && rows >= 8 && rows <= 14) {
            piece->Degenerate = true;
        }
    }
}

inline PanelGround find_panel_ground(const melonDS::GPU3D& gpu, int extra, const MapFrame& frame, int top) {
    PanelGround ground;
    for (unsigned i = 0; i < gpu.RenderNumPolygons && ground.count < ground.pieces.size(); ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!frame.has_drawn_flat(*piece)) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (card.y1 >= panel_lowest_row && card.y0 == top) {
            ground.pieces[ground.count++] = piece;
        }
    }
    return ground;
}

using PanelCopies = std::array<dev_ui::PanelCopy, dev_ui::max_panel_copies>;

inline int plan_panel_copies(const PanelGround& ground, int extra, int top, int added_height, PanelCopies& copies) {
    int height = 0;
    for (unsigned i = 0; i < ground.count; ++i) {
        height = std::max(height, card_of(ground.pieces[i], extra).y1 - top + 1);
    }
    return dev_ui::fill_grown_panel(height, added_height, copies.data());
}

// One copy of a piece of the ground: `copy.rows` rows, each one texel per pixel.
inline void place_panel_copy(melonDS::Polygon& piece, const dev_ui::PanelCopy& copy, int top, int new_top) {
    constexpr int texel = 16; // texture coordinates count sixteenths
    for (unsigned corner = 0; corner < 4; ++corner) {
        melonDS::Vertex& vertex = *piece.Vertices[corner];
        const int old_row = vertex.FinalPosition[1] - top;
        const int row_in_copy = old_row == 0 ? 0 : copy.rows;
        const int texture_rows = copy.texture_row + row_in_copy - old_row;
        set_corner_row(vertex, new_top + copy.y + row_in_copy);
        vertex.TexCoords[1] = static_cast<int16_t>(vertex.TexCoords[1] + texture_rows * texel);
    }
    update_end_rows(piece);
}

// The game's own pieces keep their upper rows, down to the split, at the new top.
inline void shorten_panel_ground(const PanelGround& ground, int top, int new_top) {
    constexpr int texel = 16;
    MovedCorners<32> moved;
    for (unsigned i = 0; i < ground.count; ++i) {
        melonDS::Polygon& piece = *ground.pieces[i];
        for (unsigned corner = 0; corner < 4; ++corner) {
            melonDS::Vertex& vertex = *piece.Vertices[corner];
            if (!moved.is_first_time(&vertex)) {
                continue;
            }
            const int old_row = vertex.FinalPosition[1] - top;
            if (old_row == 0) {
                set_corner_row(vertex, new_top);
            } else {
                const int texture_rows = old_row - dev_ui::panel_split_row;
                set_corner_row(vertex, new_top + dev_ui::panel_split_row);
                vertex.TexCoords[1] = static_cast<int16_t>(vertex.TexCoords[1] - texture_rows * texel);
            }
        }
        update_end_rows(piece);
    }
}

// Returns the number of added pieces.
inline unsigned grow_panel_ground(melonDS::GPU3D& gpu, const PanelGround& ground, const PanelCopies& copies,
                                  int copy_count, int top, int new_top) {
    unsigned added = 0;
    for (unsigned i = 0; i < ground.count; ++i) {
        for (int copy = 0; copy < copy_count; ++copy) {
            melonDS::Polygon& piece = copy_piece(*ground.pieces[i], added);
            place_panel_copy(piece, copies[static_cast<size_t>(copy)], top, new_top);
            gpu.RenderPolygonRAM[first_added_piece + added] = &piece;
            ++added;
        }
    }
    shorten_panel_ground(ground, top, new_top);
    return added;
}

// ---- The dot between the place's name and the title of a quest

struct InkColour {
    int red = 0, green = 0, blue = 0; // 0 to 31
};

// The darkest of a letter's three inks, from the palettes' memory.
inline InkColour find_darkest_ink(const melonDS::Polygon& letter) {
    static std::array<uint8_t, 128 * 1024> palette_memory;
    nds_vram_copy_texpal(palette_memory.data());
    const uint32_t base = static_cast<uint32_t>(letter.TexPalette) << 3;
    const auto byte_at = [&](uint32_t address) { return palette_memory[address & 0x1FFFFu]; };
    InkColour darkest;
    int least_light = INT32_MAX;
    for (uint32_t i = 1; i < 4; ++i) {
        const int shade = byte_at(base + 2 * i) | byte_at(base + 2 * i + 1) << 8;
        const InkColour ink{shade & 31, (shade >> 5) & 31, (shade >> 10) & 31};
        const int light = ink.red * 3 + ink.green * 6 + ink.blue;
        if (light < least_light) {
            least_light = light;
            darkest = ink;
        }
    }
    return darkest;
}

// A wide piece of the frame at the bottom of the picture: the dot takes its depth and its settings.
inline const melonDS::Polygon* find_model_for_dot(const melonDS::GPU3D& gpu, int extra, const MapFrame& frame) {
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!frame.has_drawn_flat(*piece)) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (card.y1 >= panel_lowest_row && card.x1 - card.x0 > 100) {
            return piece;
        }
    }
    return nullptr;
}

inline void colour_corner(melonDS::Vertex& vertex, const InkColour& ink) {
    const auto to_nine_bits = [](int shade) { return (shade << 4) | (shade >> 1); };
    vertex.FinalColor[0] = to_nine_bits(ink.red);
    vertex.FinalColor[1] = to_nine_bits(ink.green);
    vertex.FinalColor[2] = to_nine_bits(ink.blue);
}

// `x`, `y`: its upper left corner in the wide picture; `place`: among the added pieces.
inline void add_separator(melonDS::GPU3D& gpu, const melonDS::Polygon& model, const InkColour& ink, int extra, int x,
                          int y, unsigned place) {
    constexpr int step_forward = 4096; // just before the parchment
    const dev_ui::Card model_card = card_of(&model, extra);
    melonDS::Polygon& dot = copy_piece(model, place);
    for (unsigned corner = 0; corner < 4; ++corner) {
        melonDS::Vertex& vertex = *dot.Vertices[corner];
        const bool is_left = vertex.FinalPosition[0] == model_card.x0 + extra;
        const bool is_upper = vertex.FinalPosition[1] == model_card.y0;
        set_corner_column(vertex, is_left ? x : x + dev_ui::panel_separator_size);
        set_corner_row(vertex, is_upper ? y : y + dev_ui::panel_separator_size);
        colour_corner(vertex, ink);
        dot.FinalZ[corner] = std::max(0, model.FinalZ[corner] - step_forward);
    }
    dot.TexParam = 0;
    update_end_columns(dot);
    update_end_rows(dot);
    gpu.RenderPolygonRAM[first_added_piece + place] = &dot;
}

// ---- All of it

// The ground under the new text: the strip of the name goes, a longer text gets a higher panel, and the dot is added.
inline void lay_out_panel_ground(melonDS::GPU3D& gpu, int extra, const MapFrame& frame, int top,
                                 const dev_ui::PanelFlow& flow, const PanelLetters& description, bool may_add_pieces) {
    const int added_height = flow.extra_rows * dev_ui::panel_line_pitch;
    PanelGround ground;
    PanelCopies copies{};
    int copy_count = 0;
    if (added_height) {
        raise_place_picture(gpu, extra, top, added_height);
        ground = find_panel_ground(gpu, extra, frame, top);
        copy_count = plan_panel_copies(ground, extra, top, added_height, copies);
    }
    hide_name_strip(gpu, extra, frame, top);

    const unsigned needed = ground.count * static_cast<unsigned>(copy_count) + 1; // the dot
    if (!may_add_pieces || added_piece_count || gpu.RenderNumPolygons + needed > gpu.RenderPolygonRAM.size()) {
        return;
    }
    first_added_piece = gpu.RenderNumPolygons;
    unsigned added = 0;
    if (copy_count > 0) {
        added = grow_panel_ground(gpu, ground, copies, copy_count, top, top - added_height);
    }
    if (flow.has_separator) {
        const InkColour ink = find_darkest_ink(*description.pieces[0]);
        if (const melonDS::Polygon* model = find_model_for_dot(gpu, extra, frame)) {
            add_separator(gpu, *model, ink, extra, flow.separator_x + extra,
                          flow.separator_y + dev_ui::panel_separator_drop, added);
            ++added;
        }
    }
    if (added) {
        gpu.RenderNumPolygons = first_added_piece + added;
        added_piece_count = added;
    }
}

inline void lay_out_area_panel(melonDS::GPU3D& gpu, int extra, const MapFrame& frame, bool may_add_pieces) {
    const int top = find_panel_top(gpu, extra, frame);
    if (top == INT32_MAX) {
        return;
    }
    static PanelLetters name, description;
    static TextureCopy texture;
    name.count = description.count = 0;
    texture.forget();
    read_panel_letters(gpu, extra, top, texture, name, description);
    if (!description.count) {
        return;
    }
    name.sort();
    description.sort();
    measure_row_ends(name, description, texture.read());

    const int first_column = description.first_column() - extra;
    const int right_end = 240 + extra;
    const dev_ui::PanelFlow flow =
        dev_ui::flow_panel(name.glyphs.data(), name.count, description.glyphs.data(), description.count, first_column,
                           right_end, top, name.places, description.places);
    area_panel_top = top - flow.extra_rows * dev_ui::panel_line_pitch;
    name.move_to_places(extra);
    description.move_to_places(extra);
    if (is_dumping_pieces) {
        print_panel_letters("name", name);
        print_panel_letters("desc", description);
    }
    lay_out_panel_ground(gpu, extra, frame, top, flow, description, may_add_pieces);
    ++area_panel_frames;
}

} // namespace dev_geometry
