#pragma once
#include "dev_jobs_cards.hpp"
#include "dev_picture_limits.hpp"
#include "dev_unit_monument.hpp"
#include "dev_selected_unit_state.hpp"
#include "dev_selected_unit_layer.hpp"
#include <functional>
#include <utility>
#include <array>

namespace viewer_selected_unit {
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_fitting_room::Tracker;
using viewer_jobs_cards::box;
using viewer_jobs_cards::text;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_shop_cards::Canvas;

// Selecting a unit adds a command list and description over the formation. The header, portrait,
// stats, equipment, abilities and buttons stay in their roster positions. The wider Sort Units
// dialog needs the entire width above the formation, so it uses the compact stats band.
struct Pills {
    Rect select;
    Rect items;
    Rect back;
};

// "Select" with three free columns before the rim, in each language.
constexpr int select_w = 51;
constexpr int select_w_french = 53;
constexpr int select_w_spanish = 49;
constexpr Pills roster_pills{{132, 180, select_w, 16}, {186, 180, 74, 16}, {210, 198, 49, 16}};
// The game's words for Item List and Back are wider in French and Spanish, and so is the French "Select". The roster's
// Select stands beside Back there, left of it: the three no longer fit in one row over the other two.
using dev_game_language::Language;

constexpr Pills roster_pills_of(Language l) {
    return l == Language::french    ? Pills{{151, 198, select_w_french, 16}, {186, 180, 74, 16}, {207, 198, 52, 16}}
           : l == Language::spanish ? Pills{{155, 198, select_w_spanish, 16}, {164, 180, 96, 16}, {207, 198, 52, 16}}
                                    : roster_pills;
}

inline uint32_t key_at(int x, int y, const Pills& p) {
    if (p.select.contains(x, y)) {
        return DEV_BUTTON_A;
    }
    if (p.items.contains(x, y)) {
        return DEV_BUTTON_X;
    }
    if (p.back.contains(x, y)) {
        return DEV_BUTTON_B;
    }
    return 0;
}

// The game's (X) picture from its own Item List tab. It can be read only while the tab stands
// at full brightness, so the caller keeps the last one for the fades (story file 1, frames
// 2803-2804: the icon changed to the drawn one as the fade began). Ink colours only, 0x80000000
// = not ink.
struct KeyPicture {
    std::array<uint32_t, 12 * 13> ink{};
    bool ok = false;

    void read(const uint32_t* lower, int x, int y) {
        for (int j = 0; j < 13; ++j) {
            for (int i = 0; i < 12; ++i) {
                const uint32_t v = px(lower, x + i, y + j);
                ink[static_cast<size_t>(j * 12 + i)] =
                    v == 0 || v == 0xffffef || v == 0x6d6d5d || v == 0xaeae96 ? v : 0x80000000u;
            }
        }
        ok = true;
    }

