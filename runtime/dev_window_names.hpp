#pragma once
/* The name label under the turn queue: level and job of the unit in the ring of the DS upper screen, the orange status
 * under it, the L / R badges and the unit's place in the turn order. While the player looks at another unit (L / R,
 * aiming), the queue follows: that unit gets a second marker in the bubble's colour, and from the fifth place on the
 * small figures scroll, as the DS strip does.
 *
 *      _ACTOR_ u2 u3 u4____        the queue and its lip (dev_window_hud.hpp)
 *   [L] | Lv.03 Warrior | [R] 02   row 39
 *       | 01/01 HP Critical |
 *
 * It only shows: words, badges and figures come from the live upper screen (dev_window_strip.hpp). Both windows
 * (Windows and SDL) use it. It takes no touch, because the upper screen never did. */
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>
#include "dev_video_resume.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_place_digits.hpp"
#include "dev_window_queue_figures.hpp"
#include "dev_window_roster_canvas.hpp"
#include "dev_window_roster_figures.hpp"
#include "dev_window_status_counter.hpp"
#include "dev_window_strip.hpp"

namespace viewer_names {

using viewer_roster::Canvas;
using viewer_roster::is_in_ring;
using viewer_strip::Bits;
using viewer_strip::Tab;
// All in card pixels (384 x 216).
constexpr int label_x = 2;
constexpr int label_y = 39;
constexpr int label_h = 17; // of one row
constexpr int label_rows = 2 * label_h + 1;
constexpr viewer_layout::Rect label_part{0, label_y - 3, viewer_roster::grid_w / 2, label_rows + 4};
constexpr int badge_gap = 3; // between a badge and the bubble

constexpr int steps = 10;         // pictures in which the queue moves on by one place, as long as the DS strip takes
constexpr int arrival_frames = 6; // pictures in which the last figure fades in at a turn's end

inline int tab_width(const Tab& tab) {
    const int icon = tab.icon.empty() ? 0 : 3 + tab.icon.w;
    return 4 + tab.level.w + icon + 5 + tab.job.w + 4;
}

// The point at the upper edge that stands under a marker.
inline void draw_tail(Canvas& canvas, const Tab& tab, int x, int y) {
    for (int i = 0; i < 3; ++i) {
        canvas.rect(x - i, y - 2 + i, 2 * i + 1, 1, tab.fill);
        canvas.put(x - i - 1, y - 2 + i, tab.line);
        canvas.put(x + i + 1, y - 2 + i, tab.line);
    }
    canvas.put(x, y - 3, tab.line);
}

// One row: level, picture (if there is one), job. `tail` is the column of its point, or -1.
inline void draw_tab(Canvas& canvas, const Tab& tab, int x, int y, int tail, int least_width = 0) {
    const int width = std::max(least_width, tab_width(tab));
    canvas.rect(x + 1, y, width - 2, 1, tab.line);
    canvas.rect(x, y + 1, width, label_h - 2, tab.line);
    canvas.rect(x + 1, y + label_h - 1, width - 2, 1, tab.line);
    canvas.rect(x + 1, y + 1, width - 2, label_h - 3, tab.fill);
    if (tail >= 0) {
        draw_tail(canvas, tab, std::clamp(tail, x + 4, x + width - 5), y);
    }
    int column = x + 4;
    canvas.bits(tab.level, column, y + 3);
    column += tab.level.w;
    if (!tab.icon.empty()) {
        column += 3;
        canvas.bits(tab.icon, column, y + (label_h - tab.icon.h) / 2);
        column += tab.icon.w;
    }
    // The job keeps the height it has in the DS bubble, whose words begin in row 105.
    const int job_row = std::clamp(tab.job.y - 105, 0, std::max(0, label_h - 3 - tab.job.h));
    canvas.bits(tab.job, column + 5, y + 1 + job_row);
}

// A position in the row of figures: a place in the turn order, and the steps already gone towards the next one.
struct Position {
    int place = 1;
    int part = 0;

    bool operator==(const Position&) const = default;
};

// The places whose figures are known (1 is the acting unit), in order. A jump to a far unit runs over these alone,
// never over a hole.
struct Tape {
    std::vector<int> places;

    int steps_to(Position position) const {
        const auto found = std::lower_bound(places.begin(), places.end(), position.place);
        const int last = static_cast<int>(places.size()) - 1;
        const int index = std::min(static_cast<int>(found - places.begin()), last);
        return index * steps + (index < last ? position.part : 0);
    }

    Position after(int count) const { return {places[static_cast<size_t>(count / steps)], count % steps}; }
};

struct Names {
    // What the DS shows for the unit in the ring.
    Tab name;
    Tab status;
    Bits badge_l;
    Bits badge_r;
    int place = 1; // in the turn order, 1 is the acting unit
    PlaceDigits::Number place_number; // the same as the label shows it
    uint32_t place_colour = viewer_strip::k_number;

