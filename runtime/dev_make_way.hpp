#pragma once
// In a battle the game's own windows come before what we add from the DS's upper screen: the turn queue, the label of the
// unit under it, the Judge button and its card. On the DS they never met, because they were on two screens. In the 16:9
// picture the Help of the command menu opened under the label, and the ends of its words were covered.
//
// A part of ours that such a window touches goes completely while the window opens, and comes back when the window has
// shrunk away from it. The band with the name of an attack is no such window: it lets the picture shine through, and
// its words stand in the middle, where nothing of ours is.
#include "dev_card_hint.hpp"
#include "dev_config_opening.hpp"
#include "dev_judge_card_menus.hpp"
#include "dev_message_windows.hpp"
#include "dev_window_hud.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace viewer_make_way {

using viewer_layout::Rect;

enum Part { turn_queue, unit_label, judge_button, law_card, judge_hint, part_count };
using Places = std::array<Rect, part_count>; // in window pixels; an empty one is not shown

constexpr int fade_pictures = 4;  // a window takes six to open; ours is gone before it gets there
constexpr int size_step = 768;    // of a window in each picture, while it opens and closes

struct GameWindow {
    Rect place; // in window pixels: of the whole window, or while it closes as large as the picture still shows it
};

inline bool touches(const Rect& one, const Rect& other) {
    const bool shares_columns = one.x < other.x + other.w && other.x < one.x + one.w;
    const bool shares_rows = one.y < other.y + other.h && other.y < one.y + one.h;
    return one.w > 0 && other.w > 0 && shares_columns && shares_rows;
}

// Columns and rows of the DS screen, which is the middle of the wide picture.
inline Rect in_picture(const viewer_hud::Plan& plan, int left, int top, int columns, int rows) {
    const Rect& screen = plan.base.main;
    const int x = screen.x + viewer_hud::ds_to_px(plan, left);
    const int y = screen.y + viewer_hud::ds_to_px(plan, top);
    return {x, y, viewer_hud::ds_to_px(plan, columns), viewer_hud::ds_to_px(plan, rows)};
}

// The wide picture moves a window at one of the DS screen's edges to its own edge, with all its pieces.
inline int moved_by(const viewer_clan::Rect& box, const viewer_hud::UiLayout& moved) {
    for (int k = 0; moved.valid && k < moved.n; ++k) {
        const viewer_hud::UiGroup& group = moved.g[static_cast<size_t>(k)];
        const int columns = std::min(group.x1 + 1, box.x + box.w) - std::max(group.x0, box.x);
        const int rows = std::min(group.y1 + 1, box.y + box.h) - std::max(group.y0, box.y);
        const bool is_most_of_it = columns > 0 && rows > 0 && 2 * columns * rows >= box.w * box.h;
        if (!group.scene && is_most_of_it) {
            return group.dx;
        }
    }
    return 0;
}

// A window grows from its centre and shrinks to it.
inline viewer_clan::Rect part_of_size(const viewer_clan::Rect& box, int size) {
    const int columns = box.w * size / viewer_prompt::full;
    const int rows = box.h * size / viewer_prompt::full;
    return {box.x + (box.w - columns) / 2, box.y + (box.h - rows) / 2, columns, rows};
}

// The list is one picture ahead of what is seen.
inline viewer_clan::Rect shown_part(const viewer_message_windows::MessageWindow& window) {
    if (window.phase == viewer_message_windows::phase_opening) {
        return window.box;
    }
    return part_of_size(window.box, std::min(window.size + size_step, viewer_prompt::full));
}

inline std::vector<GameWindow> find_windows(const viewer_shop::Ram& memory, const viewer_hud::UiLayout& moved,
                                            const viewer_hud::Plan& plan) {
    std::vector<GameWindow> result;
    for (const auto& window : viewer_message_windows::read_windows_in_sight(memory)) {
        const viewer_clan::Rect box = shown_part(window);
        result.push_back({in_picture(plan, box.x + moved_by(window.box, moved), box.y, box.w, box.h)});
    }
    // The settings of Config are a menu and not a message, so they are not in that list. In Spanish their box is so wide
    // that it reaches the turn number beside the label. A menu does not say whether it opens or closes: it counts whole
    // for as long as any of it is there.
    const viewer_config_opening::Boxes config = viewer_config_opening::find_boxes(memory);
    if (config.settings_scale > 0) {
        const viewer_clan::Rect& box = config.settings;
        result.push_back({in_picture(plan, box.x + moved_by(box, moved), box.y, box.w, box.h)});
    }
    return result;
}

