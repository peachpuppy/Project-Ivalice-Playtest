// Clan Trials comes and goes in one movement: the room glides to its place in the page and is
// never shown twice, never jumps, and the way back is the same movement in reverse.
// Authored pictures only, no game data.
#include "dev_pub_page_change.hpp"
#include "dev_pub_trials_movement.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace trials = viewer_pub_trials;
using viewer_layout::Rect;

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);     \
            return false;                                                    \
        }                                                                    \
    } while (false)

namespace {

constexpr int last_step = trials::PageMovement::last_step;
constexpr int picture_width = 342;  // the widened room picture
constexpr uint32_t talent_colour = 0x9a4130;

bool opens_and_closes_one_step_at_a_time() {
    trials::PageMovement movement;
    movement.advance(true, false);
    CHECK(movement.step == 0 && !movement.is_moving());

    for (int visit = 0; visit < 2; ++visit) {
        for (int step = 1; step <= last_step; ++step) {
            movement.advance(true, true);
            CHECK(movement.step == step);
            CHECK(movement.is_moving() == (step < last_step));
        }
        movement.advance(true, true);
        CHECK(movement.step == last_step);
        for (int step = last_step - 1; step >= 0; --step) {
            movement.advance(true, false);
            CHECK(movement.step == step);
            CHECK(movement.is_moving() == (step > 0));
        }
        movement.advance(true, false);
        CHECK(movement.step == 0);
    }
    return true;
}

bool turns_round_where_it_is() {
    trials::PageMovement movement;
    movement.advance(true, false);
    movement.advance(true, true);
    movement.advance(true, true);
    movement.advance(true, true);
    CHECK(movement.step == 3);
    movement.advance(true, false);
    CHECK(movement.step == 2);
    movement.advance(true, true);
    CHECK(movement.step == 3);
    return true;
}

bool page_is_there_at_once_without_a_room_before_it() {
    trials::PageMovement movement;
    movement.advance(true, true);
    CHECK(movement.step == last_step);

    movement.advance(false, true);  // another card or the classic view in between
    CHECK(movement.step == 0);
    movement.advance(true, true);
    CHECK(movement.step == last_step);
    return true;
}

// Whether the right and lower edges of `inner` stay within those of `outer`, as well as the others.
bool lies_within(const Rect& inner, const Rect& outer) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w &&
           inner.y + inner.h <= outer.y + outer.h;
}

bool room_glides_from_the_pub_to_the_frame(int window_width, int window_height) {
    const Rect field = {0, 0, window_width, window_height};
    const Rect first = trials::room_place(0, field, window_width, window_height, picture_width);
    CHECK(first == field);

    // At the end the game's own screen covers the frame, to the window pixel or one beside it.
    const Rect last = trials::room_place(last_step, field, window_width, window_height, picture_width);
    const int side_width = (picture_width - 256) / 2;
    const int screen_left = last.x + side_width * last.w / picture_width;
    const int screen_width = 256 * last.w / picture_width;
    CHECK(std::abs(screen_left - trials::page_x * window_width / trials::width) <= 1);
    CHECK(std::abs(screen_width - 256 * window_width / trials::width) <= 1);
    CHECK(std::abs(last.y - trials::page_y * window_height / trials::height) <= 1);
    CHECK(std::abs(last.h - 192 * window_height / trials::height) <= 1);

    // Every step is as long as the others, so nothing jumps, also not into the finished page.
    Rect before = first;
    for (int step = 1; step <= last_step; ++step) {
        const Rect place = trials::room_place(step, field, window_width, window_height, picture_width);
        CHECK(std::abs((place.x - before.x) - (last.x - first.x) / last_step) <= 1);
        CHECK(std::abs((place.y - before.y) - (last.y - first.y) / last_step) <= 1);
        CHECK(std::abs((place.w - before.w) - (last.w - first.w) / last_step) <= 1);
        CHECK(std::abs((place.h - before.h) - (last.h - first.h) / last_step) <= 1);
        before = place;
    }
    return true;
}

bool room_fills_the_opening_in_every_step(int window_width, int window_height) {
    const Rect field = {0, 0, window_width, window_height};
    for (int step = 0; step <= last_step; ++step) {
        const viewer_clan::Rect opening = trials::opening_place(step);
        const int left = opening.x * window_width / trials::width;
        const int top = opening.y * window_height / trials::height;
        const int right = (opening.x + opening.w) * window_width / trials::width;
        const int bottom = (opening.y + opening.h) * window_height / trials::height;

        // One pixel of play for rounding.
        Rect room = trials::room_place(step, field, window_width, window_height, picture_width);
        room = {room.x - 1, room.y - 1, room.w + 2, room.h + 2};
        CHECK(lies_within({left, top, right - left, bottom - top}, room));
    }
    return true;
}

int leftmost_talent(const trials::Canvas& canvas) {
    for (int x = 0; x < trials::width; ++x) {
        for (int y = 0; y < trials::height; ++y) {
            if (canvas[static_cast<size_t>(y) * trials::width + x] == talent_colour) {
                return x;
            }
        }
    }
    return trials::width;
}

