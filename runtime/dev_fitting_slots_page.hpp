#pragma once
// The Fitting Room's page with the items of one unit: the five slots, and the chosen item with its abilities.
// Called by dev_fitting_cards.hpp.
#include "dev_fitting_drawing.hpp"
#include "dev_fitting_slots.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace viewer_fitting_cards {

// The end of the last sentence of `text` that is over before `end`; 0: none is. A quotation mark may follow its full
// stop.
inline size_t sentence_end_before(const std::string& text, size_t end) {
    const auto is_space_or_end = [&](size_t i) {
        return i >= text.size() || text[i] == ' ';
    };
    for (size_t i = end; i-- > 0;) {
        if (text[i] != '.' && text[i] != '!' && text[i] != '?') {
            continue;
        }
        if (is_space_or_end(i + 1)) {
            return i + 1;
        }
        const bool is_letter_next = std::isalnum(static_cast<unsigned char>(text[i + 1])) != 0;
        if (!is_letter_next && i + 2 <= end && is_space_or_end(i + 2)) {
            return i + 2;
        }
    }
    return 0;
}

// The sentences of `text` that have room as a whole in `max_lines` lines of `text_width`.
inline std::string whole_sentences(const DrawData& draw, std::string text, int text_width, int max_lines) {
    const auto line_count = [&] {
        return break_lines(draw, text, text_width, max_lines + 1, [](int, size_t, size_t) {});
    };
    while (!text.empty() && line_count() > max_lines) {
        text.resize(sentence_end_before(text, text.size() - 1));
    }
    return text;
}

// The item's abilities on the page with the slots: where each stands, and what stands under its name. Below a name the
// mark of a master is as far away as on the DS, which takes more room than the gauge.
class AbilityRows {
public:
    enum class Below { nothing, gauge, mark };

    AbilityRows(const uint32_t* upper, int ability_count) : count(ability_count) {
        for (int i = 0; i < count && has_item_sheet(upper); ++i) {
            if (has_master_mark(upper, ds_name_y(i))) {
                below[static_cast<size_t>(i)] = Below::mark;
            } else if (has_gauge(upper, ds_name_y(i))) {
                below[static_cast<size_t>(i)] = Below::gauge;
            }
        }
    }

    static int ds_name_y(int ability) { return 89 + 32 * ability; }

    Below below_name(int ability) const { return below[static_cast<size_t>(ability)]; }

    // The heading "ABILITIES" can begin at `y` or farther down. Below many values and an effect, an ability with
    // nothing under its name does not get the empty rows.
    void fit_below(int y) { is_tight = has_mark() && y + rows_needed() > end_y; }

    // Where the heading has to stand at the latest.
    int last_heading_y() const { return has_mark() ? end_y - rows_needed() : 176 - 21 * count; }

    int step(int ability) const {
        switch (below_name(ability)) {
        case Below::mark: return mark_y + 11;
        case Below::gauge: return usual_step;
        default: return is_tight ? name_rows : usual_step;
        }
    }

    static constexpr int mark_y = 13, gauge_y = 12; // from the picture before the name
    static constexpr int name_rows = 15;

private:
    static constexpr int heading_rows = 14, usual_step = 20;
    static constexpr int end_y = 183; // the buttons begin below

    bool has_mark() const { return std::count(below.begin(), below.end(), Below::mark) > 0; }

    int rows_needed() const {
        int rows = heading_rows;
        for (int i = 0; i < count; ++i) {
            rows += step(i);
        }
        const bool ends_with_mark = below_name(count - 1) == Below::mark;
        return ends_with_mark ? rows - 1 : rows; // the last row of its step is empty
    }

    int count;
    bool is_tight = false;
    std::array<Below, 3> below{};
};

inline void draw_bar_of_slot(Canvas& canvas, int row) {
    viewer_clan::rounded(canvas, 18, 67 + 16 * row, 154, 16, 3, chosen_row_colour);
}

inline void draw_empty_slot(Canvas& canvas, int y) { viewer_clan::rounded(canvas, 31, y + 2, 9, 9, 4, 0x794b35); }

inline void draw_original_equipment(Canvas& canvas, const DrawData& draw, const uint32_t* lower, int drop, int y) {
    if (viewer_fitting_slots::is_original_row_dark(lower, drop)) {
        constexpr uint32_t outline = viewer_fitting_slots::dark_letter_outline;
        viewer_clan::label(canvas, draw, 27, y - 1, draw.word(viewer_words::original), outline, outline,
                           viewer_fitting_slots::dark_letter);
    } else {
        draw_word(canvas, draw, 27, y - 1, draw.word(viewer_words::original), false);
    }
}

