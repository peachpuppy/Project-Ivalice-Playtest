#pragma once

#include "dev_prompt_motion.hpp"
#include "dev_unit_pages.hpp"
#include "dev_window_shop.hpp"
#include <array>

namespace viewer_selected_unit {

// The active message may be the parked or moving command list. Never
// extend a hand-off over a different modal (e.g. a Dismiss confirmation).
// The Unit Menu's command list, 100 rows high with five commands or 84 with four. The game makes it as wide as the
// longest name (100 in English, 98 in Spanish) and lets it rest against the right edge of the screen.
constexpr bool command_size(uint32_t size, uint32_t height) {
    return (size >> 16) == height && (size & 0xffffu) >= 60 && (size & 0xffffu) <= 180;
}

// The list says which of the game's commands stand in it. A unit that asks to join the clan has its own four: Hire
// Unit, View Equipment, View Abilities, Turn Unit Away.
inline bool has_clan_commands(const viewer_shop::Ram& ram, uint32_t list) {
    return ram.u32(list + 0x69c) == 0x00050003 && ram.u32(list + 0x6a0) == 0x00070006;
}

inline bool has_recruit_commands(const viewer_shop::Ram& ram, uint32_t list) {
    return ram.u32(list + 0x69c) == 0x0002000a && ram.u32(list + 0x6a0) == 0x000b0004;
}

// How many commands stand in this list: five, or four where the player cannot dismiss a unit (Equip Units before a battle or
// from Dispatch) and for a recruit. 0: the window is no command list. Its height belongs to the number.
inline int command_count(const viewer_shop::Ram& ram, uint32_t list) {
    if (!ram.ok(list, 0x6a6)) {
        return 0;
    }
    const uint32_t size = ram.u32(list + 0x14);
    const unsigned rows = ram.u16(list + 0x68c); // the number, in both bytes
    const unsigned fifth_command = ram.u16(list + 0x6a4);
    if (command_size(size, 100) && rows == 0x0505 && fifth_command == 8) {
        return 5;
    }
    if (command_size(size, 84) && rows == 0x0404 && fifth_command == 0) {
        return 4;
    }
    return 0;
}

inline bool command_or_idle(const viewer_shop::Ram& r) {
    if (!r.p) {
        return false;
    }
    const auto node = r.u32(0x021299f0);
    if (!node) {
        return true;
    }
    if (node % 4 || !r.ok(node, 0x6a6)) {
        return false;
    }
    const auto size = r.u32(node + 0x14);
    return (command_size(size, 100) || command_size(size, 84)) &&
           (has_clan_commands(r, node) || has_recruit_commands(r, node));
}

// The game explains a command the first time it is chosen, page by page, each page in a window of its own at the top of
// the lower screen. The window is as large as its words: 255x56 in English, 223x40 in French.
inline bool explains_a_command(const viewer_shop::Ram& ram, uint32_t window) {
    constexpr uint32_t words_alone = 6; // its mode: no answers, no description
    constexpr int top = 16;
    constexpr int most_rows = 56;
    constexpr int smallest_width = 100;
    if (!ram.ok(window, 0x28c) || ram.u32(window + 0x274) != window || ram.u32(window + 0x270) != words_alone) {
        return false;
    }
    const int left = ram.u16(window + 0x10);
    const int width = ram.u16(window + 0x14);
    const bool is_centred = std::abs(2 * left + width - 256) <= 2;
    return ram.u16(window + 0x12) == top && ram.u16(window + 0x16) <= most_rows && width >= smallest_width &&
           is_centred;
}

struct State {
    bool visible = false;
    bool interactive = false;
    bool opening = false;
    bool closing = false;
    bool description_ready = false;
    bool passive_help = false;
    bool pre_entry = false;
    // At rest beyond the edge without focus: a window this menu opened (Sort Units, Dismiss Unit) or a
    // child page has the screen. The names and the chosen row are still the menu's.
    bool parked = false;
    // Another unit was chosen with L or R: the list stands without focus for a few pictures while its open
    // description is written anew (an A or B closes that window, mode 0x1067).
    bool changing_unit = false;
    // X for the Item List: the list goes out to the right with the focus while its description closes (mode 0x1067)
    // from 2560 by 768 a picture (2454-2457), then that window is gone. How far open it is; -1: it is not closing so. A
    // narrower list (77 wide in French) is out before that: the page stays until the description is gone too.
    int folding = -1;
    bool out = false; // that list has reached x 256: nothing of it is left on the screen
    int row = -1;
    int x = 0;
    int y = 0;
    int rest = 156;   // x where the open list stands
    int commands = 5; // Dispatch > Equip Units opens a four-command Unit Menu (no Dismiss Unit).
    std::array<bool, 5> enabled{};
    uint32_t words_window =
        0; // the address of the game's window with the description, or with the words about a command
    viewer_clan::Rect help_box{};    // with passive_help: where that window stands on the lower screen
    std::array<uint32_t, 5> label{}; // Pointers to the game's current, encoded command names.

