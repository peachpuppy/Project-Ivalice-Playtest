#pragma once
/* The box "Weak / Half Damage / Immune / Absorb" during a battle. The DS shows it on the upper screen for the unit in the
 * ring, ours or an enemy, if there is something to name. In 16:9 it stands at the right edge, on the row of the name
 * label: who it is at the left (dev_window_names.hpp), what works on it at the right.
 *
 *   h 3.0                                    [Judge][helm] [Back]    rows 0 to 21
 *   ----------------- the name of an ability ---------------------   up to row 38
 *   [L] | Lv.20 Zombie | [R] 09                      | Weak:   * |   row 39
 *                                                    | Absorb: * |
 *                                                    | COMMANDS      from row 99 on
 *
 * So it keeps clear of the ability's name, which goes from edge to edge, and never has to move. It looks like the box
 * while units are placed (dev_window_affinity.hpp). It moves as the game's own portrait card does at the left edge: with
 * L / R the old one is gone in the picture in which the name changes, and the new one slides in. It takes no touch,
 * because the upper screen never did. Both windows use it (dev_window_battle_update.hpp). */
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>
#include "dev_judge_card_menus.hpp"
#include "dev_make_way.hpp"
#include "dev_message_windows.hpp"
#include "dev_window_affinity.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_names.hpp"

namespace viewer_battle_affinity {

using viewer_affinity::Affinity;
using viewer_layout::Rect;
using viewer_roster::Canvas;
using viewer_roster::grid_h;
using viewer_roster::grid_w;

constexpr int box_top = viewer_names::label_y;
constexpr unsigned slide_steps = 10; // as while units are placed (viewer_roster::slide_frames)
// It leaves twice as fast. When a turn ends, the label keeps the old name for five more pictures, and the box is gone by
// then. With L / R the label is away for longer than that.
constexpr unsigned steps_away = 2;
// The attack preview shows the same words beside its cards. When the attack begins, the DS keeps its box for 35 more
// pictures at most. Ours waits that long, so it does not come in only to leave again.
constexpr unsigned wait_after_preview = 40; // pictures
constexpr Rect drawn_part{viewer_roster::box_x, box_top, viewer_roster::box_w, grid_h - box_top};

// From the wide picture's DS pixels to the card grid, which has 216 rows for its 192. `x` counts from the DS screen's
// left edge, and the wide picture begins `side_columns` before it. A card pixel that is covered in part counts as covered:
// the box stands whole or not at all.
inline Rect on_card_grid(int side_columns, int x, int y, int columns, int rows) {
    constexpr int ds_h = viewer_hud::screen_h;
    const auto first = [](int edge) { return edge * grid_h / ds_h; };
    const auto end = [](int edge) { return (edge * grid_h + ds_h - 1) / ds_h; };
    const int left = first(side_columns + x);
    const int top = first(y);
    return {left, top, end(side_columns + x + columns) - left, end(y + rows) - top};
}

// The attack preview is open or on its way. The game knows that before the first piece of it is on the screen.
inline bool is_preview_open(const viewer_shop::Ram& memory) {
    return viewer_parts::find(memory, viewer_judge_card::attack_preview_part).up;
}

// A window or a menu of the game, on the card grid.
struct GameWindow {
    Rect place; // of the whole window from the moment it opens
    Rect shown; // what the screen shows of it in the next picture
};

// The windows of the game. `moved`: the menus and buttons that the wide picture has moved to its edges.
inline std::vector<GameWindow> message_windows(const viewer_shop::Ram& memory, const viewer_hud::UiLayout& moved) {
    std::vector<GameWindow> windows;
    for (const auto& window : viewer_message_windows::read_windows_in_sight(memory)) {
        const int dx = viewer_make_way::moved_by(window.box, moved);
        const auto on_grid = [&](const viewer_clan::Rect& part) {
            return on_card_grid(moved.extra, part.x + dx, part.y, part.w, part.h);
        };
        const int size = std::min(window.size, viewer_prompt::full);
        windows.push_back({on_grid(viewer_make_way::shown_part(window)),
                           on_grid(viewer_make_way::part_of_size(window.box, size))});
    }
    return windows;
}

// These windows, and the menus of the game at the right edge.
inline std::vector<GameWindow> game_windows(const viewer_shop::Ram& memory, const viewer_hud::UiLayout& moved) {
    std::vector<GameWindow> windows = message_windows(memory, moved);
    for (int i = 0; moved.valid && i < moved.n; ++i) {
        const viewer_hud::UiGroup& menu = moved.g[static_cast<size_t>(i)];
        if (!menu.scene && menu.dx > 0) {
            const Rect place = on_card_grid(moved.extra, menu.x0 + menu.dx, menu.y0, menu.x1 - menu.x0 + 1,
                                            menu.y1 - menu.y0 + 1);
            windows.push_back({place, place});
        }
    }
    return windows;
}

inline bool is_one_in(const std::vector<GameWindow>& windows, const Rect& place) {
    return std::any_of(windows.begin(), windows.end(),
                       [&](const GameWindow& window) { return viewer_make_way::touches(window.place, place); });
}

// What lies on top of the box while the two cross. The cards of the attack preview do not: they are not as full as a menu.
// There is much empty space beside the portrait, and a box that leaves that out looks cut off.
inline std::vector<GameWindow> windows_on_top(const viewer_shop::Ram& memory, const viewer_hud::UiLayout& moved) {
    return is_preview_open(memory) ? message_windows(memory, moved) : game_windows(memory, moved);
}

// The box belongs to the name label. It never comes before the name, and elements never stand beside the name of a unit
// that has others.
class Box {
public:
    // Once for each picture in which the attack preview is there or on its way, before update().
    void give_way_to_preview() { wait_ = wait_after_preview; }

