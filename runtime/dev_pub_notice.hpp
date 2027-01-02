#pragma once
// What an open notice of the Pub is about: a quest or a clan trial. Both the quest card (dev_pub_memory.hpp) and the
// card of Clan Trials (dev_pub_trials.hpp) ask here, so a notice never gets both cards.
//
// The low byte of the notice's kind says how it was opened. The game copies it from the open tab of the list: 1, 2 and
// 3 are the tabs of Quest Roster (3 is "Other", whose quests can only be accepted later), 4 has what the clan has
// accepted already and 5 what a party was sent to (Dispatched). 6 is a trial that can be accepted. For 2 to 5 the
// game's own record decides: the high half of the kind is the number of the quest or trial, and the game keeps a
// table with one record for each number. The first byte of a record is its type.
// The type is 4 for the fourteen clan trials, numbers 85 to 98, and for nothing else.
#include "dev_guest_ram.hpp"

namespace viewer_pub_notice {

enum class Subject : uint8_t { none, quest, trial };

constexpr uint32_t widget = 0x0213cc28;
constexpr uint32_t kind_field = 0x84;
constexpr uint32_t quest_kind = 1;
constexpr uint32_t second_tab_kind = 2;
constexpr uint32_t later_kind = 3;
constexpr uint32_t accepted_kind = 4;
constexpr uint32_t dispatched_kind = 5;
constexpr uint32_t trial_kind = 6;

constexpr uint32_t record_table_pointer = 0x021314b0; // 0 while the table is not loaded
constexpr uint32_t record_bytes = 100;
constexpr uint32_t record_count = 512;
constexpr uint32_t first_quest_type = 1;
constexpr uint32_t trial_type = 4;
constexpr uint32_t last_type = 5;

// Without a readable record: none. Then the page stays as the game draws it, rather than get the wrong card.
inline Subject subject_of_record(const viewer_shop::Ram& ram, uint32_t number) {
    const uint32_t table = ram.u32(record_table_pointer);
    if (number >= record_count || !table || table % 4 != 0 || !ram.ok(table, record_count * record_bytes)) {
        return Subject::none;
    }
    const uint32_t type = ram.u8(table + number * record_bytes);
    if (type < first_quest_type || type > last_type) {
        return Subject::none;
    }
    return type == trial_type ? Subject::trial : Subject::quest;
}

// `notice`: where the Pub's room says that its open notice is.
inline Subject subject_of(const viewer_shop::Ram& ram, uint32_t notice) {
    if (!notice || notice % 4 != 0 || !ram.ok(notice, kind_field + 4) || ram.u32(notice) != widget) {
        return Subject::none;
    }
    const uint32_t kind = ram.u32(notice + kind_field);
    switch (kind & 0xffu) {
    case quest_kind:
        return Subject::quest;
    case trial_kind:
        return Subject::trial;
    case second_tab_kind:
    case later_kind:
    case accepted_kind:
    case dispatched_kind:
        return subject_of_record(ram, kind >> 16);
    default:
        return Subject::none;
    }
}

} // namespace viewer_pub_notice
