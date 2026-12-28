#pragma once
// Battle Unit Info for both windows. compose_single refreshes the panel while the unit page is open,
// then checks visibility separately so the last bright picture can slide out after the page closes.
#include "dev_battle_unit_info.hpp"
#include "dev_shown_page.hpp"

#include <cstddef>

namespace viewer_battle_panel {

template <class Window>
void update(Window* window, viewer_card_owner::Show show, const viewer_hud::Plan& hud, int width, int height) {
    if (!viewer_shown_page::merchant_layout(window) || !viewer_shown_page::hud_mode(window) ||
        !viewer_card_owner::shows_battle_panel(show)) {
        return;
    }
    const auto scale = viewer_fitting_room::panel_scale(width, height);
    if (!scale.ok() || hud.cover.w <= 0 || !window->fitting.active) {
        return;
    }
    if (window->bpage.redraw) {
        const int panel_width = viewer_fitting_room::wide_page_w(scale.page_w);
        constexpr int panel_height = viewer_fitting_room::wide_page_h;
        window->bpage_px.assign(static_cast<size_t>(panel_width) * static_cast<size_t>(panel_height), 0);
        const auto& assets = window->law_assets;
        const auto* icons = assets.icons.ok() ? &assets.icons : nullptr;
        const auto* art = assets.page_art.ok() ? &assets.page_art : nullptr;
        viewer_fitting_room::render_wide(window->fitting, window->bpage_px.data(), scale.page_w, icons,
                                         &window->icon_memory, art, &assets);
        window->bpage_w = panel_width;
        window->bpage_h = panel_height;
    }
    window->bpage_rect = hud.cover;
}

template <class Window>
bool is_visible(const Window* window, const viewer_hud::Plan& hud) {
    return window->bpage.slide > 0 && !window->bpage_px.empty() &&
           viewer_shown_page::hud_mode(window) && hud.wide.w > 0;
}

// Closing a page normally slides it out. A loaded field has no connection to the previous unit.
template <class Window>
void reset_after_load(Window* window) {
    // Even before its values are complete, the tracker can keep the old unit for several field pictures.
    if (window->shop_panel && viewer_shown_page::hud_mode(window) &&
        (window->fitting.active || window->fitting.tracking) &&
        viewer_hud::battle_view(window->hud, static_cast<int>(window->wide_w))) {
        window->fitting.leave();
    }
    window->bpage = {};
    window->bpage_px.clear();
    window->bpage_rect = {};
    window->bpage_w = 0;
    window->bpage_h = 0;
}

} // namespace viewer_battle_panel
