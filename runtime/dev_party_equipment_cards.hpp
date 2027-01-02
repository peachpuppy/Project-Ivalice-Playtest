#pragma once
#include "dev_party_equipment_state.hpp"
#include "dev_fitting_slots.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_item_cards.hpp"
#include "dev_box_content.hpp"
#include "dev_scroll_bar.hpp"
#include "dev_element_sign.hpp"
#include "dev_picture_limits.hpp"

namespace viewer_party_equipment {
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_fitting_room::Tracker;
using viewer_jobs_cards::box;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_shop_cards::Canvas;
using viewer_shop_cards::ink;

inline bool lettering(uint32_t p) {
    return p == 0xcfe7df || p == 0x1c243c;
}

template <class Test>
bool has_ink(const uint32_t* source, Rect place, Test is_ink) {
    for (int y = place.y; y < place.y + place.h; ++y) {
        for (int x = place.x; x < place.x + place.w; ++x) {
            if (is_ink(px(source, x, y))) {
                return true;
            }
        }
    }
    return false;
}

inline void pixels(const uint32_t* source, Canvas& c, Rect r, int x, int y) {
    ink(source, c, r, x, y, [](uint32_t) { return true; });
}

// Expand touch targets using pieces of the original widget. Every touch still
// goes through the game's normal input path, including the shoulder pair.
inline void target(Layout& hits, Rect source, Rect dest) {
    for (int y = 0; y < dest.h; y += source.h) {
        for (int x = 0; x < dest.w; x += source.w) {
            hits.map({source.x, source.y, std::min(source.w, dest.w - x), std::min(source.h, dest.h - y)}, dest.x + x,
                     dest.y + y);
        }
    }
}

inline void control(Canvas& c, Layout& hits, const uint32_t* lower, Rect glyphs, Rect dest, int key_width) {
    viewer_shop_cards::button_body(c, dest.x, dest.y, dest.w);
    const int x = dest.x + (dest.w - glyphs.w) / 2;
    const int y = dest.y + (16 - glyphs.h) / 2;
    ink(lower, c, glyphs, x, y, lettering);
    ink(lower, c, {glyphs.x, glyphs.y, key_width, glyphs.h}, x, y,
        [](uint32_t p) { return p == 0 || p == 0xffffef || p == 0x6d6d5d || p == 0xaeae96; });
    target(hits, glyphs, dest);
}

// The last lettered column of a word that starts right of column `from`; no gap inside a label is wider than 6.
inline int word_end(const uint32_t* lower, int from, int y) {
    int last = from;
    for (int x = from + 1; x < 256 && x - last <= 6; ++x) {
        for (int j = 0; j < 13 && last != x; ++j) {
            if (lettering(px(lower, x, y + j))) {
                last = x;
            }
        }
    }
    return last;
}

// A button's key and word in the player's language, from one column before the key to one column after the word.
// `english` is where they stand in English: another word is longer or shorter, and as the DS button always runs to the
// screen's edge, its key stands elsewhere too (Remove Equipment 157, "Retirer" 167).
inline Rect round_label(const uint32_t* lower, Rect english) {
    const int y = english.y;
    for (int x = 140; x < 200; ++x) {
        if (px(lower, x + 5, y) != 0 || px(lower, x + 6, y + 1) != 0xffffef || px(lower, x, y + 5) != 0 ||
            px(lower, x + 2, y + 5) != 0xffffef || px(lower, x + 9, y + 5) != 0xffffef ||
            px(lower, x + 11, y + 5) != 0) {
            continue;
        }
        const int last = word_end(lower, x + 11, y);
        if (last > x + 11) {
            return {x - 1, english.y, std::min(256, last + 2) - (x - 1), english.h};
        }
    }
    return english;
}

inline Rect shoulder_label(const uint32_t* lower, Rect english) {
    if (px(lower, 4, 179) != 0xffffef || px(lower, 20, 179) != 0xffffef) {
        return english;
    }
    const int last = word_end(lower, 33, english.y);
    return last > 33 ? Rect{english.x, english.y, last + 2 - english.x, english.h} : english;
}

// The button's body with the same margins around another word; the side at `right` or the left side stays in place.
inline Rect fitted(Rect body, Rect english, Rect label, bool right) {
    const int w = body.w + label.w - english.w;
    return {right ? body.x + body.w - w : body.x, body.y, w, body.h};
}

inline void item_info_control(Canvas& c, Layout& hits, const uint32_t* lower) {
    constexpr Rect english{0, 177, 78, 13};
    const auto label = shoulder_label(lower, english);
    control(c, hits, lower, label, fitted({3, 199, 94, 16}, english, label, false), 34);
}

// On the slots page the portrait starts at row 116. Keep the stats above it and
// tuck the meter strip under ABILITIES. Inventory has room below the stats.
namespace unit_page = viewer_jobs_cards::unit_page;
constexpr Rect status_panel{unit_page::stats_x, 1, 129, 113};
constexpr Rect slot_meters{254, 120, 127, 33};
constexpr Rect inventory_meters{3, 116, 129, 36};
constexpr int stat_pitch = 11;
constexpr int stat_top = unit_page::stats_y;
constexpr int stat_right = status_panel.x + unit_page::stat_inset + unit_page::stat_room;

// Use the spare baseline space below Move and Evasion to leave the last
// number clear of the border, without moving the panel into the portrait.
constexpr int equipment_stat_y(int row) {
    return stat_top + stat_pitch * row - (row > 0) - (row > 2);
}

// The unit's number, name and job in one line, or in two where they need more room (the job then begins under the
// number). Both lines are in our own letters, and the stats keep their rows.
inline void draw_identity(Canvas& canvas, const DrawData& data, const Tracker& unit) {
    constexpr int left = status_panel.x + 3, plate_w = status_panel.w - 6, text_x = left + 2;
    constexpr int one_line_room = 113, line_room = plate_w - 4;
    constexpr uint32_t plate = 0x003051, letter = 0xcfe7df, edge = 0x182038;
    const int number = unit.unit.unit_number;
    const auto name = (number < 10 ? "0" : "") + std::to_string(number) + " " + unit.name;
    const std::string job = unit.job_name;
    if (viewer_shop_cards::advance(data, name) + viewer_shop_cards::advance(data, job) <= one_line_room) {
        viewer_clan::rounded(canvas, left, 6, plate_w, 15, 2, plate);
        const int job_width = viewer_shop_cards::advance(data, job);
        viewer_job_bar::draw(canvas, status_panel.x + status_panel.w - 5 - job_width, 18, job_width, unit.job_bar);
        viewer_jobs_cards::text(canvas, data, text_x, 5, name);
        viewer_jobs_cards::right(canvas, data, status_panel.x + status_panel.w - 5, 5, job, letter);
        return;
    }
    // Eleven rows apart, a tail in the name and an accent in the job share only their outlines. The lowest tail ends on
    // row 25, two rows over the capital letters of the first stat.
    constexpr int name_y = 1, job_y = name_y + stat_pitch;
    viewer_clan::rounded(canvas, left, 3, plate_w, 23, 2, plate);
    viewer_job_bar::draw(canvas, text_x, 24, std::min(line_room, viewer_shop_cards::advance(data, job)), unit.job_bar);
    const auto name_steps = viewer_jobs_cards::accept::name_steps(data, name, line_room);
    const auto job_steps = viewer_jobs_cards::accept::name_steps(data, job, line_room);
    for (const int layer : {viewer_clan::outline_layer, viewer_clan::shadow_layer, viewer_clan::ink_layer}) {
        const uint32_t colour = layer == viewer_clan::ink_layer ? letter : edge;
        viewer_clan::letters(canvas, data, text_x, name_y, name, layer, colour, &name_steps);
        viewer_clan::letters(canvas, data, text_x, job_y, job, layer, colour, &job_steps);
    }
}

inline void draw_badge(Canvas& canvas, const DrawData& data, const uint32_t* upper, int x, int y) {
    // Comparison arrows can cover MVP. Its two ends still identify the badge.
    int badge = 0;
    bool covered = false;
    for (int row = 176; row < 184; ++row) {
        for (int column = 98; column < 124; ++column) {
            const auto pixel = px(upper, column, row);
            badge += pixel == 0x00a2aa || pixel == 0x006992 || pixel == 0x008aa2;
            covered |= pixel == 0x081828 || pixel == 0x28d3e3 || pixel == 0xeb8271;
        }
    }
    if (badge < 24) {
        return;
    }
    if (!covered) {
        pixels(upper, canvas, {98, 176, 26, 8}, x, y);
        return;
    }
    viewer_clan::rounded(canvas, x, y - 1, 25, 10, 1, 0x008aa2);
    const char* word = data.word(viewer_words::mvp);
    const int room = viewer_shop_cards::advance(data, "MVP") - viewer_shop_cards::advance(data, word);
    viewer_jobs_cards::text(canvas, data, x + 2 + std::max(0, room / 2), y - 3, word, 0x00b5bd, 0x005c78);
}

inline void status(Canvas& canvas, const DrawData& data, const Tracker& unit, const uint32_t* upper) {
    constexpr auto panel = status_panel;
    box(canvas, panel.x, panel.y, panel.w, panel.h, 0x073455, 0x55bfdb, 0x004979);
    draw_identity(canvas, data, unit);
    const auto race = viewer_shop::race_silhouette(unit.unit.race);
    // Only the first 26 columns of each 32-wide head carry ink. Leave a column
    // between the widest translated comparison and both the head and its badge.
    constexpr int emblem_x = 103;
    viewer_fitting_cards::page_sprite(canvas, data.assets->page_art, race, emblem_x, stat_top + 8);
    draw_badge(canvas, data, upper, emblem_x, stat_top + 44);

    // The game shows the item's contributions here. Keep its actual digits,
    // blanks and signed comparisons from the same picture as the selection.
    using Digits = viewer_fitting_room::PageDigits;
    const auto labels = viewer_jobs_cards::stat_words(data);
    constexpr int number_width = Digits::cell_w * Digits::cells;
    constexpr int label_x = panel.x + unit_page::stat_inset;
    constexpr int label_room = stat_right - label_x - number_width - 2;
    // Use a single edge for every row. A wider translation can use the blank
    // pixels to the left of the race emblem without running into the value.
    int number_right = stat_right;
    for (const auto* label : labels) {
        const int excess = viewer_shop_cards::advance(data, label) - label_room;
        number_right = std::max(number_right, stat_right + std::min(excess, 5));
    }
    const auto is_digit = [](uint32_t pixel) {
        return pixel == Digits::ink || ((pixel >> 16) > 180 && ((pixel >> 8) & 255) > 150 && (pixel & 255) < 90);
    };
    // The Spanish word for Resistance has a tail, which would stand on the lower border. The two last rows are then one
    // row higher.
    constexpr int letters_end = 12;
    const Rect last_label = viewer_clan::text_ink(data, labels.back());
    const int tail_room = last_label.y + last_label.h > letters_end ? 1 : 0;
    for (int row = 0; row < 8; ++row) {
        const int source_y = Digits::row_y[row] - 1;
        const int y = equipment_stat_y(row) - (row > 5 ? tail_room : 0);
        const Rect number{Digits::cell_right - number_width + 1, source_y, number_width, 10};
        // A long label also uses the cells that hold no digit. The Spanish word for Magick (55 columns) just fits beside
        // a number of two digits.
        int blank = 0;
        while (blank < number.w && !has_ink(upper, {number.x + blank, number.y, 1, number.h}, is_digit)) {
            ++blank;
        }
        viewer_jobs_cards::accept::whole_name(canvas, data, label_x, y - 2,
                                              label_room + number_right - stat_right + blank,
                                              labels[static_cast<size_t>(row)]);
        ink(upper, canvas, number, number_right - number_width, y, is_digit);
        ink(upper, canvas, {99, source_y, 22, 10}, number_right + 1, y,
            [](uint32_t pixel) { return pixel == 0x081828 || pixel == 0x28d3e3 || pixel == 0xeb8271; });
    }
}

inline void draw_meters(Canvas& canvas, const uint32_t* upper, Rect panel) {
    constexpr Rect level_and_bars{0, 44, 121, 29};
    box(canvas, panel.x, panel.y, panel.w, panel.h, 0x073455, 0x55bfdb, 0x004979);
    pixels(upper, canvas, level_and_bars, panel.x + (panel.w - level_and_bars.w) / 2,
           panel.y + (panel.h - level_and_bars.h) / 2);
}

inline void gear_heading(Canvas& c, const DrawData& d, int x, int y) {
    viewer_fitting_cards::page_sprite(c, d.assets->page_art, viewer_shop::sprite_equipment_1, x, y);
    viewer_fitting_cards::page_sprite(c, d.assets->page_art, viewer_shop::sprite_equipment_2, x + 32, y);
}

// The same columns fit the longest names without shifting the unit's stats.
constexpr Rect remove_pill{271, 155, 110, 16};
constexpr Rect help_pill{318, 174, 63, 16};
constexpr Rect close_help_pill{305, 174, 76, 16};
constexpr Rect remove_label{156, 161, 96, 14};
constexpr Rect help_key{166, 177, 36, 13};
constexpr int slot_row_y = 19; // canvas row of slot 0 (16 apart); Optimize at slot_row_y+80

struct SlotsPlaces {
    Rect list;
    Rect abilities;
    int row_x;
    int ability_x;
    int from_y;        // the DS row in which the first slot begins, 16 rows each
    bool has_optimize; // the row under the five slots
};

constexpr SlotsPlaces usual_slots{{133, 2, 125, 116}, {259, 3, 122, 107}, 136, 261, 53, true};

// The DS column of the list's lit left edge. The game moves it to the left when an item's name is longer than 88
// columns.
inline int slot_panel_edge(const uint32_t* lower) {
    constexpr int below_rows = 150;
    constexpr int usual_edge = 132;
    constexpr uint32_t dark = 0x0c0c24;
    constexpr uint32_t lit = 0x34beff;
    constexpr uint32_t ground = 0x3c6dd7;
    for (int x = 110; x < usual_edge; ++x) {
        if (px(lower, x - 1, below_rows) == dark && px(lower, x, below_rows) == lit &&
            px(lower, x + 1, below_rows) == ground) {
            return x;
        }
    }
    return usual_edge;
}

// The unit's slots, the marked one on its light band.
inline void slot_list(Canvas& c, Layout& hits, const DrawData& d, int marked, const uint32_t* lower,
                      const SlotsPlaces& places) {
    const Rect list = places.list;
    box(c, list.x, list.y, list.w, list.h, 0x103850, 0x76a5f4, 0x3973c9);
    gear_heading(c, d, list.x + 6, list.y + 6);
    const int panel_edge = slot_panel_edge(lower);
    const int row_right = list.x + list.w - 2;
    for (int i = 0; i < (places.has_optimize ? 6 : 5); ++i) {
        const int sy = i < 5 ? places.from_y + i * 16 : 135;
        const int dy = slot_row_y + (i < 5 ? i * 16 : 80);
        const int h = i < 5 ? 16 : 14;
        if (i == marked) {
            const int margin = places.row_x > list.x + 3 ? 4 : 2; // the closer list has no more room beside its rows
            viewer_clan::rounded(c, list.x + margin, dy, list.w - 2 * margin, h, 3, 0x31ace0);
        }
        const Rect content{panel_edge + 3, sy, row_right - places.row_x, h}; // cursor, icon and name
        ink(lower, c, content, places.row_x, dy, viewer_fitting_slots::is_letter);
        target(hits, content, {places.row_x, dy, content.w, h});
    }
}

inline void slot_help_control(Canvas& c, Layout& hits, const uint32_t* lower) {
    const auto label = round_label(lower, help_key);
    control(c, hits, lower, label, fitted(help_pill, help_key, label, true), 13);
}

inline void slots(Canvas& c, Layout& hits, const DrawData& d, const State& s, const uint32_t* lower,
                  const SlotsPlaces& places = usual_slots) {
    slot_list(c, hits, d, s.row, lower, places);
    // X is absent on empty slots and Optimize. Read the current control
    // instead of drawing an available-looking Remove command on every row.
    bool remove = false;
    for (int y = 162; y < 174; ++y) {
        for (int x = 172; x < 248; ++x) {
            remove |= px(lower, x, y) == 0xcfe7df;
        }
    }
    if (remove) {
        const auto label = round_label(lower, remove_label);
        control(c, hits, lower, label, fitted(remove_pill, remove_label, label, true), 13);
    }
    slot_help_control(c, hits, lower);
}

// The inventory sits beside the unit. Its ground holds the longest line about an item, 241 columns with its outline.
constexpr int inventory_x = 135;
constexpr int inventory_w = 246;
constexpr int inventory_name_x = inventory_x + 3;
constexpr int inventory_gap_x = inventory_name_x + 129;
constexpr int inventory_numbers_x = inventory_gap_x + 19;

inline void inventory_header(Canvas& c, Layout& hits, const uint32_t* lower, bool wide_header) {
    const int left = wide_header ? 64 : inventory_x + 2;
    const int top = wide_header ? 4 : 2;
    box(c, wide_header ? 2 : inventory_x, wide_header ? 1 : 0, wide_header ? 380 : inventory_w, wide_header ? 25 : 24,
        0x112f42, 0x739092, 0x395c6c);
    // The narrow card leaves some of the free columns between the kind's name and its icons out. Three stay between the
    // longest name and the first icon, and three between the arrow and the edge of the box.
    constexpr int name_end = 119;
    constexpr int columns_left_out = 15;
    const int icons = wide_header ? 256 : std::clamp(viewer_kind_bar::KindBar(lower).first_icon(), name_end, 136);
    const int icons_shift = left - columns_left_out;
    const int split = wide_header ? 256 : name_end;
    pixels(lower, c, {0, 4, split, 16}, left, top + 4);
    if (!wide_header) {
        pixels(lower, c, {icons, 4, 256 - icons, 16}, icons + icons_shift, top + 4);
    }
    // The selected category rises above the DS title bar. Its first rows
    // share the scanline with the room and the old top rule. Subtract that
    // backing using the empty part of the very same row.
    for (const int y : {0, 1, 2, 3, 20}) {
        std::array<uint32_t, 32> backing{};
        for (int i = 0; i < 32; ++i) {
            backing[i] = px(lower, 64 + i, y);
        }
        for (int x = 0; x < 256; ++x) {
            if (!wide_header && x >= split && x < icons) {
                continue;
            }
            const auto colour = px(lower, x, y);
            if (std::find(backing.begin(), backing.end(), colour) == backing.end()) {
                picture_limits::set_page_pixel(c, x + (!wide_header && x >= icons ? icons_shift : left), top + y,
                                               colour);
            }
        }
    }
    hits.map({0, 0, split, 21}, left, top);
    if (!wide_header) {
        hits.map({icons, 0, 256 - icons, 21}, icons + icons_shift, top);
    }
}

// The words under the list, line by line as the game sets them: its kind and element, an effect, up to three lines
// about it. The most of any item is four lines, in 134 of 411 items in English (three about the item, or an effect and
// two). `base` is the row the letters stand on. Letters reach 8 rows over it, brackets and accents up to 10, a "g" 2
// below.
struct ItemWords {
    struct Line {
        int first = 0;
        int base = 0;
        int last = 0;
    };

