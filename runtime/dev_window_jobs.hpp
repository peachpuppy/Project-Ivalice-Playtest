#pragma once
// Reads Change Jobs and the ability pages of the Unit Menu from game memory: which list has the cursor and where,
// whether the question before a job change is open, and what the marked job would change. The unit tracker
// (dev_unit_tracker.hpp) asks for it once for each picture. Nothing here draws or writes to game memory.
//
// On the DS, Change Jobs keeps the unit's page on the upper screen and puts the list of jobs on the lower one. While a
// job is marked, the page still shows the unit as it is, and beside Move, Jump, Evasion and Speed what the job would
// change. Another job than the unit's own asks "Changing jobs will remove some abilities and equipment from the unit.
// Proceed?".
#include <array>
#include <cstdint>
#include "dev_jobs_list_place.hpp"
#include "dev_message_windows.hpp"
#include "dev_window_shop.hpp"

namespace viewer_jobs {

constexpr uint32_t change_jobs_step = 3u; // viewer_fitting_room::fitting_room_step_addr has this on Change Jobs
// What the marked job would change, as the game draws it: Move, Jump, Evasion and Speed, 16 bits each with a sign. All
// 0 outside Change Jobs, for the unit's own job and for a job it does not have yet.
constexpr uint32_t job_change_address = 0x021326E0u;
constexpr int job_change_count = 4;
constexpr viewer_shop::Stat job_change_stats[job_change_count] = {viewer_shop::move, viewer_shop::jump,
                                                                  viewer_shop::evasion, viewer_shop::speed};
constexpr int job_change_limit = 99; // more than that is no change: the column is left out

enum class UnitMenuPage { unknown, ability_slots, ability_choices, jobs, job_confirmation, ability_transition };

struct UnitMenuState {
    UnitMenuPage page = UnitMenuPage::unknown;
    int row = -1;    // the marked row, counted from the top of the whole list
    int choice = -1; // job_confirmation: the marked answer, 0 yes, 1 cancel
    int first = 0;   // the first row on the screen
    int length = 0;  // of the list; ability_transition: of the slot list that waits
    int waiting_slot = -1; // ability_transition: the slot list is up with this row marked, but takes no button yet.
    int panel_columns_left = 0; // ability slots: their panel stands this much farther to the left, for a long name

    bool shows_abilities() const {
        return page == UnitMenuPage::ability_slots || page == UnitMenuPage::ability_choices ||
               page == UnitMenuPage::ability_transition;
    }
};

// Where a message window keeps how many answers it offers, and the places of the first two in the game's list of open
// lines. The places depend on what else is open: the same question has other ones from another way into the menu.
constexpr uint32_t answer_count_offset = 0x318;
constexpr uint32_t first_answer_offset = 0x320;
constexpr uint32_t second_answer_offset = 0x322;
constexpr unsigned no_line = 0xffff;

inline bool is_question_with_two_answers(const viewer_shop::Ram& memory, uint32_t window) {
    const unsigned first = memory.u16(window + first_answer_offset);
    const unsigned second = memory.u16(window + second_answer_offset);
    return memory.u8(window + answer_count_offset) == 2 && first != no_line && second != no_line && first != second;
}

constexpr uint32_t active_window_pointer = 0x021299f0; // to the message window that has the buttons
constexpr uint32_t chosen_answer_offset = 0x31c;       // in a question: 0 or 1
constexpr uint32_t mode_question_stands = 0x76;        // also while it closes

inline bool is_window_open(const viewer_shop::Ram& memory, uint32_t manager, uint32_t window) {
    bool is_open = false;
    uint32_t open_window = memory.u32(manager);
    uint32_t previous_window = 0;
    for (unsigned count = 0; open_window; ++count) {
        if (count >= viewer_message_windows::most_windows || open_window % 4 || !memory.ok(open_window, 8) ||
            memory.u32(open_window) != previous_window) {
            return false;
        }
        is_open |= open_window == window;
        previous_window = open_window;
        open_window = memory.u32(open_window + viewer_message_windows::next_window_offset);
    }
    return is_open;
}

// Which answer of the open question is marked, 0 or 1. -1: no question takes an answer.
inline int job_confirmation(const viewer_shop::Ram& memory) {
    namespace windows = viewer_message_windows;
    const uint32_t window = memory.u32(active_window_pointer);
    const uint32_t manager = memory.u32(windows::window_manager_pointer);
    if (window % 4 || !memory.ok(window, windows::bytes_read) || manager % 4 || !memory.ok(manager, 4)) {
        return -1;
    }
    const bool takes_answer = memory.u32(window + windows::self_offset) == window &&
                              memory.u32(window + windows::phase_offset) == windows::phase_question &&
                              memory.u32(window + windows::mode_offset) == mode_question_stands &&
                              is_question_with_two_answers(memory, window);
    const int choice = memory.u16(window + chosen_answer_offset);
    return takes_answer && choice <= 1 && is_window_open(memory, manager, window) ? choice : -1;
}

// One of the lists that the Unit Menu and its pages have open.
struct MenuList {
    enum class Kind { ability_slots, ability_choices, jobs };
    // damaged: the game is just changing it.
    enum class Use { damaged, idle, in_use };

