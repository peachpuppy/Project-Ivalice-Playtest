// Clan Trials comes and goes in one movement: the room glides to its place in the page and is
// never shown twice, never jumps, and the way back is the same movement in reverse.
// Authored pictures only, no game data.
#include "dev_pub_trials_movement.hpp"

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
                        movement_ends_in_the_page() && keeps_a_picture_only_while_it_moves();
    if (!passed) {
        return 1;
    }
    std::puts("dev_window_pub_trials_movement: PASS");
    return 0;
}
