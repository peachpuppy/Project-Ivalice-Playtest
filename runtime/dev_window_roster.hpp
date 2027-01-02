#pragma once
/* The placement card in 16:9: what the DS upper screen shows while units are placed before a battle, on one card that
 * hangs from the middle of the picture's upper edge.
 *
 *   78                                                                321
 *   +--------------------------------------------------------------+  0
 *   | objective            | FORBIDDEN / the law with its mark     |
 *   | unit unit unit [L] UNIT [R] 06  | Lv.24 / job |  unit unit unit |
 *   |            position marks, sitting on the lower edge          |
 *   +--------------------------------------------------------------+  72
 *
 * It ends above row 73, where the game's own "Select units for the battle party." and "Proceed with these units?" boxes
 * begin on the lower screen, and between the "2/6 Unit(s)" badge at the left and the Judge button at the right.
 * The box with Weak / Half Damage / Immune / Absorb stands under the Judge button while the DS shows it.
 *
 * It only shows: figures and letters come from the live upper screen (dev_window_strip.hpp), so they move, change and
 * disappear when those of the DS do. Panels, bars and the name's box are drawn here. Both windows (Windows and SDL) use
 * it. It takes no touch, because the upper screen never did. */
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include "dev_window_affinity.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_roster_canvas.hpp"
#include "dev_window_roster_figures.hpp"
#include "dev_window_roster_header.hpp"
#include "dev_window_strip.hpp"

