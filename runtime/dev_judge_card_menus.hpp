#pragma once
// The Judge card may be opened over a battle's menus, but it hides their first rows. So it goes away as soon as the player
// goes on in a menu. This file finds that moment; slide_judge_card() in dev_window_battle_update.hpp asks for it.
//
// Everything is read from the game's memory, never from the keys: a key that moves nothing leaves the card where it is.
#include "dev_message_windows.hpp"
#include "dev_page_parts.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace viewer_judge_card {

using viewer_shop::Ram;
namespace windows = viewer_message_windows;

// A menu stands in the same list as the message windows and has the same box and mode. Unlike them it does not point to
// itself. These bytes are its own, seen in all menus of a battle: commands, abilities, items, Main Menu and Config.
constexpr uint32_t menu_rows_offset = 0x68c;         // all of them
constexpr uint32_t menu_visible_rows_offset = 0x68d; // fewer than all if the list scrolls
constexpr uint32_t menu_chosen_row_offset = 0x68e;   // counted from the first of all rows
constexpr uint32_t menu_bytes = 0x690;

// The answer beside the pointer of a question, 0 for the first one.
constexpr uint32_t chosen_answer_offset = 0x31c;

// The band with an action's name looks like a menu with leftover rows. Only the band has this bit in its mode.
constexpr uint32_t mode_name_band = 0x80;

// These have no window in that list. They are parts (dev_page_parts.hpp), here by their kind.
constexpr uint32_t law_strip_part = 0x020db730;      // "View Law" of the Main Menu
constexpr uint32_t attack_preview_part = 0x020de1e4; // the arrow with HIT and the damage
constexpr uint32_t button_part = 0x020deb14;         // a button the player can press: Back, Help, Config, Unit Info

enum class WindowKind { menu, words, preview };

struct OpenWindow {
    WindowKind kind = WindowKind::menu;
    uint32_t address = 0;
    int width = 0; // the game often puts the next menu into the place of the last one
    int height = 0;
    int rows = 0;
    int chosen_row = -1; // -1: no pointer yet

    bool is_same_as(const OpenWindow& other) const {
        return address == other.address && width == other.width && height == other.height && rows == other.rows;
    }
};

inline bool read_menu(const Ram& memory, uint32_t window, OpenWindow& menu) {
    if (!memory.ok(window, menu_bytes) || memory.u32(window + windows::self_offset) == window) {
        return false;
    }
    const uint32_t mode = memory.u32(window + windows::mode_offset);
    const bool is_in_use = (mode & windows::low_bits_of_mode) == windows::window_in_use && !(mode & mode_name_band);
    const int rows = memory.u8(window + menu_rows_offset);
    const int visible_rows = memory.u8(window + menu_visible_rows_offset);
    const int chosen_row = memory.u8(window + menu_chosen_row_offset);
    const bool has_rows = visible_rows > 0 && visible_rows <= rows && chosen_row < rows;
    if (!is_in_use || !has_rows) {
        return false;
    }
    const int width = memory.u16(window + windows::box_offset + 4);
    const int height = memory.u16(window + windows::box_offset + 6);
    menu = {WindowKind::menu, window, width, height, rows, chosen_row};
    return true;
}

inline bool read_message(const Ram& memory, uint32_t window, OpenWindow& words) {
    windows::MessageWindow message;
    if (!windows::read_window(memory, window, message)) {
        return false;
    }
    // A question is a menu too, but it has its pointer only when all its words are there.
    const WindowKind kind = message.has_answers ? WindowKind::menu : WindowKind::words;
    words = {kind, window, message.box.w, message.box.h, 0, -1};
    if (message.takes_an_answer()) {
        words.chosen_row = memory.u16(window + chosen_answer_offset);
    }
    return true;
}

// What is open in one picture of the game.
struct OpenWindows {
    std::vector<OpenWindow> list;
    bool has_menu = false;
    bool has_buttons = false; // the player can do something: there are none in the enemy's turns
    bool is_sound = false;    // false: the game is just changing its list

    void add(const OpenWindow& window) {
        list.push_back(window);
        has_menu |= window.kind == WindowKind::menu;
    }

    void add_part(const viewer_parts::Part& part, WindowKind kind) {
        if (part.up) {
            add({kind, part.object, 0, 0, 0, -1});
        }
    }
};

inline OpenWindows read_open_windows(const Ram& memory) {
    OpenWindows open;
    open.is_sound = windows::for_each_window(memory, [&](uint32_t address) {
        OpenWindow window;
        if (read_menu(memory, address, window) || read_message(memory, address, window)) {
            open.add(window);
        }
    });
    open.add_part(viewer_parts::find(memory, law_strip_part), WindowKind::menu);
    open.add_part(viewer_parts::find(memory, attack_preview_part), WindowKind::preview);
    open.has_buttons = viewer_parts::find(memory, button_part).up;
    return open;
}

// Notices when the player goes on in a menu: the pointer moves, or another menu or window opens.
class MenuWatch {
public:
    // Once for each picture of the game.
    bool player_went_on(const Ram& memory) {
        const OpenWindows now = read_open_windows(memory);
        if (!now.is_sound) {
            return false; // the next picture is compared with the last sound one
        }
        const bool went_on = std::any_of(now.list.begin(), now.list.end(), [&](const OpenWindow& window) {
            return is_news(window);
        });
        before_ = now;
        return went_on;
    }

private:
    OpenWindows before_;

    bool is_news(const OpenWindow& window) const {
        const auto same = std::find_if(before_.list.begin(), before_.list.end(), [&](const OpenWindow& other) {
            return window.is_same_as(other);
        });
        if (same == before_.list.end()) {
            return is_opened_by_player(window.kind);
        }
        const bool had_pointer = same->chosen_row >= 0 && window.chosen_row >= 0;
        return had_pointer && window.chosen_row != same->chosen_row;
    }

    // Speech comes without a menu too, and the enemy's attacks have a preview like the player's. Those do not count.
    bool is_opened_by_player(WindowKind kind) const {
        switch (kind) {
        case WindowKind::menu:
            return true;
        case WindowKind::words:
            return before_.has_menu;
        case WindowKind::preview:
            return before_.has_buttons;
        }
        return false;
    }
};

} // namespace viewer_judge_card