    bool operator==(const State&) const = default;
};

// The caller has a valid party-unit tracker. The roster and its command window
// share both the Unit Info widget and footer 0x23, even when only browsing.
// Follow the native message manager's five-command list instead. Never
// forward touch to a sliding menu or to one underneath a confirmation.
inline State read(const viewer_shop::Ram& r) {
    if (!r.p || r.u32(0x02132434) != 0 || r.u32(0x021326d4) != 0) {
        return {};
    }
    const auto count = r.u32(0x021310a8);
    if (count < 5 || count > 28) {
        return {};
    }
    const auto party = r.u32(0x02130fc8 + 3 * 4);
    const auto roster = r.u32(0x02130fc8 + 4 * 4);
    if (party % 4 || roster % 4 || r.u32(party) != 0x02132fc0 || r.u32(roster) != 0x020ddc10) {
        return {};
    }
    const auto manager = r.u32(0x021299ec);
    const auto active = r.u32(0x021299f0);
    if (manager % 4 || !r.ok(manager, 4)) {
        return {};
    }

    State result;
    bool description = false;
    bool passive_help = false;
    bool writing = false; // the description's window, in any phase
    bool gone = false;
    int closing = -1;
    uint32_t words = 0;
    uint32_t explanation = 0;
    viewer_clan::Rect explanation_box{};
    uint32_t previous = 0;
    uint32_t node = r.u32(manager);
    for (unsigned i = 0; node; ++i) {
        if (i >= 128 || node % 4 || !r.ok(node, 8) || r.u32(node) != previous) {
            return {};
        }
        if (r.ok(node, 0x28c) && r.u32(node + 0x274) == node && r.u32(node + 0x270) == 0x1067 &&
            r.u16(node + 0x14) >= 248) {
            closing = viewer_prompt::scale(r, node);
            words = node;
        }
        if (r.ok(node, 0x28c) && r.u32(node + 0x274) == node && r.u32(node + 0x270) == 0x1066 &&
            r.u16(node + 0x14) >= 248) {
            writing = true;
            words = node;
        }
        // The words about a command have a box of their own, a new one for each of their pages. Ours keeps the last
        // words until the new ones stand, but the box is this page's from the first picture in which it opens. It has
        // no focus. The command list stands behind it in the mode of a list that closes, but the words change.
        if (!active && explains_a_command(r, node)) {
            explanation = node;
            passive_help |= r.u32(node + 0x288) == 2; // the words stand
            explanation_box = {r.u16(node + 0x10), r.u16(node + 0x12), r.u16(node + 0x14), r.u16(node + 0x16)};
        }
        // The description is a separate native window. Check that its text phase
        // has settled before sampling it; a new unit's text must not be cached early.
        if (r.ok(node, 0x28c) && r.u32(node + 0x274) == node && r.u32(node + 0x288) == 2 && r.u16(node + 0x14) >= 248 &&
            r.u16(node + 0x14) <= 256 && r.u16(node + 0x10) <= 4 && r.u16(node + 0x12) <= 16) {
            const auto mode = r.u32(node + 0x270);
            description |= mode == 0x1066;
        }
        // The Unit Menu's command list: five commands in a 100x100 window at y 72, or, from
        // Dispatch > Equip Units, four in a 100x84 window at y 88 (main-PC RAM, build 25,
        // frames 10905-11002: +0x68c 0x0404, +0x6a4 0).
        const int rows = command_count(r, node);
        const bool is_recruit = rows == 4 && has_recruit_commands(r, node);
        if (rows && (has_clan_commands(r, node) || is_recruit)) {
            if (result.visible || result.pre_entry || result.parked) {
                return {};
            }
            const auto mode = r.u32(node + 0x270);
            const int x = r.u16(node + 0x10);
            const int y = r.u16(node + 0x12);
            const int rest = 256 - static_cast<int>(r.u16(node + 0x14));
            // 0x610 / 0x600 at x=256 are off-screen. Inactive Jobs, ability,
            // and other child menus can leave this same command list allocated.
            const bool focused = node == active && mode == 0x616;
            const bool retiring = !active && mode == 0x606;
            const bool entering = node == active && mode == 0x610;
            const bool parked = focused && x == 256;
            const bool resting = node != active && mode == 0x600 && x == 256;
            const bool out = entering && x == 256;
            const int top = rows == 5 ? 72 : is_recruit ? 104 : 88; // no button lies below a recruit's list
            if ((parked || resting || out || ((focused || retiring || entering) && x >= rest && x < 256)) && y == top) {
                const int row = r.u8(node + 0x68e);
                if (row >= rows) {
                    return {};
                }
                result.commands = rows;
                for (int j = 0; j < rows; ++j) {
                    const auto line = r.u32(node + 0x274 + j * 4);
                    if (line % 4 || !r.ok(line, 0x126) || r.u32(line + 0x120) != node) {
                        return {};
                    }
                    const auto ink = r.u16(line + 0x124);
                    if (ink != 0x7fff && ink != 0x4210) {
                        return {};
                    }
                    result.enabled[j] = ink == 0x7fff;
                    result.label[j] = r.u32(line + 0x11c);
                    if (!r.ok(result.label[j], 1)) {
                        return {};
                    }
                }
                // The active five-command list initially waits just beyond
                // the edge while its job description opens independently.
                // Keep the last roster image until the list starts moving.
                result.pre_entry = parked;
                result.parked = resting;
                result.visible = !parked && !resting && !out;
                gone = out;
                result.rest = rest;
                result.interactive = focused && x == rest;
                result.opening = result.visible && (entering || (focused && x > rest));
                result.closing = retiring;
                result.row = row;
                result.x = x;
                result.y = y;
            }
        }
        previous = node;
        node = r.u32(node + 4);
    }
    result.out = gone;
    // "You've mastered new abilities!" over the unit list has the place and the mode of an explanation. The command
    // list tells them apart: it always stands behind an explanation. A message without it belongs to the layer of
    // messages.
    if (explanation && result.visible) {
        words = explanation;
        result.help_box = explanation_box;
    }
    result.words_window = words;
    if (gone && closing >= 0) {
        result.visible = result.opening = true;
    }
    result.passive_help = result.visible && result.closing && result.x == result.rest && passive_help;
    result.changing_unit =
        result.visible && result.closing && result.x == result.rest && writing && !result.passive_help;
    if (result.visible && !result.closing) {
        result.folding = closing;
    }
    result.description_ready = result.visible && (description || result.passive_help);
    return result;
}

// The two widgets of the Unit Menu that show the party on its roster are open, and no dialog of another scene is.
inline bool has_roster_widgets(const viewer_shop::Ram& ram) {
    // What every page of the Unit Menu is read from; see read() and dev_unit_pages.hpp.
    constexpr uint32_t dialog = 0x02132434;
    // The menu's own five parts always have the first five places of the game's list (dev_unit_pages.hpp).
    constexpr uint32_t party_place = viewer_parts::list + 3 * 4;
    constexpr uint32_t roster_place = viewer_parts::list + 4 * 4;

    if (!ram.p || ram.u32(dialog) != 0) {
        return false;
    }
    if (!viewer_parts::open_parts(ram).readable) {
        return false;
    }
    const uint32_t party = ram.u32(party_place);
    const uint32_t roster = ram.u32(roster_place);
    if (party % 4 != 0 || roster % 4 != 0 || !ram.ok(party, 4) || !ram.ok(roster, 4)) {
        return false;
    }
    return ram.u32(party) == viewer_unit_pages::menu[3] && ram.u32(roster) == viewer_unit_pages::menu[4];
}

// The Unit Menu scene itself, whether or not the tracker can already name the
// unit: its party and roster widgets, guest step 0. After Item List closes the
// game draws the roster for 30 pictures before the unit's page is complete.
inline bool roster_scene_up(const viewer_shop::Ram& r) {
    return has_roster_widgets(r) && r.u32(viewer_unit_pages::equipment_step) == 0;
}

// The roster is what lies behind the page on the screen, so a page that leaves uncovers it. The step alone does not
// tell: once the player has looked at the jobs of an item in the Item List, the game leaves the step at 1, as in
// Change Equipment, until the list has gone again.
inline bool is_roster_behind(const viewer_shop::Ram& ram) {
    return roster_scene_up(ram) || (has_roster_widgets(ram) && viewer_unit_pages::items(ram).open);
}

// The roster itself, with no dialog or child page owning input: the party and
// roster widgets of the Unit Menu scene, guest step 0, no active text window.
// A focused window wholly beyond the right edge (x >= 256) blocks nothing:
// after a unit's command menu closes, the game leaves a 100x84 command window
// parked there, focused, while the roster is browsed again (main-PC RAM,
// Dispatch > Equip Units, frame 11080: mode 0x610 at 256,88).
inline bool roster_idle(const viewer_shop::Ram& r) {
    if (!roster_scene_up(r)) {
        return false;
    }
    const auto active = r.u32(0x021299f0);
    if (!active) {
        return true;
    }
    const auto manager = r.u32(0x021299ec);
    if (manager % 4 || !r.ok(manager, 4)) {
        return false;
    }
    uint32_t previous = 0;
    uint32_t node = r.u32(manager);
    for (unsigned i = 0; node; ++i) {
        if (i >= 128 || node % 4 || !r.ok(node, 0x28c) || r.u32(node) != previous) {
            return false;
        }
        if (node == active) {
            return r.u16(node + 0x10) >= 256;
        }
        previous = node;
        node = r.u32(node + 4);
    }
    return false;
}
} // namespace viewer_selected_unit