    std::map<int, viewer_hud::Sprite> figures; // the small figures by place, as the queue draws them

    // An L or R badge. It comes out from the edge (L) or from behind the bubble (R) and goes back the same way. The
    // room beside the bubble opens in the bubble's steps, so words and number are never pushed aside in one picture.
    struct Key {
        Bits picture;        // of the last badge seen
        int open = 0;        // the columns that the badge and its gap take now
        int missing_for = 0; // pictures
    };

    Key key_l;
    Key key_r;

    void reset() {
        const PlaceDigits known_digits = digits;
        const StatusCounter known_counter = status_counter;
        *this = Names{};
        digits = known_digits;
        status_counter = known_counter;
    }

    const Tab& words() const { return is_name_held ? held_name : name; }

    const Tab& below() const { return is_name_held ? held_status : status; }

    // Not at a turn's end, where the old name stays for some pictures while the DS has the next one already.
    bool names_ds_unit() const { return visible() && !is_name_held; }

    bool visible() const { return (is_name_held || (name.shown && !is_name_waiting)) && !is_marker_away; }

    // The width of the bubble with level and job.
    int bubble() const { return std::max(bubble_width, tab_width(words())); }

    // The first column behind the label, with the place number.
    int label_right() const { return bubble_left() + bubble() + badge_gap + key_r.open + (place > 0 ? 16 : 0); }

    // Remembers for a saved state whether this picture shows the acting unit at rest.
    void record_turn(uint64_t frame, const viewer_hud::Tracker& hud) {
        const bool shows_actor =
            is_actor_view(hud) && strip.ok && is_unit_in_ring && place == 1 && !is_queue_ours && !slide_frame;
        // The queue can be one pose behind the upper screen. We only trust it if the picture before showed the acting
        // unit too, and if its strip is exactly the one that the visible figures come from.
        const bool follows_actor = last_actor_frame && frame == last_actor_frame + 1;
        const bool is_queue_current = hud.queue.count > 0 && hud.queue.key == last_strip_key;
        const bool is_settled =
            shows_actor && follows_actor && is_queue_current && is_resting && visible() && !is_name_held;
        video_resume::turn_strip.settled_frame = is_settled ? frame : 0;
        last_actor_frame = shows_actor ? frame : 0;
        last_strip_key = hud.strip;
    }

    // Brings the queue back that a saved state has kept. It must run before the window matches its better pictures of
    // the units with the queue.
    bool restore_turn(uint64_t frame, const uint32_t* upper, viewer_hud::Tracker& hud) {
        const auto pose = video_resume::turn_strip.take(frame, upper, viewer_strip::art_y0);
        if (pose.empty() || !is_actor_view(hud)) {
            return false;
        }
        // Not directly into hud.queue: if it fails, the new key would stand on the old figures.
        viewer_hud::Queue queue;
        if (!viewer_hud::snapshot(pose.data(), queue, viewer_hud::strip_key(pose.data()))) {
            return false;
        }
        hud.queue = std::move(queue);
        ++hud.version;
        reset();
        read(pose.data());
        is_name_waiting = !name.shown; // this pose was already on the screen, and its name with it
        last_rows.assign(pose.begin() + viewer_strip::art_y0 * viewer_strip::screen_w, pose.end());
        return true;
    }

    // Figures and words stay when Unit Info opens. After loading a state the badges belong to another moment.
    void align_badges_after_load() {
        are_badges_restored = true;
        last_actor_frame = 0;
    }

    // Where the label covers a picture of width x height. Nothing under it takes a touch, and the Judge card stands
    // below it.
    viewer_layout::Rect cover(int width, int height) const {
        if (!visible()) {
            return {};
        }
        const viewer_layout::Rect view = viewer_layout::fit_aspect(0, 0, width, height, 16, 9);
        const int rows = below().shown ? label_rows : label_h;
        const int right = std::max(label_right(), below().shown ? bubble_left() + tab_width(below()) : 0);
        const int top = view.y + label_y * view.h / viewer_roster::grid_h;
        const int bottom = view.y + (label_y + rows) * view.h / viewer_roster::grid_h;
        return {view.x, top, right * view.w / viewer_roster::grid_w, bottom - top};
    }

    // The Judge card opens below the label if the two would meet.
    static void make_room(viewer_hud::Plan& plan) {
        const viewer_layout::Rect& label = plan.panels[0];
        for (viewer_layout::Rect* card : {&plan.law_home, &plan.law}) {
            if (label.w > 0 && card->w > 0 && card->x < label.x + label.w && label.x < card->x + card->w &&
                card->y < label.y + label.h && label.y < card->y + card->h) {
                card->y = label.y + label.h + viewer_hud::ds_to_px(plan, 2);
            }
        }
    }

