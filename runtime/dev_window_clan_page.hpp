#pragma once
/* The clan page on the maps. The DS shows the clan sheet on its upper screen while the player is on a map. The 16:9
 * picture shows the date and the Gil on a strip and a button with the clan's symbol; L3, J or a click brings the whole
 * sheet in from the right. It only shows: it reads the finished DS upper screen and never touches the game.
 *
 * On the area map the strip stands on the location panel. It is there while
 *   - the renderer reports the panel for the picture on screen (dev_geometry_area_panel_top),
 *   - the game's memory holds the area map (viewer_page_memory::area_map) and
 *   - the upper screen is the clan sheet.
 * The game takes the panel away for the Main Menu, the System menu and story lines on the map, so the strip leaves with
 * it. Under the town menu (Pub / Shop) the panel stays.
 *
 * On the big world map there is no panel: the same strip hangs under the game's X Main Menu tag. The proof is that tag
 * on the DS lower screen and the world map in the game's memory (viewer_page_memory::world_map). While one map turns
 * into the other, strip and button leave the one place and then come in at the other. For a walk on the area map the
 * panel leaves in the same way, so its first pictures do not tell which of the two it will be. */
#include <algorithm>
#include <cstdint>
#include <vector>
#include "dev_card_hint.hpp"
#include "dev_video_resume.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_clan_page_draw.hpp"
#include "dev_window_clan_page_keys.hpp"
#include "dev_window_game_fade.hpp"

namespace viewer_clan_page {

constexpr unsigned slide_frames = viewer_hud::law_slide_frames;

// How far to the right of its place a part stands: fully outside at step 0, in its place at slide_frames.
inline int slide_offset(int home_x, unsigned step) {
    return -viewer_hud::law_slide_y(0, width - home_x, 0, step);
}

// What a click hits: a part that turns the page on or off, one that only keeps the click from the game, or nothing.
enum class Hit { none, toggle, block };

struct Input {
    bool allowed = false;   // the widescreen view, and no other card or menu owns the picture
    int panel_top = -1;     // the DS row of the location panel in this picture, -1: none
    int light = light_full; // of the lower screen
    const uint32_t* upper = nullptr;
    DrawData data{};
    Spot spot = Spot::none; // the page in this picture, if it is not the area map with its panel
};

class State {
public:
    bool open = false; // the player's switch, not the law card's
    // Steps of the slide: strip and button, and the page.
    unsigned shown = 0;
    unsigned page = 0;
    Canvas canvas;
    static constexpr unsigned hold_frames = 3; // pictures without the sheet before strip and button leave
    static constexpr unsigned leave_step = 2;  // twice as fast: the game's menu or speaker comes in there

    bool visible() const { return shown > 0; }

    Spot spot() const { return spot_; }

    void reset() {
        open = false;
        shown = page = 0;
        place_ = {};
        strip_ = {};
        spot_ = Spot::none;
        panel_ = height;
        light_ = light_full;
        missing_ = 0;
        sheet_.clear();
        canvas.clear();
    }

    // Only while the map's strip is there. The page turns around wherever it is.
    bool toggle() {
        if (!visible() || leaving_) {
            return false;
        }
        open = !open;
        return true;
    }

    // The open page takes the buttons and the clicks (KeyGuard). On its way out, during a fade and before its first
    // picture the game has them.
    bool blocks() const { return open && page && !leaving_ && light_ == light_full; }

    void update(const Input& in, uint64_t frame = 0) {
        const uint32_t restored = video_resume::map_strip.take(frame);
        const Spot spot = in.panel_top >= 0 ? Spot::area : in.spot;
        // On another page strip and button first leave their old place.
        const bool is_here = in.allowed && spot != Spot::none && (!shown || spot == spot_);
        const bool has_sheet = in.upper && viewer_hud::clan_upper(in.upper);
        const bool is_full_light = in.light == light_full;
        if (is_here && has_sheet && is_full_light) {
            sheet_.assign(in.upper, in.upper + 256 * 192);
            missing_ = 0;
        } else {
            ++missing_;
        }
        // During the game's fade the last sheet in full colour stays and darkens with the map. A sheet that is gone at
        // full light leaves.
        const bool stays = is_here && !sheet_.empty() && (!is_full_light || missing_ <= hold_frames);
        if (!stays && must_vanish(in, is_here, has_sheet)) {
            if (visible() || !sheet_.empty()) {
                reset();
            }
            return;
        }
        leaving_ = !stays;
        if (is_here) {
            spot_ = spot;
            place_ = place_of(spot, in.panel_top);
            panel_ = spot == Spot::area ? panel_row(in.panel_top) : height;
        }
        light_ = in.light;
        const uint32_t saved_strip = strip_in_saved_state(spot);
        if (stays && !shown && saved_strip && restored == saved_strip) {
            shown = slide_frames;
        }
        move();
        if (!shown) {
            reset();
            return;
        }
        const bool is_at_rest = stays && shown == slide_frames && !open && !page && is_full_light;
        if (frame && saved_strip && is_at_rest) {
            video_resume::map_strip.remember(saved_strip, frame);
        }
        draw(in.data);
    }