    void draw(Canvas& c, int x, int y) const {
        for (int j = 0; j < 13; ++j) {
            for (int i = 0; i < 12; ++i) {
                const uint32_t v = ink[static_cast<size_t>(j * 12 + i)];
                if (v != 0x80000000u) {
                    picture_limits::set_page_pixel(c, x + i, y + j, v);
                }
            }
        }
    }
};

inline void items_legend(Canvas& c, const DrawData& d, const uint32_t* lower, Rect r, KeyPicture* kept = nullptr) {
    const char* label = d.word(viewer_words::item_list);
    viewer_shop_cards::button_body(c, r.x, r.y, r.w);
    const int x = r.x + (r.w - 16 - viewer_shop_cards::advance(d, label)) / 2;
    // The source tab can be anchored to the wide field's edge, moving its
    // glyph within the original viewport. Its level top rim locates the cap.
    int cap = 140;
    while (cap < 243 && !(px(lower, cap, 177) == 0x652c0c && px(lower, cap, 178) == 0xffcf55)) {
        ++cap;
    }
    KeyPicture now;
    if (cap < 243 && viewer_fitting_room::x_tab_at_bottom(lower)) {
        now.read(lower, cap + 1, 177);
        if (kept) {
            *kept = now;
        }
    } else if (kept) {
        now = *kept;
    }
    if (now.ok) {
        now.draw(c, x, r.y + 1);
    } else {
        viewer_clan::draw_badge(c, d, x, r.y + 2, "X");
    }
    viewer_clan::label(c, d, x + 16, r.y, label, 0xe7a634, 0xcf8e3c, 0x382818);
}

// The same message box carries both the selected job's description and the
// game's command-specific Help. Keep the actual glyphs, punctuation and spaces.
inline bool message_ink(uint32_t v) {
    return v == 0xcfe7df || v == 0x1c243c;
}

struct Word {
    Rect source;
    int space;
};

// The two native text windows have different anchors. Game state already
// owns the Unit Menu; these intact interior rows locate its rendered text.
inline Rect message_area(const uint32_t* lower, Rect help_box) {
    constexpr int frame = 3;
    if (help_box.w) {
        return {help_box.x + frame, help_box.y + frame, help_box.w - 2 * frame + 1, help_box.h - 2 * frame + 1};
    }
    constexpr Rect interiors[] = {{5, 7, 247, 51}, {3, 19, 250, 51}};
    for (const Rect r : interiors) {
        bool flat = true;
        for (int x = r.x; flat && x < r.x + r.w; x += 4) {
            flat = px(lower, x, r.y) == 0x247d86;
        }
        if (flat && px(lower, r.x, r.y + r.h - 1) == 0x247d86) {
            return r;
        }
    }
    return {};
}

inline std::vector<Word> message_words(const uint32_t* lower, Rect help_box = {}) {
    constexpr int letter_rows = 12;
    std::vector<Word> words;
    const auto area = message_area(lower, help_box);
    if (!area.w) {
        return words;
    }
    const int end = area.x + area.w - 2;
    for (int y = area.y + 4; y + letter_rows <= area.y + area.h; y += 16) {
        int first = -1;
        int last = -1;
        int gap = 0;
        for (int x = area.x + 3; x <= end; ++x) {
            bool ink = false;
            if (x < end) {
                for (int j = 0; j < 12; ++j) {
                    ink |= message_ink(px(lower, x, y + j));
                }
            }
            if (!ink && first >= 0 && (x - last >= 2 || x == end)) {
                words.push_back({{first, y, last - first + 1, 12}, gap});
                first = -1;
            }
            if (ink) {
                if (first < 0) {
                    first = x;
                    gap = last < 0 ? 3 : x - last - 1;
                }
                last = x;
            }
        }
    }
    return words;
}

struct WordPosition {
    Rect source;
    int x;
    int y;
};

// The race emblem includes three rows above the head. Leave the selected unit's
// 32-pixel cell clear between the stats and the commands when the text fits.
constexpr Rect race_mark{260, 32, 32, 35}; // Between the command list and the Equipment border.
constexpr Rect command_box{148, 24, 111, 76};
constexpr Rect words_box{148, 102, 114, 76};
constexpr Rect wide_words{132, 102, 130, 76};
constexpr Rect widest_words{126, 102, 136, 76}; // Up to the HP card, which ends at column 124.
constexpr Rect menu_box{3, 49, 262, 48}; // Sort Units expands across the formation.
constexpr int command_top = command_box.y + 14;
constexpr int command_h = 12;
constexpr int words_lines = 6;
constexpr int word_margin = 4;
constexpr int words_width = words_box.w - 2 * word_margin;
constexpr int letter_height = 12;

constexpr Rect interior(Rect area) {
    constexpr int rim = 2;
    return {area.x + rim, area.y + rim, area.w - 2 * rim, area.h - 2 * rim};
}

constexpr Rect words_inside = interior(words_box);
static_assert(wide_words.x + wide_words.w == words_box.x + words_box.w && wide_words.h == words_box.h);
static_assert(widest_words.x + widest_words.w == words_box.x + words_box.w && widest_words.h == words_box.h);
static_assert(words_lines * letter_height == words_inside.h);
static_assert(words_inside.w >= words_width);

// Cover the full card even for the shorter French tutorial. Map the overlapping
// native area last so taps there still reach the exact same spot.
inline void map_help(Layout& hits, const State& page, Rect area = words_box) {
    if (!page.passive_help || !page.description_ready) {
        return;
    }
    constexpr int margin = 7;
    const Rect& source = page.help_box;
    const int tile_height = std::max(1, source.h - 2 * margin);
    for (int y = 0; y < area.h; y += tile_height) {
        const int height = std::min(tile_height, area.h - y);
        hits.map({source.x + margin, source.y + margin, area.w, height}, area.x, area.y + y);
    }
    const int width = std::min(source.w - 2 * margin, area.w);
    const int height = std::min(source.h - margin, area.h);
    hits.map({source.x + margin, source.y + margin, width, height}, area.x, area.y);
}

// Retain all twelve rows of each letter, including the last descender. Try the
// original spaces first, then reduce only the gaps between words to fit.
constexpr int narrow_gap = 2;
constexpr int narrowest_gap = 1; // the letters' dark edges count as letters, so words still stand apart

inline bool place_words(const std::vector<Word>& words, std::vector<WordPosition>& result, Rect area = words_box,
                        int smallest_gap = narrow_gap) {
    const int room = area.w - 2 * word_margin;
    for (const int gap_limit : {room, 3, narrow_gap, narrowest_gap}) {
        if (gap_limit < smallest_gap) {
            break;
        }
        result.clear();
        int used = 0;
        int row = 0;
        for (const auto& word : words) {
            int gap = used ? std::min(word.space, gap_limit) : 0;
            if (used + gap + word.source.w > room) {
                ++row;
                used = 0;
                gap = 0;
            }
            if (row >= words_lines || word.source.w > room) {
                break;
            }
            const int x = area.x + word_margin + used + gap;
            result.push_back({word.source, x, words_inside.y + letter_height * row});
            used += gap + word.source.w;
        }
        if (result.size() == words.size()) {
            return true;
        }
    }
    result.clear();
    return false;
}

inline bool fit_description(const std::vector<Word>& words, std::vector<WordPosition>& positions, Rect& area) {
    area = words_box;
    if (place_words(words, positions, area)) {
        return true;
    }
    // A complete translation takes priority over the selected sprite.
    area = wide_words;
    if (place_words(words, positions, area)) {
        return true;
    }
    area = widest_words;
    return place_words(words, positions, area, narrowest_gap);
}

// A translated command can use the gap before the stats. Keep the right edge
// still, leaving the entire race emblem visible and the roster controls in place.
using CommandNames = std::array<std::string, 5>;
constexpr int command_inset = 4;
constexpr int command_left = command_box.x + command_inset;
constexpr int command_width = command_box.w - 2 * command_inset;
static_assert(command_left + command_width < race_mark.x);
constexpr int label_padding = 24; // Outer insets, cursor and the space after the last letter.

inline Rect command_panel(const DrawData& data, const CommandNames& names, int count, Rect stats) {
    Rect panel = command_box;
    for (int row = 0; row < count; ++row) {
        const int width = viewer_shop_cards::advance(data, names[static_cast<size_t>(row)]);
        panel.w = std::max(panel.w, width + label_padding);
    }
    const int edge = command_box.x + command_box.w;
    const int available = edge - (stats.x + stats.w + 2);
    if (panel.w > available) {
        // Use the same closer spacing as the equipment card, without dropping letters.
        if (available < command_box.w) {
            return {};
        }
        const int room = available - label_padding;
        for (int row = 0; row < count; ++row) {
            const auto& name = names[static_cast<size_t>(row)];
            int used = 0;
            for (int step : viewer_jobs_cards::accept::name_steps(data, name, room)) {
                used += step;
            }
            if (used > room) {
                return {};
            }
        }
        panel.w = available;
    }
    panel.x = edge - panel.w;
    return panel;
}

// Repeat the native hit strip over the whole row, even for short translated labels.
inline void map_command(Layout& hits, const State& page, int row, Rect area) {
    constexpr int margin = 7;
    constexpr int native_row_height = 16;
    const int native_width = std::max(1, 256 - page.rest - 2 * margin);
    const int native_y = page.y + native_row_height * (row + 1);
    for (int offset = 0; offset < area.w;) {
        const int length = std::min(native_width, area.w - offset);
        hits.map({page.x + margin, native_y, length, area.h}, area.x + offset, area.y);
        offset += length;
    }
}

inline void commands(Canvas& canvas, const DrawData& data, Layout& hits, const State& page, const CommandNames& names,
                     Rect panel, bool input) {
    const int x = panel.x + command_inset;
    const int width = panel.w - 2 * command_inset;
    const int room = panel.w - label_padding;
    for (int row = 0; row < page.commands; ++row) {
        const int y = command_top + command_h * row;
        const bool selected = row == page.row;
        if (selected) {
            viewer_clan::rounded(canvas, x, y, width, command_h, 3, 0x34dfbc);
            viewer_clan::rounded(canvas, x + 3, y + 3, 8, 8, 4, 0xff940e);
            viewer_clan::band(canvas, x + 6, y + 4, 2, 1, 0xffe8a3);
        } else {
            viewer_clan::rounded(canvas, x + 4, y + 4, 5, 5, 1, 0x103e52);
        }
        const auto& label = names[static_cast<size_t>(row)];
        const uint32_t ink = !page.enabled[row] ? 0x88a4a5 : selected ? 0xffe882 : 0xf2e8d7;
        const int label_x = x + 13;
        if (viewer_shop_cards::advance(data, label) <= room) {
            text(canvas, data, label_x, y - 1, label, ink, selected ? 0x5d491b : 0x133047);
        } else {
            viewer_jobs_cards::accept::whole_name(canvas, data, label_x, y - 1, room, label, ink);
        }
        if (input && page.enabled[row]) {
            map_command(hits, page, row, {x, y, width, command_h});
        }
    }
}

// The roster and the selected unit keep the same edges. The MVP monument sits beside
// the stat values, so the left panel can grow with the language of the labels.
constexpr Rect roster_header{3, 2, 261, viewer_jobs_cards::unit_page::header_h};
constexpr Rect roster_stats{viewer_jobs_cards::unit_page::stats_x, viewer_jobs_cards::unit_page::stats_y,
                            viewer_jobs_cards::unit_page::stats_w, viewer_jobs_cards::unit_page::stats_h};
constexpr Rect roster_gear{292, 7, 91, 94};
constexpr Rect roster_skills{270, 134, 113, 78};

// A shadow extends one pixel to the right and two below. Include each sprite's
// full bounds, even the transparent part of an ornament above its panel.
static_assert(command_box.x + command_box.w + 1 <= race_mark.x);
static_assert(race_mark.y >= roster_header.y + roster_header.h + 2);
static_assert(race_mark.x + race_mark.w <= roster_gear.x);
static_assert(race_mark.y >=
              roster_gear.y + viewer_jobs_cards::decor::ornament_dy + viewer_shop::sprite_ornament_equipment.h);
static_assert(command_box.y + command_box.h + 2 <= words_box.y);
static_assert(words_box.x + words_box.w + 1 <= roster_skills.x + viewer_jobs_cards::decor::dot_dx);
static_assert(words_box.y + words_box.h + 2 <= roster_pills.select.y);
static_assert(roster_gear.y + viewer_jobs_cards::decor::ornament_dy >= 0);
static_assert(roster_gear.y + roster_gear.h +
                  viewer_fitting_room::equipment_slots * viewer_jobs_cards::unit_page::GearWrap::step + 2 <
              roster_skills.y);

// ABILITIES, and how far its lines are from each other. An Alchemist has a fifth line: the box grows up by it, over
// free ground, and lines 2 to 5 stand where other units have lines 1 to 4. If names of two rows make EQUIPMENT (`gear`)
// too high for that, the lines stand closer.
struct SkillsPlace {
    Rect box = roster_skills;
    int pitch = viewer_jobs_cards::unit_page::row_h;
};
inline SkillsPlace roster_skills_place(const viewer_jobs_cards::accept::Sheet& sheet, const Rect& gear) {
    namespace unit = viewer_jobs_cards::unit_page;
    if (!unit::has_fifth_ability(sheet)) {
        return {};
    }
    constexpr int bottom = roster_skills.y + roster_skills.h;
    constexpr int close_height = unit::skills_height(unit::most_abilities, unit::close_row_h);
    const int gear_end = gear.y + gear.h + 2; // with its shadow
    for (const auto& [height, pitch] : {std::pair{roster_skills.h + unit::row_h, unit::row_h},
                                        std::pair{close_height, unit::close_row_h}}) {
        if (bottom - height >= gear_end) {
            return {{roster_skills.x, bottom - height, roster_skills.w, height}, pitch};
        }
    }
    return {}; // All five names of EQUIPMENT have two rows: no room for a line more.
}

// Only the exposed formation accepts taps. The original viewport starts at column 43.
// The formation can shift to the right, leaving the buttons and portrait fixed.
inline void map_roster(Layout& hits, int stride, Rect panel, int side = 0, bool show_mark = true,
                       Rect gear = roster_gear, bool decorated = true, int skills_top = roster_skills.y) {
    constexpr int left = 43;
    constexpr int top = 48;
    constexpr int second_row = 79;
    constexpr int skills_left = roster_skills.x - viewer_jobs_cards::accept::column_grow;
    // Only the top half of the ornament is a dot. Its stem follows the card rim.
    constexpr auto ornament = viewer_shop::sprite_ornament_abilities;
    const int dot_left = decorated ? roster_skills.x + viewer_jobs_cards::decor::dot_dx : skills_left;
    const int dot_top = decorated ? skills_top + viewer_jobs_cards::decor::ornament_dy : skills_top;
    const int dot_bottom = decorated ? dot_top + ornament.h / 2 : skills_top;
    const int dot_right = dot_left + ornament.w;
    constexpr int bottom = 164;
    const int offset_x = (stride - 256) / 2 + viewer_jobs::roster_x + side;
    const int right = std::min(stride, offset_x + 256);
    const int gear_left = std::min(right, gear.x);
    const int x = std::max(left, panel.x + panel.w + 1);
    const int y = std::clamp(panel.y + panel.h + 2, skills_top, bottom);
    const int top_x = std::max(154, x);
    const int below_mark = show_mark ? race_mark.y + race_mark.h : top;
    const Rect taps[] = {
        {top_x, top, gear.x - race_mark.w - top_x, below_mark - top},
        {top_x, below_mark, gear_left - top_x, second_row - below_mark},
        {x, second_row, gear_left - x, dot_top - second_row},
        {dot_right, dot_top, gear_left - dot_right, skills_top - dot_top},
        {x, dot_top, dot_left - x, y - dot_top},
        {left, y, dot_left - left, bottom - y},
        {dot_left, dot_bottom, skills_left - dot_left, bottom - dot_bottom},
        {169, bottom, skills_left - 169, 10},
    };
    for (const Rect area : taps) {
        if (area.w > 0 && area.h > 0) {
            hits.map({area.x - offset_x, area.y - viewer_jobs::roster_y, area.w, area.h}, area.x, area.y);
        }
    }
    // The sixth unit can move under Equipment. Its exposed base still takes taps
    // below the last wrapped name and both rows of shadow, up to the DS edge.
    const int below_gear = gear.y + gear.h + 2;
    if (side > 0 && right > gear.x && below_gear < skills_top) {
        hits.map({gear.x - offset_x, below_gear - viewer_jobs::roster_y, right - gear.x, skills_top - below_gear},
                 gear.x, below_gear);
    }
}

// Manual Sort (owner, Dec 22): the roster's page with Back as its only button. Buttons and units answer once the game
// has its (B) tab at the top right. The DS's upper screen shows the unit in the hand all the time, on empty places too.
constexpr Pills manual_pills(Language l) {
    return {{0, 0, 0, 0}, {0, 0, 0, 0}, roster_pills_of(l).back};
}

inline bool b_tab_at_top(const uint32_t* lower) {
    return (px(lower, 231, 5) & 0xffffffu) == 0xe7a634;
}

// The place of the unit in the hand, from the game's own list of the units on the benches (six places each; the list's
// order is not theirs): found only if the list names this unit and its coordinates are that place's. -1: not known.
inline int hand_place(const viewer_shop::Ram& r, uint32_t unit_record) {
    if (!r.p || !unit_record) {
        return -1;
    }
    const auto party = r.u32(0x02130fc8 + 3 * 4);
    if (party % 4 || !r.ok(party, 0x80) || r.u32(party) != 0x02132fc0) {
        return -1;
    }
    const auto list = r.u32(party + 0x7c);
    for (uint32_t i = 1; i <= 24 + 1; ++i) { // the first of them stands there twice
        if (list % 4 || !r.ok(list, 4 * i + 4)) {
            return -1;
        }
        const auto hand = r.u32(list + 4 * i);
        if (!hand || hand % 4 || !r.ok(hand, 0x70)) {
            return -1; // the end of the list
        }
        if (r.u32(hand) != unit_record) {
            continue;
        }
        const int slot = r.u8(hand + 0x6e);
        const int bench = r.u8(hand + 0x6f) / 2 - 1;
        if (slot >= 6 || bench < 0 || bench >= 4 || r.u8(hand + 0x6f) % 2 ||
            r.u16(hand + 0x24) != 480 - 32 * bench + 16 * slot || r.u16(hand + 0x26) != 272 + 16 * bench + 8 * slot) {
            return -1;
        }
        return 6 * bench + slot;
    }
    return -1;
}

// The first two places of the fourth bench lie behind the stats panel (measured: the first one's tile starts at column
// 84, its crystal and unit within it). While the hand is there the formation stands further right, clear of panel and
// shadow.
constexpr int hidden_place = 18;
constexpr int hidden_left = 84;

constexpr bool behind_stats(int place) {
    return place == hidden_place || place == hidden_place + 1;
}

inline Rect stats_panel(const DrawData& d) {
    namespace up = viewer_jobs_cards::unit_page;
    return up::stats_box(d, up::stat_words(d), roster_stats.x, roster_stats.y);
}

constexpr int side_for(Rect panel) {
    return panel.x + panel.w + 2 - hidden_left;
}
// settled waits for the game's (X) tab, which Manual Sort does not have. recruit: a unit that asks to join, with no
// buttons and no other unit to choose.
enum class Roster { settled, fading, manual, recruit };

inline void select_pill(Canvas& c, const DrawData& d, int x, int y, int w) {
    viewer_shop_cards::button_body(c, x, y, w);
    viewer_clan::draw_badge(c, d, x + 5, y + 2, "A");
    viewer_clan::label(c, d, x + 20, y, d.word(viewer_words::select), 0xe7a634, 0xcf8e3c, 0x382818);
}

inline void pills(Canvas& c, const DrawData& d, const uint32_t* lower, const Pills& p, KeyPicture* kept = nullptr) {
    select_pill(c, d, p.select.x, p.select.y, p.select.w);
    items_legend(c, d, lower, p.items, kept);
    viewer_jobs_cards::back_pill(c, d, p.back);
}

// Item List fades away under a modal. A and B share the lower row so neither is
// covered by the tallest dismissal question, which extends down to row 185.
constexpr Pills layer_pills(Language language) {
    const Pills footer = roster_pills_of(language);
    const int x = footer.back.x - footer.select.w - 3;
    return {{x, footer.back.y, footer.select.w, 16}, {}, footer.back};
}

constexpr int half_shown = viewer_prompt::full / 2;

constexpr int items_level(int shown) {
    return std::clamp(shown - half_shown, 0, half_shown);
}

inline uint32_t fade_item_button(uint32_t background, uint32_t button, int level) {
    uint32_t result = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const int start = static_cast<int>((background >> shift) & 255u);
        const int end = static_cast<int>((button >> shift) & 255u);
        result |= static_cast<uint32_t>(start + (end - start) * level / half_shown) << shift;
    }
    return result;
}