    // A figure that touches its neighbour or the edge of the DS screen is shown as it was seen standing free.
    void mend(viewer_hud::Sprite& figure) {
        if (figure.empty()) {
            return;
        }
        if (!figure.whole) {
            if (const viewer_hud::Sprite* known = free_figures.find_under(figure)) {
                figure = add_status_picture(*known, figure);
            }
            return;
        }
        if (const viewer_hud::Sprite* known = free_figures.find_same(figure)) {
            figure = *known;
            return;
        }
        free_figures.add(figure);
        for (auto& [at_place, other] : figures) {
            if (!other.whole && &other != &figure) {
                mend(other);
                is_queue_outdated = true;
            }
        }
    }

    // Call it after Tracker::update(). `is_battle_page`: a battle in 16:9. `is_placing`: units are still being placed,
    // also while the strip leaves after "Begin Battle". That strip is no turn order.
    void update(const uint32_t* upper, viewer_hud::Tracker& hud, bool is_battle_page, bool is_placing) {
        if (is_battle_page && is_placing) {
            if (hud.queue.count > 0) {
                hud.queue = viewer_hud::Queue{};
                ++hud.version;
            }
            is_queue_ours = false;
            is_battle_page = false;
        }
        if (is_placing && upper) {
            learn_while_placing(upper);
        }
        // Unit Info lies over the battle, and no turn passes there. The words wait for the way back, where the DS
        // brings the whole page out of the dark at once.
        const bool is_info_over_battle = upper && hud.page == viewer_hud::Page::info && hud.battle_open;
        if (!is_battle_page && is_info_over_battle && (name.shown || is_queue_ours)) {
            if (slide_frame > 0) {
                end_slide(hud);
            }
            return;
        }
        if (!is_battle_page || !upper) {
            if (name.shown || is_queue_ours || !figures.empty()) {
                release_queue(hud);
                reset();
            }
            return;
        }
        // The strip goes dark. Name and queue stay as they are and go dark with it. A slide goes on with what is known.
        if (hud.fading || hud.leaving > 0) {
            if (slide_frame > 0) {
                show_slide(hud);
            }
            return;
        }
        read_if_changed(upper);
        follow(hud);
        widen();
    }

    // `marker_x`: where the marker over the label stands, in card pixels.
    const Canvas& draw(int marker_x) {
        std::fill(canvas.px.begin(), canvas.px.end(), viewer_roster::clear);
        if (!visible()) {
            return canvas;
        }
        const int left = bubble_left();
        const int right = left + bubble() + badge_gap + key_r.open;
        // The badges first: the bubble lies over them.
        draw_key(key_l, left);
        draw_key(key_r, right);
        if (below().shown) {
            draw_tab(canvas, below(), left, label_y + label_h + 1, -1);
        }
        draw_tab(canvas, words(), left, label_y, marker_x, bubble());
        PlaceDigits::draw(canvas, right, label_y + 4, place_number, place_colour);
        return canvas;
    }

private:
    // ---- what is known ----
    viewer_strip::Strip strip;
    std::vector<uint32_t> last_rows; // the strip's rows in the picture before
    std::vector<int> last_centers;   // of the figures in the picture before
    PlaceDigits digits;
    StatusCounter status_counter;
    FreeFigures free_figures;
    viewer_hud::Sprite actor;
    std::array<uint32_t, 3> tone{}; // the name bubble's outline, fill and shade, for the second marker
    bool is_unit_in_ring = false;   // at its full size
    bool is_resting = false;        // and nothing on the strip moves

    // While units are placed: how many marks there are, and for how many pictures.
    int marks_while_placing = -1;
    int marks_unchanged_for = 0;

    // ---- the queue that follows the look at other units ----
    Position scroll{2, 0}; // the first small figure
    Position marker;
    int scroll_pace = 0; // steps in the last picture, below 0 towards the acting unit
    int marker_pace = 0;
    bool is_marker_away = false;    // a whole place or more from the named unit: no name under another one
    bool is_queue_ours = false;     // hud.queue holds figures that this code put there
    bool is_queue_outdated = false; // and it needs new ones
    uint64_t our_key = 0;           // of the queue we made last
    uint64_t taken_key = 0;         // of the acting unit's own queue that we took last

