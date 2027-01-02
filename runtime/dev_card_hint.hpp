// L3 and a short action on a gold plate, beside the button that it presses: the clan's on the maps, the Judge's in a
// battle. It is the name on a controller for every player; J on the keyboard does the same (docs/CONTROLS.md).
// Drawn on the button's pixel grid. Only the button takes a click.
#pragma once

#include "dev_game_words.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_shop.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace viewer_card_hint {
using viewer_layout::Rect;
enum class Action { clan, judge, close };

// The two words of the battle's hint. "Clan" is the same word in every language of the game.
struct Words {
    const char* judge = "Judge";
    const char* close = "Close";
};

// In the player's language, with the clan page's own word for Close.
inline Words words_of(const viewer_words::Store& store) {
    return {store[viewer_words::judge], store.say(viewer_words::back, "Close")};
}

constexpr int plate_height = 13;
constexpr int gap = 2;
constexpr int stick_width = 23;
constexpr uint32_t border = 0x652c0c;
constexpr uint32_t highlight = 0xffcf55;
constexpr uint32_t amber = 0xe7a634;
constexpr uint32_t cream = 0xffffef;
constexpr uint32_t ink = 0x382818;

inline int plate_width(Action action, const Words& words = {}) {
    // Keep the same battle footprint when Judge changes to Close.
    constexpr int margins = 4;
    static const int clan_width = viewer_shop::text_w("Clan");
    const int battle_width = std::max(viewer_shop::text_w(words.judge), viewer_shop::text_w(words.close));
    return margins + stick_width + (action == Action::clan ? clan_width : battle_width);
}

inline Rect map_box(Rect button, bool world) {
    const int width = plate_width(Action::clan);
    if (button.w < width || button.h < plate_height) return {};
    // A world map marker can stand immediately to the left of the crest.
    if (world) return {button.x + (button.w - width) / 2, button.y - gap - plate_height, width, plate_height};
    return {button.x - gap - width, button.y + (button.h - plate_height) / 2, width, plate_height};
}

inline bool overlaps(Rect first, Rect other) {
    return other.w > 0 && other.h > 0 && first.x < other.x + other.w && other.x < first.x + first.w &&
           first.y < other.y + other.h && other.y < first.y + first.h;
}

inline Rect battle_box(const viewer_hud::Plan& hud, const Words& words = {}) {
    const Rect helm = hud.helm;
    if (helm.h < plate_height || helm.w <= 0 || hud.law_tab.w > 0) return {};
    const int width = viewer_hud::ds_to_px(hud, plate_width(Action::judge, words));
    const int height = viewer_hud::ds_to_px(hud, plate_height);
    const int right = helm.x - viewer_hud::ds_to_px(hud, gap);
    // Ability banners start below this row. Leave the left half to the height and turn order.
    const Rect plate{right - width, helm.y, width, height};
    if (height < plate_height || plate.x < hud.anchor.x + hud.anchor.w / 2) return {};
    for (const Rect box : {hud.queue_area, hud.panels[0], hud.panels[1], hud.law_home}) {
        if (overlaps(plate, box)) return {};
    }
    return plate;
}

inline bool has_battle_hint(bool open, unsigned slide, bool automatic, bool covered) {
    // An automatic announcement has no manual toggle to close.
    if (automatic || covered) return false;
    return open ? slide == viewer_hud::law_slide_frames : slide == 0;
}

// Use the same lettering as the shop. Join consecutive pixels in a row so
// each horizontal stroke needs only one draw call.
template<class Paint>
void word(const Paint& paint, int left, const char* text) {
    for (; *text; ++text) {
        const auto* glyph = viewer_shop::glyph(*text);
        if (!glyph) return;
        for (int y = 0; y < viewer_shop::glyph_rows && glyph->row[y]; ++y) {
            const char* row = glyph->row[y];
            for (int x = 0; row[x];) {
                const int start = x;
                while (row[x] == '#') ++x;
                if (x > start) paint(left + start, y + 3, x - start, 1, ink);
                else ++x;
            }
        }
        left += viewer_shop::glyph_w(glyph) + 1;
    }
}

// The nested bands share a rounded silhouette at the ends.
template<class Paint>
void capsule(const Paint& paint, int left, int top, int width, int height, uint32_t colour) {
    constexpr int corner_rows = 3;
    for (int row = 0; row < corner_rows; ++row) {
        const int inset = corner_rows - row + (row == 0 ? 1 : 0);
        paint(left + inset, top + row, width - 2 * inset, 1, colour);
        paint(left + inset, top + height - row - 1, width - 2 * inset, 1, colour);
    }
    paint(left, top + corner_rows, width, height - 2 * corner_rows, colour);
}

// The left stick, pressed: a downward arrow above it, and its name on a controller.
template<class Paint>
void stick_click(const Paint& paint) {
    capsule(paint, 0, 0, stick_width, plate_height, ink);
    capsule(paint, 1, 1, stick_width - 2, plate_height - 2, cream);
    paint(4, 3, 3, 1, border);
    paint(5, 4, 1, 1, border);
    paint(3, 6, 5, 1, ink);
    paint(4, 7, 3, 1, ink);
    paint(3, 8, 5, 1, ink);
    word(paint, 9, "L3");
}

template<class Fill>
void draw(Action action, Rect box, Fill fill, const Words& words = {}) {
    if (box.w <= 0 || box.h <= 0) return;
    const int whole_width = plate_width(action, words);
    const auto paint = [&](int x, int y, int w, int h, uint32_t colour) {
        const int left = x * box.w / whole_width;
        const int top = y * box.h / plate_height;
        const int right = (x + w) * box.w / whole_width;
        const int bottom = (y + h) * box.h / plate_height;
        fill(Rect{box.x + left, box.y + top, right - left, bottom - top}, colour);
    };
    capsule(paint, 0, 0, whole_width, plate_height, border);
    capsule(paint, 1, 1, whole_width - 2, plate_height - 2, highlight);
    capsule(paint, 2, 2, whole_width - 4, plate_height - 4, amber);
    stick_click(paint);
    const char* label = action == Action::clan ? "Clan" : action == Action::judge ? words.judge : words.close;
    word(paint, stick_width + 2, label);
}

inline Action battle_action(bool is_card_open) { return is_card_open ? Action::close : Action::judge; }

template<class Window>
bool is_battle_hint_due(const Window& window, bool covered) {
    const bool automatic = window.hud.law_auto > 0 || window.law_cards.popup.left > 0;
    return has_battle_hint(window.law_open, window.law_slide, automatic, covered);
}
} // namespace viewer_card_hint