// The five slots and "Original Equipment" under them. `selected`: the row under the cursor, -1: none.
inline void draw_slots(Canvas& canvas, Layout& hits, const DrawData& draw, const Tracker& tracker,
                       const uint32_t* lower, int selected) {
    constexpr int slot_count = 5, row_step = 16;
    const int drop = find_slots_drop(lower);
    if (selected >= 0) {
        draw_bar_of_slot(canvas, selected);
    }
    for (int row = 0; row <= slot_count; ++row) {
        const int y = 68 + row_step * row, ds_y = 17 + row_step * row + drop;
        if (row == selected) {
            viewer_shop_cards::ink(lower, canvas, {134, ds_y + 1, 10, 14}, 17, y, viewer_item_cards::is_pointer);
        }
        if (row == slot_count) {
            draw_original_equipment(canvas, draw, lower, drop, y);
        } else if (viewer_fitting_slots::has_item(tracker.unit, row)) {
            viewer_shop_cards::ink(lower, canvas, {144, ds_y + 2, 16, 16}, 27, y - 1, [&](uint32_t pixel) {
                return viewer_shop_cards::palette_pixel(*draw.assets, pixel);
            });
            // One row higher the tails of the name above end.
            viewer_shop_cards::ink(lower, canvas, {159, ds_y + 2, 96, 16}, 47, y, viewer_fitting_slots::is_letter);
        } else {
            draw_empty_slot(canvas, y);
        }
        hits.map({135, ds_y, 121, 15}, 18, y);
    }
}

// An ability of the chosen item: its sign, name and job, and the AP gauge or the mark of a master under the name.
inline void draw_ability(Canvas& canvas, const DrawData& draw, const viewer_shop::Item& item, int ability,
                         AbilityRows::Below below_name, const uint32_t* upper, int y) {
    constexpr int job_end_x = 369, room_beside_name = 165;
    constexpr uint32_t sheet_teal = 0x08b2b2, sheet_light_teal = 0x30c39a, sheet_blue = 0x2092aa;
    const int ds_y = AbilityRows::ds_name_y(ability);
    const char *name = item.ability_name[ability].data(), *job = item.job_name[ability].data();
    if (has_item_sheet(upper)) {
        viewer_shop_cards::ink(upper, canvas, {137, ds_y, 16, 14}, 188, y, [](uint32_t pixel) {
            return pixel != sheet_teal && pixel != sheet_blue && pixel != sheet_light_teal;
        });
    }
    draw_word(canvas, draw, 204, y - 1, name);
    const int both_widths = viewer_shop_cards::advance(draw, name) + viewer_shop_cards::advance(draw, job) + 4;
    draw_word_before(canvas, draw, job_end_x, both_widths <= room_beside_name ? y - 1 : y + 9, job);
    // For a job that the unit is not learning, the DS has the job's badge there instead.
    const auto is_ink = [](uint32_t pixel) {
        return pixel != sheet_teal && pixel != sheet_light_teal;
    };
    if (below_name == AbilityRows::Below::mark) {
        viewer_shop_cards::ink(upper, canvas, {144, ds_y + 14, 85, 10}, 200, y + AbilityRows::mark_y, is_ink);
    }
    if (below_name == AbilityRows::Below::gauge) {
        viewer_shop_cards::ink(upper, canvas, {144, ds_y + 13, 85, 8}, 200, y + AbilityRows::gauge_y, is_ink);
    }
}

// The chosen item: its values, its effect, as much of its description as has room, and its abilities. The whole
// description is always in the Help (Y).
inline void draw_chosen_item(Canvas& canvas, const DrawData& draw, const Tracker& tracker, const uint32_t* upper,
                             const std::string& description) {
    constexpr int x = 188, text_width = 177, line_step = 13;
    const viewer_shop::Item& item = tracker.shown;
    draw_word(canvas, draw, x, 48, item.name);
    draw_rule(canvas, x, 64, 178);
    int y = 66;
    draw_values_of_item(canvas, draw, tracker, y);
    if (tracker.shown_effect_line[0]) {
        y = draw_wrapped(canvas, draw, tracker.shown_effect_line.data(), x, y, text_width, 130);
    }
    AbilityRows rows(upper, item.ability_count);
    rows.fit_below(y);
    const int end_y = item.ability_count ? rows.last_heading_y() : 147;
    const int max_lines = std::max(0, (end_y - y) / line_step);
    y = draw_wrapped(canvas, draw, whole_sentences(draw, description, text_width, max_lines), x, y, text_width, end_y);
    if (!item.ability_count) {
        draw_word(canvas, draw, x + 1, y, viewer_shop_cards::teaches_none(draw, false));
        return;
    }
    draw_word(canvas, draw, x + 1, y, draw.word(viewer_words::abilities));
    y += 14;
    for (int row = 0; row < item.ability_count && y + AbilityRows::name_rows < buttons_y; ++row) {
        draw_ability(canvas, draw, item, row, rows.below_name(row), upper, y);
        y += rows.step(row);
    }
}

