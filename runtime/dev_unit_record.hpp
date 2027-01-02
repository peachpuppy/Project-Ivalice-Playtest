#pragma once
// A unit as the game's memory has it: who it is, its values, its equipment and its abilities. Read by the tracker
// (dev_unit_tracker.hpp) and by the pages that show other units than the chosen one.
#include "dev_window_shop.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

namespace viewer_fitting_room {

using viewer_shop::Item;
using viewer_shop::Ram;

// The records of the clan's units follow each other. In one record:
//   +0x06 job               +0x09 number            +0x0C name (15 bits)     +0x0F second set of A-Abilities
//   +0x14 times MVP         +0x1A level             +0x1B experience         +0x1C speed
//   +0x34 HP, max HP, MP, max MP (u16 each)         +0x3C attack, defense, magick, resistance (u16, four times the
//   value) +0x44 five items (u16, 0 = none)                +0x4E R-Ability          +0x50 P-Ability (u16, 0 = none)
// A value on the page is the unit's own plus what the items add.
constexpr uint32_t roster_addr = 0x0212B120u, unit_record_size = 0x11Cu;
constexpr int roster_slots = 32; // the active party is the first 8; the rest stay plausible
constexpr int unit_name_count = 779, equipment_slots = 5;
// Unit 1 is the hero, whom the player names at the start: the list of names only has the suggestion for that keyboard.
constexpr uint32_t hero_name_addr = 0x0212B0CCu;
constexpr int hero_name_id = 1, hero_name_bytes = 20;
// One row for each job: its race, Move, Jump and first set of A-Abilities. Races: 1 Hume, 2 Bangaa, 3 Nu Mou, 4 Viera,
// 5 Moogle, 6 Seeq, 7 Gria, 10 and more: monsters.
constexpr uint32_t job_table_addr = 0x022F5E40u, job_row_size = 72u;
constexpr uint32_t job_race = 0x0Eu, job_move = 0x11u, job_jump = 0x12u, job_a_ability_set = 0x2Eu;
constexpr uint32_t job_bare_hands = 0x30u; // Attack of a unit that holds no weapon
constexpr int ability_set_name_count = 96;
// A job can bring the set "Items" along, besides the two sets of the record: bit 0x40 of this byte. Of the game's jobs
// only the Alchemist has it. A record with bit 0x20 in its flags never gets it; no unit seen so far had that bit.
// Read in the game's code: 0x020BC1E8 asks both questions, and everything that lists a unit's abilities calls it.
constexpr uint32_t job_extras = 0x42u, record_flags = 0x0Au;
constexpr int job_brings_items = 0x40, record_without_extras = 0x20;

// Enemies and guests have records of the same form in the battle's own array. The battle's list names those that are on
// the field.
constexpr uint32_t battle_records_addr = 0x02129FB4u, battle_unit_list_addr = 0x021310B0u;
constexpr int battle_record_slots = 12, battle_unit_list_count = 16;
// A unit that asks to join the clan after a battle ("Someone wants to join the clan!"). It has no place in the roster
// yet: the game keeps it in a record of its own, in the same form, and copies it into the first free place after "Yes"
//.
constexpr uint32_t recruit_addr = 0x02143cccu;

struct Unit {
    bool ok = false;
    bool is_recruit = false; // not in the clan yet: its pages offer no Item List and no other unit
    bool roster = true;      // false: a battle unit outside the roster (Attack and Evasion not shown)
    uint32_t record = 0;
    int job = 0, level = 0, hp = 0, max_hp = 0, mp = 0, max_mp = 0, name_id = 0, speed = 0;
    int unit_number = 0, exp = 0; // the page's "01" and EXP. (0..99)
    int mvp = 0;                  // how many times MVP (0..20): the page's monument
    int move = 0, jump = 0;       // the job's Move and Jump (before equipment)
    int bare_hands = 0;           // what the job adds to Attack while no weapon is held
    int race = 0;                 // the job's race (picks the medallion's head; 0 = unknown)
    int evasion_base = 0;         // Evasion besides the equipment's (from the game's own page values)
    int a_ability_set_1 = 0, a_ability_set_2 = 0, r_ability = 0, p_ability = 0; // ABILITIES (0 = none)
    bool has_items_line = false; // ABILITIES also has the set "Items", which is in no slot (dev_unit_ability_lines.hpp)
    std::array<int, 4> internal{};                                              // attack, defense, magick, resistance
    std::array<int, equipment_slots> equipment{};                               // equipped item IDs (0 = none)
};

inline bool record_ok(const Ram& memory, uint32_t record) {
    if (record < roster_addr || (record - roster_addr) % unit_record_size ||
        (record - roster_addr) / unit_record_size >= static_cast<uint32_t>(roster_slots)) {
        return false;
    }
    return memory.ok(record, unit_record_size);
}

// An enemy or a guest that is on the field now.
inline bool battle_record_ok(const Ram& memory, uint32_t record) {
    if (record < battle_records_addr || (record - battle_records_addr) % unit_record_size ||
        (record - battle_records_addr) / unit_record_size >= static_cast<uint32_t>(battle_record_slots) ||
        !memory.ok(record, unit_record_size)) {
        return false;
    }
    if (!memory.ok(battle_unit_list_addr, 4u * battle_unit_list_count)) {
        return false;
    }
    for (int i = 0; i < battle_unit_list_count; ++i) {
        if (memory.u32(battle_unit_list_addr + 4u * static_cast<uint32_t>(i)) == record) {
            return true;
        }
    }
    return false;
}

// Does a unit with this record have the extra line "Items" when its job is `job`?
inline bool has_items_line(const Ram& memory, uint32_t record, int job) {
    const uint32_t job_row = job_table_addr + static_cast<uint32_t>(job) * job_row_size;
    if (!job || !memory.ok(record, unit_record_size) || !memory.ok(job_row, job_row_size)) {
        return false;
    }
    const bool can_have_extras = (memory.u16(record + record_flags) & record_without_extras) == 0;
    return can_have_extras && (memory.u8(job_row + job_extras) & job_brings_items) != 0;
}

inline Unit read_unit(const Ram& memory, uint32_t record) {
    Unit unit;
    unit.is_recruit = record == recruit_addr && memory.ok(record, unit_record_size);
    const bool has_clan_page =
        record_ok(memory, record) || unit.is_recruit; // its page has the values of a unit of the clan
    if (!has_clan_page && !battle_record_ok(memory, record)) {
        return unit;
    }
    unit.roster = has_clan_page;
    unit.record = record;
    unit.job = memory.u8(record + 0x06);
    unit.name_id = memory.u16(record + 0x0C) & 0x7fff;
    unit.level = memory.u8(record + 0x1A);
    unit.speed = memory.u8(record + 0x1C);
    unit.hp = memory.u16(record + 0x34);
    unit.max_hp = memory.u16(record + 0x36);
    unit.mp = memory.u16(record + 0x38);
    unit.max_mp = memory.u16(record + 0x3A);
    for (int i = 0; i < 4; ++i) {
        unit.internal[i] = memory.u16(record + 0x3C + 2u * i);
    }
    for (int i = 0; i < equipment_slots; ++i) {
        const int item = memory.u16(record + 0x44 + 2u * i);
        unit.equipment[i] = item >= 1 && item <= viewer_shop::equipment_last ? item : 0;
    }
    unit.unit_number = memory.u8(record + 0x09);
    unit.exp = memory.u8(record + 0x1B);
    unit.mvp = memory.u8(record + 0x14);
    const uint32_t job_row = job_table_addr + static_cast<uint32_t>(unit.job) * job_row_size;
    auto set_or_none = [](int v) {
        return v > 0 && v < ability_set_name_count ? v : 0;
    };
    auto ability_or_none = [](int v) {
        return v > 0 && v < viewer_shop::ability_name_count ? v : 0;
    };
    unit.a_ability_set_1 = memory.ok(job_row, job_row_size) ? set_or_none(memory.u16(job_row + job_a_ability_set)) : 0;
    if (memory.ok(job_row, job_row_size)) {
        unit.move = memory.u8(job_row + job_move);
        unit.jump = memory.u8(job_row + job_jump);
        unit.race = memory.u8(job_row + job_race);
        unit.bare_hands = memory.u8(job_row + job_bare_hands);
    }
    unit.a_ability_set_2 = set_or_none(memory.u8(record + 0x0F));
    unit.r_ability = ability_or_none(memory.u16(record + 0x4E));
    unit.p_ability = ability_or_none(memory.u16(record + 0x50));
    unit.has_items_line = has_items_line(memory, record, unit.job);
    unit.ok = unit.max_hp > 0 && unit.hp <= unit.max_hp && unit.mp <= unit.max_mp && unit.level >= 1 &&
              unit.level <= 99 && unit.job >= 1 && unit.job < viewer_shop::job_name_count && unit.name_id >= 1 &&
              unit.name_id < unit_name_count;
    return unit;
}

// The game counts no higher than this.
constexpr int highest_value(viewer_shop::Stat stat) {
    switch (stat) {
    case viewer_shop::move:
    case viewer_shop::jump: return 97;
    case viewer_shop::evasion: return 99;
    case viewer_shop::speed: return 149;
    default: return 999;
    }
}

// One weapon in any of the slots is enough. A shield is none: with only a shield the unit fights with bare hands.
inline bool holds_weapon(const std::array<Item, equipment_slots>& items) {
    return std::any_of(items.begin(), items.end(), [](const Item& item) { return item.ok && item.is_weapon; });
}

// The value as the game shows it for a unit with these items. Read in the game's code: 0x020B99CC adds them up in the
// same way for every page about a unit.
inline int stat_value(const Unit& unit, viewer_shop::Stat stat, const std::array<Item, equipment_slots>& items) {
    int value = 0;
    switch (stat) {
    case viewer_shop::attack: value = unit.internal[0] / 4; break;
    case viewer_shop::defense: value = unit.internal[1] / 4; break;
    case viewer_shop::magick: value = unit.internal[2] / 4; break;
    case viewer_shop::resistance: value = unit.internal[3] / 4; break;
    case viewer_shop::speed: value = unit.speed; break;
    case viewer_shop::move: value = unit.move; break;
    case viewer_shop::jump: value = unit.jump; break;
    case viewer_shop::evasion: value = unit.evasion_base; break;
    default: break;
    }
    for (const Item& item : items) {
        if (item.ok) {
            value += item.stat[stat] + (item.grown_stat == stat ? item.grown : 0);
        }
    }
    if (stat == viewer_shop::attack && !holds_weapon(items)) {
        value += unit.bare_hands;
    }
    return std::min(value, highest_value(stat));
}

// While its page about a unit is up, the game keeps the page's values in its working memory: Attack, Defense, Magick,
// Resistance, Move, Jump, Evasion and Speed, two bytes each. Their place changes, so they are found by the seven values
// we already know. The result is the eighth, Evasion; -1 = not found.
inline int page_evasion(const Ram& memory, int attack, int defense, int magick, int resistance, int move, int jump,
                        int speed) {
    if (!memory.p) {
        return -1;
    }
    const uint16_t wanted[6] = {static_cast<uint16_t>(attack), static_cast<uint16_t>(defense),
                                static_cast<uint16_t>(magick), static_cast<uint16_t>(resistance),
                                static_cast<uint16_t>(move),   static_cast<uint16_t>(jump)};
    for (uint32_t offset = 0; offset + 16 <= viewer_shop::ram_size; offset += 2) {
        const uint8_t* values = memory.p + offset;
        if ((values[0] | values[1] << 8) != wanted[0]) {
            continue;
        }
        bool is_equal = true;
        for (int i = 1; i < 6 && is_equal; ++i) {
            is_equal = (values[2 * i] | values[2 * i + 1] << 8) == wanted[i];
        }
        if (!is_equal || (values[14] | values[15] << 8) != speed) {
            continue;
        }
        const int evasion = values[12] | values[13] << 8;
        if (evasion < 256) {
            return evasion;
        }
    }
    return -1;
}

} // namespace viewer_fitting_room
