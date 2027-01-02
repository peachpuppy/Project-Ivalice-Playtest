#pragma once
// Unit Info in a battle, drawn as the pages of the map are drawn: the Unit Menu, View Equipment as Change Equipment,
// View Abilities as Set Abilities, and Status in the style of the Unit Menu. This file only places the cards. All of
// them are drawn by the functions of the map's pages, so both always look alike.
//
// The canvas is as large as the map's, but has no scene: what no card covers has the colour `clear`, and there the
// window shows the live field with the unit's portrait card. Start reading at Cards::draw().
#include "dev_ability_cards.hpp"
#include "dev_battle_unit_state.hpp"
#include "dev_party_equipment_cards.hpp"
#include "dev_selected_unit_cards.hpp"
#include "dev_unit_monument.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace viewer_battle_unit {

using viewer_clan::DrawData;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_shop_cards::Canvas;
using viewer_shop_cards::ink;

constexpr uint32_t clear = 0xffffffffu; // of the canvas: the field shows there

// What the pages are drawn from: the unit, and both DS screens of the same picture.
struct Source {
    const viewer_fitting_room::Tracker& unit;
    const viewer_law::Assets& assets;
    const viewer_shop::IconMemory& icons;
    const uint32_t* upper = nullptr;
    const uint32_t* lower = nullptr;
    const uint8_t* ram = nullptr;
};

// ---- The buttons ----

struct Buttons {
    Rect select;
    Rect help;
    Rect back;
    Rect words; // of Help while it is open: a click closes it, as Y does
};

constexpr int button_height = 16;

inline uint32_t key_at(int x, int y, const Buttons& buttons) {
    if (buttons.select.contains(x, y)) {
        return DEV_BUTTON_A;
    }
    if (buttons.help.contains(x, y) || buttons.words.contains(x, y)) {
        return DEV_BUTTON_Y;
    }
    return buttons.back.contains(x, y) ? DEV_BUTTON_B : 0;
}

inline int help_width(const DrawData& data) {
    constexpr int sign_and_margins = 24;
    return sign_and_margins + viewer_shop_cards::advance(data, data.word(viewer_words::help));
}

inline int back_width(const DrawData& data) {
    return viewer_selected_unit::roster_pills_of(data.language()).back.w;
}

inline void draw_help_button(Canvas& canvas, const DrawData& data, Rect place) {
    viewer_shop_cards::button_body(canvas, place.x, place.y, place.w);
    viewer_clan::draw_badge(canvas, data, place.x + 5, place.y + 2, "Y");
    viewer_clan::label(canvas, data, place.x + 20, place.y, data.word(viewer_words::help), 0xe7a634, 0xcf8e3c,
                       0x382818);
}

// Help and Back side by side. `right`: the column after Back.
constexpr Buttons help_and_back(int help_width, int back_width, int right, int y) {
    constexpr int gap = 4;
    Buttons buttons;
    buttons.back = {right - back_width, y, back_width, button_height};
    buttons.help = {buttons.back.x - gap - help_width, y, help_width, button_height};
    return buttons;
}

inline Buttons help_and_back(const DrawData& data, int right, int y) {
    return help_and_back(help_width(data), back_width(data), right, y);
}

// Status has the places of the Unit Menu, with Help where Select is. The French word is too long to stand beside Back:
// it takes the place above, which the map has for the Item List.
constexpr Buttons status_buttons(dev_game_language::Language language, int help_width) {
    const auto places = viewer_selected_unit::roster_pills_of(language);
    Buttons buttons;
    buttons.back = places.back;
    buttons.help = {places.select.x, places.select.y, help_width, button_height};
    if (buttons.help.y == buttons.back.y && buttons.help.x + help_width > buttons.back.x) {
        buttons.help.x = places.items.x;
        buttons.help.y = places.items.y;
    }
    return buttons;
}

inline void draw_buttons(Canvas& canvas, const DrawData& data, const Buttons& buttons) {
    if (buttons.select.w) {
        viewer_selected_unit::select_pill(canvas, data, buttons.select.x, buttons.select.y, buttons.select.w);
    }
    if (buttons.help.w) {
        draw_help_button(canvas, data, buttons.help);
    }
    if (buttons.back.w) {
        viewer_jobs_cards::back_pill(canvas, data, buttons.back);
    }
}

// ---- The lists on the lower screen ----