// The command list can regain focus before Select reaches its resting place.
// Return the buttons actually drawn so a tap follows the moving label.
inline Pills pills_under(Canvas& canvas, const DrawData& data, const uint32_t* lower, int shown,
                         KeyPicture* kept = nullptr) {
    const Pills menu = roster_pills_of(data.language());
    const Pills layer = layer_pills(data.language());
    if (shown >= viewer_prompt::full) {
        pills(canvas, data, lower, menu, kept);
        return menu;
    }
    if (const int level = items_level(shown)) {
        const Rect area = menu.items;
        Canvas with_items = canvas;
        items_legend(with_items, data, lower, area, kept);
        for (int y = area.y; y < area.y + area.h + 2; ++y) {
            for (int x = area.x; x < area.x + area.w + 2; ++x) {
                const auto index = static_cast<size_t>(y * viewer_clan::width + x);
                canvas[index] = fade_item_button(canvas[index], with_items[index], level);
            }
        }
    }
    Rect select = menu.select;
    const int progress = std::clamp(half_shown - shown, 0, half_shown);
    select.x += (layer.select.x - select.x) * progress / half_shown;
    select.y += (layer.select.y - select.y) * progress / half_shown;
    select_pill(canvas, data, select.x, select.y, select.w);
    viewer_jobs_cards::back_pill(canvas, data, layer.back);
    return {select, items_level(shown) ? menu.items : Rect{}, layer.back};
}