    // On most pages the open page hides the button. On the big world map it stands a little farther out than the page,
    // so there it slides away while the page comes in, and back again after it.
    Rect button_place() const {
        Rect button = button_at(place_);
        const bool is_under_page =
            button.x + button.w <= page_rect.x + page_rect.w && button.y + button.h <= page_rect.y + page_rect.h;
        button.x += slide_offset(button.x, is_under_page ? shown : shown - std::min(shown, page));
        return button;
    }

    Rect page_place() const {
        Rect rect = page_rect;
        rect.x += slide_offset(rect.x, page);
        return rect;
    }

    // A click on a picture of view_w x view_h. Page and button take it. The strip leaves it to the area map under it,
    // but not to the world map, where the sea under it would take it for a region.
    Hit hit(int view_w, int view_h, int view_x, int view_y) const {
        if (!visible() || view_w <= 0 || view_h <= 0 || view_x < 0 || view_y < 0 || view_x >= view_w ||
            view_y >= view_h) {
            return Hit::none;
        }
        const int x = static_cast<int>(int64_t(view_x) * width / view_w);
        const int y = static_cast<int>(int64_t(view_y) * height / view_h);
        if (page && page_place().contains(x, y)) {
            return Hit::toggle;
        }
        if (blocks()) {
            return Hit::block;
        }
        Rect strip = strip_;
        strip.x += slide_offset(strip.x, shown);
        if (spot_ == Spot::world && strip.w && strip.contains(x, y)) {
            return Hit::block;
        }
        const Rect button = button_place();
        if (!button.w || !button.contains(x, y)) {
            return Hit::none;
        }
        return leaving_ ? Hit::block : Hit::toggle;
    }

private:
    Place place_;
    Rect strip_{}; // as drawn, without the slide
    Spot spot_ = Spot::none;
    int panel_ = height; // the card row in which the location panel begins
    int light_ = light_full;
    unsigned missing_ = 0; // pictures since the last sheet
    bool leaving_ = false;
    std::vector<uint32_t> sheet_; // the last DS clan sheet in full colour
    Canvas layer_;

    // Another scene, menu or card: nothing of the map's may stay over it, not even on its way out. If the scene goes
    // dark right after the map has left, the page finishes its way out and darkens with it.
    bool must_vanish(const Input& in, bool is_here, bool has_sheet) const {
        if (sheet_.empty() || !in.allowed) {
            return true;
        }
        const bool goes_dark = !is_here && in.light > 0 && in.light <= light_ && in.light < light_full;
        return !goes_dark && (in.light != light_full || (!is_here && !has_sheet));
    }

    // The name that a saved state has for strip and button of this page, 0 where neither is shown.
    static uint32_t strip_in_saved_state(Spot spot) {
        switch (spot) {
        case Spot::area:
            return video_resume::area_strip;
        case Spot::world:
            return video_resume::world_strip;
        case Spot::menu:
            return video_resume::menu_button;
        case Spot::world_menu:
            return video_resume::world_menu_button;
        default:
            return 0;
        }
    }

    void move() {
        if (leaving_) {
            open = false;
            shown -= std::min(shown, leave_step);
            page -= std::min(page, leave_step);
            return;
        }
        shown = std::min(shown + 1, slide_frames);
        if (open) {
            page = std::min(page + 1, slide_frames);
        } else if (page) {
            --page;
        }
    }

    void draw(const DrawData& data) {
        const uint32_t* sheet = sheet_.data();
        canvas.assign(canvas_size, clear);
        // A page in its place has taken the button's room. The strip stays, under the lower part of the page.
        if (page < slide_frames) {
            begin_layer();
            const Rect home = button_at(place_);
            draw_button(sheet, layer_, home);
            draw_key_hint(home);
            lay(button_place().x - home.x);
        }
        const Strip strip = strip_layout(sheet, place_);
        strip_ = strip.box;
        if (strip.box.w) {
            begin_layer();
            draw_strip(sheet, layer_, strip, panel_);
            lay(slide_offset(strip.box.x, shown));
        }
        if (page) {
            begin_layer();
            draw_page(sheet, layer_, data);
            lay(slide_offset(page_rect.x, page));
        }
    }

    // The key on the button, while the button rests on a map.
    void draw_key_hint(const Rect& button) {
        const bool is_at_rest = shown == slide_frames && !leaving_ && !open && !page && light_ == light_full;
        if (!is_map(spot_) || !button.w || !is_at_rest) {
            return;
        }
        const Rect box = viewer_card_hint::map_box(button, spot_ == Spot::world);
        viewer_card_hint::draw(viewer_card_hint::Action::clan, box, [&](Rect cell, uint32_t colour) {
            viewer_clan::band(layer_, cell.x, cell.y, cell.w, cell.h, colour);
        });
    }

    static constexpr size_t canvas_size = static_cast<size_t>(width) * height;

    void begin_layer() { layer_.assign(canvas_size, clear); }

    // Puts the layer on the canvas, moved to the right and in the game's light.
    void lay(int offset) {
        for (int y = 0; y < height; ++y) {
            const uint32_t* from = layer_.data() + static_cast<size_t>(y) * width;
            uint32_t* to = canvas.data() + static_cast<size_t>(y) * width;
            for (int x = std::max(0, -offset); x < width && x + offset < width; ++x) {
                if (from[x] != clear) {
                    to[x + offset] = lit(from[x] & 0xffffffu, light_);
                }
            }
        }
    }
};

} // namespace viewer_clan_page