    // ---- the next turn ----
    // The DS strip slides one place on, three pixels a picture, then its new unit grows in the ring. The queue slides
    // in the same pictures. All figures but the last one are known, and that one fades in once the strip has it whole.
    int slide_frame = 0;             // counts from 1, 0 without a slide
    int arrival_frame = 0;           // the same for the last figure
    bool has_missed_slide = false;   // the strip has slid without us: we follow when the new figures are known
    viewer_hud::Sprite last_actor;   // the unit whose turn is over
    viewer_hud::Sprite called_small; // the new acting unit's small figure

    // The DS writes the next name into its bubble in the first picture of the slide, while the bubble is still over the
    // unit that leaves. Here the old words stay until the new figure is the clearer one of the two, so no name stands
    // under another unit.
    static constexpr int new_name_frame = 5; // the picture of the slide in which the words change
    bool is_name_waiting = true;             // the name is known, but its figure is not in the queue yet
    bool is_name_held = false;
    Tab held_name;
    Tab held_status;

    // The bubble grows and shrinks in steps, and it is never too small for its words. 0 while it is not shown.
    int bubble_width = 0;
    int wanted_width = 0;
    bool are_badges_restored = false;

    // For record_turn.
    uint64_t last_actor_frame = 0;
    uint64_t last_strip_key = 0;

    Canvas canvas;

    // ---- the label --------------------------------------------------------------------------------------------------
    int bubble_left() const { return label_x + key_l.open; }

    // `right` is the column behind the badge's gap.
    void draw_key(const Key& key, int right) {
        if (key.open > 0) {
            canvas.bits(key.picture, right - badge_gap - key.picture.w, label_y + (label_h - key.picture.h) / 2);
        }
    }

    static constexpr int columns_per_frame = 5;

    // When the player goes from one menu to the next, the DS takes a badge away for three pictures. Here it stays.
    static void move_key(Key& key, const Bits& badge, bool at_once) {
        constexpr int longest_gap = 4;
        if (badge.empty()) {
            ++key.missing_for;
        } else {
            key.picture = badge;
            key.missing_for = 0;
        }
        const bool is_gone = badge.empty() && (at_once || key.missing_for > longest_gap);
        const int wanted = is_gone || key.picture.empty() ? 0 : key.picture.w + badge_gap;
        if (at_once) {
            key.open = wanted;
        } else if (!badge.empty() || wanted == 0) {
            key.open += std::clamp(wanted - key.open, -columns_per_frame, columns_per_frame);
        }
    }

    // Moves badges and bubble towards the width that they need.
    void widen() {
        if (!visible()) {
            bubble_width = 0;
            return;
        }
        const bool is_first_after_load = are_badges_restored && strip.ok;
        const bool at_once = bubble_width == 0 || is_first_after_load;
        move_key(key_l, badge_l, at_once);
        move_key(key_r, badge_r, at_once);
        if (is_first_after_load) {
            are_badges_restored = false;
        }
        if (name.shown || bubble_width == 0) {
            // Make room for the longer words first.
            wanted_width = is_name_held ? std::max(tab_width(held_name), tab_width(name)) : tab_width(name);
        }
        if (bubble_width == 0) {
            bubble_width = wanted_width;
        }
        const int missing = wanted_width - bubble_width;
        int step = columns_per_frame;
        if (is_name_held) {
            // The width must be reached when the words change.
            const int frames_left = std::max(1, new_name_frame + 1 - slide_frame);
            step = (std::abs(missing) + frames_left - 1) / frames_left;
        }
        bubble_width = std::max(bubble_width + std::clamp(missing, -step, step), tab_width(words()));
    }

    // ---- reading the strip ------------------------------------------------------------------------------------------
    static bool is_actor_view(const viewer_hud::Tracker& hud) {
        return hud.memory.known && hud.memory.page == viewer_hud::Page::battle &&
               hud.page == viewer_hud::Page::battle && hud.phase.turns && !hud.fading && !hud.leaving && !hud.deploy &&
               !hud.inspect;
    }

    // The digits of the place number stand free while units are placed. We learn them there once the strip rests.
    void learn_while_placing(const uint32_t* upper) {
        const int marks = viewer_strip::marks_left(upper);
        if (marks != marks_while_placing) {
            marks_while_placing = marks;
            marks_unchanged_for = 0;
        } else if (++marks_unchanged_for == 2 * steps && marks < viewer_strip::marks_left_max) {
            const viewer_strip::Strip resting_strip = viewer_strip::read_strip(upper);
            if (resting_strip.ok) {
                digits.learn(resting_strip, marks + 1);
            }
        }
    }

