#pragma once
// The live scene with everything of ours over it: what compose_single() of both windows (Windows and Linux) draws when
// no page fills the whole view (dev_window_whole_page.hpp). Start reading at draw_layers(): the order there is the
// rule, and it stands nowhere else.
//
// Each window brings a `struct SceneLayers` that knows how to draw a single layer with its own means:
//   canvas            has `light` and `opacity`, which hold for everything drawn from then on
//   field()           the game's own picture
//   plates(), helm()  the strip under the turn queue and the plate of the Judge button; the plate alone
//   queue()           the figures of the turn queue
//   part()            one part of a canvas of viewer_roster::grid_w x grid_h
//   law_tab()         window->law_card_px, beside the game's list of privileges
//   judge_card()      window->law_card_px, with its upper edge at `y`; what is above the field stays hidden
//   cell()            a rectangle in one colour
//   inside()          draws something, but only inside a rectangle
//   overlay()         a card with see-through places, as large as the view
//   system_popup()    the small windows of the System menu
//   clan_page()       the clan page over the map
#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "dev_bazaar_cards.hpp"
#include "dev_bazaar_new_item.hpp"
#include "dev_battle_unit_cards.hpp"
#include "dev_card_hint.hpp"
#include "dev_make_way.hpp"
#include "dev_pub_cards.hpp"
#include "dev_shown_page.hpp"
#include "dev_window_battle_affinity.hpp"
#include "dev_window_broken_law.hpp"
#include "dev_window_clan_page.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_law.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_names.hpp"
#include "dev_window_roster.hpp"

