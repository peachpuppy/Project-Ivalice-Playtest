#pragma once
// Unit Info in a battle, from the picture in which the game opens it to the one in which it has gone: which page is up,
// how one page follows another, and which clicks are ours. dev_battle_unit_state.hpp reads the game,
// dev_battle_unit_cards.hpp draws a page, dev_battle_unit_fade.hpp moves it. Start reading at View::step().
//
// While Unit Info is open the runtime draws the field without the game's own windows, but with the unit's portrait card
// (presented_mode). Our pages lie over that. The two DS screens stay as the game draws them, and the pages are read from
// them.
#include "dev_ability_card_state.hpp"
#include "dev_battle_unit_cards.hpp"
#include "dev_battle_unit_fade.hpp"
#include "dev_battle_unit_state.hpp"
#include "dev_card_numbers.hpp"
#include "dev_geometry.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace viewer_battle_unit {

constexpr int presented_mode = dev_battle_unit_mode; // for dev_geometry_set_presented_ui()

inline uint64_t number_of(Page page) {
    switch (page) {
    case Page::menu:
        return viewer_card_number::unit_menu;
    case Page::equipment:
        return viewer_card_number::gear_slots;
    case Page::abilities:
        return viewer_card_number::ability_sets;
    case Page::status:
        return viewer_card_number::battle_status;
    case Page::none:
        break;
    }
    return viewer_card_number::none;
}

// The game's upper screen shows what belongs to the page, and nothing there is still on its way.
inline bool is_upper_in_place(const uint32_t* upper, Page page) {
    if (page == Page::equipment) { // the dark and the light line of the item's card, then its blue
        return px(upper, 131, 78) == 0x000830 && px(upper, 132, 78) == 0x69bafb && px(upper, 133, 78) == 0x3071db;
    }
    if (page == Page::abilities) { // as Set Abilities tests it
        return px(upper, 13, 96) == 0x08b2b2 && px(upper, 15, 96) == 0x1882cb;
    }
    return viewer_ability_cards::unit_page_above(upper);
}

// What a page was drawn from. As long as nothing of it changes, its picture is still right. Drawing takes up to five
// milliseconds, and a page stands for a long time.
class DrawnFrom {
public:
    // Compares with the last call. A page that has just changed is drawn a few times more: the tracker learns the
    // pictures of the items a little later than their names.
    bool is_unchanged(const State& state, const Source& source, int first_list_column) {
        const bool is_upper_equal = keep(seen_upper, source.upper, {0, 0, 256, 192});
        const bool are_words_equal = keep(seen_words, source.lower, state.words.scale ? words_place : Rect{});
        const bool is_list_equal = keep(seen_list, source.lower, list_place(first_list_column));
        const bool is_unit_equal = state == seen_state && source.unit.version == seen_version;
        seen_state = state;
        seen_version = source.unit.version;
        const bool is_equal = is_upper_equal && are_words_equal && is_list_equal && is_unit_equal;
        equal_pictures = is_equal ? equal_pictures + 1 : 0;
        return equal_pictures > late_pictures;
    }

    void forget() { equal_pictures = 0; }

private:
    static constexpr int late_pictures = 10;

    // On the lower screen, whose other parts show the field.
    static constexpr Rect words_place{0, 0, 256, 76};
    static constexpr Rect list_place(int first_column) {
        return first_column ? Rect{first_column, 76, 256 - first_column, 92} : Rect{};
    }

    // Puts this part of the screen into `seen`. True if it was there already.
    static bool keep(std::vector<uint32_t>& seen, const uint32_t* screen, const Rect& part) {
        const size_t size = static_cast<size_t>(part.w) * part.h;
        bool is_equal = seen.size() == size;
        seen.resize(size);
        for (int row = 0; row < part.h; ++row) {
            const uint32_t* from = screen + (part.y + row) * 256 + part.x;
            uint32_t* to = seen.data() + static_cast<size_t>(row) * part.w;
            if (!is_equal || !std::equal(from, from + part.w, to)) {
                std::copy_n(from, part.w, to);
                is_equal = false;
            }
        }
        return is_equal;
    }

    State seen_state;
    uint64_t seen_version = 0;
    std::vector<uint32_t> seen_upper, seen_words, seen_list;
    int equal_pictures = 0;
};

// Which pages can be drawn before all of the unit's values are known? View Equipment shows what the items add, and View
// Abilities none of them. After a load on such a page the tracker cannot learn the values before the player leaves it.
inline bool has_values_for(Page page, const viewer_fitting_room::Tracker& unit, bool is_unit_from_load) {
    const bool needs_none = page == Page::equipment || (page == Page::abilities && is_unit_from_load);
    return unit.active || (needs_none && unit.tracking);
}

class View {
public:
    // The game has Unit Info open. Its pieces stay at their DS places then, because the pages are read there.
    bool is_open = false;
    // The game shows something that we cannot read: both DS screens, until we can.
    bool native_pair = false;

    const std::array<Layer, 3>& layers() const { return fade.layers(); }
    bool is_visible() const { return fade.is_visible(); }