    // Only a changed strip needs reading. The same picture twice means that it rests.
    void read_if_changed(const uint32_t* upper) {
        using namespace viewer_strip;
        const uint32_t* rows = upper + art_y0 * screen_w;
        const size_t size = static_cast<size_t>((screen_h - art_y0) * screen_w);
        const bool is_same = last_rows.size() == size && std::equal(rows, rows + size, last_rows.begin());
        if (!is_same) {
            last_rows.assign(rows, rows + size);
            read(upper);
        } else if (is_unit_in_ring && !is_resting) {
            is_resting = true;
            if (const int marks = marks_left(upper); marks < marks_left_max) {
                digits.learn(strip, marks + 1);
            }
            take_resting_figures();
        }
    }

    void read(const uint32_t* upper) {
        strip = viewer_strip::read_strip(upper);
        is_resting = is_unit_in_ring = false;
        const bool was_visible = visible();
        if (was_visible && !is_name_held) {
            hold_name();
        }
        if (!strip.ok) {
            name.shown = status.shown = false;
            is_name_waiting = true;
            is_name_held = slide_frame > 0 && (is_name_held || was_visible);
            last_centers.clear();
            return;
        }
        const bool is_other_name =
            !(name.job == strip.tab.job && name.level == strip.tab.level && name.fill == strip.tab.fill);
        name = strip.tab;
        status = strip.status;
        status_counter.complete(status);
        badge_l = strip.badge_l;
        badge_r = strip.badge_r;
        if (name.shown) {
            tone = {name.line, name.fill, name.shade};
        }
        const int last_place = place;
        const int marks = viewer_strip::marks_left(upper);
        const bool is_place_marked = marks < viewer_strip::marks_left_max;
        place = is_place_marked ? marks + 1 : digits.read(strip.number, last_place);
        if (is_place_marked) {
            place_number = digits.find_number(place, strip);
        } else if (!strip.number.empty()) {
            // `place` is a guess if a figure is not known yet, but the strip's number is right.
            place_number = PlaceDigits::cut_number(strip);
        }
        place_colour = strip.number_colour;
        const bool is_still = read_centers(last_place == 1 && marks == 0);
        const bool was_actor = last_place == 1 && place == 1;
        // In the next turn the name may be there while its figure is still on the way.
        if (!name.shown || (is_other_name && was_actor && slide_frame <= new_name_frame)) {
            is_name_waiting = true;
        }
        // A big figure on its way out can hide the DS bubble for a picture. The words stay until the slide is over.
        const bool is_next_name = name.shown && (is_name_held || (was_visible && last_place == 1));
        const bool is_sliding = slide_frame > 0 && (is_name_held || was_visible);
        is_name_held = is_name_waiting && place == 1 && (is_next_name || is_sliding);
        is_resting = is_still;
        has_missed_slide = (has_missed_slide || !is_unit_in_ring) && place == 1 && !is_queue_ours && slide_frame == 0;
        if (is_still) {
            if (is_place_marked) {
                digits.learn(strip, place);
            }
            take_resting_figures();
        } else if (is_place_marked) {
            take_passing_figures();
        }
    }

    // Looks how far the figures have moved. Returns whether they rest: a big one stands in the ring, and none moved
    // farther than a figure sways. `can_turn_end`: the acting unit was and is in the ring, so a slide may begin.
    bool read_centers(bool can_turn_end) {
        constexpr int sway = 8;
        std::vector<int> centers;
        for (const viewer_strip::Unit& unit : strip.units) {
            centers.push_back(unit.center);
            is_unit_in_ring |= unit.big && is_in_ring(unit.center);
        }
        bool is_still = is_unit_in_ring && centers.size() == last_centers.size();
        for (size_t i = 0; is_still && i < centers.size(); ++i) {
            is_still = std::abs(centers[i] - last_centers[i]) <= sway;
        }
        if (can_turn_end && starts_slide(centers)) {
            begin_slide();
        }
        last_centers = std::move(centers);
        return is_still;
    }

    void hold_name() {
        held_name = name;
        held_status = status;
    }

    // ---- the figures ------------------------------------------------------------------------------------------------
    // The small figure in one of the strip's places. `offset` counts from the ring.
    viewer_hud::Sprite cut_figure(int offset) const {
        return cut_small_figure(strip.art, strip.middle, viewer_roster::ds_slot[static_cast<size_t>(4 + offset)]);
    }

    // While the acting unit is in the ring this is not needed: the tracker cuts that queue itself.
    void take_resting_figures() {
        if (place == 1) {
            return;
        }
        for (int offset = -3; offset <= 3; ++offset) {
            if (offset != 0 && place + offset >= 2) {
                mend(figures[place + offset] = cut_figure(offset));
            }
        }
        if (place <= 4) {
            viewer_hud::Sprite small_actor = cut_figure(1 - place);
            mend(small_actor);
            actor = draw_big(small_actor);
        }
        for (const viewer_strip::Unit& unit : strip.units) {
            // If a badge lies over it, we keep the whole one from before.
            const bool is_known = unit.hidden && figures.count(place);
            if (unit.big && is_in_ring(unit.center) && !is_known) {
                mend(figures[place] = cut_ring_figure(unit));
            }
        }
        is_queue_outdated = true;
    }