namespace viewer_layers {

using namespace viewer_shown_page;
using viewer_clan_page::light_full;

constexpr int solid = 255; // `opacity` of something that hides what is under it

// The field once more, see-through, so that what stands in `place` fades as one.
template <class Layers>
void lay_field_over(Layers& layers, const viewer_layout::Rect& place, int opacity) {
    layers.inside(place, [&] {
        layers.canvas.opacity = opacity;
        layers.field();
        layers.canvas.opacity = solid;
    });
}

// Name, level and job under the turn queue. The label follows the marker.
template <class Window, class Layers>
void draw_unit_label(Window* window, Layers& layers, const viewer_hud::Plan& hud, int width, int height) {
    if (!hud.queue || !window->names.visible() || window->make_way.is_gone(viewer_make_way::unit_label)) {
        return;
    }
    const viewer_layout::Rect box = viewer_layout::fit_aspect(0, 0, width, height, 16, 9);
    const int marker = hud.browse_cx >= 0 ? hud.browse_cx : hud.marker_cx;
    const int column = (marker - box.x) * viewer_roster::grid_w / std::max(1, box.w);
    layers.part(window->names.draw(column).px.data(), viewer_names::label_part);
}

// The objective and the law as a narrow tab beside the game's list of privileges.
template <class Window, class Layers>
void draw_law_tab(Window* window, Layers& layers, const viewer_hud::Plan& hud) {
    const auto& assets = window->law_assets;
    const bool is_judge_card_away = window->law_slide == 0;
    if (hud.law_tab.w <= 0 || !window->law.ok || !assets.font.ok() || !is_judge_card_away) {
        return;
    }
    static_assert(viewer_law::tab_w == viewer_hud::law_tab_w, "law tab width");
    const int width = viewer_law::tab_w;
    const int height = viewer_law::tab_height(window->law, assets);
    window->law_card_px.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    viewer_law::render_tab(window->law, assets, window->law_card_px.data(), width, height);
    layers.law_tab(hud.law_tab, width, height);
}

template <class Window>
bool has_judge_card(const Window* window, const viewer_hud::Plan& hud) {
    const bool has_words = window->law_cards.shown ? !window->law_line.text.empty() : window->law.ok;
    return has_words && window->law_assets.font.ok() && hud.law_home.w > 0;
}

// The card comes down from the upper edge of the field to its place under the Judge button, and goes up again.
template <class Window, class Layers>
void draw_judge_card(Window* window, Layers& layers, const viewer_hud::Plan& hud) {
    if (!has_judge_card(window, hud) || window->law_slide == 0) {
        return;
    }
    const int width = hud.law_w;
    const int height = hud.law_h;
    const auto& assets = window->law_assets;
    window->law_card_px.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    uint32_t* pixels = window->law_card_px.data();
    if (window->law_cards.shown) {
        const char* objective = window->law_line.text.c_str();
        viewer_broken::render(window->law_cards.page, objective, assets.font, pixels, width, height);
    } else {
        viewer_law::render_card(window->law, assets, pixels, width, height);
    }
    const viewer_layout::Rect& home = hud.law_home;
    layers.judge_card(viewer_hud::law_slide_y(home.y, home.h, hud.anchor.y, window->law_slide));
    layers.helm(); // the card comes out from behind the Judge button
}

// The key for the Judge card beside its button. The card passes over it.
template <class Window, class Layers>
void draw_judge_hint(Window* window, Layers& layers, const viewer_hud::Plan& hud, viewer_clan_page::PanelFade fade) {
    const viewer_make_way::HintFade& hint = window->make_way.hint;
    const bool is_in_full_light = fade.opacity == solid && fade.light == light_full;
    if (!has_judge_card(window, hud) || !hud_mode(window) || window->layout.info || !is_in_full_light ||
        hint.opacity() == 0) {
        return;
    }
    const auto fill = [&](const viewer_layout::Rect& place, uint32_t colour) { layers.cell(place, colour); };
    const viewer_card_hint::Words words = viewer_card_hint::words_of(window->law_assets.words);
    const viewer_layout::Rect box = viewer_card_hint::battle_box(hud, words);
    viewer_card_hint::draw(hint.action(), box, fill, words);
    if (hint.opacity() < solid) {
        lay_field_over(layers, box, solid - hint.opacity());
    }
}

// Pages of the Pub, the Bazaar, the System menu and a battle that leave the live scene around them.
template <class Window, class Layers>
void draw_overlays(Window* window, Layers& layers) {
    if (pub_view(window)) {
        const auto* with_messages = window->messages.picture();
        layers.overlay(with_messages ? *with_messages : window->pub_cards.canvas, viewer_pub_cards::clear);
    }
    if (bazaar_sliding(window)) {
        layers.overlay(window->bazaar_cards.overlay, viewer_bazaar::State::clear);
    }
    if (new_item_view(window)) {
        layers.overlay(window->new_item.overlay, viewer_new_item::clear);
    }
    if (battle_unit_view(window)) {
        for (const auto& [pixels, opacity] : window->battle_unit.layers()) {
            layers.canvas.opacity = opacity;
            layers.overlay(pixels, viewer_battle_unit::clear);
        }
        layers.canvas.opacity = solid;
    }
    if (item_list_sliding(window)) {
        layers.overlay(window->unit_view.layer, viewer_unit_info::Presenter::clear_pixel);
    }
    using SystemPage = viewer_system_transition::Page;
    const bool is_popup = window->system_page == SystemPage::menu || window->system_page == SystemPage::overlay;
    if (system_panel(window) && is_popup && !window->system_transition.main_shown) {
        layers.system_popup();
    }
}

// What the DS shows on its upper screen, except the Judge card: that one also lies over the placing card.
template <class Window, class Layers>
void draw_upper_pieces(Window* window, Layers& layers, const viewer_hud::Plan& hud, int width, int height) {
    layers.plates();
    if (hud.queue) {
        layers.queue();
    }
    draw_unit_label(window, layers, hud, width, height);
    if (window->affinity_box.visible()) {
        layers.part(window->affinity_box.draw().px.data(), viewer_battle_affinity::drawn_part);
    }
    draw_law_tab(window, layers, hud);
}

// The battle's own pieces. What the DS shows on its upper screen fades together with that screen.
template <class Window, class Layers>
void draw_battle_layers(Window* window, Layers& layers, const viewer_hud::Plan& hud, int width, int height) {
    auto& canvas = layers.canvas;
    const viewer_clan_page::PanelFade fade =
        viewer_clan_page::panel_fade(window->upper_light, window->picture_light, window->hud.own_opacity());
    const bool is_visible = fade.opacity > 0; // otherwise the field is all there is
    canvas.light = fade.light;
    if (is_visible) {
        draw_upper_pieces(window, layers, hud, width, height);
    }
    if (is_visible && fade.opacity < solid) {
        // The field once more, see-through over the finished pieces: so they fade as one where they overlap.
        draw_judge_card(window, layers, hud);
        canvas.light = light_full;
        canvas.opacity = solid - fade.opacity;
        layers.field();
        canvas.opacity = solid;
    }

    canvas.light = light_full; // the placing card follows the page by itself
    if (window->place_card.visible()) {
        const uint32_t* pixels = window->place_card.draw().px.data();
        layers.part(pixels, viewer_roster::card_part);
        layers.part(pixels, viewer_roster::box_part);
    }
    if (fade.opacity == solid) {
        canvas.light = fade.light;
        draw_judge_hint(window, layers, hud, fade);
        draw_judge_card(window, layers, hud);
    }
    canvas.light = light_full;
}

// `hud`: where everything stands in a view of width x height.
template <class Window, class Layers>
void draw_layers(Window* window, Layers& layers, const viewer_hud::Plan& hud, int width, int height) {
    layers.field();
    draw_battle_layers(window, layers, hud, width, height);
    // A piece of ours that makes way for a window of the game: the field comes back over it.
    window->make_way.fade(hud, [&](const viewer_layout::Rect& place, int opacity) {
        lay_field_over(layers, place, opacity);
    });
    draw_overlays(window, layers);
    layers.clan_page();
}

} // namespace viewer_layers