// The game fades the roster in and out by scaling every colour alike. Undo it
// on copies of its screens, draw the card as if settled, then apply the same
// level to the whole card: the card fades with the game instead of waiting.
inline void unfade(const uint32_t* source, size_t count, int level, std::vector<uint32_t>& out) {
    out.resize(count);
    for (size_t i = 0; i < count; ++i) {
        uint32_t v = 0;
        for (int s = 0; s < 24; s += 8) {
            v |= uint32_t(std::min(255, int((source[i] >> s) & 255u) * 256 / level)) << s;
        }
        out[i] = v;
    }
}

inline void apply_fade(Canvas& c, int level) {
    for (auto& p : c) {
        uint32_t v = 0;
        for (int s = 0; s < 24; s += 8) {
            v |= uint32_t(int((p >> s) & 255u) * level / 256) << s;
        }
        p = v;
    }
}

// The original disc ends at the edge of the native screen. Here the race head sits
// on a rounded extension of Equipment, flush with the panel below its diamond.
inline void draw_race_tab(Canvas& canvas, const viewer_shop::PageArt& art, int race, Rect gear = roster_gear) {
    namespace decor = viewer_jobs_cards::decor;
    const auto head = viewer_shop::race_silhouette(race);
    int left = head.w;
    int right = -1;
    int top = head.h;
    int bottom = -1;
    for (int y = 0; y < head.h; ++y) {
        for (int x = 0; x < head.w; ++x) {
            if (art.at(head.tile, head.w, x, y)) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    if (right < left) {
        return;
    }

    // Leave two pixels beside the command list unless the actual image needs them.
    const int head_width = right - left + 1;
    const int head_height = bottom - top + 1;
    const int gap = std::min(2, race_mark.w - head_width);
    const int width = race_mark.w - gap;
    const int tab_left = gear.x - race_mark.w + gap;
    const auto layer = [&](int rim, uint32_t colour) {
        const int height = race_mark.h - 2 * rim;
        constexpr int radius = 8;
        for (int y = 0; y < height; ++y) {
            const int inset = rim + viewer_clan::rounded_inset(y, height, radius - rim);
            viewer_clan::band(canvas, tab_left + inset, race_mark.y + rim + y, width - inset, 1, colour);
        }
    };
    layer(0, decor::border_dark);
    layer(1, decor::equipment_light);
    layer(2, 0x3071db);
    const int x = tab_left + (width - head_width) / 2 - left;
    const int y = race_mark.y + (race_mark.h - head_height) / 2 - top;
    viewer_fitting_cards::page_sprite(canvas, art, head, x, y);
}

// The game selects the sixth unit at its feet, below its centre. Leave six columns
// beyond that point at full slide. Measure the narrowest box once per picture using
// the original line breaks, so the names never reflow as the formation moves.
inline Rect roster_gear_box(const DrawData& data, const viewer_jobs_cards::accept::Sheet& sheet,
                            const viewer_jobs_cards::unit_page::GearWrap& wrap, int side, int full_side, int stride) {
    namespace unit = viewer_jobs_cards::unit_page;
    using viewer_shop_cards::advance;
    constexpr int foot_y = viewer_jobs::roster_y + 90;
    constexpr int inset = 16;
    constexpr int heading = viewer_jobs_cards::decor::equipment_heading + 32 + viewer_shop::sprite_equipment_2.w;
    static_assert(roster_gear.w - inset >= heading + 2);
    const int foot_x = (stride - 256) / 2 + viewer_jobs::roster_x + 231 + full_side;
    if (side <= 0 || full_side <= 0 || foot_y >= roster_gear.y + roster_gear.h + wrap.extra + 2 ||
        foot_x < roster_gear.x || foot_x >= roster_gear.x + inset) {
        return roster_gear;
    }
    const auto slot = unit::slot_at(roster_gear, 0, viewer_fitting_room::equipment_slots, 1);
    const int room = slot.name_end - slot.name_x - inset;
    for (size_t i = 0; i < sheet.item.size(); ++i) {
        if (!sheet.item[i]) {
            continue;
        }
        const auto& name = sheet.item_name[i];
        const auto split = wrap.split[i];
        if (!split) {
            if (advance(data, name) > room) {
                return roster_gear;
            }
            continue;
        }
        const auto second = split + (name[split] == ' ');
        if (advance(data, name.substr(0, split)) > room || advance(data, name.substr(second)) > room) {
            return roster_gear;
        }
    }
    const int shift = inset * std::min(side, full_side) / full_side;
    return {roster_gear.x + shift, roster_gear.y, roster_gear.w - shift, roster_gear.h};
}

// The hand can shift the entire formation to the right during Manual Sort. In both
// sorting modes keep its room free, as the original roster did.
enum class UnitLayout { regular, manual, sort };

// Where EQUIPMENT and ABILITIES were drawn: the formation takes taps only beside them.
struct DrawnLists {
    Rect gear;
    Rect skills;
};

// `side`: the formation's way to the right in a picture of `stride` columns. The canvas has the scene already.
inline bool draw_unit_panels(Canvas& canvas, const Tracker& tracker, const viewer_law::Assets& assets,
                             const viewer_shop::IconMemory& icons, const uint32_t* upper,
                             const viewer_monument::Layouts& monument, Language language, Rect panel,
                             UnitLayout layout, int side = 0, int stride = 0, DrawnLists* drawn = nullptr) {
    namespace unit = viewer_jobs_cards::unit_page;
    namespace accept = viewer_jobs_cards::accept;
    const DrawData data{&assets};
    const auto sheet = accept::from_tracker(tracker, upper);
    if (layout == UnitLayout::sort) {
        if (!unit::header_fits(data, sheet) || !accept::stat_places(data, sheet).ok) {
            return false;
        }
    } else if (!unit::header_fits(data, sheet, unit::header_meter_end)) {
        return false;
    }

    const auto wrap = unit::wrap_names(data, sheet, roster_gear);
    const auto gear = roster_gear_box(data, sheet, wrap, side, side_for(panel), stride);
    const Rect whole_gear{gear.x, gear.y, gear.w, gear.h + wrap.extra};
    const SkillsPlace skills = roster_skills_place(sheet, whole_gear);
    if (drawn) {
        *drawn = {whole_gear, skills.box};
    }
    if (layout == UnitLayout::sort) {
        // Sort uses the full width. Its compact summary keeps every stat and
        // the MVP mark above the popup, and leaves the formation visible below.
        unit::band(canvas, data, sheet, upper, accept::band_box, true);
    } else {
        unit::header(canvas, data, sheet, upper, roster_header);
        if (layout == UnitLayout::regular) {
            draw_race_tab(canvas, assets.page_art, sheet.race, gear);
        }
        unit::stats(canvas, data, sheet, unit::stat_words(data), panel);
        viewer_monument::draw(canvas, assets, monument, tracker.unit.mvp, language,
                              panel.x + panel.w - viewer_monument::from_right, panel.y + viewer_monument::from_top);
    }
    unit::gear(canvas, data, sheet, upper, icons, gear, 1, true, &wrap);
    unit::skills(canvas, data, sheet, skills.box, 1, true, skills.pitch, true);
    return true;
}

inline bool draw_roster(Canvas& canvas, Layout& hits, const Tracker& tracker, const viewer_law::Assets& assets,
                        const viewer_shop::IconMemory& icons, const uint32_t* upper, const uint32_t* lower,
                        const uint32_t* wide, int stride, const viewer_monument::Layouts& monument, Language language,
                        Roster state = Roster::settled, KeyPicture* kept = nullptr, int side = 0) {
    hits.pieces.clear();
    if (!upper || !lower || !wide || stride < 256 + 64 || !assets.font.ok() || !assets.page_art.ok() ||
        !tracker.unit.ok || (state == Roster::settled && !viewer_fitting_room::x_tab_at_bottom(lower))) {
        return false;
    }
    const DrawData data{&assets};
    const Rect panel = stats_panel(data);
    const auto layout = state == Roster::manual ? UnitLayout::manual : UnitLayout::regular;
    DrawnLists lists;
    viewer_jobs::roster_scene(canvas, wide, stride);
    if (!draw_unit_panels(canvas, tracker, assets, icons, upper, monument, language, panel, layout, side, stride,
                          &lists)) {
        return false;
    }
    if (state != Roster::recruit && (state != Roster::manual || b_tab_at_top(lower))) {
        map_roster(hits, stride, panel, side, layout == UnitLayout::regular, lists.gear,
                   viewer_jobs_cards::decor::on(data), lists.skills.y);
    }
    if (state == Roster::manual) {
        viewer_jobs_cards::back_pill(canvas, data, manual_pills(data.language()).back);
    } else if (!tracker.unit.is_recruit) {
        pills(canvas, data, lower, roster_pills_of(data.language()), kept);
    }
    return true;
}

// The first `count` names of one of the game's lists, from its own encoded texts.
template <size_t N>
inline bool list_names(const viewer_shop::Ram& mem, const Tracker& t, const std::array<uint32_t, N>& label, int count,
                       std::array<std::string, N>& names) {
    if (count < 1 || count > static_cast<int>(N) || !t.text.charset) {
        return false;
    }
    for (size_t i = 0; i < static_cast<size_t>(count); ++i) {
        const auto ptr = label[i];
        if (!mem.ok(ptr, 1)) {
            return false;
        }
        const size_t cap = std::min<size_t>(64, viewer_shop::ram_base + viewer_shop::ram_size - ptr);
        const auto* bytes = mem.at(ptr);
        const auto* end = std::find(bytes, bytes + cap, uint8_t{0});
        if (end == bytes || end == bytes + cap) {
            return false;
        }
        char text[64]{};
        viewer_law::decode(mem, t.text.charset, bytes, static_cast<size_t>(end - bytes), text, sizeof(text));
        if (!text[0]) {
            return false;
        }
        names[i] = text;
    }
    return true;
}

// The description as last drawn whole. The DS closes its description before it opens a window of its own and
// opens it again after the command list is back; the page keeps the words until the game's are there.
struct Description {
    Rect box_at = words_box;
    std::vector<uint32_t> pixels;

    bool ok() const { return !pixels.empty(); }

    void keep(const Canvas& canvas, Rect area = words_box) {
        box_at = area;
        const Rect inside = interior(area);
        pixels.clear();
        for (int y = inside.y; y < inside.y + inside.h; ++y) {
            const auto first = canvas.begin() + y * viewer_clan::width + inside.x;
            pixels.insert(pixels.end(), first, first + inside.w);
        }
    }

    void put(Canvas& canvas) const {
        const Rect inside = interior(box_at);
        for (int y = 0; y < inside.h; ++y) {
            const auto first = canvas.begin() + (inside.y + y) * viewer_clan::width + inside.x;
            std::copy_n(pixels.begin() + y * inside.w, inside.w, first);
        }
    }
};

// Sort slides the commands out and takes over the wider panel. Remember the measured
// Help width during the animation so its cached text never covers a different area.
struct Panel {
    int grown = 0;
    int slide = 0;
    bool menu = true;
    bool farewell = false; // The native speech bubble takes the footer, including touch input.
    bool has_buttons = true; // Unit Info in a battle has its own.
    Rect help = words_box;
    Pills footer{};
    std::function<void(Canvas&)> content;
};

constexpr int panel_travel = menu_box.w;

inline void slide_words(Canvas& canvas, const Canvas& words, Rect area, int slide) {
    const int right = area.x + area.w - 3;
    std::vector<uint32_t> background(static_cast<size_t>(area.w));
    for (int y = area.y + 3; y < area.y + area.h - 2; ++y) {
        uint32_t* row = canvas.data() + y * viewer_clan::width;
        std::copy_n(row + area.x, area.w, background.begin());
        for (int x = area.x + 3 + std::max(slide, 0); x < right; ++x) {
            const auto pixel = words[static_cast<size_t>(y * viewer_clan::width + x - slide)];
            if (pixel != background[static_cast<size_t>(x - slide - area.x)]) {
                row[x] = pixel;
            }
        }
    }
}

inline void draw_command_panel(Canvas& canvas, const DrawData& data, Layout& hits, const State& page,
                               const CommandNames& names, Rect list, bool input, const Panel& panel) {
    const Rect area = panel.menu ? list : Rect{menu_box.x, menu_box.y, menu_box.w, menu_box.h + panel.grown};
    box(canvas, area.x, area.y, area.w, area.h, 0x172535, 0x7bb4b2, 0x217281);
    viewer_clan::band(canvas, area.x + 5, area.y + (panel.menu ? 2 : 5), area.w - 10, panel.menu ? 12 : 13, 0x145568);
    if (!panel.menu && !panel.content) {
        return;
    }
    Canvas with_words = canvas;
    if (panel.menu) {
        text(with_words, data, area.x + 9, area.y, data.word(viewer_words::unit_menu), 0x92f1dd, 0x123b52);
        commands(with_words, data, hits, page, names, area, input);
    } else {
        panel.content(with_words);
    }
    if (panel.slide || !panel.menu) {
        slide_words(canvas, with_words, area, panel.slide * area.w / panel_travel);
    } else {
        canvas.swap(with_words);
    }
}

// The unit's cards with its menu, over the scene that the canvas has already. Reuse the cached description only while
// the native text window is away.
inline bool draw_menu(Canvas& canvas, Layout& hits, const Tracker& tracker, const viewer_law::Assets& assets,
                      const viewer_shop::IconMemory& icons, const uint32_t* upper, const uint32_t* lower,
                      const State& page, const uint8_t* ram, const viewer_monument::Layouts& monument, bool input,
                      KeyPicture* kept, const Description* cached, int words_size, Panel& panel) {
    hits.pieces.clear();
    if ((!page.visible && !cached) || !upper || !lower || !ram || !assets.font.ok() || !assets.page_art.ok() ||
        !tracker.unit.ok || !tracker.text.charset) {
        return false;
    }
    viewer_shop::Ram memory{ram};
    CommandNames names;
    if (!list_names(memory, tracker, page.label, page.commands, names)) {
        return false;
    }
    const bool words_open = words_size == viewer_prompt::full;
    std::vector<WordPosition> positions;
    if (page.description_ready && words_open) {
        const auto words = message_words(lower, page.passive_help ? page.help_box : Rect{});
        if (words.empty() && !page.changing_unit) {
            return false;
        }
        if (!words.empty() && !fit_description(words, positions, panel.help)) {
            return false;
        }
    }
    const DrawData data{&assets};
    const Rect stats = stats_panel(data);
    const auto list = command_panel(data, names, page.commands, stats);
    if (!list.w || stats.x + stats.w + 2 > command_box.x) {
        return false;
    }
    const auto layout = panel.menu ? UnitLayout::regular : UnitLayout::sort;
    if (!draw_unit_panels(canvas, tracker, assets, icons, upper, monument, dev_game_language::read(ram), stats,
                          layout)) {
        return false;
    }
    moving_layer(canvas, panel.help, words_size, 0x172535, 0x7bb4b2, 0x124d61);
    if (!page.description_ready && cached && cached->ok() && words_open) {
        cached->put(canvas);
    }
    map_help(hits, page, panel.help);
    for (const auto& word : positions) {
        viewer_shop_cards::ink(lower, canvas, word.source, word.x, word.y, message_ink);
    }
    draw_command_panel(canvas, data, hits, page, names, list, input, panel);
    if (!tracker.unit.is_recruit && !panel.farewell && panel.has_buttons) {
        panel.footer = pills_under(canvas, data, lower, words_size, kept);
    }
    return true;
}

// The Unit Menu of the map and of Dispatch: the same cards over the roster.
inline bool draw(Canvas& canvas, Layout& hits, const Tracker& tracker, const viewer_law::Assets& assets,
                 const viewer_shop::IconMemory& icons, const uint32_t* upper, const uint32_t* lower,
                 const uint32_t* wide, int stride, const State& page, const uint8_t* ram,
                 const viewer_monument::Layouts& monument, bool input, KeyPicture* kept, const Description* cached,
                 int words_size, Panel& panel) {
    if (!wide || stride < 256) {
        hits.pieces.clear();
        return false;
    }
    viewer_jobs::roster_scene(canvas, wide, stride);
    return draw_menu(canvas, hits, tracker, assets, icons, upper, lower, page, ram, monument, input, kept, cached,
                     words_size, panel);
}
} // namespace viewer_selected_unit