    // While the DS strip runs past, every other picture has all figures exactly on their places.
    bool are_figures_on_places() const {
        using viewer_roster::ds_slot;
        int on_place = 0;
        for (const viewer_strip::Unit& unit : strip.units) {
            bool is_on_place = false;
            for (size_t slot = 1; slot < 8; ++slot) {
                is_on_place |= std::abs(unit.center - 2 * ds_slot[slot]) <= 6;
            }
            const bool is_between = unit.center > 2 * ds_slot[1] && unit.center < 2 * ds_slot[7];
            if (is_on_place) {
                ++on_place;
            } else if (is_between && !unit.big) {
                return false;
            }
        }
        return on_place >= 4;
    }

    // Takes the figures that are not known yet out of a running strip, so the queue can run over them too. The ring's
    // own one is a neighbour two pictures earlier or later.
    void take_passing_figures() {
        if (!are_figures_on_places()) {
            return;
        }
        for (int offset = -3; offset <= 3; ++offset) {
            if (offset == 0 || place + offset < 2 || figures.count(place + offset)) {
                continue;
            }
            const int center = 2 * viewer_roster::ds_slot[static_cast<size_t>(4 + offset)];
            const bool is_visible = std::any_of(strip.units.begin(), strip.units.end(), [&](const auto& unit) {
                return !unit.hidden && std::abs(unit.center - center) <= 6;
            });
            if (is_visible) {
                mend(figures[place + offset] = cut_figure(offset));
                is_queue_outdated = true;
            }
        }
    }

    // ---- the next turn ----------------------------------------------------------------------------------------------
    // Whether this is the first picture of a turn's end: the unit in the ring has left it by 10 to 20 pixels, the next
    // one has come 3 to 7 pixels nearer, the others 1 to 5. (Centers are doubled.)
    bool starts_slide(const std::vector<int>& centers) const {
        if (is_queue_ours || slide_frame > 0 || actor.empty() || last_centers.size() < 2 ||
            centers.size() < last_centers.size()) {
            return false;
        }
        const auto has_gone = [&](size_t i, int least, int most) {
            const int distance = last_centers[i] - centers[i];
            return distance >= least && distance <= most;
        };
        if (!is_in_ring(last_centers[0]) || !has_gone(0, 20, 40) || !has_gone(1, 6, 14)) {
            return false;
        }
        for (size_t i = 2; i < last_centers.size(); ++i) {
            if (!has_gone(i, 2, 10)) {
                return false;
            }
        }
        const auto next = figures.find(2);
        return next != figures.end() && !next->second.empty();
    }

    // The figures known from before move up: the next unit at the acting one's size, the others by one place.
    void begin_slide() {
        last_actor = actor;
        called_small = figures[2];
        actor = draw_big(called_small);
        slide_frame = 1;
        arrival_frame = 0;
        std::map<int, viewer_hud::Sprite> moved_up;
        for (const int old_place : {3, 4}) {
            if (const auto figure = figures.find(old_place); figure != figures.end()) {
                moved_up[old_place - 1] = figure->second;
            }
        }
        figures = std::move(moved_up);
        scroll = {2, 0};
        marker = {};
        scroll_pace = marker_pace = 0;
    }

    // Shows the new turn's queue as far as it is known, every figure whole and in its place.
    void end_slide(viewer_hud::Tracker& hud) {
        viewer_hud::Queue queue;
        queue.slot[0] = actor;
        queue.count = 1;
        for (int at_place = 2; at_place <= 4; ++at_place) {
            if (const auto figure = figures.find(at_place); figure != figures.end()) {
                queue.slot[static_cast<size_t>(queue.count++)] = figure->second;
            }
        }
        slide_frame = 0;
        show_queue(hud, queue);
    }

    void show_queue(viewer_hud::Tracker& hud, viewer_hud::Queue& queue) {
        constexpr uint64_t ours = uint64_t{1} << 63;
        is_queue_outdated = false;
        queue.key = our_key = (our_key + 1) | ours;
        hud.queue = queue;
        ++hud.version;
        is_queue_ours = true;
    }

