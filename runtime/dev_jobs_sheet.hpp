#pragma once
// Everything that the game's Unit Info page says about the unit, for the pages of ours that show the same: Change Jobs,
// the page of a chosen unit, Set Abilities and Change Equipment. Read from the unit tracker and from the page itself.
#include "dev_jobs_drawing.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace viewer_jobs_cards::accept {

struct Sheet {
    bool ok = false; // there is a unit, and its name and job are known
    int number = 0;
    int level = 0;
    int exp = 0;
    int job_bar = 0; // filled columns of the bar at the job's name (dev_job_bar.hpp)
    int hp = 0;
    int max_hp = 0;
    int mp = 0;
    int max_mp = 0;
    int race = 0;
    std::string name;
    std::string job;
    std::array<int, 8> stat{};   // viewer_fitting_room::page_stats order; -1 = not shown
    std::array<int, 8> change{}; // the page's change column (0 = none drawn)
    std::array<int, viewer_fitting_room::equipment_slots> item{};
    std::array<std::string, viewer_fitting_room::equipment_slots> item_name;
    // The lines of ABILITIES in the order of the game's page, four or five, and the name of each.
    viewer_fitting_room::AbilityLines abilities = viewer_fitting_room::ability_lines({});
    std::array<std::string, viewer_fitting_room::AbilityLines::max_count> ability;
    bool page = false; // the game's Unit Info page is on the upper screen
};

// Does the page show a change in this row, right of the number? It draws the changes one picture after memory has them,
// so when memory is cleared they still stand there for a picture.
inline bool has_change_on_page(const uint32_t* upper, int row) {
    const int top = viewer_fitting_room::PageDigits::row_y[row];
    for (int y = top - 2; y < top + 10; ++y) {
        for (int x = 96; x < 126; ++x) {
            const auto pixel = px(upper, x, y);
            if (pixel == 0x28d3e3 || pixel == 0xeb8271) {
                return true;
            }
        }
    }
    return false;
}

// The unit as the game's page shows it. last_change: the changes on the picture before (null: none), for the rows in
// which the page still shows one that memory no longer has.
inline Sheet from_tracker(const Tracker& tracker, const uint32_t* upper,
                          const std::array<int, 8>* last_change = nullptr) {
    Sheet sheet;
    const auto& unit = tracker.unit;
    sheet.ok = unit.ok && tracker.name[0] && tracker.job_name[0];
    sheet.number = unit.unit_number;
    sheet.level = unit.level;
    sheet.exp = unit.exp;
    sheet.job_bar = tracker.job_bar;
    sheet.hp = unit.hp;
    sheet.max_hp = unit.max_hp;
    sheet.mp = unit.mp;
    sheet.max_mp = unit.max_mp;
    sheet.race = unit.race;
    sheet.name = tracker.name;
    sheet.job = tracker.job_name;
    sheet.page = upper && viewer_fitting_room::info_top(upper);
    const bool has_change_column = tracker.step == viewer_fitting_room::Step::change_job;
    for (int i = 0; i < 8; ++i) {
        const auto stat = viewer_fitting_room::page_stats[i];
        const int on_page = sheet.page ? tracker.digits.read(upper, i) : -1;
        sheet.stat[static_cast<size_t>(i)] = on_page >= 0 ? on_page : tracker.value(stat);
        int change = has_change_column ? tracker.job_change.of(stat) : 0;
        if (!change && last_change && sheet.page && i < 4 && has_change_on_page(upper, i)) {
            change = (*last_change)[static_cast<size_t>(i)];
        }
        sheet.change[static_cast<size_t>(i)] = change;
    }
    for (int i = 0; i < viewer_fitting_room::equipment_slots; ++i) {
        const auto& item = tracker.equipment[static_cast<size_t>(i)];
        sheet.item[static_cast<size_t>(i)] = item.ok ? item.id : 0;
        sheet.item_name[static_cast<size_t>(i)] = item.ok ? item.name : "";
    }
    sheet.abilities = tracker.abilities;
    for (size_t i = 0; i < sheet.abilities.count; ++i) {
        sheet.ability[i] = tracker.ability_name[i].data();
    }
    return sheet;
}

} // namespace viewer_jobs_cards::accept