namespace viewer_roster {

// With its frame and its shadow.
constexpr int card_x = 78;
constexpr int card_w = 244;
constexpr int card_h = 73;
constexpr unsigned slide_frames = 10; // as the Judge card (viewer_hud::law_slide_frames)

constexpr uint32_t c_shadow = 0x0c1826;
constexpr uint32_t c_outer = 0x073455;
constexpr uint32_t c_fill = 0x144d7d;

// ---- the strip: from a DS column to a column of the card ----------------------------------------------------------
constexpr int ring_x = 92;    // the middle of the unit in the ring
constexpr int foot_y = 61;    // the row on which the figures stand
constexpr int badge_gap = 13; // from the unit's middle to a badge

// The card's columns for the places in ds_slot: three figures, the L badge, the unit in the ring, the R badge with the
// number, the name, three figures. A figure reaches up to 13 columns to the left of its place and 10 to the right,
// swords and pom-poms included. So the first and the last one stand whole, with a free column to the card's edge.
constexpr std::array<int, 9> card_slot{-10, 14, 33, 52, ring_x, 189, 208, 227, 251};

// Between the places the figures move in proportion, so a strip that scrolls on the DS scrolls here too. Both columns
// are doubled.
inline int slot_x(int center2) {
    size_t i = 1;
    while (i + 1 < ds_slot.size() && center2 > 2 * ds_slot[i]) {
        ++i;
    }
    const int ds_from = 2 * ds_slot[i - 1];
    const int from = 2 * card_slot[i - 1];
    const int ds_distance = 2 * ds_slot[i] - ds_from;
    const int way = (center2 - ds_from) * (2 * card_slot[i] - from);
    const int rounded =
        way >= 0 ? (2 * way + ds_distance) / (2 * ds_distance) : -((-2 * way + ds_distance) / (2 * ds_distance));
    return from + rounded;
}

// The place in which a resting figure stands, or -1.
inline int settled_slot(int center2) {
    for (size_t i = 1; i + 1 < ds_slot.size(); ++i) {
        if (ds_slot[i] == ds_ring ? is_in_ring(center2) : std::abs(center2 - 2 * ds_slot[i]) <= 16) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// ---- the name of the unit in the ring -----------------------------------------------------------------------------
constexpr int tab_x = 105;
constexpr int tab_y = 29;
constexpr int tab_w = 71;
constexpr int tab_h = 22;

inline void draw_tab(Canvas& canvas, const viewer_strip::Tab& tab, int y) {
    if (!tab.shown) {
        return;
    }
    const int width = std::max(tab_w, std::max(tab.level.w, tab.job.w) + 4);
    canvas.rect(tab_x + 1, y, width - 2, 1, tab.line);
    canvas.rect(tab_x + 1, y + tab_h - 1, width - 2, 1, tab.line);
    canvas.rect(tab_x, y + 1, width, tab_h - 2, tab.line);
    canvas.rect(tab_x + 1, y + 1, width - 2, tab_h - 2, tab.fill);
    // The point towards the unit.
    for (int i = 0; i < 3; ++i) {
        canvas.rect(tab_x - i, y + 8 + i, i + 1, 5 - 2 * i, tab.fill);
        canvas.put(tab_x - i, y + 7 + i, tab.line);
        canvas.put(tab_x - i, y + 13 - i, tab.line);
    }
    canvas.put(tab_x - 3, y + 10, tab.line);
    canvas.bits(tab.level, tab_x + 3, y + 2);
    canvas.bits(tab.job, tab_x + (width - tab.job.w) / 2, y + tab_h - 1 - std::max(tab.job.h, 12));
}

// ---- the position marks -------------------------------------------------------------------------------------------
// The card's column for a DS column of the marks, or -1. The lit mark stays in the middle, and seven marks beside it
// keep their size. From the eighth on each gives up an empty column, so all marks of the DS fit and run out at the
// card's edges.
inline int mark_x(int x) {
    constexpr int lit_from = 125;
    constexpr int lit_to = 132;
    constexpr int mark_w = 8;
    constexpr int whole_columns = 7 * mark_w;
    constexpr int middle = in_w / 2 - ds_ring;
    if (x >= lit_from && x <= lit_to) {
        return middle + x;
    }
    const bool is_right = x > lit_to;
    int columns = is_right ? x - lit_to - 1 : lit_from - 1 - x; // between it and the lit mark
    if (columns >= whole_columns) {
        const int beyond = columns - whole_columns;
        if (beyond % mark_w == mark_w - 1) {
            return -1;
        }
        columns -= beyond / mark_w;
    }
    return is_right ? middle + lit_to + 1 + columns : middle + lit_from - 1 - columns;
}

inline void draw_marks(Canvas& canvas, const Bits& marks) {
    for (int row = 0; row < marks.h; ++row) {
        for (int column = 0; column < marks.w; ++column) {
            if (const uint32_t pixel = marks.get(column, row)) {
                const int x = mark_x(marks.x + column);
                if (x >= 0 && x < in_w) {
                    canvas.put(x, in_h - viewer_strip::screen_h + marks.y + row, pixel);
                }
            }
        }
    }
}

// ---- the card -----------------------------------------------------------------------------------------------------
// Whether units are being placed. `word` is the game's own state (viewer_hud::battle_phase_addr): 0x0102xxxx with zeros
// in the lower half while they are, its two questions included. Dialogue, the privilege menu, COMMENCE and the turns
// have other values. Without the game's memory (0) the "2/6 Unit(s)" badge decides.
inline bool placing(uint32_t word, bool badge) {
    return (word >> 24) == 0x01u ? (word & 0x00ffffffu) == 0x00020000u : word == 0 && badge;
}

// The parts of the canvas to copy: the card, and the box under the Judge button.
constexpr viewer_layout::Rect card_part{card_x, 0, card_w, card_h};
constexpr viewer_layout::Rect box_part{box_x, box_y, grid_w - box_x, grid_h - box_y - 60};

struct Card {
    viewer_strip::Header header;
    viewer_strip::Strip strip; // with the figures as the card shows them
    Affinity affinity;
    bool moving = false; // a figure is on its way to another place

    // Steps from 0 (away) to slide_frames (in its place), for the card and for the box with the elements.
    unsigned slide = 0;
    unsigned side = 0;

    int light = 256; // the game's own fade, 256 is full colour
    Canvas canvas;

    bool visible() const { return slide > 0; }

    void reset() { *this = Card{}; }

    // Where card and box cover a picture of width x height. Nothing under them takes a touch.
    std::array<viewer_layout::Rect, 2> cover(int width, int height) const {
        const viewer_layout::Rect view = viewer_layout::fit_aspect(0, 0, width, height, 16, 9);
        const auto in_view = [&](int x, int y, int w, int h) {
            const int left = view.x + x * view.w / grid_w;
            const int top = view.y + y * view.h / grid_h;
            return viewer_layout::Rect{left, top, view.x + (x + w) * view.w / grid_w - left,
                                       view.y + (y + h) * view.h / grid_h - top};
        };
        std::array<viewer_layout::Rect, 2> covered{};
        const int shown_rows = card_h + eased(-card_h, 0, slide, slide_frames);
        if (slide > 0 && shown_rows > 0) {
            covered[0] = in_view(card_x, 0, card_w, shown_rows);
        }
        if (slide > 0 && side > 0) {
            covered[1] = in_view(eased(grid_w, box_x, side, slide_frames), box_y, box_w, affinity_height(affinity));
        }
        return covered;
    }

    // `is_placing`: see placing(). `is_aside`: the player has opened something else in this place (the Judge card).
    void update(const uint32_t* upper, bool is_placing, bool is_aside = false) {
        const viewer_strip::Header new_header = viewer_strip::read_header(upper);
        const bool is_ready = is_placing && new_header.ok && viewer_strip::ring_ready(upper);
        light = 256;
        if (is_ready) {
            header = new_header;
            read(upper);
        } else {
            step_side_back();
            if (slide > 0 && upper && darken(upper, is_placing)) {
                return;
            }
        }
        if (is_ready && !is_aside) {
            slide = std::min(slide + 1, slide_frames);
        } else if (slide > 0) {
            --slide;
        }
        if (slide == 0) {
            side = 0;
            figures.reset();
        }
    }

    const Canvas& draw() {
        std::fill(canvas.px.begin(), canvas.px.end(), clear);
        if (slide == 0) {
            return canvas;
        }
        limit_columns(0, grid_w);
        if (side > 0) {
            canvas.ox = eased(grid_w, box_x, side, slide_frames);
            canvas.oy = box_y + eased(-card_h - box_y, 0, slide, slide_frames);
            draw_affinity(canvas, affinity);
        }
        canvas.ox = in_x;
        canvas.oy = eased(-card_h, 0, slide, slide_frames);
        draw_frame();
        limit_columns(in_x, in_x + in_w); // figures come and go at the card's edges
        draw_header(canvas, header);
        draw_strip(header_look(header).extra);
        limit_columns(0, grid_w);
        if (light < 256) {
            fade();
        }
        return canvas;
    }

private:
    RosterFigures figures;

    void read(const uint32_t* upper) {
        strip = viewer_strip::read_strip(upper);
        moving = figures.follow(strip.units);
        const Affinity new_affinity = viewer_affinity::read(upper);
        if (new_affinity.names_something()) {
            affinity = new_affinity;
            side = std::min(side + 1, slide_frames);
        } else {
            step_side_back();
        }
    }

    void step_side_back() {
        if (side > 0) {
            --side;
        }
    }

    // How bright the cream ground of the DS page is, or 256 for any other colour.
    static int page_light(const uint32_t* upper) {
        const uint32_t ground = viewer_strip::at(upper, 128, 20);
        const auto channel = [&](uint32_t colour, int shift) { return static_cast<int>((colour >> shift) & 255); };
        const int page = channel(ground, 16) * 256 / channel(viewer_strip::k_cream, 16);
        const auto is_near = [&](int shift) {
            return std::abs(channel(ground, shift) - channel(viewer_strip::k_cream, shift) * page / 256) <= 12;
        };
        return page < 250 && is_near(8) && is_near(0) ? page : 256;
    }

    // The page goes dark, for example for Equip Units: the card goes dark with it and is gone when the page is black.
    // Returns whether the card is still there because of that.
    bool darken(const uint32_t* upper, bool is_placing) {
        light = page_light(upper);
        if (light == 256) {
            return false;
        }
        if (light < 8) {
            slide = 0;
            side = 0;
        } else if (!is_placing) {
            --slide; // it was already on its way out and does not wait for the black screen
        }
        return slide > 0;
    }

    void limit_columns(int from, int to) {
        canvas.x0 = from;
        canvas.x1 = to;
    }

    void fade() {
        const uint32_t part = static_cast<uint32_t>(light);
        for (uint32_t& pixel : canvas.px) {
            if (pixel != clear) {
                const uint32_t red = ((pixel >> 16) & 255) * part >> 8;
                const uint32_t green = ((pixel >> 8) & 255) * part >> 8;
                const uint32_t blue = (pixel & 255) * part >> 8;
                pixel = red << 16 | green << 8 | blue;
            }
        }
    }

    void draw_frame() {
        canvas.rect(-1, 0, in_w + 3, in_h + 3, c_shadow);
        canvas.rect(-2, 0, in_w + 3, in_h + 2, c_outer);
        canvas.rect(-1, 0, in_w + 2, in_h + 1, c_rim);
        canvas.rect(0, 0, in_w, in_h, c_fill);
        // The lower corners are round.
        canvas.erase(-2, in_h + 1);
        canvas.erase(-1, in_h + 2);
        canvas.erase(-2, in_h + 2);
        canvas.erase(in_w + 1, in_h + 2);
    }

    // The lit floor under the unit in the ring.
    void draw_ring() {
        constexpr int rows = 5;
        constexpr int half_width[rows] = {7, 11, 12, 11, 7};
        constexpr uint32_t tone[rows] = {0xfbe300, 0xeba210, 0xeba210, 0xeba210, 0xeb8a00};
        for (int row = 0; row < rows; ++row) {
            canvas.rect(ring_x - half_width[row], foot_y - 3 + row, 2 * half_width[row] + 1, 1, tone[row]);
        }
    }

    // `extra`: how much higher the header is than usual.
    void draw_strip(int extra) {
        draw_ring();
        draw_marks(canvas, strip.marks);
        // Figures on their way pass behind the name and the number, so both stay readable.
        for (const viewer_strip::Unit& unit : strip.units) {
            if (!is_in_front(unit)) {
                draw_figure(unit, false);
            }
        }
        draw_tab(canvas, strip.tab, tab_y + extra);
        canvas.bits(strip.number, ring_x + badge_gap + 18, foot_y - 8);
        for (const viewer_strip::Unit& unit : strip.units) {
            if (is_in_front(unit)) {
                draw_figure(unit, true);
            }
        }
        canvas.bits(strip.badge_l, ring_x - badge_gap - viewer_strip::badge_w, foot_y - 10);
        canvas.bits(strip.badge_r, ring_x + badge_gap, foot_y - 10);
    }

    // The ring's unit stands in front. One that comes into the ring from the right, or leaves it that way, is behind
    // the name until it stands in the ring.
    bool is_in_front(const viewer_strip::Unit& unit) const {
        return is_in_ring(unit.center) && (!moving || unit.center <= 2 * ds_ring + 4);
    }

    void draw_figure(const viewer_strip::Unit& unit, bool in_front) {
        const Bits& figure = unit.px;
        // While all rest, each figure keeps its place, so that its breathing does not move it.
        const int slot = moving ? -1 : settled_slot(unit.center);
        const int x = slot >= 0 ? resting_x(unit, slot, in_front) : (slot_x(unit.center) - figure.w) / 2;
        const int y = unit.big ? foot_y - figure.h + 1 + (figure.y + 2 * figure.h - 174) / 2 : foot_y + figure.y - 180;
        canvas.bits(figure, x, y);
    }

    static int resting_x(const viewer_strip::Unit& unit, int slot, bool in_front) {
        const Bits& figure = unit.px;
        const int ds_column = ds_slot[static_cast<size_t>(slot)];
        const int column = card_slot[static_cast<size_t>(slot)];
        const int from_middle = figure.x - ds_column;
        const int x = column + (unit.big ? from_middle / 2 : from_middle);
        const bool is_whole = figure.x > 0 && figure.x + figure.w < viewer_strip::screen_w;
        if (in_front || !is_whole || std::abs(unit.center - 2 * ds_column) > 6) {
            return x;
        }
        // Also a wider one than any we know stands clear of the edges, the L badge and the name.
        const bool is_left = slot < 4;
        const int from = is_left ? 1 : tab_x + tab_w;
        const int end = is_left ? ring_x - badge_gap - viewer_strip::badge_w : in_w - 1;
        return std::max(from, std::min(x, end - figure.w));
    }
};

} // namespace viewer_roster
