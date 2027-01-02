#pragma once
/* Reader for the unit strip on the DS upper screen's battle page: the big unit in the ring, the small units beside it,
 * the L / R badges, the number and the marks of the place in the turn order, and the "Lv. / job" bubble.
 *
 * It only reads the picture that the game has already drawn, never the game's memory. So every language and every unit
 * comes out exactly as the game drew it.
 *
 * Used by the placement card (dev_window_roster.hpp), the turn queue (dev_window_hud.hpp) and the name label under it
 * (dev_window_names.hpp). */
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>
#include "dev_window_cutout.hpp"
#include "dev_window_strip_page.hpp"

namespace viewer_strip {

// ---- the bubbles
// ----------------------------------------------------------------------------------------------------- The "Lv. / job"
// bubble right of the ring, or the "01/02 / status" bubble left of it.
struct Tab {
    bool shown = false;
    // The bubble's own colours: cyan for our side, pink for enemies, orange for a status.
    uint32_t fill = 0;
    uint32_t line = 0;
    uint32_t shade = 0;
    Bits level; // or the status bubble's counter
    Bits job;   // or the status
    Bits icon;  // a small white picture that some statuses have

    bool operator==(const Tab& other) const {
        return shown == other.shown && fill == other.fill && line == other.line && level == other.level &&
               job == other.job && icon == other.icon;
    }
};

// The name bubble without the tail that points to the ring. The status bubble has the same shape.
constexpr int bubble_x0 = 129;
constexpr int bubble_x1 = 241;
constexpr int bubble_y1 = 121;
constexpr int status_dx = -114; // from the name bubble to the status bubble
// The tails. They are not equally far from their bubbles.
constexpr int tail_x0 = 148;
constexpr int status_tail_x0 = 82;
constexpr int tail_w = 26;
constexpr int tail_y1 = 136;

constexpr uint32_t k_white = 0xfbfbeb;

// A status may bring its small white picture, left of its name. Then the name begins farther right.
inline void read_status_icon(Tab& tab, const uint32_t* screen) {
    const auto is_white = [&](int x) {
        return near_rgb(at(screen, x, 110), k_white, 4) || near_rgb(at(screen, x, 107), k_white, 4);
    };
    if (is_white(22) && is_white(33)) {
        tab.icon = cut(screen, 20, 104, 36, 120, [&](uint32_t rgb, int x, int y) {
            const bool is_lower_edge = y > 118 && is_one_of(rgb, {tab.line, tab.shade}, 3);
            // The counter's last row stands out on both sides of the picture.
            return !near_rgb(rgb, tab.fill, 3) && !is_lower_edge && !covers(tab.level, x, y);
        });
    }
    if (!tab.icon.empty()) {
        tab.job = cut(screen, 37, 105, 125, 119,
                      [](uint32_t rgb, int, int) { return is_one_of(rgb, {0x182038u, 0xcbe3dbu, 0x82a2a2u}, 6); });
    }
}

inline Tab read_tab(const uint32_t* screen, bool is_status = false) {
    Tab tab;
    const auto is_like = [&](int x, int y, uint32_t rgb) { return near_rgb(at(screen, x, y), rgb, 3); };
    // Places that no word reaches (the widest job ends in column 226), on the side that a big monster does not cover.
    const uint32_t fill = is_status ? at(screen, 60, 100) : at(screen, 238, 105);
    if (is_one_of(fill, {k_cream, k_sand, k_ring}, 20)) {
        return tab;
    }
    const bool is_filled = is_status ? is_like(90, 100, fill) && is_like(17, 108, fill) && is_like(17, 115, fill)
                                     : is_like(232, 100, fill) && is_like(232, 116, fill) && is_like(190, 101, fill);
    if (!is_filled) {
        return tab;
    }
    const int edge = is_status ? 15 : 240;
    tab.line = at(screen, edge, 107);
    if (near_rgb(tab.line, fill, 20) || !is_like(edge, 113, tab.line)) {
        return tab;
    }
    tab.shown = true;
    tab.fill = fill;
    tab.shade = at(screen, is_status ? 50 : 200, 120);
    const int dx = is_status ? status_dx : 0;
    tab.level = cut(screen, 134 + dx, 99, 170 + dx, 105, [](uint32_t rgb, int, int) {
        // The level's colour, the counter's, and both on the teal page.
        return is_one_of(rgb, {0x182028u, 0x712818u, 0x382841u}, 4);
    });
    tab.job = cut(screen, 132 + dx, 105, 239 + dx, 119, [](uint32_t rgb, int, int) {
        return is_one_of(rgb, {0x182038u, 0x184182u, 0xcbe3dbu, 0x82a2a2u}, 6);
    });
    // Letters hang together by their outline. One or two such pixels alone belong to a big monster behind them.
    drop_specks(tab.job, 6);
    keep_word(tab.job, 184 + dx); // the game centres it in the bubble
    if (is_status) {
        read_status_icon(tab, screen);
    }
    return tab;
}

// Whether this is a colour of the bubble: its own three, or a blend of its fill and its outline, as in the rounded
// corners and along the tail.
inline bool is_bubble_colour(const Tab& tab, uint32_t rgb, bool teal) {
    if (is_one_of(rgb, {tab.fill, tab.line, tab.shade}, 4)) {
        return true;
    }
    const bool is_pink = near_rgb(tab.fill, 0xd3aaaa, 4);
    if (is_pink && is_one_of(rgb, {0xb26969u, 0xc38a8au}, 4)) {
        return true;
    }
    for (int shift = 0; shift < 24; shift += 8) {
        const int value = channel(rgb, shift);
        const int fill = channel(tab.fill, shift);
        const int line = channel(tab.line, shift);
        if (value < std::min(fill, line) - 4 || value > std::max(fill, line) + 4) {
            return false;
        }
    }
    if (teal) {
        // The cyan bubble of the teal page has blends of its own. In another one any colour in between counts.
        return !near_rgb(tab.fill, 0xb2f3fb, 4) || is_one_of(rgb, {0x59a2b2u, 0x79cbdbu, 0x382841u}, 4);
    }
    // A blend holds as much of the fill in its red as in its blue.
    const int fill_red = channel(tab.fill, 16) - channel(tab.line, 16);
    const int fill_blue = channel(tab.fill, 0) - channel(tab.line, 0);
    const int red = channel(rgb, 16) - channel(tab.line, 16);
    const int blue = channel(rgb, 0) - channel(tab.line, 0);
    return std::abs(red * fill_blue - blue * fill_red) < 3200;
}

// ---- badges, number and marks
// ----------------------------------------------------------------------------------------
constexpr int badge_y0 = 169;
constexpr int badge_y1 = 181;
constexpr int badge_lx = 96;
constexpr int badge_rx = 144;
constexpr int badge_w = 16;

// Whether the L or R badge that begins at column `x0` is there: a white key with a dark letter.
inline bool badge(const uint32_t* screen, int x0) {
    return near_rgb(at(screen, x0 + 3, badge_y0 + 1), k_white) &&
           near_rgb(at(screen, x0 + 12, badge_y0 + 1), k_white) && near_rgb(at(screen, x0 + 3, badge_y0 + 7), k_white);
}

constexpr int number_x0 = 116;
constexpr int number_x1 = 140;
constexpr int number_y0 = 176;
constexpr int marks_y0 = 184;
constexpr uint32_t k_number = 0xebcb79;
constexpr uint32_t k_teal_number = 0x69bab2;
// The ring's unit has one mark in front of it for every unit that acts earlier. The page's edge hides those after the
// 15th.
constexpr int marks_left_max = 15;

// How many units act before the one in the ring (0: it is the acting one), at most marks_left_max.
inline int marks_left(const uint32_t* screen) {
    constexpr int mark_step = 8;
    // No mark has a colour of either page.
    const auto is_page = [&](int x, int y) {
        const uint32_t rgb = at(screen, x, y);
        return is_ground(rgb, x, y) || is_ground(rgb, x, y, true);
    };
    int count = 0;
    while (count < marks_left_max && !is_page(119 - mark_step * count, 190) && !is_page(119 - mark_step * count, 191)) {
        ++count;
    }
    return count;
}

inline bool mark_colour(uint32_t rgb) {
    return is_one_of(rgb, {0x102828u, 0x2059c3u, 0x188abau, 0x103882u, 0x10baf3u, 0x00e3fbu}, 4);
}

// ---- the ring
// --------------------------------------------------------------------------------------------------------
constexpr int ring_column = 128; // the middle of the ring

// Whether the ring is there at full colour. We test places that no figure reaches.
inline bool ring_shows(const uint32_t* screen, bool teal) {
    const auto count_page = [&](std::initializer_list<int> columns, std::initializer_list<int> rows) {
        int count = 0;
        for (const int x : columns) {
            for (const int y : rows) {
                count += is_ground(at(screen, x, y), x, y, teal);
            }
        }
        return count;
    };
    if (read_tab(screen, true).shown) {
        // The status bubble lies over them. There are lower ones, left of its tail.
        return count_page({68, 71, 74, 77}, {126, 131, 136}) >= 9;
    }
    return count_page({74, 78, 84, 88, 92}, {114, 119, 124}) >= 12;
}

inline bool ring_ready(const uint32_t* screen) {
    return ring_shows(screen, false) || ring_shows(screen, true);
}

// ---- the figures
// ----------------------------------------------------------------------------------------------------- The rows
// between the top of the bubbles and the marks.
constexpr int art_y0 = 98;
constexpr int art_y1 = 184;
constexpr int art_rows = art_y1 - art_y0;

struct Unit {
    Bits px;             // at its small size
    int center = 0;      // twice the DS column of its middle, so that half columns count
    bool big = false;    // the game draws it doubled, in the ring
    bool hidden = false; // a badge or the number lies over a part of it
};

struct Strip {
    bool ok = false; // the ring is at full colour and at least one figure is there
    // Whether the L and R badges are there, and their pictures.
    bool left = false;
    bool right = false;
    Bits badge_l;
    Bits badge_r;
    Bits number;
    uint32_t number_colour = k_number; // another one after a broken law
    Bits marks;
    Tab tab;                 // the name, right of the ring
    Tab status;              // left of the ring
    std::vector<Unit> units; // from left to right
    // The rows art_y0 to art_y1 - 1 with nothing but the figures. For each pixel of them `middle` has twice the column
    // of its figure's middle, or -1 where two figures touch.
    std::vector<uint32_t> art;
    std::vector<int> middle;
};

inline void read_badges_and_tabs(Strip& strip, const uint32_t* screen, bool teal) {
    const auto cut_badge = [&](int x0) {
        return cut(screen, x0, badge_y0, x0 + badge_w, badge_y1,
                   [](uint32_t rgb, int, int) { return is_one_of(rgb, {0x101008u, 0x516959u, k_white}, 4); });
    };
    strip.left = badge(screen, badge_lx);
    strip.right = badge(screen, badge_rx);
    if (strip.left) {
        strip.badge_l = cut_badge(badge_lx);
    }
    if (strip.right) {
        strip.badge_r = cut_badge(badge_rx);
    }
    strip.number_colour = teal ? k_teal_number : k_number;
    strip.number = cut(screen, number_x0, number_y0, number_x1, marks_y0,
                       [&](uint32_t rgb, int, int) { return near_rgb(rgb, strip.number_colour, 2); });
    strip.marks = cut(screen, 0, marks_y0, screen_w, screen_h, [](uint32_t rgb, int, int) { return mark_colour(rgb); });
    strip.tab = read_tab(screen);
    strip.status = read_tab(screen, true);
}

// Whether a pixel belongs to this bubble or to the words on it. `x0` and `tail` are the bubble's and its tail's first
// columns.
inline bool is_part_of_bubble(const Tab& tab, uint32_t rgb, int x, int y, int x0, int tail, bool teal) {
    if (!tab.shown) {
        return false;
    }
    const int x1 = x0 + bubble_x1 - bubble_x0;
    const bool is_box = y < bubble_y1 && x >= x0 - 2 && x < x1 + 2;
    const bool is_tail = y >= bubble_y1 && y < tail_y1 && x >= tail && x < tail + tail_w;
    if (is_box && (covers(tab.level, x, y) || covers(tab.job, x, y))) {
        return true;
    }
    return (is_box || is_tail) && is_bubble_colour(tab, rgb, teal);
}

// The Weak / Immune box above the strip ends in row 99.
inline bool has_affinity_box(const uint32_t* screen, bool teal) {
    return (near_rgb(at(screen, 20, 95), 0xc3a271) && near_rgb(at(screen, 12, 99), 0x8a6941)) ||
           (teal && !is_ground(at(screen, 20, 95), 20, 95, true));
}

// Fills `art` with what is left when the page, the badges, the number and the bubbles are taken away.
inline void cut_figures(Strip& strip, const uint32_t* screen, bool teal) {
    std::vector<uint32_t>& art = strip.art;
    art.assign(static_cast<size_t>(screen_w * art_rows), 0u);
    const int first_row = has_affinity_box(screen, teal) ? 100 : art_y0;
    for (int y = first_row; y < art_y1; ++y) {
        for (int x = 0; x < screen_w; ++x) {
            const uint32_t rgb = at(screen, x, y);
            if (is_ground(rgb, x, y, teal)) {
                continue;
            }
            if (covers(strip.badge_l, x, y) || covers(strip.badge_r, x, y) || covers(strip.number, x, y)) {
                continue;
            }
            if (is_part_of_bubble(strip.tab, rgb, x, y, bubble_x0, tail_x0, teal) ||
                is_part_of_bubble(strip.status, rgb, x, y, bubble_x0 + status_dx, status_tail_x0, teal)) {
                continue;
            }
            const bool is_status_icon = x >= 20 && x < 36 && y >= 103 && y < bubble_y1;
            if (is_status_icon && !strip.status.icon.empty()) {
                continue;
            }
            art[static_cast<size_t>((y - art_y0) * screen_w + x)] = opaque | rgb;
        }
    }
    // One pixel of a page colour inside a figure (a light spot in the hair) belongs to the figure.
    for (int y = 1; y + 1 < art_rows; ++y) {
        for (int x = 1; x + 1 < screen_w; ++x) {
            const size_t i = static_cast<size_t>(y * screen_w + x);
            if (!art[i] && art[i - 1] && art[i + 1] && art[i - screen_w] && art[i + screen_w]) {
                art[i] = opaque | at(screen, x, art_y0 + y);
            }
        }
    }
}

// Pixels of `art` that hang together: their first and last column and row, and how many they are.
struct Piece {
    int x0;
    int x1;
    int y0;
    int y1;
    int pixels;
};

struct Pieces {
    std::vector<Piece> list;
    std::vector<int> at_pixel; // for each pixel of `art` the place of its piece in `list`, or -1
};

inline Pieces find_pieces(const std::vector<uint32_t>& art) {
    Pieces pieces;
    pieces.at_pixel.assign(art.size(), -1);
    std::vector<int> to_visit;
    for (int start = 0; start < static_cast<int>(art.size()); ++start) {
        if (!art[static_cast<size_t>(start)] || pieces.at_pixel[static_cast<size_t>(start)] >= 0) {
            continue;
        }
        const int number = static_cast<int>(pieces.list.size());
        Piece piece{screen_w, -1, art_rows, -1, 0};
        to_visit.assign(1, start);
        pieces.at_pixel[static_cast<size_t>(start)] = number;
        while (!to_visit.empty()) {
            const int pixel = to_visit.back();
            to_visit.pop_back();
            const int x = pixel % screen_w;
            const int y = pixel / screen_w;
            piece.x0 = std::min(piece.x0, x);
            piece.x1 = std::max(piece.x1, x);
            piece.y0 = std::min(piece.y0, y);
            piece.y1 = std::max(piece.y1, y);
            ++piece.pixels;
            visit_neighbours(pixel, screen_w, art_rows, [&](int next) {
                int& piece_of_next = pieces.at_pixel[static_cast<size_t>(next)];
                if (art[static_cast<size_t>(next)] && piece_of_next < 0) {
                    piece_of_next = number;
                    to_visit.push_back(next);
                }
            });
        }
        pieces.list.push_back(piece);
    }
    return pieces;
}

// The small white picture that a status shows above a figure.
inline bool is_status_picture(const std::vector<uint32_t>& art, const Piece& piece) {
    int white = 0;
    for (int y = piece.y0; y <= piece.y1; ++y) {
        for (int x = piece.x0; x <= piece.x1; ++x) {
            white += near_rgb(art[static_cast<size_t>(y * screen_w + x)], k_white, 4);
        }
    }
    return piece.x1 - piece.x0 <= 17 && piece.y1 - piece.y0 <= 17 && white * 5 >= piece.pixels * 2;
}

// Which figure each piece belongs to.
struct Figures {
    std::vector<Piece> bodies; // each figure's biggest piece
    std::vector<int> of_piece; // for each piece the place of its figure in `bodies`, or -1
};

// The figure nearest to a loose piece (a lock of hair, a floating ball), at most five columns away, or -1.
inline int nearest_figure(const Piece& piece, const std::vector<Piece>& bodies) {
    int smallest_gap = 6;
    int nearest = -1;
    for (size_t i = 0; i < bodies.size(); ++i) {
        const int gap = std::max({0, bodies[i].x0 - piece.x1, piece.x0 - bodies[i].x1});
        if (gap < smallest_gap) {
            smallest_gap = gap;
            nearest = static_cast<int>(i);
        }
    }
    return nearest;
}

inline Figures find_figures(const std::vector<uint32_t>& art, const std::vector<Piece>& pieces) {
    constexpr int least_body = 60;
    constexpr int least_piece = 8; // smaller ones are specks: a blended corner of a bubble
    Figures figures;
    figures.of_piece.assign(pieces.size(), -1);
    for (size_t i = 0; i < pieces.size(); ++i) {
        if (pieces[i].pixels >= least_body && !is_status_picture(art, pieces[i])) {
            figures.of_piece[i] = static_cast<int>(figures.bodies.size());
            figures.bodies.push_back(pieces[i]);
        }
    }
    for (size_t i = 0; i < pieces.size(); ++i) {
        const bool is_beyond_edge = pieces[i].x1 < 6 || pieces[i].x0 >= screen_w - 6; // the next unit's first columns
        if (figures.of_piece[i] < 0 && pieces[i].pixels >= least_piece && !is_beyond_edge) {
            figures.of_piece[i] = nearest_figure(pieces[i], figures.bodies);
        }
    }
    return figures;
}

// Strip::middle. A piece too wide for one figure is two that touch.
inline std::vector<int> find_middles(const Pieces& pieces, const Figures& figures) {
    constexpr int widest_in_ring = 66;
    constexpr int widest = 36;
    std::vector<int> middle(pieces.at_pixel.size(), -1);
    for (size_t i = 0; i < middle.size(); ++i) {
        if (pieces.at_pixel[i] < 0) {
            continue;
        }
        const size_t number = static_cast<size_t>(pieces.at_pixel[i]);
        const int figure = figures.of_piece[number];
        const Piece& body = figure >= 0 ? figures.bodies[static_cast<size_t>(figure)] : pieces.list[number];
        const bool is_in_ring = body.x0 < ring_column && body.x1 > ring_column && body.y1 <= 182 - art_y0;
        if (body.x1 - body.x0 < (is_in_ring ? widest_in_ring : widest)) {
            middle[i] = body.x0 + body.x1 + 1;
        }
    }
    return middle;
}

// Whether two pieces of the picture overlap or touch.
inline bool do_touch(const Bits& a, const Bits& b) {
    return !b.empty() && b.x <= a.x + a.w && a.x <= b.x + b.w && b.y <= a.y + a.h && a.y <= b.y + b.h;
}

// All pieces of one figure together.
inline Unit read_unit(const Strip& strip, const Pieces& pieces, const Figures& figures, int figure) {
    int x0 = screen_w;
    int x1 = -1;
    int y0 = art_rows;
    int y1 = -1;
    for (size_t i = 0; i < pieces.list.size(); ++i) {
        if (figures.of_piece[i] == figure) {
            const Piece& piece = pieces.list[i];
            x0 = std::min(x0, piece.x0);
            x1 = std::max(x1, piece.x1);
            y0 = std::min(y0, piece.y0);
            y1 = std::max(y1, piece.y1);
        }
    }
    Unit unit;
    unit.px.x = x0;
    unit.px.y = art_y0 + y0;
    unit.px.resize(x1 - x0 + 1, y1 - y0 + 1);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const size_t i = static_cast<size_t>(y * screen_w + x);
            const int piece = pieces.at_pixel[i];
            if (piece >= 0 && figures.of_piece[static_cast<size_t>(piece)] == figure) {
                unit.px.set(x - x0, y - y0, strip.art[i]);
            }
        }
    }
    unit.center = x0 + x1 + 1;
    unit.hidden =
        do_touch(unit.px, strip.badge_l) || do_touch(unit.px, strip.badge_r) || do_touch(unit.px, strip.number);
    if (is_doubled(unit.px)) {
        unit.px = halve(unit.px);
        unit.big = true;
    }
    return unit;
}

inline Strip read_strip(const uint32_t* screen) {
    Strip strip;
    if (!screen || !ring_ready(screen)) {
        return strip;
    }
    const bool teal = !ring_shows(screen, false);
    read_badges_and_tabs(strip, screen, teal);
    cut_figures(strip, screen, teal);
    const Pieces pieces = find_pieces(strip.art);
    const Figures figures = find_figures(strip.art, pieces.list);
    strip.middle = find_middles(pieces, figures);
    for (size_t i = 0; i < figures.bodies.size(); ++i) {
        strip.units.push_back(read_unit(strip, pieces, figures, static_cast<int>(i)));
    }
    std::sort(strip.units.begin(), strip.units.end(), [](const Unit& a, const Unit& b) { return a.center < b.center; });
    strip.ok = !strip.units.empty();
    return strip;
}

} // namespace viewer_strip
