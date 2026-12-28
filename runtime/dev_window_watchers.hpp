#pragma once
// The last steps with each new picture of the game, after all cards are up to date: update_messages() lays the game's
// messages over a page of ours, then watch_last_step() looks at what will be shown. It logs what looks wrong, and its
// page guard keeps the last picture for a moment while a page is unsure. Both windows (Windows and Linux) call them from
// observe_frame(). They are templates because each window has its own `struct DevWindow`.
#include <cstdint>
#include <cstdio>

#include "dev_card_jump.hpp"
#include "dev_hidden_window.hpp"
#include "dev_last_step.hpp"
#include "dev_message_layer.hpp"
#include "dev_page_guard.hpp"
#include "dev_page_leaving.hpp"
#include "dev_page_messages.hpp"
#include "dev_shown_page.hpp"

namespace viewer_window_watchers {

using namespace viewer_shown_page;

// The last thing drawn over a page of ours, before the watchers look at it.
template <class Window>
void update_messages(Window* window, uint64_t frame) {
    if (!window->wide_mode || !hud_mode(window)) {
        window->messages.forget();
        return;
    }
    const MenuView card = page_under_messages(window);
    auto page = viewer_last_step::page_of(*window, card.canvas);
    if (card.canvas == &window->pub_cards.canvas) {
        page = viewer_last_step::Page::pub;
    } else if (card.canvas == &window->system_canvas) {
        page = viewer_last_step::Page::system;
    }
    const auto shown = viewer_page_messages::of_pages(*window, page, {window->guest_ram});
    const uint32_t* upper = window->pixels.data();
    window->messages.update({window->guest_ram}, shown, card.canvas, card.hits, {upper}, {upper + 256u * 192u});
    if (window->messages.has_new_message()) {
        viewer_message_layer::print(stderr, window->messages, viewer_last_step::name(page), frame);
    }
}

template <class Window>
void watch_last_step(Window* window, uint64_t frame) {
    if (!window->wide_mode || !hud_mode(window)) {
        window->last_step.reset();
        window->last_screens.forget();
        window->hidden_window.forget();
        window->page_guard.forget();
        window->page_leaving.forget();
        window->card_jump.forget();
        return;
    }
    window->last_screens.read(window->pixels.data(), 2u * 256u * 192u);
    const bool is_blank = window->last_screens.blank;
    const viewer_last_step::View view = shown_view(window);
    viewer_last_step::Finding found[2];
    const int count = window->last_step.see(frame, view, page_keeps_picture(window), is_blank, found);
    for (int i = 0; i < count; ++i) {
        viewer_last_step::print(stderr, found[i], frame, window->last_screens.changed);
    }
    const auto guarded = window->page_guard.see({frame, view, is_blank, window->has_last_picture()});
    if (guarded.is_finished) {
        viewer_page_guard::print(stderr, guarded, frame);
    }
    const auto left = window->page_leaving.see(view, {window->guest_ram}, is_blank);
    if (left.end != viewer_page_leaving::End::none) {
        viewer_page_leaving::print(stderr, left, frame);
    }
    const auto* page = view.kind == viewer_last_step::Kind::card ? menu_view(window).canvas : nullptr;
    const auto jump = window->card_jump.see(view.page, page);
    if (jump.kind != viewer_card_jump::Kind::none) {
        viewer_card_jump::print(stderr, jump, frame);
    }
    const auto hidden = window->hidden_window.see({window->guest_ram}, page, window->pixels.data() + 256u * 192u);
    if (hidden.is_hidden) {
        viewer_hidden_window::print(stderr, hidden, viewer_last_step::name(view.page), frame);
    }
}

} // namespace viewer_window_watchers