    std::array<Line, 4> line{};
    int count = 0;
    bool known = true; // false: more lines than any item has

    explicit ItemWords(const uint32_t* lower) {
        int above = 0;
        int drop = 0;
        bool in = false;
        for (int y = 113; y <= 174; ++y) {
            int now = 0;
            if (y < 174) {
                for (int x = 4; x <= 251; ++x) {
                    now += px(lower, x, y) == 0xcfe7df;
                }
            }
            if (now && !in && count && line[count - 1].last - line[count - 1].first < 3 &&
                y - line[count - 1].last <= 3) {
                --count;
                above = now;
                drop = 0;
                in = true;
                continue; // only dots or accents so far: the letters under them belong to them
            }
            if (now && !in) {
                if (count == 4) {
                    known = false;
                    return;
                }
                line[count] = {y, y, y};
                above = now;
                drop = 0;
                in = true;
                continue;
            }
            if (!in) {
                continue;
            }
            if (above - now > drop) {
                drop = above - now;
                line[count].base = y - 1;
            } // most letters end here
            above = now;
            if (now) {
                line[count].last = y;
            } else {
                ++count;
                in = false;
            }
        }
    }
};

inline bool item_words(Canvas& c, const uint32_t* lower, int top, int end) {
    const ItemWords words(lower);
    if (!words.known) {
        return false;
    }
    if (!words.count) {
        return true;
    }
    // 13 rows a line where there is room, as on the DS; four lines share what there is.
    int first = top + 13;
    int room = end - 6 - first;
    if (13 * (words.count - 1) > room) {
        first = top + 2 + words.line[0].base - words.line[0].first;
        room = end - 6 - first;
    }
    const int steps = std::max(1, words.count - 1);
    const int way = std::min(13 * (words.count - 1), room);
    if (way < 11 * (words.count - 1)) {
        return false; // closer, a letter's tail would touch an accent under it
    }
    // Outlines first: where two lines are close no letter loses a row to the outline of its neighbour.
    for (const uint32_t colour : {0x1c243cu, 0xcfe7dfu}) {
        for (int i = 0; i < words.count; ++i) {
            const auto& l = words.line[i];
            const Rect from{4, l.first - 1, 246, l.last - l.first + 3};
            const int y = first + way * i / steps - (l.base - from.y);
            // The longest lines reach column 249 with their outline. Beyond that a letter would be lost.
            int left = 256;
            for (int yy = 0; yy < from.h; ++yy) {
                for (int x = 4; x <= 251; ++x) {
                    if (lettering(px(lower, x, from.y + yy))) {
                        if (x >= 250) {
                            return false;
                        }
                        left = std::min(left, x);
                    }
                }
            }
            // Lines about the item stand 3 columns further right than its kind on the DS; here all begin at the same
            // column.
            const int to = inventory_x + 1 - (left >= 9 ? 3 : 0);
            ink(lower, c, from, to, y, [&](uint32_t p) { return p == colour; });
            if (i > 1 || colour != 0xcfe7df) {
                continue;
            }
            for (int x = from.x, last = -1; x < from.x + from.w; ++x) {
                bool letter = false;
                for (int yy = 0; yy < from.h && !letter; ++yy) {
                    letter = lettering(px(lower, x, from.y + yy));
                }
                if (!letter) {
                    continue;
                }
                if (last >= 0 && x - last - 1 > viewer_element_sign::widest_word_space) {
                    ink(lower, c, {last + 1, l.base - 11, x - last - 1, 15}, to + last + 1 - from.x,
                        y + l.base - 11 - from.y, viewer_element_sign::is_sign);
                }
                last = x;
            }
        }
    }
    return true;
}

constexpr int details_end = 154;
constexpr int strip_y = 155;

// The game's list has a row every 18 pixels, and an item's picture is 16 pixels high. The first picture begins one row
// higher in French and Spanish than in English. The dark heading over the list tells which: only the English one still
// covers row 35. Compared with the heading itself, so that a dimmed screen gives the same answer.
inline int first_picture_y(const uint32_t* lower_screen) {
    constexpr int heading_y = 31;
    constexpr int last_english_heading_y = 35;
    for (const int x : {20, 30, 90}) {
        if (px(lower_screen, x, last_english_heading_y) != px(lower_screen, x, heading_y)) {
            return 38;
        }
    }
    return 39;
}

// The list's box begins on canvas row 24. Its heading ends right over the first row of the list.
constexpr int list_box_y = 24;
constexpr int list_rows_y = 37;

// The words over the list, on their dark band. In French the band is low, and an accent reaches the box's upper edge.
inline void inventory_heading(Canvas& canvas, const uint32_t* lower_screen) {
    constexpr int edge_y = 23;
    const int end_y = first_picture_y(lower_screen) - 3;
    const int down = list_rows_y - end_y;
    const int first_y = std::max(edge_y + 1, list_box_y + 2 - down); // under the two rows of our box's own edge
    // The edge's light line shines through a little differently in every column. Only an accent on it is dark.
    const auto is_accent = [](uint32_t pixel) { return (pixel >> 8 & 255) < 0x40; };
    for (const auto [from_x, columns, to_x] :
         {std::array{17, 129, inventory_name_x}, std::array{146, 90, inventory_numbers_x}}) {
        ink(lower_screen, canvas, {from_x, edge_y, columns, 1}, to_x, edge_y + down, is_accent);
        pixels(lower_screen, canvas, {from_x, first_y, columns, end_y - first_y}, to_x, first_y + down);
    }
    for (int y = first_y; y < end_y; ++y) {
        viewer_clan::band(canvas, inventory_gap_x, y + down, 19, 1, px(lower_screen, 141, y));
    }
}

// The bar's column on the DS's lower screen.
inline int inventory_bar_column(const uint32_t* lower_screen) {
    constexpr int english_column = 229;
    const int wide_row = first_picture_y(lower_screen) - 1 + viewer_scroll_bar::arrow_rows - 1;
    return viewer_scroll_bar::left_column(lower_screen, wide_row, english_column);
}

// The bar beside the list, with a free row over it and one between it and the lower edge of the list's box.
inline void inventory_scroll_bar(Canvas& canvas, Layout& hits, const uint32_t* lower_screen, int rows_end) {
    constexpr int ds_rows = 72;
    constexpr int wide_x = inventory_x + inventory_w - 3 - viewer_scroll_bar::arrow_columns;
    constexpr int wide_y = list_rows_y + 1;
    const int ds_y = first_picture_y(lower_screen) - 1;
    const int ds_x = inventory_bar_column(lower_screen);
    const int rows = rows_end - 1 - wide_y;
    for (int row = 0; row < rows; ++row) {
        const Rect source{ds_x, ds_y + viewer_scroll_bar::source_row(row, ds_rows, rows),
                          viewer_scroll_bar::arrow_columns, 1};
        ink(lower_screen, canvas, source, wide_x, wide_y + row, viewer_scroll_bar::is_bar_pixel);
        hits.map(source, wide_x, wide_y + row);
    }
}

// The ground between an item's name and its numbers, to fill the wider gap of our list with. The longest names, 94
// columns wide, end with their dark outline on the usual column; three columns on, every row is free.
inline uint32_t ground_beside_name(const uint32_t* lower_screen, int y) {
    constexpr int usual_column = 141;
    constexpr int free_column = 144;
    const uint32_t usual = px(lower_screen, usual_column, y);
    const bool is_outline = (usual & 255) < 0x50;
    return is_outline ? px(lower_screen, free_column, y) : usual;
}

inline bool inventory(Canvas& c, Layout& hits, const State& s, const uint32_t* lower) {
    const int count = std::min(4, s.length - s.first);
    if (count <= 0 || s.row < s.first || s.row >= s.first + count) {
        return false;
    }
    inventory_header(c, hits, lower, false);
    const int details_y = std::max(77, 39 + 16 * count);
    box(c, inventory_x, list_box_y, inventory_w, details_y - list_box_y, 0x15384e, 0x759cea, 0x3861ba);
    const bool has_scroll_bar = s.length > 4;
    const int numbers_w = has_scroll_bar ? inventory_bar_column(lower) - 146 : 90;
    inventory_heading(c, lower);
    for (int i = 0; i < count; ++i) {
        const int sy = first_picture_y(lower) + 18 * i;
        const int dy = list_rows_y + 16 * i;
        const int h = 16;
        pixels(lower, c, {17, sy, 129, h}, inventory_name_x, dy);
        for (int y = 0; y < h; ++y) {
            viewer_clan::band(c, inventory_gap_x, dy + y, 19, 1, ground_beside_name(lower, sy + y));
        }
        pixels(lower, c, {146, sy, numbers_w, h}, inventory_numbers_x, dy);
        target(hits, {19, sy, 206, h}, {inventory_name_x, dy, 225, h});
    }
    if (has_scroll_bar) {
        inventory_scroll_bar(c, hits, lower, list_rows_y + 16 * count);
    }
    box(c, inventory_x, details_y, inventory_w, details_end - details_y, 0x173543, 0x77a2a2, 0x385c6b);
    if (!item_words(c, lower, details_y, details_end)) {
        return false;
    }
    item_info_control(c, hits, lower);
    viewer_shop_cards::back(lower, c, hits, 341, 198);
    return true;
}

// One taught ability as the DS top screen shows it, up to the last column a name reaches: French has names of 99
// columns that end on 253 (the panel goes on to the screen's edge there).
constexpr Rect skill_row(int i) {
    return {137, 88 + i * 32, 117, 31};
}

// The teal ground of the DS's ABILITIES panel. Its green and blue stay alike when the game dims the page; the room
// behind the panel is clearly blue.
inline bool is_abilities_ground(uint32_t pixel) {
    const unsigned red = (pixel >> 16) & 255;
    const unsigned green = (pixel >> 8) & 255;
    const unsigned blue = pixel & 255;
    return green > red && 4 * blue <= 5 * green && 4 * green <= 5 * blue;
}

// The panel of the DS's upper screen comes in from the right, and goes out there. How many columns it is still away
// from its place; as many as an ability row is wide when nothing of it can be seen.
inline int item_panel_distance(const uint32_t* upper_screen) {
    const Rect first_row = skill_row(0);
    constexpr int looked_at_rows = 62; // two abilities, with free ground around their names
    for (int column = 0; column < first_row.w; ++column) {
        int ground_rows = 0;
        for (int y = first_row.y; y < first_row.y + looked_at_rows; ++y) {
            if (is_abilities_ground(px(upper_screen, first_row.x + column, y))) {
                ++ground_rows;
            }
        }
        if (2 * ground_rows >= looked_at_rows) {
            return column;
        }
    }
    return first_row.w;
}

// Our card is in its place at once: what the game's panel has not uncovered yet stays empty, and never shows the room.
inline Rect part_on_item_panel(Rect source, int distance) {
    const int hidden = std::min(distance, source.w);
    return {source.x + hidden, source.y, source.w - hidden, source.h};
}

inline void draw_ability_row(Canvas& canvas, const uint32_t* upper_screen, int ability, int wide_x, int wide_y) {
    const Rect row = skill_row(ability);
    const Rect visible = part_on_item_panel(row, item_panel_distance(upper_screen));
    ink(upper_screen, canvas, visible, wide_x + visible.x - row.x, wide_y, [](uint32_t pixel) {
        const bool is_panel = pixel == 0x08b2b2 || pixel == 0x2092aa || pixel == 0x18eba2; // ground and its two edges
        return !is_panel;
    });
}

// The slots page: the DS top screen always shows the ABILITIES panel, empty or not; here it is a column of up to
// three complete rows (the game's exact AP meter, digits or MASTER stamp, A/R/P art, job badge and spelling).
inline void slot_ability_column(Canvas& c, const DrawData& d, const uint32_t* upper, int count,
                                const SlotsPlaces& places) {
    const Rect r = places.abilities;
    box(c, r.x, r.y, r.w, r.h, 0x07576b, 0x62cfcc, 0x08b2b2);
    viewer_fitting_cards::page_sprite(c, d.assets->page_art, viewer_shop::sprite_abilities_1, r.x + 7, r.y + 3);
    viewer_fitting_cards::page_sprite(c, d.assets->page_art, viewer_shop::sprite_abilities_2, r.x + 39, r.y + 3);
    for (int i = 0; i < count; ++i) {
        const int y = r.y + 12 + i * 31;
        if (i) {
            viewer_clan::band(c, r.x + 5, y - 1, r.w - 10, 1, 0x148b9c);
        }
        draw_ability_row(c, upper, i, places.ability_x, y);
    }
}

inline void item_details(Canvas& c, const DrawData& d, const Tracker& t, const uint32_t* upper, bool slot, int count,
                         const State& s, const SlotsPlaces& places = usual_slots) {
    if (slot) {
        slot_ability_column(c, d, upper, count, places);
        return;
    }
    const int y = strip_y;
    if (count) {
        box(c, 3, y, count == 1 ? 184 : 377, 43, 0x07576b, 0x62cfcc, 0x08b2b2);
        viewer_fitting_cards::page_sprite(c, d.assets->page_art, viewer_shop::sprite_abilities_1, 10, y + 3);
        viewer_fitting_cards::page_sprite(c, d.assets->page_art, viewer_shop::sprite_abilities_2, 42, y + 3);
        for (int i = 0; i < count; ++i) {
            const int x = 10 + i * (count == 2 ? 187 : 124);
            if (i) {
                viewer_clan::band(c, x - 5, y + 12, 1, 28, 0x148b9c);
            }
            // Copy the same complete row for mastered and unmastered skills.
            // This keeps the game's exact AP meter, digits or MASTER stamp,
            // A/R/P art, any job badge, and its full spelling together.
            draw_ability_row(c, upper, i, x, y + 10);
        }
    }
    if (count >= 2 && s.slot >= 0 && s.slot < 5) {
        // A full-width strip leaves no room for the equipment box; keep its
        // "was" reminder in the strip's empty header row instead, clear of the ability's name under it.
        const auto& was = t.equipment[s.slot];
        if (was.ok && t.shown.id != was.id && was.name[0]) {
            const auto label = std::string(d.word(viewer_words::was)) + was.name;
            viewer_jobs_cards::text(c, d, 374 - viewer_shop_cards::advance(d, label), y - 2, label, 0x87b9bf, 0x1a4055);
        }
    }
    if (count <= 1) {
        const int x = count ? 191 : 3;
        box(c, x, y, 381 - x, 43, 0x15384e, 0x759cea, 0x3672d3);
        gear_heading(c, d, x + 8, y + 3);
        constexpr Rect item_name{139, 56, 115, 17};
        const Rect visible = part_on_item_panel(item_name, item_panel_distance(upper));
        ink(upper, c, visible, x + 8 + visible.x - item_name.x, y + 14,
            [](uint32_t p) { return p != 0x3071db && p != 0x1859ba; });
        if (s.slot >= 0 && s.slot < 5) {
            const auto& was = t.equipment[s.slot];
            if (was.ok && t.shown.id != was.id && was.name[0]) {
                const auto label = std::string(d.word(viewer_words::was)) + was.name;
                viewer_jobs_cards::text(c, d, x + 8, y + 28, label, 0x87b9bf, 0x1a4055);
            }
        }
    }
}

// Help (Y) on the slots page, in the Jobs card's Help style: the game's own box colours and its lettering at
// the original size (complete lines, as the inventory page repacks its description), in a box at the bottom
// left over the ABILITIES strip, so the slot list, every stat and the Remove/Help controls stay visible. A long
// Help grows the box upward over the units (owner, Dec 11: "temporary covering of units can work").
// The game's box covers DS rows 4-76 (252x72 at 2,4 plus its shadow), hiding slot rows 0-1 and the top of the
// units block; the view takes those rows from the same picture without the box (dev_equipment_under_help.hpp).
constexpr int help_cover = 78;
constexpr int help_least = 50; // the Help box's height for up to three lines

// Match the game's full 252 columns, including both edges. Even the shadow
// stops before the level and HP strip on the tallest Help pages.
constexpr Rect help_panel(int height) {
    return {1, 211 - height, 252, height};
}

static_assert(help_panel(80).x + help_panel(80).w + 1 <= slot_meters.x);
static_assert(help_panel(80).y > usual_slots.list.y + usual_slots.list.h);

// The words of the game's Help box. Empty rows between its lines are left out, so our box is lower.
struct HelpText {
    Rect area; // the game's box on the lower screen
    std::vector<std::pair<int, int>> lines;
    int height = 0; // of our box around them; 0: there are no words that we can read
};

inline HelpText read_help_text(const uint32_t* lower) {
    HelpText help;
    help.area = viewer_item_cards::message_box(lower);
    const Rect& area = help.area;
    std::array<bool, 72> used{};
    const int top = area.y + 1;
    const int rows = area.h - 2;
    if (area.x > 4 || area.y > 8 || area.w < 240 || area.w > help_panel(help_least).w ||
        rows > static_cast<int>(used.size()) || !viewer_item_cards::has_message_text(lower, area)) {
        return help;
    }
    for (int j = 0; j < rows; ++j) {
        for (int x = area.x + 2; x < area.x + area.w - 2; ++x) {
            used[j] = used[j] || viewer_box_content::is_in_blue_box(px(lower, x, top + j));
        }
    }
    int text = 0;
    for (int j = 0; j < rows;) {
        if (!used[j]) {
            ++j;
            continue;
        }
        int end = j + 1;
        while (end < rows && used[end]) {
            ++end;
        }
        help.lines.push_back({j, end});
        text += end - j + 1;
        j = end;
    }
    help.height = help.lines.empty() ? 0 : std::max(help_least, text + 7);
    return help;
}

inline void draw_help_text(Canvas& c, const uint32_t* lower, const HelpText& help, const Rect& panel) {
    box(c, panel.x, panel.y, panel.w, panel.h, 0x123449, 0x75dfd7, 0x247d86);
    int dest = panel.y + 5;
    for (const auto& [a, b] : help.lines) {
        const Rect line{help.area.x + 2, help.area.y + 1 + a, help.area.w - 4, b - a};
        ink(lower, c, line, panel.x + 2, dest, viewer_box_content::is_in_blue_box);
        dest += b - a + 1;
    }
}

inline bool help_box(Canvas& c, Layout& hits, const DrawData& d, const uint32_t* lower, int* drawn_h = nullptr) {
    const HelpText help = read_help_text(lower);
    if (!help.height) {
        return false;
    }
    const Rect panel = help_panel(help.height);
    if (drawn_h) {
        *drawn_h = panel.h;
    }
    draw_help_text(c, lower, help, panel);
    // Rows 0-1 lie under the game's box on the DS: a tap there would land on the Help box, not the slot.
    // The list slides left on the original screen for long item names. Help
    // covers both of the first two rows regardless of that horizontal offset.
    std::erase_if(hits.pieces, [](const viewer_clan::Piece& piece) { return piece.source.y < help_cover; });
    // A tap on the box closes Help, like Y (the game's own Y Help control).
    target(hits, help_key, panel);
    {
        // Over the whole Help control, however long its word: Y / this pill now closes Help.
        Rect pill = fitted(help_pill, help_key, round_label(lower, help_key), true);
        if (pill.w < close_help_pill.w) {
            pill = close_help_pill;
        }
        viewer_shop_cards::button_body(c, pill.x, pill.y, pill.w);
        const char* label = d.word(viewer_words::close_help);
        const int x = pill.x + (pill.w - 16 - viewer_shop_cards::advance(d, label)) / 2;
        ink(lower, c, {167, 177, 12, 13}, x, pill.y + 1,
            [](uint32_t v) { return v == 0 || v == 0x6d6d5d || v == 0xaeae96 || v == 0xffffef; });
        viewer_clan::label(c, d, x + 16, pill.y, label, 0xe7a634, 0xcf8e3c, 0x382818);
        target(hits, help_key, pill);
    }
    return true;
}

// The page's cards, over the scene that the canvas has already.
inline bool draw_page(Canvas& c, Layout& hits, const State& s, const Tracker& t, const viewer_law::Assets& assets,
                      const uint32_t* upper, const uint32_t* lower, const uint32_t* help_screen = nullptr,
                      int* help_h = nullptr, Canvas* under_help = nullptr) {
    hits.pieces.clear();
    if (!s.interactive || !upper || !lower || !assets.font.ok() || !assets.page_art.ok() || !t.unit.ok || !t.name[0] ||
        !t.job_name[0]) {
        return false;
    }
    const bool slot = s.page == Page::slots;
    const int count = t.shown.ok ? t.shown.ability_count : 0;
    if (count < 0 || count > 3) {
        return false;
    }
    const DrawData d{&assets};
    const SlotsPlaces& places = usual_slots;
    status(c, d, t, upper);
    draw_meters(c, upper, slot ? slot_meters : inventory_meters);
    if (slot) {
        slots(c, hits, d, s, lower, places);
    } else if (s.page != Page::inventory || !inventory(c, hits, s, lower)) {
        hits.pieces.clear();
        return false;
    }
    item_details(c, d, t, upper, slot, count, s, places);
    if (slot && s.help == Help::open && under_help) {
        *under_help = c;
    }
    if (slot && s.help == Help::open && (!help_screen || !help_box(c, hits, d, help_screen, help_h))) {
        hits.pieces.clear();
        return false;
    }
    return true;
}

// Change Equipment of the map and of Dispatch: the page over the roster.
inline bool draw(Canvas& c, Layout& hits, const State& s, const Tracker& t, const viewer_law::Assets& assets,
                 const viewer_shop::IconMemory&, const uint32_t* upper, const uint32_t* lower, const uint32_t* wide,
                 int stride, const uint8_t*, const uint32_t* help_screen = nullptr, int* help_h = nullptr,
                 Canvas* under_help = nullptr) {
    if (!wide || stride < 256) {
        hits.pieces.clear();
        return false;
    }
    viewer_jobs::roster_scene(c, wide, stride);
    return draw_page(c, hits, s, t, assets, upper, lower, help_screen, help_h, under_help);
}

// The Optimize question over the held slots card. The game halves everything
// behind its box; do the same to the card, then copy the box itself at its DS
// place (spare build 23 frame 3020: outline x 16-239 + shadow 240, y 17-86 +
// shadow 87 inside the window's 15,16 226x72). Pixels matching the window's
// outer ring on the same row are the background showing at the rounded
// corners. The box is copied only once its outline is complete (it is drawn
// a few frames after the window opens).
inline void dim(Canvas& c, int size = viewer_prompt::full) {
    for (auto& p : c) {
        p = viewer_prompt::toward(p & 0xffffffu, (p >> 1) & 0x7f7f7fu, size);
    }
}

// The empty box while the game opens or closes it: the question's outline is x+1,y+1 to 2,2 short of
// the window (16-239 x 17-86 of 15,16 226x72); Help stands where help_box puts it.
inline void moving_box(Canvas& c, Rect settled, int size) {
    const Rect r = viewer_prompt::grown(settled, size);
    if (r.w >= 8 && r.h >= 5) {
        box(c, r.x, r.y, r.w, r.h, 0x123449, 0x75dfd7, 0x247d86);
    }
}

inline Rect question_outline(const State& s) {
    return {s.box_x + 1, s.box_y + 1, s.box_w - 2, s.box_h - 2};
}

inline bool question_box(Canvas& c, Layout& hits, const uint32_t* lower, const State& s) {
    hits.pieces.clear();
    const int x = s.box_x;
    const int y = s.box_y;
    const int w = s.box_w;
    const int h = s.box_h;
    if (!lower || w < 64 || h < 32 || x < 0 || y < 0 || x + w > 255 || y + h > 192) {
        return false;
    }
    auto at = [&](int px, int py) { return picture_limits::ds_pixel(lower, px, py); };
    for (int py = y + 3; py < y + h - 4; ++py) {
        if (at(x + 1, py) || at(x + w - 2, py)) {
            return false;
        }
    }
    for (int px = x + 3; px < x + w - 4; ++px) {
        if (at(px, y + 1) || at(px, y + h - 2)) {
            return false;
        }
    }
    for (int py = y + 1; py < y + h; ++py) {
        const auto left = at(x, py);
        const auto right = at(x + w, py);
        for (int px = x + 1; px < x + w; ++px) {
            const auto p = at(px, py);
            if (p != left && p != right) {
                picture_limits::set_page_pixel(c, px, py, p);
            }
        }
    }
    hits.map({x + 1, y + 1, w - 2, h - 2}, x + 1, y + 1);
    return true;
}

#include "dev_party_equipment_jobs.hpp"
} // namespace viewer_party_equipment