// The column of the left edge of the page's list on the lower screen, 0 if there is none. The list comes in from the
// right, and in some languages it is wider than in others.
inline int list_edge(const uint32_t* lower, Page page) {
    struct Edge {
        uint32_t dark, light, ground;
    };
    constexpr Edge equipment{0x0c0c24, 0x34beff, 0x3c6dd7};
    constexpr Edge abilities{0x0c1424, 0x1ce7e7, 0x1c969e};
    constexpr Edge status{0x0c1424, 0x55c7d7, 0x2486a6};
    const Edge& edge = page == Page::equipment ? equipment : page == Page::abilities ? abilities : status;
    constexpr int row_below_names = 168;
    for (int x = 1; x < 254; ++x) {
        if (px(lower, x - 1, row_below_names) == edge.dark && px(lower, x, row_below_names) == edge.light &&
            px(lower, x + 1, row_below_names) == edge.ground) {
            return x;
        }
    }
    return 0;
}

// Where the list comes to rest. A panel with a long name rests farther to the left.
constexpr int usual_edge(Page page) { return page == Page::status ? 125 : 132; }

// Does the list stand, judged by the first picture after a load? Its place tells, also while the game takes the buttons
// away because Help opens. Versions before v0.4.10 saved it at another place, and there the buttons tell.
inline bool is_list_at_rest(int edge, const State& state) {
    return edge && (state.interactive || edge <= usual_edge(state.page));
}

// The unit's sets. The game begins their panel farther to the left when a name is longer than 88 columns.
inline viewer_ability_cards::SetList set_list(const uint32_t* lower) {
    constexpr int first_row = 87;
    const int edge = list_edge(lower, Page::abilities);
    const int columns_left = edge ? std::max(0, usual_edge(Page::abilities) - edge) : 0;
    return {false, first_row, &viewer_ability_cards::english_list, columns_left};
}

// ---- Level, experience, HP and MP on View Equipment ----

// The DS has them on its upper screen, where Help never covers them. Here they stand below Help, left of the buttons.
constexpr Rect battle_meters{142, 181, viewer_party_equipment::slot_meters.w, viewer_party_equipment::slot_meters.h};

// ---- Help ----

// Help and Back share a row if there is room. The French word for Help is too long: there one stands above the other.
constexpr Buttons buttons_beside_meters(int help_width, int back_width) {
    constexpr int right = 380;
    constexpr int gap = 4;
    constexpr int lower_row = 199;
    Buttons buttons = help_and_back(help_width, back_width, right, battle_meters.y);
    if (buttons.help.x < battle_meters.x + battle_meters.w + gap) {
        buttons.help.x = right - buttons.help.w;
        buttons.back.y = lower_row;
    }
    return buttons;
}

// The game's own box is as wide as this one and covers the top of its lower screen. Ours stands to the right of the
// portrait card, with its lower edge just above the buttons.
constexpr Rect help_place(int height, int end) {
    constexpr int x = 130;
    constexpr int columns = 252;
    return {x, end - height, columns, height};
}

constexpr int help_end(const Buttons& buttons) { return buttons.help.y - 3; }

// ---- The list of buffs and debuffs ----

// Where the game has it on its lower screen: five rows, and a bar beside them if there are more.
namespace ds_status {
constexpr int rows = 5;
constexpr int first_row = 87;
constexpr int row_height = 16;
constexpr Rect heading{129, 76, 94, 9};
constexpr Rect mark{128, 89, 8, 9}; // the round mark of the first row
constexpr Rect name{139, 90, 93, 12};
constexpr Rect bar{238, 87, viewer_scroll_bar::arrow_columns, 80};
constexpr uint32_t ground = 0x2486a6;
constexpr uint32_t marked_ground = 0x2cefb6;
constexpr uint32_t marked_edge = 0x0cc7b6;

inline bool is_ink(uint32_t pixel) { return pixel != ground && pixel != marked_ground && pixel != marked_edge; }
} // namespace ds_status

// It stands where the Unit Menu has its commands, and has rows as high as theirs.
class StatusList {
public:
    static constexpr int end_x = viewer_selected_unit::command_box.x + viewer_selected_unit::command_box.w;
    static constexpr int mark_x = 5;
    static constexpr int name_x = 15;
    static constexpr int columns = name_x + ds_status::name.w + ds_status::bar.w + 7;

    static constexpr Rect place{end_x - columns, viewer_selected_unit::command_box.y, columns,
                                viewer_selected_unit::command_box.h};