    void show_slide(viewer_hud::Tracker& hud) {
        constexpr int longest_wait = 120; // pictures for the last figure
        const int step = std::min(slide_frame, steps);
        const auto last_figure = figures.find(4);
        if (step == steps && last_figure != figures.end()) {
            arrival_frame = last_figure->second.empty() ? arrival_frames : std::min(arrival_frames, arrival_frame + 1);
        }
        // The same words again: the next unit has the same level and job.
        if (step == 1 && name.shown && !is_name_waiting) {
            is_name_waiting = is_name_held = true;
            hold_name();
        }
        if (step >= new_name_frame && name.shown) {
            is_name_waiting = is_name_held = false;
        }
        const bool is_complete = arrival_frame == arrival_frames && is_resting;
        if (is_complete || place > 1 || slide_frame > longest_wait) {
            end_slide(hud);
            return;
        }
        viewer_hud::Queue queue = make_slide_queue(step);
        ++slide_frame;
        show_queue(hud, queue);
    }

    // The queue after so many steps of a slide. (What each slot is for: viewer_hud::Queue.)
    viewer_hud::Queue make_slide_queue(int step) const {
        viewer_hud::Queue queue;
        queue.count = static_cast<int>(viewer_hud::queue_slots);
        queue.shift = small_w * step / steps;
        queue.slot[0] = actor;
        if (step < steps) {
            // The unit that acted lies over the new one and fades out.
            queue.slot[0].alpha = std::min(254, 2 * 255 * step / steps);
            queue.slot[5] = last_actor;
            queue.slot[5].alpha = 255 * (steps - step) / steps;
        }
        queue.slot[1] = called_small;
        queue.slot[1].alpha = std::clamp(255 * (2 * steps - 3 * step) / (2 * steps), 0, 255);
        for (int at_place = 2; at_place <= 4; ++at_place) {
            if (const auto figure = figures.find(at_place); figure != figures.end()) {
                queue.slot[static_cast<size_t>(at_place)] = figure->second;
            }
        }
        queue.slot[4].alpha = 255 * arrival_frame / arrival_frames;
        return queue;
    }

    // ---- following the look at another unit -------------------------------------------------------------------------
    // The page goes: no slide stays standing, and the tracker makes the next queue.
    void release_queue(viewer_hud::Tracker& hud) {
        if (slide_frame > 0) {
            end_slide(hud);
        }
        if (is_queue_ours) {
            hud.queue.key = 0;
            hud.queue.shift = 0;
            hud.queue.browse = -1;
            is_queue_ours = false;
        }
    }

    // The tracker has cut a new queue for the acting unit: we take its figures.
    void take_queue(viewer_hud::Tracker& hud) {
        if (has_missed_slide && is_resting && place == 1 && !is_queue_ours && slide_frame == 0 && !actor.empty()) {
            if (const auto next = figures.find(2); next != figures.end() && !next->second.empty()) {
                last_actor = actor;
                called_small = next->second;
                slide_frame = 1;
                arrival_frame = 0;
            }
        }
        has_missed_slide = false;
        taken_key = hud.queue.key;
        actor = hud.queue.slot[0];
        for (int slot = 1; slot <= 3; ++slot) {
            if (slot >= hud.queue.count) {
                figures[slot + 1] = viewer_hud::Sprite{};
                continue;
            }
            viewer_hud::Sprite& figure = hud.queue.slot[static_cast<size_t>(slot)];
            const bool was_covered = !figure.whole;
            mend(figure);
            if (was_covered && figure.whole) {
                ++hud.version;
            }
            figures[slot + 1] = figure;
        }
        if (scroll.place <= 2 && scroll.part == 0) {
            figures.erase(figures.upper_bound(4), figures.end());
        }
        is_queue_outdated = true;
    }

    // Back on the acting unit: the queue is the tracker's again.
    void give_queue_back(viewer_hud::Tracker& hud) {
        for (int slot = 1; slot < hud.queue.count; ++slot) {
            if (const auto figure = figures.find(slot + 1); figure != figures.end()) {
                hud.queue.slot[static_cast<size_t>(slot)] = figure->second;
            }
        }
        is_queue_ours = false;
        hud.queue.shift = 0;
        hud.queue.browse = -1;
        hud.queue.key = 0;
        ++hud.version;
        taken_key = 0;
    }

    // Moves `position` towards `target`. One place takes as long as on the DS. A far jump runs as fast as there, a
    // place in two pictures, and gets faster and slower by one step a picture.
    static void glide(int& position, int target, int& pace) {
        const int distance = target - position;
        if (distance == 0) {
            pace = 0;
            return;
        }
        const int length = std::abs(distance);
        const int fastest = length <= steps ? 1 : std::min(steps / 2, 1 + (length - 1) / 8);
        const bool keeps_direction = pace != 0 && (pace > 0) == (distance > 0);
        const int next_pace = (keeps_direction ? std::abs(pace) : 0) + 1;
        const int step = std::min({fastest, next_pace, length});
        pace = distance > 0 ? step : -step;
        position += pace;
    }