    // The page that is up takes clicks: not while it is on its way, and not while the game is.
    bool takes_clicks() const { return can_click && !fade.is_moving(); }
    const viewer_clan::Layout& hits() const { return cards.hits; }
    uint32_t key_at(int x, int y) const { return takes_clicks() ? viewer_battle_unit::key_at(x, y, cards.buttons) : 0; }

    void forget() { *this = {}; }

    // A loaded state can have a page open. Its first picture is drawn before the page is read, and must already be
    // without the game's windows. `before` is the view up to the load: the window may paint its last picture once more,
    // and then the page belongs over it as it was.
    void prepare_for_loaded_state(const State& state, const View& before) {
        fade = before.fade;
        native_pair = before.native_pair;
        is_open = state.page != Page::none;
        pictures_after_load = 1;
        is_unit_from_load = is_open;
    }

    // The page that is up was not opened by the player but came with a loaded state. It stands from the start.
    bool is_from_loaded_state() const { return is_open && pictures_after_load > 0; }

    // One picture of the game.
    void step(const State& state, const Source& source) {
        is_open = state.page != Page::none;
        if (pictures_after_load == 1) {
            fade.forget();
        }
        can_click = false;
        is_unit_from_load = is_unit_from_load && is_open && !source.unit.active;
        follow_list(state, source);
        if (state.is_unreadable) {
            fade.leave();
            wait();
        } else if (!is_open) {
            waited = 0;
            native_pair = false;
            fade.leave();
        } else if (is_ready(state, source) && has_drawn(state, source)) {
            waited = 0;
            native_pair = false;
            can_click = state.interactive;
            const uint64_t number = number_of(state.page);
            if (pictures_after_load) {
                fade.show_at_once(number, cards.canvas);
                pictures_after_load = 0;
            } else {
                fade.show(number, cards.canvas, kind_of_change(fade.number(), number));
            }
        } else {
            wait();
        }
        fade.step();
        count_pictures_after_load();
    }

private:
    Cards cards;
    DrawnFrom drawn_from;
    PageFade fade;
    bool can_click = false;
    int waited = 0; // pictures for which the game's page could not be drawn
    int pictures_after_load = 0; // the number of the next picture after a load; 0 = no load, or its page is up
    bool is_unit_from_load = false; // and not all of its values are known yet
    int last_edge = 0;
    bool has_list_arrived = false;

    void follow_list(const State& state, const Source& source) {
        const bool has_list = is_open && state.page != Page::menu && source.lower;
        const int edge = has_list ? list_edge(source.lower, state.page) : 0;
        // After a load there is no last picture to compare with, and the page must not be missing for one.
        const bool has_stood = edge == last_edge || (is_from_loaded_state() && is_list_at_rest(edge, state));
        has_list_arrived = edge && has_stood;
        last_edge = edge;
    }

    bool is_ready(const State& state, const Source& source) const {
        constexpr int full_light = 256;
        return has_values_for(state.page, source.unit, is_unit_from_load) && source.unit.fade >= full_light &&
               is_upper_in_place(source.upper, state.page) &&
               (state.page == Page::menu ? is_menu_ready(state) : has_list_arrived);
    }

    bool has_drawn(const State& state, const Source& source) {
        if (drawn_from.is_unchanged(state, source, last_edge) || cards.draw(state, source)) {
            return true;
        }
        drawn_from.forget();
        return false;
    }

    // The job's description closes when the Unit Menu does, and is written anew for the next unit. Our page stays as it
    // is meanwhile, and so its words neither vanish nor come one by one. A unit without a description is not waited for.
    // After a load there is no page to keep: it is drawn without the words until they are whole.
    bool is_menu_ready(const State& state) const {
        constexpr int longest_wait_for_words = 20;
        const bool stands_after_load = is_from_loaded_state() && state.menu.x == state.menu.rest;
        return state.are_words_ready || stands_after_load || (state.interactive && waited >= longest_wait_for_words);
    }

    // A state can also be saved while a page is on its way in. Then the page comes as it always does.
    void count_pictures_after_load() {
        constexpr int longest_wait = 3;
        if (pictures_after_load && ++pictures_after_load > longest_wait) {
            pictures_after_load = 0;
        }
    }

    // The page before stays until the next one can be drawn. The game's own way from page to page is much shorter.
    void wait() {
        constexpr int longest_wait = 60;
        if (++waited > longest_wait) {
            native_pair = true;
            fade.forget();
        }
    }

    static PageFade::Kind kind_of_change(uint64_t before, uint64_t next) {
        using Way = viewer_unit_info::Presenter::Fade;
        if (!before) {
            return PageFade::Kind::together;
        }
        switch (viewer_unit_info::Presenter::panel_fade(before, next)) {
        case Way::text:
            return PageFade::Kind::through_blue;
        case Way::equipment:
        case Way::jobs:
            return PageFade::Kind::through_empty_panels;
        case Way::together:
            break;
        }
        return PageFade::Kind::together;
    }
};

} // namespace viewer_battle_unit