    // The game's flags for a list. Others mean that it is on its way in or out.
    static constexpr uint32_t flags_stands_without_buttons = 3;
    static constexpr uint32_t flags_takes_buttons = 7;
    static constexpr uint32_t takes_buttons_bit = 4;

    Kind kind = Kind::jobs;
    uint32_t flags = 0;
    int length = 0;
    int row = 0; // of the rows on the screen
    int scroll = 0;
    int panel_columns_left = 0; // of the slots
    bool is_focused = false; // it has the cursor

    bool has_cursor() const { return flags == flags_takes_buttons && is_focused; }

    bool is_waiting() const { return flags == flags_stands_without_buttons && !is_focused; }

    // Are these the slots of Set Abilities, and not those of Change Equipment?
    bool has_ability_slots(const viewer_shop::Ram& memory, uint32_t part) const;

    // Which of the lists is this part of the game's page? The Unit Menu and Change Jobs are different steps.
    bool has_kind(uint32_t part_kind, uint32_t step) {
        constexpr uint32_t slots_part = 0x021367e4;
        constexpr uint32_t choices_part = 0x0213b864;
        if (step == change_jobs_step) {
            kind = Kind::jobs;
            return part_kind == viewer_jobs_list::list_kind;
        }
        kind = part_kind == slots_part ? Kind::ability_slots : Kind::ability_choices;
        return part_kind == slots_part || part_kind == choices_part;
    }

