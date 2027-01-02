#pragma once
// The unit's page around the game's roster, on the Change Jobs page and during the animation of a job change: the
// roster and everything that the upper DS screen says about the unit, on one 16:9 picture. dev_jobs_cards.hpp draws the
// list or the question over it.
//
// The game's 16:9 roster stands at its own size where every card has it, with free space in the middle for the beam of
// light and at the lower left for the portrait. Above it and to its left are name, job, level and the eight stats with
// their changes, at the right HP, MP, EQUIPMENT and ABILITIES.
//
// All values are those of the game's own page on that very picture. During the animation the game rewrites the unit in
// its memory about a second before it draws the page anew; the tracker (dev_unit_tracker.hpp) and the page's own digits
// follow the page, so nothing changes too early. A name that is too wide is drawn closer. If a number does not fit, the
// card is not drawn at all and the window shows the game's own screens.
#include "dev_jobs_backdrop.hpp"
#include "dev_jobs_messages.hpp"
#include "dev_unit_page.hpp"

#include <string>
#include <vector>

namespace viewer_jobs_cards::accept {

// The game's roster. roster_marks (optional): marks every pixel as the roster's, for the fade (dev_jobs_fade.hpp). What
// is drawn over it later loses its mark there.
inline void scene(Canvas& canvas, const uint32_t* wide, int stride, std::vector<uint32_t>* roster_marks = nullptr) {
    viewer_jobs::roster_scene(canvas, wide, stride);
    if (roster_marks) {
        roster_marks->resize(canvas.size());
        for (size_t i = 0; i < canvas.size(); ++i) {
            (*roster_marks)[i] = 0xff000000u | (canvas[i] & 0xffffffu);
        }
    }
}

constexpr Rect header_box{3, 2, 261, unit_page::header_h};
static_assert(list_area.x + list_area.w <= gear_box.x + decor::diamond_dx);
static_assert(list_area.x + 3 + list_row_width <= bar_column - 4);

// While the question is up, the list is gone and the abilities stand in its place, as wide as before. There is room for
// their ornament above and their shadow below.
constexpr Rect question_skills{146, 32, skills_box.w, skills_box.h};
static_assert(question_skills.x + decor::dot_dx >= list_area.x);
static_assert(question_skills.y + decor::ornament_dy >= list_area.y);
static_assert(question_skills.x + question_skills.w + 1 <= gear_box.x + decor::diamond_dx);

// EQUIPMENT and ABILITIES, and how far their rows are from each other.
struct ListPlaces {
    Rect gear = gear_box;
    Rect skills = skills_box;
    Rect question_skills = accept::question_skills;
    int pitch = unit_page::row_h;