// `plan`: as long as the queue is shown, its first panel is the label under it. `words`: of the Judge button's hint.
inline Places places_of_ours(const viewer_hud::Plan& plan, const viewer_card_hint::Words& words = {}) {
    return {plan.queue_area, plan.queue ? plan.panels[0] : Rect{}, plan.helm, plan.law_home,
            viewer_card_hint::battle_box(plan, words)};
}

// The hint beside the Judge button. It goes for a window of the game, and while the Judge card slides: first the old
// words fade out, then the new ones in.
class HintFade {
public:
    // Once for each picture of the game. `is_due`: the hint may stand there now, and says `wanted`.
    void step(bool is_due, viewer_card_hint::Action wanted) {
        if (pictures_shown_ == 0) {
            action_ = wanted;
        }
        const bool is_coming = is_due && action_ == wanted;
        pictures_shown_ = std::clamp(pictures_shown_ + (is_coming ? 1 : -1), 0, fade_pictures);
    }

    int opacity() const { return 255 * pictures_shown_ / fade_pictures; }
    viewer_card_hint::Action action() const { return action_; }

private:
    int pictures_shown_ = fade_pictures;
    viewer_card_hint::Action action_ = viewer_card_hint::Action::judge;
};

class MakeWay {
public:
    HintFade hint;
    viewer_judge_card::MenuWatch menus; // the Judge card goes away when the player goes on in one

    // `plan`: before leave_out_what_is_gone(). Once for each picture of the game.
    void step(const Places& ours, const std::vector<GameWindow>& windows) {
        for (size_t part = 0; part < ours.size(); ++part) {
            is_covered_[part] = std::any_of(windows.begin(), windows.end(), [&](const GameWindow& window) {
                return touches(ours[part], window.place);
            });
        }
        // The hint names a key that opens the Judge card. While a window stands in the card's place, it does nothing.
        is_covered_[judge_hint] = is_covered_[judge_hint] || is_covered_[law_card] || is_covered_[judge_button];
        for (size_t part = 0; part < ours.size(); ++part) {
            pictures_away_[part] = std::clamp(pictures_away_[part] + (is_covered_[part] ? 1 : -1), 0, fade_pictures);
        }
        // The label hangs on the queue and never stands alone.
        pictures_away_[unit_label] = std::max(pictures_away_[unit_label], pictures_away_[turn_queue]);
    }

    // 255: there; 0: gone.
    int opacity(Part part) const { return 255 - 255 * pictures_away_[part] / fade_pictures; }
    bool is_gone(Part part) const { return opacity(part) == 0; }
    bool is_covered(Part part) const { return is_covered_[part]; }

    // What is gone takes no click either. The Judge card slides away by itself (viewer_law_cards).
    void leave_out_what_is_gone(viewer_hud::Plan& plan) const {
        if (is_gone(turn_queue)) {
            plan.queue = false;
            plan.queue_area = {};
        }
        if (is_gone(unit_label)) {
            plan.panels[0] = {};
        }
        if (is_gone(judge_button)) {
            plan.helm = {};
        }
    }

    // What is on its way out or in is drawn whole first. Then the map is laid over it: calls lay_map(where, opacity).
    // The Judge card slides instead, through the place of the hint too. So the hint fades where it is drawn, under the
    // card.
    template <class LayMap> void fade(const viewer_hud::Plan& plan, LayMap lay_map) const {
        const Places ours = places_of_ours(plan);
        const int tip = viewer_hud::ds_to_px(plan, 3); // of the label's bubble, above its first row
        for (const Part part : {turn_queue, unit_label, judge_button}) {
            Rect place = ours[part];
            if (part == unit_label) {
                place.y -= tip;
                place.h += tip;
            }
            if (place.w > 0 && opacity(part) > 0 && opacity(part) < 255) {
                lay_map(place, 255 - opacity(part));
            }
        }
    }

private:
    std::array<int, part_count> pictures_away_{};
    std::array<bool, part_count> is_covered_{};
};

} // namespace viewer_make_way
