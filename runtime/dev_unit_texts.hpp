#pragma once
// The unit that our pages show, its equipment and the item beside it, with their names in the player's language. The
// names come from the game's own lists in the memory. First part of the tracker (dev_unit_tracker.hpp).
#include "dev_unit_ability_lines.hpp"
#include "dev_unit_record.hpp"
#include "dev_window_law.hpp" // the game's text with the signs of the elements
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace viewer_fitting_room {

struct UnitTexts {
    Unit unit;
    std::array<Item, equipment_slots> equipment{}; // what the unit wears, with names
    Item shown;                                    // the item the game shows (of the slot or of the list)
    char name[viewer_shop::name_cap]{}, job_name[viewer_shop::name_cap]{};
    // The names in the unit's four slots: two sets of A-Abilities, the R-Ability and the P-Ability; "" = none.
    std::array<std::array<char, viewer_shop::name_cap>, 4> ability_line{};
    // The lines of ABILITIES in the order of the game's page, four or five, and the name of each; "" = an empty slot.
    AbilityLines abilities = ability_lines({});
    std::array<std::array<char, viewer_shop::name_cap>, AbilityLines::max_count> ability_name{};
    // What an item does besides its values ("Immune: Stone"). The window sets the list of these texts.
    const std::vector<std::string>* effect_texts = nullptr;
    static constexpr int effect_cap = 64;
    std::array<char, effect_cap> shown_effect_line{};
    viewer_shop::Tracker text; // the game's letters and its lists of names
    uint32_t unit_names = 0, set_names = 0;
    unsigned name_wait = 0, set_wait = 0; // pictures until the next search for a list
    uint64_t version = 0;                 // grows with every change of what the pages show

    void named(const Ram& memory, Item& item, int id) {
        item = viewer_shop::read_item(memory, id);
        if (!item.ok) {
            return;
        }
        copy_name(memory, text.item_names, item.id, item.name);
        for (int i = 0; i < item.ability_count; ++i) {
            copy_name(memory, text.ability_names, item.ability[i], item.ability_name[i].data());
            copy_name(memory, text.job_names, item.job[i], item.job_name[i].data());
        }
    }

    void find_lists(const Ram& memory) {
        text.find_text(memory);
        find_list(memory, unit_names, name_wait, unit_name_count);
        find_list(memory, set_names, set_wait, ability_set_name_count);
    }

    void read_texts(const Ram& memory, int item) {
        named(memory, shown, item);
        read_effect(memory);
        read_unit_name(memory);
        copy_name(memory, text.job_names, unit.job, job_name);
        const std::array<int, 4> slots{unit.a_ability_set_1, unit.a_ability_set_2, unit.r_ability, unit.p_ability};
        for (size_t i = 0; i < slots.size(); ++i) {
            ability_line[i][0] = 0;
            if (slots[i]) {
                copy_name(memory, i < 2 ? set_names : text.ability_names, slots[i], ability_line[i].data());
            }
        }
        read_abilities(memory);
    }

    // Has every line with something in it got its name?
    bool has_ability_names() const {
        for (size_t i = 0; i < abilities.count; ++i) {
            if (abilities.line[i].number && !ability_name[i][0]) {
                return false;
            }
        }
        return true;
    }

private:
    void read_abilities(const Ram& memory) {
        abilities = ability_lines(unit);
        for (auto& name : ability_name) {
            name[0] = 0;
        }
        for (size_t i = 0; i < abilities.count; ++i) {
            const AbilityLine& line = abilities.line[i];
            const uint32_t names = line.kind == AbilityKind::action_set ? set_names : text.ability_names;
            if (line.number) {
                copy_name(memory, names, line.number, ability_name[i].data());
            }
        }
    }

    void copy_name(const Ram& memory, uint32_t list, int id, char* to) const {
        viewer_shop::decode(memory, text.charset, list, id, to, viewer_shop::name_cap);
    }

    // The search goes through the whole memory, so a list that is not there is looked for only now and then.
    static void find_list(const Ram& memory, uint32_t& list, unsigned& wait, int names) {
        if (viewer_shop::group_ok(memory, list, names)) {
            return;
        }
        list = 0;
        if (wait > 0) {
            --wait;
            return;
        }
        wait = viewer_shop::Tracker::scan_frames;
        list = viewer_shop::find_group(memory, names);
    }

    void read_effect(const Ram& memory) {
        shown_effect_line[0] = 0;
        if (!effect_texts || !shown.ok || shown.effect < 1 || shown.effect > static_cast<int>(effect_texts->size())) {
            return;
        }
        const std::string& effect = (*effect_texts)[static_cast<size_t>(shown.effect - 1)];
        viewer_law::decode(memory, text.charset, reinterpret_cast<const uint8_t*>(effect.data()), effect.size(),
                           shown_effect_line.data(), effect_cap);
    }

    void read_unit_name(const Ram& memory) {
        copy_name(memory, unit_names, unit.name_id, name);
        if (unit.name_id != hero_name_id || !memory.u8(hero_name_addr)) {
            return;
        }
        constexpr uint8_t first_not_a_letter = 0xC0;
        int length = 0;
        for (int i = 0; i < hero_name_bytes; ++i) {
            const uint8_t letter = memory.u8(hero_name_addr + static_cast<uint32_t>(i));
            if (!letter || letter >= first_not_a_letter) {
                break;
            }
            name[length++] = viewer_shop::charset_char(memory, text.charset, letter);
        }
        name[length] = 0;
    }
};

} // namespace viewer_fitting_room
