#pragma once
// The lines under ABILITIES on a unit's page, in the order of the game's page: the two sets of A-Abilities, the set
// "Items" if the unit's job brings it along, the R-Ability and the P-Ability. The unit tracker (dev_unit_texts.hpp)
// adds the names; every page of ours that lists a unit's abilities should draw this list.
//
// So there are four or five lines, never six. An empty slot keeps its line, with the letter alone. Read in the game's
// code: 0x0210EED0 writes the names and 0x0210FA20 the letters, and no other code writes this list on the upper screen.
#include "dev_unit_record.hpp"
#include <array>
#include <cstddef>

namespace viewer_fitting_room {

constexpr int items_ability_set = 86; // "Items" in the game's list of ability sets

enum class AbilityKind { action_set, reaction, passive };

struct AbilityLine {
    AbilityKind kind = AbilityKind::action_set;
    int number = 0; // in the list of ability sets, or in the list of abilities for R and P; 0: the slot is empty
};

struct AbilityLines {
    static constexpr size_t usual_count = 4;
    static constexpr size_t max_count = 5;
    static constexpr size_t items_line = 2; // where "Items" stands if there are five

    std::array<AbilityLine, max_count> line{};
    size_t count = 0;

    void add(AbilityKind kind, int number) { line[count++] = {kind, number}; }
    bool has_items_line() const { return count == max_count; }
};

inline AbilityLines ability_lines(const Unit& unit) {
    AbilityLines lines;
    lines.add(AbilityKind::action_set, unit.a_ability_set_1);
    lines.add(AbilityKind::action_set, unit.a_ability_set_2);
    if (unit.has_items_line) {
        lines.add(AbilityKind::action_set, items_ability_set);
    }
    lines.add(AbilityKind::reaction, unit.r_ability);
    lines.add(AbilityKind::passive, unit.p_ability);
    return lines;
}

} // namespace viewer_fitting_room
