#pragma once
// I / R3 switches between the widescreen and the standard view. viewer_layout::MapDialSwitch (dev_window_layout.hpp) says
// when; this is how both windows (Windows and Linux) use it.
#include "dev_scene_room.hpp"

namespace viewer_view_switch {

// What the renderer has drawn the picture for that is shown now: which page of ours, and how much room for its panel.
struct ShownPicture {
    int page = 0;
    scene_room::Room room;
};

// Before the window looks at a new picture: may it stand in the view that is shown now? No: the last picture stays.
//
// That is so when the picture was drawn for a view that the player does not want any more, and for the last picture
// before the switch. The renderer lays out a picture at VBlank, but when the game changes its textures right after that,
// the picture is drawn once more, for the page that the window has asked for in the meantime. On Set Abilities the
// portrait stood at its DS place in the wide picture then, for one picture.
template <class Window>
bool take_picture(Window* window) {
    const bool was_standard = window->layout.info;
    const bool may_stand = window->map_dial.present(window->incoming_dial, window->layout.info);
    if (window->layout.info != was_standard) {
        window->cancel_pointer(); // the same place of the window is another place of the game in the other view
    }
    if (may_stand) {
        window->shown_picture = {window->frame_presented, window->selected_unit.room_drawn};
    } else {
        window->frame_presented = window->shown_picture.page;
        window->selected_unit.room_drawn = window->shown_picture.room;
    }
    return may_stand;
}

// While this stands, the window's pages answer for the view that has been asked for. What a window tells the renderer
// (dev_window_wide_hud and the functions after it) is about pictures that arrive after the switch.
template <class Window>
class AskedView {
public:
    // The functions of dev_window.h only read the window, so they get it as const. No window is one.
    explicit AskedView(const Window* read_only) : window(const_cast<Window*>(read_only)) {
        if (window) {
            shown = window->layout.info;
            window->layout.info = window->map_dial.asked(shown);
        }
    }
    ~AskedView() {
        if (window) {
            window->layout.info = shown;
        }
    }
    AskedView(const AskedView&) = delete;
    AskedView& operator=(const AskedView&) = delete;

private:
    Window* window;
    bool shown = false;
};

} // namespace viewer_view_switch