inline void draw_slots_panel(Canvas& canvas, const DrawData& draw, const Tracker& tracker) {
    draw_title_bar(canvas, draw, tracker);
    draw_panel(canvas, 12, 48, 166, 130);
    draw_word(canvas, draw, 18, 50, draw.word(viewer_words::equipment), false);
}

inline void draw_beside_slots_panel(Canvas& canvas, const DrawData& draw, const Tracker& tracker, const uint32_t* upper,
                                    int selected, const std::string& description) {
    const bool has_item = viewer_fitting_slots::has_item(tracker.unit, selected) && tracker.shown.ok;
    if (has_item) {
        draw_chosen_item(canvas, draw, tracker, upper, description);
    }
    if (!has_item || tracker.shown.ability_count == 0) {
        draw_word(canvas, draw, 188, 159, hit_points(draw, tracker));
        draw_word(canvas, draw, 281, 159, magic_points(draw, tracker));
    }
}

inline void draw_slots_page(Canvas& canvas, Layout& hits, const DrawData& draw, const Tracker& tracker,
                            const uint32_t* lower, const uint32_t* upper, const std::string& description) {
    const int selected = find_slot_cursor(lower);
    draw_slots_panel(canvas, draw, tracker);
    draw_slots(canvas, hits, draw, tracker, lower, selected);
    draw_beside_slots_panel(canvas, draw, tracker, upper, selected, description);
}

// The items a unit came with. An item in another place was tried on, and the game writes its name yellow.
struct OriginalItems {
    uint32_t unit = 0;
    std::array<int, viewer_fitting_room::equipment_slots> items{};

    // "Original Equipment" is dark as long as nothing was tried on.
    void remember(const Tracker& tracker, const uint32_t* lower) {
        if (viewer_fitting_slots::is_original_row_dark(lower, find_slots_drop(lower))) {
            unit = tracker.unit.record;
            std::copy(tracker.unit.equipment.begin(), tracker.unit.equipment.end(), items.begin());
        }
    }

    bool is_tried_on(const Tracker& tracker, size_t slot) const {
        return unit == tracker.unit.record && items[slot] != tracker.unit.equipment[slot];
    }
};

// The rows as draw_slots() has them, but from the memory, because the help covers them on the screen.
inline void draw_covered_slots(Canvas& canvas, const DrawData& draw, const Tracker& tracker,
                               const viewer_shop::IconMemory& icons, const OriginalItems& original, int selected) {
    constexpr uint32_t light = 0xcfe7df, yellow = 0xcfe700, outline = 0x1c243c;
    if (selected >= 0) {
        draw_bar_of_slot(canvas, selected);
    }
    for (int row = 0; row < viewer_fitting_room::equipment_slots; ++row) {
        const int y = 68 + 16 * row;
        if (!viewer_fitting_slots::has_item(tracker.unit, row)) {
            draw_empty_slot(canvas, y);
            continue;
        }
        const viewer_shop::Item& item = tracker.equipment[static_cast<size_t>(row)];
        if (icons.known(item.id)) {
            viewer_shop::Canvas{canvas.data(), width, height}.item_icon(26, y - 2, draw.assets->icons, item.id,
                                                                        icons.get(item.id));
        }
        const uint32_t ink = original.is_tried_on(tracker, static_cast<size_t>(row)) ? yellow : light;
        viewer_clan::label(canvas, draw, 48, y, item.name, outline, outline, ink);
    }
}

// The page behind the help.
inline void draw_covered_slots_page(Canvas& canvas, const DrawData& draw, const Tracker& tracker,
                                    const viewer_shop::IconMemory& icons, const OriginalItems& original,
                                    const uint32_t* lower, const uint32_t* upper, int selected,
                                    const std::string& description) {
    constexpr int original_equipment_y = 148;
    draw_slots_panel(canvas, draw, tracker);
    draw_covered_slots(canvas, draw, tracker, icons, original, selected);
    draw_original_equipment(canvas, draw, lower, find_slots_drop(lower), original_equipment_y);
    draw_beside_slots_panel(canvas, draw, tracker, upper, selected, description);
}

} // namespace viewer_fitting_cards
