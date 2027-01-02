#pragma once
// Which page of a battle's Unit Info the game has open, from its memory: the Unit Menu with its three commands, View
// Equipment, View Abilities, or Status with the unit's buffs and debuffs. Start reading at read().
//
// The Unit Menu is a window of the game's window list, like the one of the map (dev_selected_unit_state.hpp), with other
// commands. The three pages are parts of the kind dev_page_parts.hpp describes, each with a list. A page that the player
// has left stays in the game's memory, idle, until Unit Info closes.
#include "dev_page_parts.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_selected_unit_state.hpp"

#include <cstdint>

namespace viewer_battle_unit {

using viewer_shop::Ram;

enum class Page { none, menu, equipment, abilities, status };

struct State {
    Page page = Page::none;
    bool interactive = false; // it stands, and the game takes its buttons and touches
    int row = -1;             // the marked entry, counted from the first one in view
    int first = 0;            // the first entry in view
    int length = 0;
    // The commands, as the functions that draw the map's Unit Menu want them. Also filled in while a page lies over it.
    viewer_selected_unit::State menu;
    // The game's box with the job's description or with Help. Its size is 0 while there is none.
    viewer_prompt::Prompt words;
    bool are_words_ready = false; // the box stands, with all of its words
    bool is_unreadable = false;   // Unit Info is open, as the upper screen shows, but its menu was not found

