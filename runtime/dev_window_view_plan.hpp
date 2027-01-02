#pragma once
// Where the game's picture and everything of ours stand in the window, for drawing, for clicks and for the windows of
// the game that ours make way for. Both windows (Windows and Linux) ask here; the arithmetic is in dev_window_hud.hpp.
// The functions are templates because each window has its own `struct DevWindow`.
#include "dev_shown_page.hpp"
#include "dev_window_battle_affinity.hpp"
#include "dev_window_card_owner.hpp"
#include "dev_window_fitting.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_names.hpp"

namespace viewer_view_plan {

using namespace viewer_shown_page;

// The 16:9 box in the window that the single-screen layouts live in. The stacked layout has the whole window.
template <class Window>
viewer_layout::Rect layout_box(const Window* window, int width, int height) {
    if (!hud_mode(window)) {
        return {0, 0, width, height};
    }
    return viewer_hud::layout_box(width, height);
}

// The plan with everything of ours, also what makes way for a window of the game at the moment.
template <class Window>
viewer_hud::Plan whole_hud_plan(const Window* window, int width, int height) {
    const int wide_width = static_cast<int>(window->wide_w);
    viewer_hud::Plan plan =
        viewer_hud::plan(width, height, window->hud, window->layout.info, window->law_open, wide_width);
    plan.panels = window->place_card.cover(width, height);
    const int first_law_y = plan.law_home.y;
    if (plan.queue && window->names.visible()) {
        plan.panels[0] = window->names.cover(width, height);
        viewer_names::Names::make_room(plan);
    }
    if (window->affinity_box.visible()) {
        plan.panels[1] = window->affinity_box.cover(width, height);
    }
    window->law_place.hold(plan, first_law_y);
    return plan;
}

// What is really on the screen: without the pieces that have made way.
template <class Window>
viewer_hud::Plan hud_plan(const Window* window, int width, int height) {
    viewer_hud::Plan plan = whole_hud_plan(window, width, height);
    window->make_way.leave_out_what_is_gone(plan);
    return plan;
}

} // namespace viewer_view_plan