    static void draw(Canvas& canvas, viewer_clan::Layout& hits, const uint32_t* lower, const State& state) {
        viewer_jobs_cards::box(canvas, place.x, place.y, place.w, place.h, 0x0c3450, 0x55c7d7, ds_status::ground);
        ink(lower, canvas, ds_status::heading, place.x + 7, place.y + 4, ds_status::is_ink);
        const int shown = std::min(ds_status::rows, state.length - state.first);
        for (int row = 0; row < shown; ++row) {
            draw_row(canvas, hits, lower, row, row == state.row);
        }
        if (state.length > ds_status::rows) {
            draw_bar(canvas, hits, lower);
        }
    }

private:
    static constexpr int row_height = viewer_selected_unit::command_h;
    static constexpr int first_y = viewer_selected_unit::command_top;

    static void draw_row(Canvas& canvas, viewer_clan::Layout& hits, const uint32_t* lower, int row, bool is_marked) {
        const int y = first_y + row * row_height;
        const int from_y = row * ds_status::row_height;
        const auto below = [&](Rect first) { return Rect{first.x, first.y + from_y, first.w, first.h}; };
        const Rect band{place.x + name_x - 2, y, ds_status::name.w + 2, row_height};
        if (is_marked) {
            viewer_clan::rounded(canvas, band.x, band.y, band.w, band.h, 4, ds_status::marked_ground);
        }
        ink(lower, canvas, below(ds_status::mark), place.x + mark_x, y + 1, ds_status::is_ink);
        ink(lower, canvas, below(ds_status::name), place.x + name_x, y, ds_status::is_ink);
        const Rect touched{ds_status::mark.x, ds_status::first_row + from_y, name_x - mark_x + band.w, row_height};
        hits.map(touched, place.x + mark_x, y);
    }

    static void draw_bar(Canvas& canvas, viewer_clan::Layout& hits, const uint32_t* lower) {
        const auto pixel_at = [&](int column, int row) { return px(lower, column, row); };
        const Rect& bar = ds_status::bar;
        const int x = place.x + place.w - bar.w - 4;
        constexpr int rows = ds_status::rows * row_height - 1;
        viewer_scroll_bar::draw(pixel_at, bar, canvas, x, first_y, rows, viewer_scroll_bar::blue);
        constexpr int touch_rows = 10; // an arrow and a little more, as beside the other lists
        hits.map({bar.x, bar.y, bar.w, touch_rows}, x, first_y);
        hits.map({bar.x, bar.y + bar.h - touch_rows, bar.w, touch_rows}, x, first_y + rows - touch_rows);
    }
};

// ---- The pages ----

class Cards {
public:
    Canvas canvas;
    viewer_clan::Layout hits; // where the game's own list takes touches
    Buttons buttons;

    // False: something on the page could not be read or does not fit. The canvas is of no use then.
    bool draw(const State& state, const Source& source) {
        const auto& assets = source.assets;
        canvas.assign(static_cast<size_t>(viewer_clan::width) * viewer_clan::height, clear);
        hits.pieces.clear();
        buttons = {};
        if (!source.upper || !source.lower || !source.ram || !assets.font.ok() || !assets.page_art.ok() ||
            !source.unit.unit.ok || !source.unit.name[0] || !source.unit.job_name[0]) {
            return false;
        }
        monument.read({source.ram});
        switch (state.page) {
        case Page::menu:
            return draw_unit_menu(state, source);
        case Page::equipment:
            return draw_equipment(state, source);
        case Page::abilities:
            return draw_abilities(state, source);
        case Page::status:
            return draw_status(state, source);
        case Page::none:
            break;
        }
        return false;
    }

private:
    viewer_monument::Layouts monument; // the game's own table
    std::vector<uint32_t> scratch;
    int help_height = 0; // of the last Help: the next one opens towards it

    bool draw_unit_menu(const State& state, const Source& source) {
        const DrawData data{&source.assets};
        viewer_selected_unit::Panel panel;
        panel.has_buttons = false; // the map's include the Item List, which a battle has elsewhere
        const viewer_selected_unit::Description nothing_kept;
        if (!viewer_selected_unit::draw_menu(canvas, hits, source.unit, source.assets, source.icons, source.upper,
                                             source.lower, state.menu, source.ram, monument, state.interactive, nullptr,
                                             &nothing_kept, viewer_prompt::full, panel)) {
            return false;
        }
        const auto places = viewer_selected_unit::roster_pills_of(data.language());
        buttons.select = places.select;
        buttons.back = places.back;
        draw_buttons(canvas, data, buttons);
        return true;
    }

