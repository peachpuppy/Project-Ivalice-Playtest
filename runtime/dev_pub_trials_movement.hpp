#pragma once
#include "dev_pub_trials.hpp"
#include "dev_window_layout.hpp"

// How the Clan Trials page comes and goes in widescreen (both window files use it).
//
// The page shows the same Pub room as before, only smaller and further left, inside a frame.
// Blending the two pictures showed the room and its people twice. So the one room glides to its
// place in the frame instead: the page closes around it and the talents come in from the right.
// The way back is the same movement in reverse.
namespace viewer_pub_trials {

// A pixel of this colour in the page picture is left open: the room behind it shows through.
// Pictures have 24-bit colours, so no pixel of the page itself can have it.
constexpr uint32_t opening_colour = 0xffffffffu;

// The page's place between "only the room" (0) and "the whole page" (`last_step`).
struct PageMovement {
    static constexpr int last_step = 8;

    int step = 0;

    void reset() {
        step = 0;
        has_start = false;
    }

    // Called once for each game picture. `can_show`: the 16:9 view without another card.
    // The page is there at once when no room picture came before it, for example after a loaded
    // state or a change of the view.
    void advance(bool can_show, bool page_open) {
        if (!can_show) {
            reset();
            return;
        }
        if (page_open && !has_start) {
            step = last_step;
        } else if (page_open) {
            step = std::min(step + 1, last_step);
        } else {
            step = std::max(step - 1, 0);
        }
        has_start = true;
    }

    bool is_moving() const { return step > 0 && step < last_step; }

private:
    bool has_start = false;
};

inline int between(int start, int end, int step) {
    const int way = (end - start) * step;
    const int half = way < 0 ? -PageMovement::last_step / 2 : PageMovement::last_step / 2;
    return start + (way + half) / PageMovement::last_step;
}

// Where the widened room picture is drawn, in window pixels. It starts at `field`, where the Pub
// draws it, and ends where the game's 256 x 192 screen lies exactly on the page's frame.
inline viewer_layout::Rect room_place(int step, const viewer_layout::Rect& field, int window_width, int window_height,
                                      int picture_width) {
    const int side_width = (picture_width - 256) / 2;
    const int end_left = (page_x - side_width) * window_width / width;
    const int end_top = page_y * window_height / height;
    const int end_width = picture_width * window_width / width;
    const int end_height = 192 * window_height / height;

    viewer_layout::Rect place;
    place.x = between(field.x, end_left, step);
    place.y = between(field.y, end_top, step);
    place.w = between(field.w, end_width, step);
    place.h = between(field.h, end_height, step);
    return place;
}

// The page's opening for the room, in page pixels: the whole page at first, the frame at the end.
inline Rect opening_place(int step) {
    const int left = between(0, page_x, step);
    const int top = between(0, page_y, step);
    const int right = between(width, page_x + 256, step);
    const int bottom = between(height, page_y + 192, step);
    return {left, top, right - left, bottom - top};
}

// Unlike viewer_clan::rounded, the box may reach past the page's edges.
inline void fill_box(Canvas& canvas, const Rect& box, int corner_radius, uint32_t colour) {
    const int bottom = std::min(box.y + box.h, height);
    for (int y = std::max(box.y, 0); y < bottom; ++y) {
        const int inset = viewer_clan::rounded_inset(y - box.y, box.h, corner_radius);
        const int left = std::max(box.x + inset, 0);
        const int right = std::min(box.x + box.w - inset, width);
        for (int x = left; x < right; ++x) {
            canvas[static_cast<size_t>(y) * width + x] = colour;
        }
    }
}

// The clan sheet's talents, moved right by `distance`; what is past the page's edge is cut off.
inline void draw_moved_talents(Canvas& canvas, const uint32_t* upper_screen, int distance) {
    const int visible_width = std::min(sheet.w, width - sheet_x - distance);
    for (int y = 0; y < sheet.h; ++y) {
        const uint32_t* source = upper_screen + (sheet.y + y) * 256 + sheet.x;
        uint32_t* target = canvas.data() + static_cast<size_t>(sheet_y + y) * width + sheet_x + distance;
        for (int x = 0; x < visible_width; ++x) {
            const uint32_t pixel = source[x] & 0xffffffu;
            if (pixel != sheet_paper) {
                target[x] = pixel;
            }
        }
    }
}

// The page without the game's screen, for one step of the movement. `upper_screen` is null while
// the upper screen does not show the clan sheet.
inline void draw_moving_page(Canvas& canvas, const uint32_t* upper_screen, int step) {
    constexpr int rim_width = 2;
    constexpr int rim_corner_radius = 3;

    viewer_clan::system_paper(nullptr, canvas);
    viewer_clan::card(canvas, 3, 1, width - 6, height - 2);
    if (upper_screen) {
        draw_moved_talents(canvas, upper_screen, between(width - sheet_x, 0, step));
    }
    const Rect opening = opening_place(step);
    const Rect rim = {opening.x - rim_width, opening.y - rim_width, opening.w + 2 * rim_width,
                      opening.h + 2 * rim_width};
    fill_box(canvas, rim, rim_corner_radius, frame_rim);
    fill_box(canvas, opening, 0, opening_colour);
}

// What a window keeps for the movement.
struct MovingPage {
    PageMovement movement;
    Canvas canvas;

    void reset() {
        movement.reset();
        canvas.clear();
    }

    void update(bool can_show, bool page_open, const uint32_t* upper_screen) {
        movement.advance(can_show, page_open);
        if (movement.is_moving()) {
            draw_moving_page(canvas, upper_screen, movement.step);
        } else {
            canvas.clear();
        }
    }

    // Current Quests comes back while the trial's page still goes away: its card lies over the page. In both pictures
    // an open pixel has the same colour.
    void lay_over(const std::vector<uint32_t>& card) {
        if (!movement.is_moving() || card.size() != canvas.size()) {
            return;
        }
        for (size_t i = 0; i < card.size(); ++i) {
            if (card[i] != opening_colour) {
                canvas[i] = card[i];
            }
        }
    }
};

} // namespace viewer_pub_trials
