#pragma once
// Everything the viewer does with a new picture of the game before it paints the window: keep the picture, find out
// which page the game shows, and bring all our own cards up to date. Start reading at observe(); observe_frame() of
// both windows (Windows and Linux) calls it. The battle has a file of its own, dev_window_battle_update.hpp.
//
// The functions are templates because each window has its own `struct DevWindow`. Where the windows differ, they answer
// through a member of the same name:
//   read_test_switches()   Windows can make a card drop out for a test (IVALICE_DEV_CARD_DROP, IVALICE_DEV_PAGE_DOUBT)
//   forget_page_picture()  clears the retained Windows picture. SDL keeps it until a load.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "dev_job_resume.hpp"
#include "dev_menu_cards.hpp"
#include "dev_merchant_cards.hpp"
#include "dev_selected_unit_view.hpp"
#include "dev_shown_page.hpp"
#include "dev_window_battle_update.hpp"
#include "dev_window_fitting.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_page_memory.hpp"
#include "dev_window_shop.hpp"
#include "dev_window_watchers.hpp"

namespace viewer_new_picture {

using namespace viewer_shown_page;
using viewer_battle_update::lower_screen;

// One picture as the runtime hands it over.
struct Picture {
    const uint32_t* upper = nullptr; // the two DS screens, 256x192 each
    const uint32_t* lower = nullptr;
    const uint32_t* lower_wide = nullptr; // the lower screen drawn wider, or null
    unsigned lower_width = 0;
    const int* moved_pieces = nullptr; // where the runtime has put the pieces of the battle HUD
    unsigned moved_piece_count = 0;
    uint64_t frame = 0;
};

// The title picture with our crest. One line when it comes or goes.
template <class Window>
void update_title(Window* window, const Picture& picture) {
    auto& title = window->title_crest;
    if (!hud_mode(window) || !title.loaded()) {
        return;
    }
    const int fade = title.present(picture.upper, picture.lower) ? title.fade : 0;
    const bool is_shown = fade > 0;
    const bool was_shown = window->crest_logged > 0;
    if (is_shown != was_shown) {
        std::fprintf(stderr, "DEV_TITLE_CREST shown=%d fade=%d frame=%llu\n", is_shown ? 1 : 0, fade,
                     static_cast<unsigned long long>(picture.frame));
    }
    window->crest_logged = fade;
}

// Keeps the wide lower screen, and returns it. Null: this picture has none, or the layout does not show it.
template <class Window>
const uint32_t* keep_wide_picture(Window* window, const Picture& picture) {
    constexpr unsigned widest = 448;
    const bool is_wide = picture.lower_wide && picture.lower_width > 256u && picture.lower_width <= widest;
    if (!hud_mode(window) || !is_wide) {
        window->wide_w = 256;
        return nullptr;
    }
    window->wide_w = picture.lower_width;
    const size_t pixel_count = static_cast<size_t>(picture.lower_width) * 192u;
    std::memcpy(window->wide.data(), picture.lower_wide, pixel_count * sizeof(uint32_t));
    return picture.lower_wide;
}

// The same picture drawn two to four times as fine, if the runtime has one. It is copied because the window can be
// painted again between two pictures of the game (resize, a menu of the system).
template <class Window>
void keep_fine_picture(Window* window, const uint32_t* source) {
    window->fine_w = 0;
    if (!window->scaled_source) {
        return;
    }
    unsigned width = 0;
    unsigned height = 0;
    const uint32_t* fine = window->scaled_source(source, window->wide_w, &width, &height);
    const unsigned scale = height / 192u;
    const bool has_known_scale = scale >= 2u && scale <= 4u;
    if (!fine || !has_known_scale || height != 192u * scale || width != window->wide_w * scale) {
        return;
    }
    window->fine_pixels.assign(fine, fine + static_cast<size_t>(width) * height);
    window->fine_w = width;
    window->fine_h = height;
}

// The page of a shop where things are bought. Also learns the colours of the item's icon from the game's own list.
template <class Window>
void update_shop(Window* window, uint64_t frame) {
    auto& shop = window->shop;
    auto& icon_colours = window->icon_memory;
    const uint32_t* lower = lower_screen(window);
    const bool has_item_list = viewer_unit_pages::items(viewer_shop::Ram{window->guest_ram}).list;
    shop.update(window->pixels.data(), lower, window->guest_ram, hud_mode(window), has_item_list);
    if (shop.active && shop.item.ok && !icon_colours.known(shop.item.id) &&
        icon_colours.learn(lower, window->law_assets.icons, shop.item.id)) {
        std::fprintf(stderr, "DEV_WINDOW_ICON item=%d palette=%d frame=%llu\n", shop.item.id,
                     icon_colours.get(shop.item.id), static_cast<unsigned long long>(frame));
    }
    if (shop.active != window->shop_logged) { // one line for each visit
        window->shop_logged = shop.active;
        std::fprintf(stderr, "DEV_WINDOW_SHOP active=%d ram=%d item=%d id=%d names=%d frame=%llu\n",
                     shop.active ? 1 : 0, window->guest_ram ? 1 : 0, shop.item.ok ? 1 : 0, shop.item.id,
                     shop.item_names ? 1 : 0, static_cast<unsigned long long>(frame));
    }
}

// The cards of the shop and of a unit's pages, and what is kept of them for the next load of a save.
template <class Window>
void update_unit_pages(Window* window, const Picture& picture, const uint32_t* wide) {
    auto& unit = window->fitting;
    unit.effect_texts = window->law_assets.effect_lines(dev_game_language::read(window->guest_ram));
    job_resume::update(unit, picture.upper, picture.lower, window->guest_ram, picture.frame, &window->icon_memory);
    const bool was_loaded = picture.frame < window->frames; // the count goes back with a save
    if (was_loaded) {
        window->forget_page_picture();
    }
    viewer_merchant_cards::update_merchant_cards(window, picture.upper, picture.lower, wide, picture.frame);

    constexpr int command_list_drawn = 11; // viewer_selected_unit::View::why
    const auto& commands = window->selected_unit;
    const bool can_take_command = commands.visible && commands.interactive && commands.why == command_list_drawn;
    job_resume::remember(unit, window->jobs_cards.accept_phase == 1, picture.upper, window->guest_ram, picture.frame,
                         can_take_command, window->party_equipment.drawn_slot_help, &window->icon_memory);
}

template <class Window>
bool has_unit_card(const Window* window) {
    const auto& abilities = window->ability_cards;
    const auto& equipment = window->party_equipment;
    const auto& commands = window->selected_unit;
    return window->jobs_cards.visible || abilities.visible || abilities.holding_parent || equipment.visible ||
           equipment.holding_parent || commands.visible || commands.holding_parent;
}

// The roster behind a unit's pages: it stands in the place of the cards while none of them is up.
template <class Window>
void update_roster(Window* window, const uint32_t* wide, uint64_t frame) {
    const viewer_shop::Ram ram{window->guest_ram};
    const bool is_roster_behind = viewer_selected_unit::is_roster_behind(ram);
    const bool has_roster = (window->fitting.active && window->fitting.unit_menu) || is_roster_behind;
    window->plain_roster.update(has_roster, has_unit_card(window), wide, static_cast<int>(window->wide_w));
    window->roster_sliding = viewer_selected_unit::roster_idle(ram) &&
                             !viewer_fitting_room::x_tab_at_bottom(lower_screen(window));
    window->roster_items = window->item_cards.visible && window->item_cards.list_moving && is_roster_behind;
    viewer_menu_cards::update_unit_view(window, wide, frame);
}

// Learns the colours of the icons on Unit Info. One line for each step of the Fitting Room.
template <class Window>
void follow_unit_info(Window* window, uint64_t frame) {
    const auto& page = window->fitting;
    const auto& icons = window->law_assets.icons;
    if (page.active && page.unit.ok && icons.ok()) {
        const int learned = window->icon_memory.learn_menu(window->pixels.data(), icons, page.unit.equipment.data(),
                                                           viewer_fitting_room::equipment_slots);
        if (learned > 0) {
            std::fprintf(stderr, "DEV_WINDOW_ICON unit_info frame=%llu\n", static_cast<unsigned long long>(frame));
        }
    }
    const int step = page.active ? static_cast<int>(page.step) : -1;
    if (step == window->fitting_logged) {
        return;
    }
    window->fitting_logged = step;
    std::fprintf(stderr, "DEV_WINDOW_FITTING active=%d step=%d unit=%d names=%d frame=%llu\n", step >= 0 ? 1 : 0, step,
                 page.unit.ok ? page.unit.name_id : 0, page.unit_names ? 1 : 0,
                 static_cast<unsigned long long>(frame));
}

// Which page the game shows, from its memory. One line for each change.
template <class Window>
void read_page(Window* window, uint64_t frame) {
    const viewer_page_memory::Reading reading = window->pages.read(window->guest_ram);
    if (hud_mode(window)) {
        const uint32_t* upper = window->pixels.data();
        const uint32_t* lower = lower_screen(window);
        window->bazaar_cards.update(upper, lower, window->guest_ram, &window->law_assets, frame);
        window->new_item.update(upper, lower, window->guest_ram, window->fitting, &window->law_assets);
    } else {
        window->bazaar_cards.reset();
        window->new_item.reset();
    }
    constexpr uint32_t battle_scene = 1; // the top byte of the scene's word
    const bool is_outside_battle = reading.known && (reading.scene >> 24) != battle_scene;
    window->hud.memory = {reading.known, reading.page, reading.privilege_menu, is_outside_battle};

    const int page = reading.known ? static_cast<int>(reading.page) : -1;
    if (page != window->page_logged) {
        window->page_logged = page;
        std::fprintf(stderr, "DEV_WINDOW_PAGE source=%s page=%d scene=%08x widgets=%u frame=%llu\n",
                     reading.known ? "memory" : "none", page, static_cast<unsigned>(reading.scene),
                     reading.widgets, static_cast<unsigned long long>(frame));
    }
}

// The pages of the main menu, the Pub and the map.
template <class Window>
void update_menus(Window* window, bool is_wide, uint64_t frame) {
    if (hud_mode(window)) {
        viewer_menu_cards::update_menu_cards(window, is_wide, frame);
    }
    viewer_menu_cards::update_trials_card(window, frame);
    viewer_menu_cards::update_house_card(window, frame);
    viewer_menu_cards::update_pub_card(window, frame);
    viewer_merchant_cards::update_card_hold(window, frame);
    viewer_menu_cards::update_clan_page(window, frame);
}

// Both DS screens are in window->pixels already. The order is the rule: each step uses what the ones before it found.
template <class Window>
void observe(Window* window, const Picture& picture) {
    const uint64_t frame = picture.frame;
    window->restart.update(picture.upper, picture.lower);
    update_title(window, picture);
    const uint32_t* wide = keep_wide_picture(window, picture);
    keep_fine_picture(window, wide ? wide : picture.lower);
    window->law_assets.follow({window->guest_ram}); // before any page of ours draws its fixed words
    viewer_hud::set_groups(window->ui, picture.moved_pieces, picture.moved_piece_count,
                           static_cast<int>(window->wide_w));
    if (shows_widescreen(window)) {
        window->dispatch.update(picture.upper, picture.lower, window->guest_ram, &window->law_assets.jobs_portraits,
                                frame);
    } else {
        window->dispatch.reset();
    }
    window->fitting_room_owner = false; // read again by update_merchant_cards()
    window->read_test_switches(frame);
    if (hud_mode(window)) {
        update_shop(window, frame);
        update_unit_pages(window, picture, wide);
        update_roster(window, wide, frame);
        follow_unit_info(window, frame);
    }

    const uint32_t phase_word = viewer_battle_update::read_phase(window);
    read_page(window, frame);
    viewer_battle_update::update_hud(window, phase_word, frame);
    update_menus(window, wide != nullptr, frame);
    viewer_battle_update::update_battle(window, wide ? picture.upper : nullptr, phase_word, frame);

    if (screens_white(window)) {
        viewer_menu_cards::forget_restarted(window); // last, so nothing read in this picture stays
    }
    viewer_window_watchers::update_messages(window, frame);
    viewer_window_watchers::watch_last_step(window, frame);
}

} // namespace viewer_new_picture