    // The unit's values, its slots, and what the marked item adds and teaches.
    bool draw_equipment(const State& state, const Source& source) {
        namespace menu = viewer_party_equipment;
        constexpr int first_slot_row = 87; // of the list on the DS's lower screen
        constexpr int most_abilities = 3;  // of an item; a place without one is empty on the DS too
        const DrawData data{&source.assets};
        menu::SlotsPlaces places = menu::usual_slots;
        places.from_y = first_slot_row;
        places.has_optimize = false;
        menu::status(canvas, data, source.unit, source.upper);
        menu::draw_meters(canvas, source.upper, battle_meters);
        menu::slot_list(canvas, hits, data, state.row, source.lower, places);
        menu::slot_ability_column(canvas, data, source.upper, most_abilities, places);
        buttons = buttons_beside_meters(help_width(data), back_width(data));
        draw_buttons(canvas, data, buttons);
        draw_help(state, source.lower, menu::help_least);
        return true;
    }

    // The unit's sets, and what it has learned of the marked one.
    bool draw_abilities(const State& state, const Source& source) {
        namespace sets = viewer_ability_cards;
        const DrawData data{&source.assets};
        const auto learned = sets::learned_card(source.upper, scratch);
        const int left_end = learned.end_of_left_card();
        const sets::SetList list = set_list(source.lower);
        const auto rows = sets::place_set_rows(source.lower, list, state.length, left_end);
        if (!rows.fits) {
            return false;
        }
        sets::draw_set_list_box(canvas, source.assets.page_art, rows, left_end);
        sets::draw_set_rows(canvas, source.lower, list, rows, state.row, state.interactive ? &hits : nullptr);
        sets::draw_learned_card(canvas, data, source.unit, source.upper, learned);
        buttons = help_and_back(data, 371, 190);
        draw_buttons(canvas, data, buttons);
        draw_help(state, source.lower, viewer_party_equipment::help_least);
        return true;
    }

    // The unit's cards as in the Unit Menu, with its buffs and debuffs in the place of the commands. Help about the
    // marked one opens in the place of the job's description.
    bool draw_status(const State& state, const Source& source) {
        namespace menu = viewer_selected_unit;
        const DrawData data{&source.assets};
        const Rect stats = menu::stats_panel(data);
        if (stats.x + stats.w + 2 > StatusList::place.x ||
            !menu::draw_unit_panels(canvas, source.unit, source.assets, source.icons, source.upper, monument,
                                    data.language(), stats, menu::UnitLayout::regular)) {
            return false;
        }
        StatusList::draw(canvas, hits, source.lower, state);
        buttons = status_buttons(data.language(), help_width(data));
        if (!draw_status_help(state, source.lower)) {
            return false;
        }
        draw_buttons(canvas, data, buttons);
        return true;
    }

    bool draw_status_help(const State& state, const uint32_t* lower) {
        namespace menu = viewer_selected_unit;
        if (!state.words.scale) {
            return true;
        }
        std::vector<menu::WordPosition> words;
        Rect place = menu::words_box;
        if (state.are_words_ready && !menu::fit_description(menu::message_words(lower), words, place)) {
            return false;
        }
        menu::moving_layer(canvas, place, state.words.scale, 0x172535, 0x7bb4b2, 0x124d61);
        for (const auto& word : words) {
            ink(lower, canvas, word.source, word.x, word.y, menu::message_ink);
        }
        buttons.words = place;
        return true;
    }

    // Over the lower part of the page, but never over a button.
    void draw_help(const State& state, const uint32_t* lower, int least_height) {
        namespace menu = viewer_party_equipment;
        if (!state.words.scale) {
            return;
        }
        const int end = help_end(buttons);
        help_height = std::max(help_height, least_height);
        if (state.are_words_ready) {
            const auto help = menu::read_help_text(lower);
            if (help.height) {
                help_height = std::max(help.height, least_height);
                buttons.words = help_place(help_height, end);
                menu::draw_help_text(canvas, lower, help, buttons.words);
                return;
            }
        }
        menu::moving_box(canvas, help_place(help_height, end), state.words.scale);
    }
};

} // namespace viewer_battle_unit