    constexpr int question_skills_end() const { return question_skills.y + question_skills.h + 2; } // with its shadow
};
// An Alchemist's fifth ability needs a line more than the column has. Both lists then stand as close as on Set
// Abilities, and the column ends where it always does.
constexpr ListPlaces places_with_fifth_ability() {
    constexpr int pitch = unit_page::close_row_h;
    constexpr int height = unit_page::skills_height(unit_page::most_abilities, pitch);
    constexpr int skills_top = skills_box.y + skills_box.h - height;
    constexpr int gap = skills_box.y - gear_box.y - gear_box.h;
    return {{gear_box.x, gear_box.y, gear_box.w, skills_top - gap - gear_box.y},
            {skills_box.x, skills_top, skills_box.w, height},
            {question_skills.x, question_skills.y, question_skills.w, height},
            pitch};
}
inline ListPlaces list_places(const Sheet& sheet) {
    return unit_page::has_fifth_ability(sheet) ? places_with_fifth_ability() : ListPlaces{};
}
static_assert(places_with_fifth_ability().gear.h >=
              unit_page::skills_height(viewer_fitting_room::equipment_slots, unit_page::close_row_h));
// The longer French and Spanish questions.
static_assert(ListPlaces{}.question_skills_end() < question_box_top(3));
static_assert(places_with_fifth_ability().question_skills_end() < question_box_top(3, unit_page::close_row_h));

inline Rect stats_panel(const DrawData& data) {
    return unit_page::stats_box(data, stat_words(data), unit_page::stats_x, unit_page::stats_y);
}

inline bool stats_fit(const DrawData& data, const Sheet& sheet, const Rect& panel) {
    const auto width_of = [&](const std::string& words) { return viewer_shop_cards::advance(data, words); };
    const int value_edge = unit_page::stat_value_edge(panel);
    const auto labels = stat_words(data);
    for (size_t i = 0; i < sheet.stat.size(); ++i) {
        const int number_x = panel.x + unit_page::stat_inset + width_of(labels[i]) + 3;
        if (sheet.stat[i] >= 0 && number_x + width_of(std::to_string(sheet.stat[i])) > value_edge) {
            return false;
        }
        const int change_x = value_edge + 2;
        if (sheet.change[i] && change_x + width_of(signed_change(sheet.change[i])) > panel.x + panel.w - 3) {
            return false;
        }
    }
    return true;
}

inline bool vitals_fit(const DrawData& data, const Sheet& sheet) {
    const auto width_of = [&](const std::string& words) { return viewer_shop_cards::advance(data, words); };
    const int label = std::max(width_of(data.word(viewer_words::hp)), width_of(data.word(viewer_words::mp)));
    const int number = std::max(width_of(viewer_fitting_cards::health(sheet.hp, sheet.max_hp)),
                                width_of(viewer_fitting_cards::health(sheet.mp, sheet.max_mp)));
    return vitals_x + label + 4 + number <= vitals_right;
}

// The names of items and abilities are always whole (whole_name), so only numbers can be too wide.
inline bool fits_all(const DrawData& data, const Sheet& sheet, const uint32_t*) {
    const Rect panel = stats_panel(data);
    return unit_page::header_fits(data, sheet, unit_page::header_meter_end) && panel.x + panel.w + 2 <= jobs_list.x &&
           stats_fit(data, sheet, panel) && vitals_fit(data, sheet);
}

// The changes that the marked job would bring, beside the numbers.
inline void stat_changes(Canvas& canvas, const DrawData& data, const Sheet& sheet, const Rect& panel) {
    const int x = unit_page::stat_value_edge(panel) + 2;
    for (size_t i = 0; i < sheet.change.size(); ++i) {
        const int change = sheet.change[i];
        if (change) {
            const int y = panel.y + 1 + unit_page::stat_step * static_cast<int>(i);
            text(canvas, data, x, y, signed_change(change), change > 0 ? 0x28d3e3 : 0xeb8271, 0x081828);
        }
    }
}

// The head of the race on its disc (the head alone if there is no background layer), HP and MP.
inline void vitals(Canvas& canvas, const DrawData& data, const Sheet& sheet) {
    const Rect place = grown(vitals_box);
    box(canvas, place.x, place.y, place.w, place.h, 0x112738, 0x32698a, 0x144d7d);
    if (decor::on(data)) {
        decor::emblem(canvas, data, sheet.race, medallion_x, vitals_box.y + 2);
    } else {
        viewer_fitting_cards::page_sprite(canvas, data.assets->page_art, viewer_shop::race_silhouette(sheet.race),
                                          medallion_x, vitals_box.y + 2);
    }
    constexpr int meter_width = vitals_right + 1 - vitals_x;
    text(canvas, data, vitals_x, 2, data.word(viewer_words::hp), 0x96cdf3);
    right(canvas, data, vitals_right, 2, viewer_fitting_cards::health(sheet.hp, sheet.max_hp), 0xffffef);
    meter(canvas, vitals_x, 15, meter_width, sheet.hp, sheet.max_hp, 0x3ccad9);
    text(canvas, data, vitals_x, 17, data.word(viewer_words::mp), 0xf39c8d);
    right(canvas, data, vitals_right, 17, viewer_fitting_cards::health(sheet.mp, sheet.max_mp), 0xffffef);
    meter(canvas, vitals_x, 30, meter_width, sheet.mp, sheet.max_mp, 0xef8445);
}

// All panels, at the same places under the list, the question and the animation.
// hide_skills: the question or the Help covers the abilities.
inline void panels(Canvas& canvas, const DrawData& data, const Sheet& sheet, const uint32_t* upper,
                   const viewer_shop::IconMemory& icons, bool hide_skills = false) {
    const Rect panel = stats_panel(data);
    unit_page::header(canvas, data, sheet, upper, header_box);
    unit_page::stats(canvas, data, sheet, stat_words(data), panel, 0, true);
    stat_changes(canvas, data, sheet, panel);
    if (sheet.page) {
        // The game's MVP mark. It stands beside the last stat, as on its page.
        const auto is_not_ground = [&](uint32_t pixel) { return pixel != px(upper, 94, 175); };
        viewer_shop_cards::ink(upper, canvas, {98, 176, 26, 8}, panel.x + panel.w - 30, panel.y + panel.h - 12,
                               is_not_ground);
    }
    vitals(canvas, data, sheet);
    const ListPlaces lists = list_places(sheet);
    unit_page::gear(canvas, data, sheet, upper, icons, lists.gear, 1, true, nullptr, lists.pitch, true);
    if (!hide_skills) {
        unit_page::skills(canvas, data, sheet, lists.skills, 1, true, lists.pitch, true);
    }
}

// The whole picture during the animation. False: a number does not fit, and nothing is drawn.
inline bool draw(Canvas& canvas, const DrawData& data, const Sheet& sheet, const uint32_t* upper, const uint32_t* wide,
                 int stride, const viewer_shop::IconMemory& icons, std::vector<uint32_t>* roster_marks = nullptr) {
    if (!wide || stride <= 256 || !data.assets || !fits_all(data, sheet, upper)) {
        return false;
    }
    scene(canvas, wide, stride, roster_marks);
    panels(canvas, data, sheet, upper, icons);
    return true;
}

} // namespace viewer_jobs_cards::accept