bool talents_come_in_from_the_right() {
    const std::vector<uint32_t> upper_screen(256 * 192, talent_colour);
    trials::Canvas canvas;
    int before = trials::width;
    for (int step = 1; step <= last_step; ++step) {
        trials::draw_moving_page(canvas, upper_screen.data(), step);
        const int left = leftmost_talent(canvas);
        const viewer_clan::Rect opening = trials::opening_place(step);
        CHECK(left < before);
        CHECK(left > opening.x + opening.w);  // the room never lies on the talents
        before = left;
    }
    CHECK(before == trials::sheet_x);

    trials::draw_moving_page(canvas, nullptr, 4);  // the upper screen does not show the clan sheet
    CHECK(leftmost_talent(canvas) == trials::width);
    return true;
}

// The finished movement and the page that follows it are the same picture around the game's screen.
bool movement_ends_in_the_page() {
    const std::vector<uint32_t> upper_screen(256 * 192, talent_colour);
    const std::vector<uint32_t> lower_screen(256 * 192, trials::opening_colour);
    trials::Card page;
    page.draw(upper_screen.data(), lower_screen.data(), true);
    trials::Canvas canvas;
    trials::draw_moving_page(canvas, upper_screen.data(), last_step);
    CHECK(canvas == page.canvas);
    return true;
}

bool keeps_a_picture_only_while_it_moves() {
    const std::vector<uint32_t> upper_screen(256 * 192, talent_colour);
    trials::MovingPage page;
    page.update(true, false, upper_screen.data());
    CHECK(page.canvas.empty());
    page.update(true, true, upper_screen.data());
    CHECK(page.canvas.size() == static_cast<size_t>(trials::width) * trials::height);
    page.update(false, true, upper_screen.data());
    CHECK(page.canvas.empty());

    // The next card comes over a page that still goes away, not after it.
    std::vector<uint32_t> card(static_cast<size_t>(trials::width) * trials::height, trials::opening_colour);
    card[5] = 0x123456;
    page.lay_over(card);
    CHECK(page.canvas.empty()); // nothing moves
    page.update(true, true, upper_screen.data());
    page.update(true, false, upper_screen.data());
    const std::vector<uint32_t> alone = page.canvas;
    page.lay_over(card);
    CHECK(alone.size() == card.size() && page.canvas[5] == 0x123456);
    page.canvas[5] = alone[5];
    CHECK(page.canvas == alone);
    return true;
}

// How many columns at the right show the trial's page, or -1 if the picture is anything else.
int trial_columns(const viewer_pub_change::PageChange& change, uint32_t trial_colour, uint32_t quest_colour) {
    std::vector<uint32_t> picture;
    change.draw(picture);
    if (picture.size() != static_cast<size_t>(trials::width) * trials::height) {
        return -1;
    }
    const auto first = std::find(picture.begin(), picture.begin() + trials::width, trial_colour);
    const int left = static_cast<int>(first - picture.begin());
    for (size_t i = 0; i < picture.size(); ++i) {
        const bool is_trial = static_cast<int>(i % trials::width) >= left;
        if (picture[i] != (is_trial ? trial_colour : quest_colour)) {
            return -1;
        }
    }
    return trials::width - left;
}

// L / R in Current Quests: the trial's page slides over the quest's and off it, in even steps and never at once.
bool slides_between_a_trial_and_a_quest() {
    constexpr uint32_t trial_colour = 0x112233, quest_colour = 0x445566;
    constexpr int step_width = trials::width / viewer_pub_change::PageChange::last_step;
    const std::vector<uint32_t> trial(static_cast<size_t>(trials::width) * trials::height, trial_colour);
    const std::vector<uint32_t> quest(trial.size(), quest_colour);
    viewer_pub_change::PageChange change;
    CHECK(!change.has_trial());

    for (int step = 1; step < change.last_step; ++step) {
        CHECK(change.slide_in(trial, step == 1 ? quest : trial)); // the ground is taken once, at the start
        CHECK(trial_columns(change, trial_colour, quest_colour) == step * step_width);
    }
    CHECK(!change.slide_in(trial, trial)); // it has arrived
    change.keep_trial(trial);

    for (int picture = 0; picture < change.covered_pictures; ++picture) {
        CHECK(change.slide_out(quest));
        CHECK(trial_columns(change, trial_colour, quest_colour) == trials::width);
    }
    for (int step = change.last_step - 1; step >= 4; --step) {
        CHECK(change.slide_out(quest));
        CHECK(trial_columns(change, trial_colour, quest_colour) == step * step_width);
    }
    CHECK(change.slide_in(trial, trial)); // turned back on the way: it goes on from there
    CHECK(trial_columns(change, trial_colour, quest_colour) == 5 * step_width);
    for (int step = 4; step > 0; --step) {
        CHECK(change.slide_out(quest));
        CHECK(trial_columns(change, trial_colour, quest_colour) == step * step_width);
    }
    CHECK(!change.slide_out(quest) && !change.has_trial());
    return true;
}

}  // namespace

int main() {
    const bool passed = opens_and_closes_one_step_at_a_time() && turns_round_where_it_is() &&
                        page_is_there_at_once_without_a_room_before_it() &&
                        room_glides_from_the_pub_to_the_frame(1616, 909) &&
                        room_glides_from_the_pub_to_the_frame(1280, 720) &&
                        room_fills_the_opening_in_every_step(1616, 909) &&
                        room_fills_the_opening_in_every_step(1280, 720) && talents_come_in_from_the_right() &&
                        movement_ends_in_the_page() && keeps_a_picture_only_while_it_moves() &&
                        slides_between_a_trial_and_a_quest();
    if (!passed) {
        return 1;
    }
    std::puts("dev_window_pub_trials_movement: PASS");
    return 0;
}
