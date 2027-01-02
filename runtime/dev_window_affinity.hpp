#pragma once
/* Draws the box "Weak / Half Damage / Immune / Absorb" at the right edge under the Judge button, with only the lines that
 * name something. On the DS it lies in the middle of the upper screen. It is used while units are placed
 * (dev_window_roster.hpp) and during a battle (dev_window_battle_affinity.hpp). */
#include <algorithm>
#include <array>
#include <cstdint>
#include "dev_window_affinity_reader.hpp"
#include "dev_window_roster_canvas.hpp"

namespace viewer_roster {

using viewer_affinity::Affinity;

struct BoxColours {
    uint32_t fill;
    uint32_t line;
    uint32_t shade;
};

constexpr BoxColours usual_box{viewer_hud::weak_ground, 0x382810, 0x8a6941};
// After a broken law, like the page on the DS.
constexpr BoxColours teal_box{viewer_hud::weak_ground_teal, 0x181828, 0x415969};

constexpr int box_x = 322;
constexpr int box_y = 24;
constexpr int box_w = 62;
constexpr int box_in = 58; // the room for a line

// The icons stand beside their label, also after the longest one ("Half Damage:"). A group too wide for that goes under
// it, in as many rows as it needs.
inline bool beside(const Bits& label, const Bits& icons) {
    return label.w + 2 + icons.w <= box_in;
}

// Where the row of icons that starts at column `from` ends: between two icons.
inline int icon_row(const Bits& icons, int from) {
    if (icons.w - from <= box_in) {
        return icons.w;
    }
    for (int x = from + box_in; x > from + 8; --x) {
        bool is_free = true;
        for (int y = 0; y < icons.h; ++y) {
            is_free = is_free && !icons.get(x, y);
        }
        if (is_free) {
            return x;
        }
    }
    return from + box_in;
}

inline int icon_rows(const Bits& icons) {
    int rows = 0;
    for (int x = 0; x < icons.w; x = icon_row(icons, x)) {
        ++rows;
    }
    return rows;
}

// The heights of a line with its icons beside it, of a label alone, and of a row of icons.
constexpr int affinity_line_h = 14;
constexpr int affinity_label_h = 12;
constexpr int affinity_icons_h = 13;

inline int affinity_height(const Affinity& affinity) {
    int height = 5;
    for (const viewer_affinity::Line& line : affinity.lines) {
        if (!line.icons.empty()) {
            height += beside(line.label, line.icons) ? affinity_line_h
                                                     : affinity_label_h + affinity_icons_h * icon_rows(line.icons);
        }
    }
    return height;
}

// Draws the icons in rows and returns the row under them.
inline int draw_icon_rows(Canvas& canvas, const Bits& icons, int y) {
    for (int from = 0; from < icons.w; y += affinity_icons_h) {
        const int end = icon_row(icons, from);
        for (int row = 0; row < icons.h; ++row) {
            for (int x = from; x < end; ++x) {
                if (const uint32_t pixel = icons.get(x, row)) {
                    canvas.put(2 + x - from, y + row, pixel);
                }
            }
        }
        from = end;
    }
    return y;
}

inline void draw_affinity(Canvas& canvas, const Affinity& affinity) {
    const BoxColours& colours = affinity.is_teal ? teal_box : usual_box;
    const int height = affinity_height(affinity);
    canvas.rect(1, 0, box_w - 2, height, colours.line);
    canvas.rect(0, 1, box_w, height - 2, colours.line);
    canvas.rect(1, 1, box_w - 2, height - 3, colours.fill);
    canvas.rect(1, height - 2, box_w - 2, 1, colours.shade);
    int y = 2;
    for (const auto& [label, icons] : affinity.lines) {
        if (icons.empty()) {
            continue;
        }
        if (beside(label, icons)) {
            canvas.bits(label, 2, y + (13 - label.h) / 2);
            canvas.bits(icons, 2 + label.w + 2, y + (13 - icons.h) / 2);
            y += affinity_line_h;
        } else {
            canvas.bits(label, 2, y + 1);
            y = draw_icon_rows(canvas, icons, y + affinity_label_h);
        }
    }
}

} // namespace viewer_roster
