#pragma once
// What a pressed button does, wherever it comes from: the keyboard, a controller or a click on a painted button. Both
// windows (Windows and Linux) find out for themselves which buttons are held and then call change_held_buttons().
//
// The functions are templates because each window has its own `struct DevWindow`.
#include <cstdint>

#include "dev_menu_cards.hpp"
#include "dev_shown_page.hpp"
#include "dev_window_gamepad.hpp"

namespace viewer_buttons {

using namespace viewer_shown_page;

// The game gets these buttons for three pictures, so that a short tap is never missed.
template <class Window>
void latch_game_buttons(Window* window, uint32_t buttons) {
    constexpr unsigned ds_button_count = 12;
    constexpr unsigned latched_pictures = 3;
    for (unsigned button = 0; button < ds_button_count; ++button) {
        if (buttons & (1u << button)) {
            window->latch_until[button] = window->frames + latched_pictures;
        }
    }
}

// `held`: every button that is down now, on all devices together. The VIEWER_HOST ones are for the viewer alone and
// never reach the game (dev_window_poll).
template <class Window>
void change_held_buttons(Window* window, uint32_t held, void (*toggle_info)(Window*)) {
    const uint32_t pressed = held & ~window->held;
    const uint32_t released = window->held & ~held;
    window->held = held;
    if (pressed & viewer_pad::VIEWER_HOST_FAST) { // the same fast-forward as holding Tab
        window->audio.suspend();
        window->pacing.set_trigger(true);
    }
    if (released & viewer_pad::VIEWER_HOST_FAST) {
        window->pacing.set_trigger(false);
    }
    if ((pressed & viewer_pad::VIEWER_HOST_INFO) && single_screen(window)) {
        toggle_info(window);
    }
    if (pressed & viewer_pad::VIEWER_HOST_LAW) {
        viewer_menu_cards::card_key(window);
    }
    const uint32_t game_buttons = pressed & viewer_pad::DS_BUTTON_MASK;
    if (game_buttons) {
        window->law_cards.popup.player_input = true;
    }
    latch_game_buttons(window, game_buttons);
}

} // namespace viewer_buttons