    Use read(const viewer_shop::Ram& memory, uint32_t part);
};

// Set Abilities lists two sets of A-Abilities, the R-Ability and the P-Ability. An Alchemist has a fifth row between
// them, for the set "Items" (dev_unit_ability_lines.hpp). The slots of Change Equipment are the same kind of part and
// have five or six rows, so five rows need another sign: the game keeps in the part which of its functions fills the
// list, and Set Abilities has its own (0x02135E6C; Change Equipment 0x02135348). Seen in memory with both parts open.
constexpr int ability_slot_count = 4;
constexpr int most_ability_slots = 5;

inline bool MenuList::has_ability_slots(const viewer_shop::Ram& memory, uint32_t part) const {
    constexpr uint32_t filled_by_offset = 0x1d8;
    constexpr uint32_t fills_ability_slots = 0x02135e6c;
    if (kind != Kind::ability_slots) {
        return false;
    }
    return length == ability_slot_count ||
           (length == most_ability_slots && memory.ok(part, filled_by_offset + 4) &&
            memory.u32(part + filled_by_offset) == fills_ability_slots);
}

inline MenuList::Use MenuList::read(const viewer_shop::Ram& memory, uint32_t part) {
    constexpr uint32_t flags_offset = 0x78;
    constexpr uint32_t list_offset = 0x08;
    // in the list itself
    constexpr uint32_t length_offset = 0x9c;
    constexpr uint32_t row_offset = 0xa4;
    constexpr uint32_t scroll_offset = 0xa6;
    constexpr uint32_t state_offset = 0xc4;
    constexpr uint32_t has_cursor_bit = 0x10;
    constexpr uint32_t list_type = 0x020b31e8;
    constexpr uint32_t list_bytes = 0xc8;
    constexpr int longest_list = 128;

    if (!memory.ok(part, flags_offset + 4)) {
        return Use::damaged;
    }
    flags = memory.u32(part + flags_offset);
    const uint32_t list = memory.u32(part + list_offset);
    is_focused = (memory.u32(list + state_offset) & has_cursor_bit) != 0;
    length = memory.u16(list + length_offset);
    // Every page of the menu leaves its lists behind without a cursor, and the six slots of Change Equipment are the
    // same kind of list as the slots here. A list that is not in use says nothing about the page, whatever its length.
    // Six slots in use are Change Equipment, not one of these pages.
    const bool is_idle = !(flags & takes_buttons_bit) && !is_focused;
    const bool are_ability_slots = has_ability_slots(memory, part);
    const bool can_be_left_behind =
        kind == Kind::ability_choices || (kind == Kind::ability_slots && !are_ability_slots);
    if (is_idle && can_be_left_behind) {
        return Use::idle;
    }
    if (list % 4 || !memory.ok(list, list_bytes) || memory.u32(list) != list_type) {
        return Use::damaged;
    }
    row = memory.u16(list + row_offset);
    scroll = memory.u16(list + scroll_offset);
    if (are_ability_slots) {
        panel_columns_left = viewer_parts::slots_panel_columns_left(memory, part);
    }
    const bool has_place = length >= 1 && length <= longest_list && row + scroll < length;
    const bool has_all_slots = are_ability_slots && scroll == 0;
    return has_place && (kind != Kind::ability_slots || has_all_slots) ? Use::in_use : Use::damaged;
}

// The page whose list has the cursor, or the question over the list of jobs. Unknown: this list has none.
inline UnitMenuState page_of_list(const viewer_shop::Ram& memory, const MenuList& list) {
    const int row = list.row + list.scroll;
    if (list.has_cursor()) {
        const UnitMenuPage page = list.kind == MenuList::Kind::ability_slots     ? UnitMenuPage::ability_slots
                                  : list.kind == MenuList::Kind::ability_choices ? UnitMenuPage::ability_choices
                                                                                 : UnitMenuPage::jobs;
        return {page, row, -1, list.scroll, list.length, -1, list.panel_columns_left};
    }
    if (list.kind == MenuList::Kind::jobs && list.is_waiting()) {
        const int choice = job_confirmation(memory);
        if (choice >= 0) {
            return {UnitMenuPage::job_confirmation, row, choice, list.scroll, list.length};
        }
    }
    return {};
}

// What the parts of the ability pages say together, while neither list has the cursor.
struct AbilityLists {
    bool has_waiting_slots = false;
    bool has_slots = false;
    bool has_footer = false;
    bool are_choices_up = false;
    int waiting_slot = -1;
    int slot_count = 0; // of the list with waiting_slot
    int panel_columns_left = 0; // and of its panel

    void add(const MenuList& list) {
        if (list.kind == MenuList::Kind::ability_choices) {
            are_choices_up |= list.flags == MenuList::flags_takes_buttons;
        }
        if (list.kind != MenuList::Kind::ability_slots) {
            return;
        }
        constexpr uint32_t moves_in = 0x107;
        constexpr uint32_t moves_out = 0x11f;
        const uint32_t flags = list.flags;
        has_slots |= flags == MenuList::flags_stands_without_buttons || flags == MenuList::flags_takes_buttons ||
                     flags == moves_in || flags == moves_out;
        has_waiting_slots |= list.is_waiting();
        // After L or R the game shows the slots of the next unit at once, but they get the cursor only when the camera
        // has arrived: after 3 pictures between neighbours, after 16 between the last unit and the first.
        if (flags == MenuList::flags_takes_buttons && !list.is_focused) {
            waiting_slot = list.row;
            slot_count = list.length;
            panel_columns_left = list.panel_columns_left;
        }
    }