    // Once for each picture of the game, after the label (viewer_names::Names). `has_room(place)`: nothing else of ours
    // or of the game is in this place.
    template <class Label, class HasRoom>
    void update(const uint32_t* upper, const Label& label, HasRoom has_room) {
        const Affinity on_ds = viewer_affinity::read(upper);
        // The DS fills its box over two pictures. What it shows counts when it is the same twice.
        const bool is_settled = on_ds == last_read_;
        last_read_ = on_ds;
        // Two units after another often have the same elements. Then the box stays, whichever of them the label names.
        const bool is_right = visible() && on_ds == shown_;
        if (label.visible() && !is_right && !(label.words() == name_)) {
            step_ = 0;
        }
        const bool is_unit_named = is_right ? label.visible() : label.names_ds_unit();
        const bool is_wanted =
            is_settled && on_ds.names_something() && is_unit_named && wait_ == 0 && has_room(home(on_ds));
        wait_ -= std::min(wait_, 1u);
        if (is_wanted && step_ == 0) {
            shown_ = on_ds;
        }
        if (label.visible() && on_ds == shown_) {
            name_ = label.words();
        }
        if (is_wanted && on_ds == shown_) {
            step_ = std::min(step_ + 1, slide_steps);
        } else {
            step_ -= std::min(step_, steps_away);
        }
    }

    // Menus slide in from the right while a box in their way slides out to the right. For some pictures they cross, and then
    // the menu lies on top: the box leaves out what the screen shows of it. Once for each picture. The game knows that one
    // picture before the screen shows it.
    void stay_under(std::vector<GameWindow> windows) { on_top_ = std::exchange(next_on_top_, std::move(windows)); }

    void reset() { *this = Box{}; }

    bool visible() const { return step_ > 0; }
    unsigned step() const { return step_; }
    const Affinity& shown() const { return shown_; }

    // Its place on the card grid (384 x 216) when it is in, for these elements.
    static Rect home(const Affinity& affinity) {
        return {viewer_roster::box_x, box_top, viewer_roster::box_w, viewer_roster::affinity_height(affinity)};
    }

    // Where it covers a picture of width x height.
    Rect cover(int width, int height) const {
        if (!visible()) {
            return {};
        }
        const Rect view = viewer_layout::fit_aspect(0, 0, width, height, 16, 9);
        const Rect box = home(shown_);
        const int left = view.x + left_column() * view.w / grid_w;
        const int top = view.y + box.y * view.h / grid_h;
        const int bottom = view.y + (box.y + box.h) * view.h / grid_h;
        return {left, top, view.x + view.w - left, bottom - top};
    }

    const Canvas& draw() {
        std::fill(canvas_.px.begin(), canvas_.px.end(), viewer_roster::clear);
        if (visible()) {
            canvas_.ox = left_column();
            canvas_.oy = box_top;
            viewer_roster::draw_affinity(canvas_, shown_);
            for (const GameWindow& window : on_top_) {
                leave_out(window.shown);
            }
        }
        return canvas_;
    }

private:
    int left_column() const { return viewer_roster::eased(grid_w, viewer_roster::box_x, step_, slide_steps); }

    void leave_out(const Rect& place) {
        const int first_column = std::clamp(place.x, 0, grid_w);
        const int end_column = std::clamp(place.x + place.w, first_column, grid_w);
        for (int y = std::max(place.y, 0); y < std::min(place.y + place.h, grid_h); ++y) {
            const auto row = canvas_.px.begin() + y * grid_w;
            std::fill(row + first_column, row + end_column, viewer_roster::clear);
        }
    }

    Affinity last_read_;
    Affinity shown_;
    viewer_strip::Tab name_; // of the unit that has these elements
    unsigned step_ = 0;
    unsigned wait_ = 0;
    std::vector<GameWindow> on_top_; // as this picture shows them
    std::vector<GameWindow> next_on_top_;
    Canvas canvas_;
};

} // namespace viewer_battle_affinity
