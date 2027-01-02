#pragma once
// What both windows (Windows and Linux) do in a battle with each new picture of the game: read what is going on, then
// move our own cards one step. Start reading at update_battle(). Only the Weak / Immune words are painted here, into
// the picture of the field itself; everything else is drawn later by compose_single().
//
// The functions are templates because each window has its own `struct DevWindow`. Where the windows differ, they answer
// through a member of the same name:
//   whole_plan()  where everything of ours stands at the window's present size
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "dev_battle_unit_view.hpp"
#include "dev_make_way.hpp"
#include "dev_menu_sprite.hpp"
#include "dev_shown_page.hpp"
#include "dev_window_battle_affinity.hpp"
#include "dev_window_broken_law.hpp"
#include "dev_window_clan_page.hpp"
#include "dev_window_fitting.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_law.hpp"
#include "dev_window_names.hpp"
#include "dev_window_roster.hpp"
#include "dev_window_shop.hpp"
#include "dev_window_weak.hpp"

namespace viewer_battle_update {

using namespace viewer_shown_page;

template <class Window>
const uint32_t* lower_screen(const Window* window) {
    return window->pixels.data() + 256u * 192u;
}

template <class Window>
bool is_battle_page(const Window* window) {
    return window->hud.page == viewer_hud::Page::battle;
}

// The field is wider than the DS screen in this picture.
template <class Window>
bool has_wide_field(const Window* window) {
    return hud_mode(window) && window->wide_w > viewer_hud::screen_w;
}

// The battle's phase decides when the Judge card shows by itself. The result is the game's own word for the phase.
template <class Window>
uint32_t read_phase(Window* window) {
    const uint32_t phase_word = viewer_shop::Ram{window->guest_ram}.u32(viewer_hud::battle_phase_addr);
    window->hud.phase = viewer_hud::battle_phase(phase_word);
    return phase_word;
}

// How bright the game shows its upper screen. One line when a fade begins or ends in a battle.
template <class Window>
void read_fade(Window* window, uint64_t frame) {
    auto& hud = window->hud;
    constexpr int light_white = 2 * viewer_clan_page::light_full;
    const int light = window->upper_light;
    const bool is_fading = light != viewer_clan_page::light_full;
    if (is_fading != hud.fading) {
        hud.fading = is_fading;
        if (is_battle_page(window)) {
            std::fprintf(stderr, "DEV_WINDOW_HUD_FADE on=%d light=%d frame=%llu\n", is_fading ? 1 : 0, light,
                         static_cast<unsigned long long>(frame));
        }
    }
    hud.dark = light <= 0 || light >= light_white;
}

// Finds the page, the turn queue and the marks of the battle in the picture.
template <class Window>
void update_hud(Window* window, uint32_t phase_word, uint64_t frame) {
    auto& hud = window->hud;
    const bool was_open_by_itself = hud.law_auto > 0;
    read_fade(window, frame);
    if (hud_mode(window)) {
        const uint32_t* wide_field = window->ui.n ? window->wide.data() : nullptr;
        hud.update(window->pixels.data(), lower_screen(window), wide_field, static_cast<int>(window->wide_w));
    }
    const bool is_open_by_itself = hud.law_auto > 0;
    if (is_open_by_itself != was_open_by_itself) {
        std::fprintf(stderr, "DEV_WINDOW_LAW_AUTO open=%d word=%08x frame=%llu\n", is_open_by_itself ? 1 : 0,
                     static_cast<unsigned>(phase_word), static_cast<unsigned long long>(frame));
    }
    if (hud.battle_began) {
        window->law_open = false; // each battle starts with the card closed (it opens by itself at COMMENCE)
    }
}

// The figure from the sprite pack is finer than the game's: the slot gets the edges of what will really be drawn.
inline void set_figure_edges(viewer_hud::Sprite& slot, const menu_sprite::Pack& pack, const menu_sprite::Match& match) {
    const auto& art = pack.frames[static_cast<size_t>(match.frame)];
    const int scale = static_cast<int>(pack.scale);
    const int last_column = menu_sprite::width * scale - 1;
    const int left = match.mirror ? last_column - art.max_x : art.min_x;
    const int right = match.mirror ? last_column - art.min_x : art.max_x;
    slot.ox0 = std::max(0, match.x + left * match.factor / scale);
    slot.ox1 = std::min(slot.w - 1, match.x + right * match.factor / scale);
    slot.oy0 = std::max(0, match.y + art.min_y * match.factor / scale);
}

// Finds the figures of the turn queue in the optional sprite pack, once for each new queue.
template <class Window>
void match_queue_figures(Window* window, bool is_queue_restored, uint64_t frame) {
    auto& queue = window->hud.queue;
    const bool is_new_queue = is_queue_restored || queue.key != window->menu_queue_key;
    if (window->menu_pack.frames.empty() || !is_new_queue) {
        return;
    }
    window->menu_queue_key = queue.key;
    window->menu_match = {};
    for (int i = 0; i < queue.count; ++i) {
        auto& slot = queue.slot[static_cast<size_t>(i)];
        auto& match = window->menu_match[static_cast<size_t>(i)];
        match = window->menu_pack.match(slot);
        if (match.frame < 0) {
            continue;
        }
        set_figure_edges(slot, window->menu_pack, match);
        if (!window->menu_seen) {
            std::fprintf(stderr, "DEV_MENU_SPRITE_FIRST frame=%llu slot=%d pose=%d\n",
                         static_cast<unsigned long long>(frame), i, match.frame);
            window->menu_seen = true;
        }
    }
}

// The player may open the Judge card over a menu, to look up the law while choosing. It hides rows of the menu, so it
// closes as soon as the player goes on there. It stays closed until the player opens it again.
template <class Window>
void close_judge_card_over_menus(Window* window, uint64_t frame) {
    const bool went_on = window->make_way.menus.player_went_on({window->guest_ram});
    if (went_on && window->law_open && is_battle_page(window)) {
        window->law_open = false;
        std::fprintf(stderr, "DEV_WINDOW_LAW_MENU open=0 frame=%llu\n", static_cast<unsigned long long>(frame));
    }
}

// The Judge card goes one step towards open or away. It never moves the field.
template <class Window>
void slide_judge_card(Window* window, uint64_t frame) {
    auto& cards = window->law_cards;
    if (window->hud.battle_began) {
        cards.page.reset();
    }
    if (hud_mode(window) && is_battle_page(window) && cards.page.update(window->pixels.data())) {
        std::fprintf(stderr, "DEV_WINDOW_BROKEN_LAW broken=%d behind_bars=%d frame=%llu\n", cards.page.broken ? 1 : 0,
                     cards.page.count(), static_cast<unsigned long long>(frame));
    }
    const bool was_up = cards.popup.left > 0;
    const bool is_up = cards.popup.step(cards.page, viewer_broken::has_game_pieces(window->ui),
                                        viewer_broken::has_message_box(lower_screen(window)));
    if (is_up != was_up) {
        std::fprintf(stderr, "DEV_WINDOW_LAW_POPUP open=%d frame=%llu\n", is_up ? 1 : 0,
                     static_cast<unsigned long long>(frame));
    }
    // A window of the game may stand in the card's place. The card after a broken law waits for it by itself.
    const bool is_asked_for = window->law_open || window->hud.law_auto > 0;
    const bool can_open = is_asked_for && !window->make_way.is_covered(viewer_make_way::law_card);
    const bool is_open = hud_mode(window) && (can_open || is_up) && !window->layout.info && is_battle_page(window);
    cards.step(window->law_slide, is_open, viewer_hud::law_slide_frames);
}

// Unit Info lies over the field with the pages of the map's Unit Info. Behind both DS screens (R3 / I) the page is kept
// ready as well, so it stands there whole in the first picture after the way back.
template <class Window>
void update_unit_info(Window* window) {
    const viewer_shop::Ram ram{window->guest_ram};
    const bool can_be_open = has_wide_field(window) && !screens_white(window);
    const viewer_battle_unit::State state =
        can_be_open ? viewer_battle_unit::read(ram, window->fitting.tracking) : viewer_battle_unit::State{};
    if (window->battle_unit.is_from_loaded_state()) {
        window->fitting.take_loaded_page(window->pixels.data(), window->guest_ram);
    }
    window->battle_unit.step(state, {window->fitting, window->law_assets, window->icon_memory, window->pixels.data(),
                                     lower_screen(window), window->guest_ram});
}

// While units are placed: the card with the DS upper screen's objective, law and units. Afterwards: the label with the
// name under the turn queue.
template <class Window>
void update_unit_cards(Window* window, uint32_t phase_word, uint64_t frame) {
    const uint32_t* upper = window->pixels.data();
    const bool is_placing = viewer_roster::placing(phase_word, window->hud.deploy);
    if (has_wide_field(window)) {
        window->place_card.update(upper, is_battle_page(window) && is_placing, window->law_slide > 0);
    } else {
        window->place_card.reset();
    }
    window->names.update(upper, window->hud, has_wide_field(window) && is_battle_page(window), is_placing);
    window->names.record_turn(frame, window->hud);
}

// Ours goes away while a window of the game stands in the same place.
template <class Window>
void make_way_for_game_windows(Window* window) {
    const viewer_hud::Plan plan = window->whole_plan();
    window->law_place.step(window->law_slide, plan.law_drop);
    const viewer_card_hint::Words words = viewer_card_hint::words_of(window->law_assets.words);
    window->make_way.step(viewer_make_way::places_of_ours(plan, words),
                          viewer_make_way::find_windows({window->guest_ram}, window->ui, plan));
    const bool is_covered = window->make_way.is_covered(viewer_make_way::judge_hint);
    window->make_way.hint.step(viewer_card_hint::is_battle_hint_due(*window, is_covered),
                               viewer_card_hint::battle_action(window->law_open));
}

// The words of the Judge card, and its size for them. One line when they become readable or are lost.
template <class Window>
void read_law(Window* window, uint64_t frame) {
    const auto& assets = window->law_assets;
    auto& law = window->law;
    if (!hud_mode(window) || !assets.ok() || !window->guest_ram || !is_battle_page(window)) {
        law.ok = false;
        return;
    }
    const viewer_shop::Ram ram{window->guest_ram};
    if (!viewer_shop::charset_ok(ram, window->law_charset)) {
        window->law_charset = viewer_shop::find_charset(ram);
    }
    auto& objective = window->law_line;
    if (window->hud.battle_began) {
        objective.reset();
    }
    objective.update(window->pixels.data(), assets.font);
    law = viewer_law::read(ram, window->law_charset, assets, objective.text);
    if (window->law_cards.shown) {
        window->hud.law_w = viewer_broken::card_width(objective.text.c_str(), assets.font, viewer_hud::law_card_w);
        window->hud.law_h = viewer_broken::card_height;
    } else {
        window->hud.law_w = viewer_law::card_width(law, assets, viewer_hud::law_card_w);
        window->hud.law_h = viewer_hud::law_card_h;
    }
    if (law.ok != window->law_logged) {
        window->law_logged = law.ok;
        std::fprintf(stderr, "DEV_WINDOW_LAW ok=%d forbidden=%d privilege=%d frame=%llu\n", law.ok ? 1 : 0,
                     law.forbidden, law.privilege, static_cast<unsigned long long>(frame));
    }
}

// Weak, Half Damage, Immune or Absorb beside the attack preview (dev_window_weak.hpp).
template <class Window>
void paint_weak_words(Window* window, uint64_t frame) {
    auto& words = window->weak;
    if (!has_wide_field(window) || window->layout.info || !is_battle_page(window) || screens_white(window)) {
        words.reset();
        return;
    }
    const int before = words.level();
    words.update(window->pixels.data(), window->hud.preview);
    const int level = words.level();
    const bool began_or_ended = (level > 0) != (before > 0);
    const bool whole_or_fading = (level == viewer_weak::fade_steps) != (before == viewer_weak::fade_steps);
    if (began_or_ended || whole_or_fading) {
        std::fprintf(stderr, "DEV_WINDOW_WEAK level=%d lines=%d dx=%d frame=%llu\n", level, words.shown().lines(),
                     window->hud.preview_dx, static_cast<unsigned long long>(frame));
    }
    const int wide_width = static_cast<int>(window->wide_w);
    words.paint(window->wide.data(), wide_width, 1, window->picture_light);
    if (window->fine_w) {
        const int fine_scale = static_cast<int>(window->fine_h) / 192;
        words.paint(window->fine_pixels.data(), wide_width, fine_scale, window->picture_light);
    }
}

// The same words during the rest of the battle, for the unit whose name is shown (dev_window_battle_affinity.hpp).
template <class Window>
void slide_affinity_box(Window* window, uint64_t frame) {
    auto& box = window->affinity_box;
    const auto& hud = window->hud;
    const bool is_battle = has_wide_field(window) && !window->layout.info && is_battle_page(window);
    if (!is_battle || hud.dark || window->place_card.visible() || screens_white(window)) {
        box.reset();
        return;
    }
    if (hud.fading || hud.leaving > 0) {
        return; // it goes dark with the page, as it is
    }
    const bool was_visible = box.visible();
    const viewer_shop::Ram memory{window->guest_ram};
    if (viewer_battle_affinity::is_preview_open(memory) || hud.preview || window->weak.level() > 0) {
        box.give_way_to_preview();
    }
    const auto game_windows = viewer_battle_affinity::game_windows(memory, window->ui);
    box.update(window->pixels.data(), window->names, [&](const viewer_layout::Rect& place) {
        const bool is_judge_card_away = window->law_slide == 0;
        return is_judge_card_away && !viewer_battle_affinity::is_one_in(game_windows, place);
    });
    box.stay_under(viewer_battle_affinity::windows_on_top(memory, window->ui));
    if (box.visible() != was_visible) {
        std::fprintf(stderr, "DEV_WINDOW_AFFINITY_BOX shown=%d frame=%llu\n", box.visible() ? 1 : 0,
                     static_cast<unsigned long long>(frame));
    }
}

// Once for each picture, after update_hud() and after the menus. `wide_upper`: the DS upper screen of a widescreen
// picture, else null. The order is the rule: each step uses what the ones before it have found.
template <class Window>
void update_battle(Window* window, const uint32_t* wide_upper, uint32_t phase_word, uint64_t frame) {
    const bool is_queue_restored = window->names.restore_turn(frame, wide_upper, window->hud);
    match_queue_figures(window, is_queue_restored, frame);
    close_judge_card_over_menus(window, frame);
    slide_judge_card(window, frame);
    update_unit_info(window);
    update_unit_cards(window, phase_word, frame);
    make_way_for_game_windows(window);
    read_law(window, frame);
    paint_weak_words(window, frame);
    slide_affinity_box(window, frame);
}

} // namespace viewer_battle_update