    // Neither list has the cursor while it goes from one to the other. The bar at the foot of the screen tells then
    // that this is still the ability page, also after B: on the Unit Menu it has another number.
    void add_footer(const viewer_shop::Ram& memory, uint32_t part, uint32_t part_kind) {
        constexpr uint32_t footer_part = 0x020deb14;
        constexpr uint32_t footer_size = 0x001000c8;
        constexpr uint32_t footer_of_abilities = 0x20;
        if (part_kind == footer_part && memory.ok(part, 0x80)) {
            has_footer |= memory.u32(part + 0x20) == footer_size && memory.u32(part + 0x7c) == footer_of_abilities;
        }
    }
};

// Which page of the Unit Menu is open, and its cursor. The caller knows that a unit is chosen and that this is no shop.
// Unknown if the lists do not fit together, because the game is just changing them.
inline UnitMenuState read_unit_menu(const viewer_shop::Ram& memory, uint32_t step, bool is_after_abilities = false) {
    if (step != 0 && step != change_jobs_step) {
        return {};
    }
    AbilityLists abilities;
    UnitMenuState result;
    for (const auto& [part, part_kind] : viewer_parts::open_parts(memory)) {
        if (is_after_abilities && step == 0) {
            abilities.add_footer(memory, part, part_kind);
        }
        MenuList list;
        if (!list.has_kind(part_kind, step)) {
            continue;
        }
        const MenuList::Use use = list.read(memory, part);
        if (use == MenuList::Use::damaged) {
            return {};
        }
        if (use == MenuList::Use::idle) {
            continue;
        }
        abilities.add(list);
        const UnitMenuState found = page_of_list(memory, list);
        if (found.page == UnitMenuPage::unknown) {
            continue;
        }
        if (result.page != UnitMenuPage::unknown) {
            return {}; // two lists cannot have the cursor
        }
        result = found;
    }
    if (result.page == UnitMenuPage::ability_choices && !abilities.has_waiting_slots) {
        return {};
    }
    if (result.page == UnitMenuPage::unknown && abilities.has_slots && abilities.has_footer) {
        // Between the two lists.
        const int waiting_slot = abilities.are_choices_up ? -1 : abilities.waiting_slot;
        return {UnitMenuPage::ability_transition, -1, -1, 0, abilities.slot_count, waiting_slot,
                abilities.panel_columns_left};
    }
    return result;
}

// What the marked job would change.
struct JobChange {
    bool ok = false;
    std::array<int, job_change_count> changes{};

    // 0 for the stats that never change with a job, and if nothing could be read.
    int of(viewer_shop::Stat stat) const {
        if (!ok) {
            return 0;
        }
        for (int index = 0; index < job_change_count; ++index) {
            if (job_change_stats[index] == stat) {
                return changes[static_cast<size_t>(index)];
            }
        }
        return 0;
    }

    bool operator==(const JobChange& other) const { return ok == other.ok && changes == other.changes; }
};

inline JobChange read_job_change(const viewer_shop::Ram& memory) {
    JobChange column;
    if (!memory.p || !memory.ok(job_change_address, 2u * job_change_count)) {
        return column;
    }
    for (int index = 0; index < job_change_count; ++index) {
        const int change = static_cast<int16_t>(memory.u16(job_change_address + 2u * static_cast<uint32_t>(index)));
        if (change < -job_change_limit || change > job_change_limit) {
            return JobChange{};
        }
        column.changes[static_cast<size_t>(index)] = change;
    }
    column.ok = true;
    return column;
}

} // namespace viewer_jobs