    bool operator==(const State&) const = default;
};

// ---- The Unit Menu ----

constexpr uint32_t window_manager = 0x021299ec; // its first word is the first window of the list
constexpr uint32_t active_window = 0x021299f0;  // the one that takes the buttons

constexpr int command_count = 3;
constexpr int command_list_height = 68;
constexpr int command_list_y = 120;

inline bool is_command_list(const Ram& ram, uint32_t window) {
    constexpr uint32_t rows_offset = 0x68c;     // the number of rows, in both bytes
    constexpr uint32_t commands_offset = 0x69c; // View Equipment, View Abilities, Status
    if (!ram.ok(window, 0x6a6) || !viewer_selected_unit::command_size(ram.u32(window + 0x14), command_list_height)) {
        return false;
    }
    return ram.u16(window + rows_offset) == 0x0303 && ram.u32(window + commands_offset) == 0x00040002 &&
           ram.u16(window + commands_offset + 4) == 9;
}

inline uint32_t find_command_list(const Ram& ram) {
    constexpr unsigned most_windows = 128; // a longer list is one that is being changed
    const uint32_t manager = ram.u32(window_manager);
    if (manager % 4 || !ram.ok(manager, 4)) {
        return 0;
    }
    uint32_t window = ram.u32(manager);
    for (unsigned i = 0; window && i < most_windows; ++i) {
        if (window % 4 || !ram.ok(window, 8)) {
            return 0;
        }
        if (is_command_list(ram, window)) {
            return window;
        }
        window = ram.u32(window + 4);
    }
    return 0;
}

// The names of the commands, and whether the player can choose them.
inline bool read_commands(const Ram& ram, uint32_t window, viewer_selected_unit::State& menu) {
    constexpr uint32_t lines_offset = 0x274;
    constexpr uint16_t bright = 0x7fff;
    constexpr uint16_t grey = 0x4210;
    menu.commands = command_count;
    menu.row = ram.u8(window + 0x68e);
    for (int i = 0; i < command_count; ++i) {
        const uint32_t line = ram.u32(window + lines_offset + static_cast<uint32_t>(4 * i));
        if (line % 4 || !ram.ok(line, 0x126) || ram.u32(line + 0x120) != window) {
            return false;
        }
        const uint16_t ink = ram.u16(line + 0x124);
        const uint32_t label = ram.u32(line + 0x11c);
        if ((ink != bright && ink != grey) || !ram.ok(label, 1)) {
            return false;
        }
        menu.enabled[static_cast<size_t>(i)] = ink == bright;
        menu.label[static_cast<size_t>(i)] = label;
    }
    return menu.row < command_count;
}

// The list comes in from the right edge and goes out there. It stays in the window list, parked beyond the edge, while a
// page lies over it.
inline bool read_menu(const Ram& ram, viewer_selected_unit::State& menu) {
    const uint32_t window = find_command_list(ram);
    if (!window || !read_commands(ram, window, menu)) {
        return false;
    }
    constexpr int screen_width = 256;
    constexpr uint32_t has_focus = 0x616;
    constexpr uint32_t is_away = 0x600;
    const uint32_t mode = ram.u32(window + 0x270);
    const bool is_active = ram.u32(active_window) == window;
    menu.x = ram.u16(window + 0x10);
    menu.y = ram.u16(window + 0x12);
    menu.rest = screen_width - ram.u16(window + 0x14);
    if (menu.y != command_list_y) {
        return false;
    }
    menu.parked = mode == is_away && !is_active;
    menu.visible = !menu.parked && menu.x < screen_width;
    menu.interactive = is_active && mode == has_focus && menu.x == menu.rest;
    return true;
}

// ---- The pages over it ----

struct OpenList {
    Page page = Page::none;
    bool has_focus = false;
    int row = 0;
    int first = 0;
    int length = 0;
};

inline OpenList read_list(const Ram& ram, uint32_t part) {
    constexpr uint32_t list_kind = 0x020b31e8;
    constexpr uint32_t focus_bit = 0x10;
    const uint32_t list = ram.u32(part + 8);
    if (list % 4 || !ram.ok(list, 0xc8) || ram.u32(list) != list_kind) {
        return {};
    }
    OpenList open;
    open.length = ram.u16(list + 0x9c);
    open.row = ram.u16(list + 0xa4);
    open.first = ram.u16(list + 0xa6);
    open.has_focus = (ram.u32(list + 0xc4) & focus_bit) != 0;
    return open;
}

// The three pages are parts of one kind. The game gives each its own place in the memory for textures, and that tells
// them apart. The length of the list does not: a unit has five places for equipment, four or five lines of abilities,
// and any number of buffs.
inline Page page_of(const Ram& ram, uint32_t part) {
    constexpr uint32_t texture_offset = 0x38;
    switch (ram.u32(part + texture_offset)) {
    case 0:
        return Page::equipment;
    case 0x10000:
        return Page::abilities;
    case 0x48000:
        return Page::status;
    default:
        return Page::none;
    }
}

inline OpenList find_open_list(const Ram& ram) {
    constexpr uint32_t page_kind = 0x021367e4;
    for (const auto& [object, kind] : viewer_parts::open_parts(ram)) {
        if (kind == page_kind && viewer_parts::part(ram, object).up) {
            OpenList open = read_list(ram, object);
            open.page = page_of(ram, object);
            return open;
        }
    }
    return {};
}

// Nothing is open outside a battle, and before one the units' own menu lies over the roster.
inline State read(const Ram& ram, bool has_page_on_upper_screen = false) {
    State state;
    const bool can_be_open =
        ram.p && viewer_unit_pages::is_in_battle(ram) && !viewer_selected_unit::is_roster_behind(ram);
    if (!can_be_open) {
        return {};
    }
    if (!read_menu(ram, state.menu)) {
        State unknown;
        unknown.is_unreadable = has_page_on_upper_screen;
        return unknown;
    }
    state.words = viewer_prompt::find(ram);
    constexpr uint32_t words_stand = 2;
    state.are_words_ready =
        state.words.scale == viewer_prompt::full && ram.u32(state.words.window + 0x288) == words_stand;
    const OpenList open = find_open_list(ram);
    if (open.page != Page::none) {
        state.page = open.page;
        state.interactive = open.has_focus;
        state.row = open.row;
        state.first = open.first;
        state.length = open.length;
        return state;
    }
    state.page = Page::menu;
    state.interactive = state.menu.interactive;
    state.row = state.menu.row;
    state.length = command_count;
    state.menu.description_ready = state.are_words_ready;
    return state;
}

} // namespace viewer_battle_unit
