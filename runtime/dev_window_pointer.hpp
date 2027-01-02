#pragma once
// What a click means in the single-screen layouts. Something of ours can take it (the clan page, a button on a card,
// the Judge button); everything else becomes a touch on the DS's lower screen. Start reading at point_of_step(): both
// windows (Windows and Linux) call it for each step of the pointer.
//
// Points on the touch screen count from the upper of the two DS screens: the lower one begins at y = 192. A point
// without a place there is {-1, -1}, which lifts the stylus.
//
// The functions are templates because each window has its own `struct DevWindow`. Where the windows differ, they answer
// through a member of the same name:
//   cancel_pointer()  forgets a click or touch that is under way
//   toggle_law()      opens or closes the law card
//   auction_trace     Windows can log each step of an auction (IVALICE_DEV_AUCTION_TRACE)
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <optional>

#include "dev_input.h"
#include "dev_shown_page.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_transition.hpp"
#include "dev_title_crest.hpp"
#include "dev_window_buttons.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_clan_page.hpp"
#include "dev_window_gamepad.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_view_plan.hpp"

namespace viewer_pointer {

using namespace viewer_shown_page;
using namespace viewer_view_plan;
using viewer_layout::Point;
using viewer_layout::Rect;

enum class Step { press, move, release };

// A place in the view -> the same place on a card's canvas (384x216).
inline Point on_canvas(int width, int height, int x, int y) {
    return {static_cast<int>(static_cast<int64_t>(x) * viewer_clan::width / width),
            static_cast<int>(static_cast<int64_t>(y) * viewer_clan::height / height)};
}

// ---- places that are touches ----

// The auction's actions have buttons of their own. Only "Retire" is a touch, and only while its window is open: the
// game's controls under our page must not get a click.
template <class Window>
Point auction_touch(const Window* window, int width, int height, int x, int y) {
    const bool is_question = !window->layout.info && window->bidding_page == BiddingPage::modal;
    if (!is_question || width <= 0 || height <= 0) {
        return {};
    }
    const Point place = on_canvas(width, height, x, y);
    const int ds_x = place.x - (viewer_clan::width - viewer_layout::screen_w) / 2;
    const int ds_y = place.y - (viewer_clan::height - viewer_layout::screen_h) / 2;
    if (!window->bidding_state.retire_area.contains(ds_x, ds_y)) {
        return {};
    }
    return {ds_x, ds_y + viewer_layout::screen_h};
}

template <class Window>
Point system_touch(const Window* window, int width, int height, int x, int y) {
    using SystemPage = viewer_system_transition::Page;
    if (window->system_page == SystemPage::cover || window->system_page == SystemPage::overlay) {
        return {}; // on its way in or out
    }
    const bool is_menu = window->system_page == SystemPage::menu && width > 0 && height > 0;
    const auto is_on_menu = [&] {
        const Point place = on_canvas(width, height, x, y);
        return viewer_system_menu::bounds.contains(place.x, place.y);
    };
    if (!is_menu || is_on_menu()) {
        return viewer_clan::touch(window->system_hits, width, height, x, y);
    }
    // The menu leaves the rest of the map and its touches in place.
    return viewer_hud::to_stacked(hud_plan(window, width, height), x, y, &window->ui);
}

// The game's own menu has its place in our 16:9 title picture.
template <class Window>
Point title_touch(const Window* window, int width, int height, int x, int y) {
    const TitleWide& title = window->title_crest.wide;
    const Rect place = viewer_layout::fit_aspect(0, 0, width, height, 16, 9);
    if (place.w <= 0 || !place.contains(x, y)) {
        return {};
    }
    const int title_x = static_cast<int>(static_cast<int64_t>(x - place.x) * title.w / place.w);
    const int title_y = static_cast<int>(static_cast<int64_t>(y - place.y) * title.h / place.h);
    int ds_x = 0;
    int ds_y = 0;
    if (!title.to_ds(title_x, title_y, ds_x, ds_y)) {
        return {};
    }
    return {ds_x, viewer_layout::screen_h + ds_y};
}

// A place in the 16:9 box -> the touch screen, on whatever page is up.
template <class Window>
Point single_touch(const Window* window, int width, int height, int x, int y) {
    const bool shows_lots =
        window->bidding_page == BiddingPage::preview || window->bidding_page == BiddingPage::watch;
    if (bidding_view(window) && !shows_lots) {
        return auction_touch(window, width, height, x, y);
    }
    if (has_whole_system_page(window) && window->messages.picture()) {
        return viewer_clan::touch(window->messages.hits(), width, height, x, y);
    }
    if (system_panel(window)) {
        return system_touch(window, width, height, x, y);
    }
    if (const MenuView card = menu_view(window); card.hits) {
        return viewer_clan::touch(*card.hits, width, height, x, y);
    }
    if (shows_widescreen(window) && window->title_crest.shown) {
        return title_touch(window, width, height, x, y);
    }
    if (pub_view(window)) {
        // Only the card's own places: the game's tab bar and footers are not in the picture, so the room beside the
        // card must not answer for them.
        if (window->messages.picture()) {
            return viewer_clan::touch(window->messages.hits(), width, height, x, y);
        }
        bool is_covered = false;
        return window->pub_cards.touch(width, height, x, y, is_covered);
    }
    if (battle_unit_view(window)) {
        // The game's own windows stand in other places and are not in the picture, so only our own places answer.
        const auto& unit = window->battle_unit;
        return unit.takes_clicks() ? viewer_clan::touch(unit.hits(), width, height, x, y) : Point{};
    }
    if (new_item_view(window)) {
        bool is_covered = false;
        const Point place = window->new_item.touch(width, height, x, y, is_covered);
        if (is_covered) {
            return place;
        }
    }
    return viewer_hud::to_stacked(hud_plan(window, width, height), x, y, &window->ui);
}

// The two DS screens beside each other: the right one is the touch screen. Its place in the whole window.
template <class Window>
Rect classic_touch_rect(const Window* window, int width, int height) {
    const Rect box = layout_box(window, width, height);
    Rect left;
    Rect right;
    viewer_layout::classic_rects(box.w, box.h, left, right);
    right.x += box.x;
    right.y += box.y;
    return right;
}

template <class Window>
Point classic_touch(const Window* window, int width, int height, int x, int y) {
    const Rect screen = classic_touch_rect(window, width, height);
    if (!screen.contains(x, y) || is_page_held(window)) {
        return {-1, -1};
    }
    return {(x - screen.x) * viewer_layout::screen_w / std::max(1, screen.w),
            viewer_layout::screen_h + (y - screen.y) * viewer_layout::screen_h / std::max(1, screen.h)};
}

// ---- places that are ours ----

// The DS button that a painted button of the card stands for, or 0. Every other place of a card is a touch.
template <class Window>
uint32_t menu_button_at(const Window* window, int width, int height, int x, int y) {
    const bool is_inside = x >= 0 && x < width && y >= 0 && y < height;
    if (!is_inside || system_panel(window)) {
        return 0;
    }
    if (battle_unit_view(window)) {
        const Point place = on_canvas(width, height, x, y);
        return window->battle_unit.key_at(place.x, place.y) & viewer_pad::DS_BUTTON_MASK;
    }
    const auto* canvas = page_view(window).canvas;
    if (canvas && canvas == &window->unit_view.out) {
        canvas = window->unit_view.live_card ? live_menu_view(window).canvas : nullptr;
    }
    if (!canvas) {
        return 0;
    }
    const Point place = on_canvas(width, height, x, y);
    if (window->messages.covers(place.x, place.y)) {
        return 0; // a click on the message, not on what lies under it
    }
    uint32_t button = 0;
    if (canvas == &window->bidding_card.canvas && window->bidding_page == BiddingPage::live &&
        window->bidding_state.input_ready) {
        button = window->bidding_card.key_at(place.x, place.y);
    } else if (canvas == &window->fitting_cards.canvas) {
        button = window->fitting_cards.key_at(place.x, place.y);
    } else if (canvas == &window->jobs_cards.canvas) {
        button = window->jobs_cards.key_at(place.x, place.y);
    } else if (canvas == &window->selected_unit.canvas) {
        button = window->selected_unit.button_at(place.x, place.y);
    } else if (canvas == &window->ability_cards.picture()) {
        button = window->ability_cards.key_at(place.x, place.y);
    } else if (canvas == &window->shop_cards.canvas && window->shop_cards.confirm_at(place.x, place.y)) {
        button = DEV_BUTTON_A;
    }
    return button & viewer_pad::DS_BUTTON_MASK;
}

// A card or page has its own places for clicks, so the rules of the battlefield do not count.
template <class Window>
bool has_own_targets(const Window* window) {
    return system_panel(window) || bidding_view(window) || battle_unit_view(window) || menu_view(window).hits;
}

// True: something of ours took the press, and it is no touch.
template <class Window>
bool press_on_ours(Window* window, int width, int height, int x, int y) {
    auto& clan_page = window->clan_page;
    if (window->clan_layer) { // the clan button and its page are the top layer
        const auto hit = clan_page.hit(width, height, x, y);
        if (hit == viewer_clan_page::Hit::toggle && clan_page.toggle() && clan_page.open) {
            window->cancel_pointer();
        }
        if (hit != viewer_clan_page::Hit::none) {
            return true;
        }
    }
    if (const uint32_t button = menu_button_at(window, width, height, x, y)) {
        if (window->auction_trace && bidding_view(window)) {
            std::fprintf(stderr, "DEV_AUCTION_CLICK frame=%llu mask=%u\n",
                         static_cast<unsigned long long>(window->frames), static_cast<unsigned>(button));
        }
        viewer_buttons::latch_game_buttons(window, button);
        return true;
    }
    if (!has_own_targets(window) && hud_mode(window) && hud_plan(window, width, height).helm.contains(x, y)) {
        window->toggle_law();
        return true;
    }
    return false;
}

// ---- the rules of a press ----

template <class Window>
bool is_refused(const Window* window, const viewer_hud::Plan& plan, Point touch, int x, int y) {
    if (has_own_targets(window)) {
        return touch.x < 0;
    }
    return hud_mode(window) && viewer_hud::refused_point(plan, x, y, &window->ui);
}

// The touch for a press in the 16:9 box, with one line in the log. A press beyond the edge of the DS screen moves the
// game's cursor and camera to that edge. A second one right after it could confirm the tile there instead of the one
// under the pointer, so it is ignored.
template <class Window>
Point press_on_game(Window* window, int width, int height, int x, int y) {
    constexpr auto pause_at_edge = std::chrono::milliseconds(500);
    Point touch = single_touch(window, width, height, x, y);
    const viewer_hud::Plan plan = hud_plan(window, width, height);
    const bool refused = is_refused(window, plan, touch, x, y);
    const bool has_edges = !has_own_targets(window) && !refused && hud_mode(window);
    const bool is_edge = has_edges && viewer_hud::edge_point(plan, x, y, &window->ui);
    const auto now = std::chrono::steady_clock::now();
    const bool is_ignored = is_edge && now < window->edge_until;
    if (is_ignored) {
        touch = {-1, -1};
    } else if (is_edge) {
        window->edge_until = now + pause_at_edge;
    }
    const char* remark = refused ? " refused" : is_ignored ? " edge-ignored" : is_edge ? " edge" : "";
    const int lower_y = touch.y >= viewer_layout::screen_h ? touch.y - viewer_layout::screen_h : -1;
    std::fprintf(stderr, "DEV_WINDOW_CLICK frame=%llu client=%d,%d size=%dx%d wide=%u touch=%d,%d%s\n",
                 static_cast<unsigned long long>(window->frames), x, y, width, height, window->wide_w, touch.x,
                 lower_y, remark);
    return touch;
}

// One step of the pointer at a place in the whole window. The touch it means for the game, or nothing when something
// of ours took the press.
template <class Window>
std::optional<Point> point_of_step(Window* window, Step step, int width, int height, int x, int y) {
    if (classic_view(window)) {
        return classic_touch(window, width, height, x, y);
    }
    const Rect box = layout_box(window, width, height);
    x -= box.x;
    y -= box.y;
    if (step != Step::press) {
        return single_touch(window, box.w, box.h, x, y);
    }
    if (press_on_ours(window, box.w, box.h, x, y)) {
        return std::nullopt;
    }
    return press_on_game(window, box.w, box.h, x, y);
}

// Nothing at this place of the whole window takes a click. Windows shows its no-entry cursor there.
template <class Window>
bool is_dead_place(const Window* window, int width, int height, int x, int y) {
    if (classic_view(window)) {
        return classic_touch(window, width, height, x, y).x < 0;
    }
    const Rect box = layout_box(window, width, height);
    x -= box.x;
    y -= box.y;
    const bool is_clan_page =
        window->clan_layer && window->clan_page.hit(box.w, box.h, x, y) != viewer_clan_page::Hit::none;
    if (is_clan_page || menu_button_at(window, box.w, box.h, x, y)) {
        return false;
    }
    const Point touch = single_touch(window, box.w, box.h, x, y);
    return is_refused(window, hud_plan(window, box.w, box.h), touch, x, y);
}

} // namespace viewer_pointer