    // The end of the step that has begun: the whole place in the direction of `pace`.
    static int next_whole_place(int position, int pace) {
        if (position % steps == 0) {
            return position;
        }
        const int place_before = position - position % steps;
        return pace < 0 ? place_before : place_before + steps;
    }

    // Moves the small figures and the marker one picture on.
    void move_along(const Tape& tape) {
        const int before_scroll = std::max(0, place - 4);
        bool are_figures_known = !actor.empty();
        for (int slot = 2; slot <= 4; ++slot) {
            are_figures_known = are_figures_known && figures.count(before_scroll + slot) > 0;
        }
        int scroll_steps = tape.steps_to(scroll);
        int marker_steps = tape.steps_to(marker);
        // If a wanted figure is not known, the queue waits on a whole place.
        const int scroll_target =
            are_figures_known ? tape.steps_to({before_scroll + 2, 0}) : next_whole_place(scroll_steps, scroll_pace);
        const int marker_target =
            are_figures_known ? tape.steps_to({place, 0}) : next_whole_place(marker_steps, marker_pace);
        glide(scroll_steps, scroll_target, scroll_pace);
        glide(marker_steps, marker_target, marker_pace);
        const Position new_scroll = tape.after(scroll_steps);
        const Position new_marker = tape.after(marker_steps);
        is_queue_outdated |= !(new_scroll == scroll) || !(new_marker == marker);
        scroll = new_scroll;
        marker = new_marker;
    }

    // The queue with its small figures scrolled and the second marker over the unit that the player looks at. Both are
    // given in steps on the tape.
    viewer_hud::Queue make_scrolled_queue(const Tape& tape, int scrolled, int marked) const {
        const int first = scrolled / steps;
        const int part = scrolled % steps;
        viewer_hud::Queue queue;
        queue.slot[0] = actor;
        queue.count = 1;
        queue.shift = small_w * part / steps;
        const int shown = queue.shift > 0 ? 4 : 3;
        for (int i = 0; i < shown; ++i) {
            const size_t index = static_cast<size_t>(1 + first + i);
            if (index >= tape.places.size()) {
                break;
            }
            viewer_hud::Sprite& figure = queue.slot[static_cast<size_t>(queue.count++)];
            figure = figures.at(tape.places[index]);
            // The one that leaves is gone after two thirds of the way. The one that arrives begins after one third.
            if (queue.shift > 0 && (i == 0 || i == 3)) {
                const int visible_part = i == 0 ? 2 * steps - 3 * part : 3 * part - steps;
                figure.alpha = std::clamp(255 * visible_part / (2 * steps), 0, 255);
            }
        }
        if (marked > 0) {
            queue.browse = marker_column(marked - scrolled);
        }
        queue.tone = tone;
        return queue;
    }

    // Where the second marker stands: over the acting unit, over a small figure, or between them.
    int marker_column(int position) const {
        const int actor_center = (actor.ox0 + actor.ox1 + 1) / 2;
        const int first_small = actor_w + small_w / 2;
        if (position <= 0) {
            return actor_center;
        }
        if (position < steps) {
            return actor_center + (first_small - actor_center) * position / steps;
        }
        return first_small + (position - steps) * small_w / steps;
    }

    void follow(viewer_hud::Tracker& hud) {
        const bool is_our_queue = is_queue_ours && hud.queue.key == our_key;
        if (!hud.inspect && hud.queue.count > 0 && !is_our_queue && hud.queue.key != taken_key) {
            take_queue(hud);
        }
        if (slide_frame > 0) {
            show_slide(hud);
            return;
        }
        const bool is_actor_shown =
            place == 1 && !hud.inspect && hud.queue.count > 0 && (is_queue_ours || hud.queue.key == hud.strip);
        if (is_resting && (is_actor_shown || place > 1)) {
            is_name_waiting = is_name_held = false;
        }
        Tape tape{{1}};
        for (const auto& figure : figures) {
            tape.places.push_back(figure.first);
        }
        move_along(tape);
        const int scrolled = std::max(0, tape.steps_to(scroll) - steps);
        const int marked = tape.steps_to(marker);
        is_marker_away = std::abs(marked - tape.steps_to({place, 0})) >= steps;
        if (actor.empty() || (place == 1 && scrolled == 0 && marked == 0)) {
            if (is_queue_ours) {
                give_queue_back(hud);
            }
            is_queue_outdated = false;
            return;
        }
        if (is_queue_outdated || !is_queue_ours || hud.queue.key != our_key) {
            viewer_hud::Queue queue = make_scrolled_queue(tape, scrolled, marked);
            show_queue(hud, queue);
        }
    }
};

} // namespace viewer_names
