#pragma once
/* The figures of the turn queue while it follows the player's look at other units (dev_window_names.hpp): how they are
 * cut from the DS strip, and how a figure that is partly covered there is made whole again. */
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include "dev_window_hud.hpp"
#include "dev_window_roster_figures.hpp"
#include "dev_window_strip.hpp"

namespace viewer_names {

// The windows of the turn queue (viewer_hud::mini_box, actor_box). `ground` is the row a figure stands on.
constexpr int small_w = viewer_hud::mini_step;
constexpr int small_h = viewer_hud::mini_box[0].y1 - viewer_hud::mini_box[0].y0;
constexpr int small_ground = viewer_hud::mini_box[0].ground - viewer_hud::mini_box[0].y0;
constexpr int actor_w = viewer_hud::actor_box.x1 - viewer_hud::actor_box.x0;
constexpr int actor_h = viewer_hud::actor_box.y1 - viewer_hud::actor_box.y0;
constexpr int actor_ground = viewer_hud::actor_box.ground - viewer_hud::actor_box.y0;

// The rows of the DS screen on which the small figures and the big one stand.
constexpr int small_foot = viewer_hud::mini_box[0].ground;
constexpr int actor_foot = viewer_hud::actor_box.ground;

inline void set_pixel(viewer_hud::Sprite& sprite, int x, int y, uint32_t pixel) {
    sprite.px[static_cast<size_t>(y) * viewer_hud::sprite_max + static_cast<size_t>(x)] = pixel;
}

// The small figure that stands at DS column `center` of the strip. `art` and `middle` are those of viewer_strip::Strip.
inline viewer_hud::Sprite cut_small_figure(const std::vector<uint32_t>& art, const std::vector<int>& middle,
                                           int center) {
    constexpr int top = small_foot - small_ground;
    viewer_hud::Sprite figure;
    viewer_hud::cut(art, middle, viewer_hud::Box{center - 15, top, center + 17, top + small_h, small_foot}, figure);
    return figure;
}

// Half of a distance, rounded away from zero.
inline int half_distance(int distance) {
    return distance >= 0 ? distance / 2 : -((1 - distance) / 2);
}

// The unit in the ring at its small size, as if it stood where a small one stands.
inline viewer_hud::Sprite cut_ring_figure(const viewer_strip::Unit& unit) {
    using namespace viewer_strip;
    std::vector<uint32_t> art(static_cast<size_t>(screen_w * art_rows), 0u);
    for (int y = 0; y < unit.px.h; ++y) {
        for (int x = 0; x < unit.px.w; ++x) {
            if (const uint32_t pixel = unit.px.get(x, y)) {
                const int to_x = ring_column + half_distance(unit.px.x + 2 * x - ring_column);
                const int to_y = small_foot + half_distance(unit.px.y + 2 * y - actor_foot);
                if (to_x >= 0 && to_x < screen_w && to_y >= art_y0 && to_y < art_y1) {
                    art[static_cast<size_t>((to_y - art_y0) * screen_w + to_x)] = pixel;
                }
            }
        }
    }
    return cut_small_figure(art, {}, viewer_roster::ds_ring);
}

// A small figure at the acting unit's size: every pixel doubled, as the DS draws it in the ring.
inline viewer_hud::Sprite draw_big(const viewer_hud::Sprite& figure) {
    viewer_hud::Sprite big;
    big.left = viewer_hud::reach_actor;
    big.w = actor_w + 2 * big.left;
    big.whole = figure.whole;
    big.h = actor_h;
    big.ground = actor_ground;
    big.ox0 = big.w;
    big.oy0 = big.h;
    for (int y = 0; y < big.h; ++y) {
        for (int x = 0; x < big.w; ++x) {
            const int from_x = (x - big.left + 1000) / 2 - 500 + figure.left; // + 1000: so that it is never negative
            const int from_y =
                small_ground + (y >= actor_ground ? (y - actor_ground) / 2 : -((actor_ground - y + 1) / 2));
            const bool is_inside = from_x >= 0 && from_x < figure.w && from_y >= 0 && from_y < figure.h;
            const uint32_t pixel = is_inside ? figure.get(from_x, from_y) : 0u;
            if (!pixel) {
                continue;
            }
            set_pixel(big, x, y, pixel);
            big.ox0 = std::min(big.ox0, x);
            big.ox1 = std::max(big.ox1, x);
            big.oy0 = std::min(big.oy0, y);
        }
    }
    if (big.ox1 < 0) {
        big.ox0 = 0;
        big.oy0 = 0;
    }
    return big;
}

// The small figures that we have seen standing free in this battle, with nothing over them and nobody beside them.
class FreeFigures {
public:
    void add(const viewer_hud::Sprite& figure) {
        constexpr size_t most = 48;
        if (figures.size() >= most) {
            figures.erase(figures.begin());
        }
        figures.push_back(figure);
    }

    // The same picture, or nullptr. The ring's figure at half its size can differ by a pixel or two.
    const viewer_hud::Sprite* find_same(const viewer_hud::Sprite& figure) const {
        constexpr int most_different = 4;
        for (const viewer_hud::Sprite& known : figures) {
            if (known.w != figure.w || known.h != figure.h) {
                continue;
            }
            int different = 0;
            for (size_t i = 0; i < figure.px.size() && different <= most_different; ++i) {
                different += known.px[i] != figure.px[i];
            }
            if (different <= most_different) {
                return &known;
            }
        }
        return nullptr;
    }

    // The figure of which the most can be seen in `covered`, at least 80 of 100 pixels, or nullptr.
    const viewer_hud::Sprite* find_under(const viewer_hud::Sprite& covered) const {
        const viewer_hud::Sprite* best = nullptr;
        int most_equal = 0;
        for (const viewer_hud::Sprite& known : figures) {
            if (known.w != covered.w || known.h != covered.h) {
                continue;
            }
            int pixels = 0;
            int equal = 0;
            for (int y = 0; y < known.h; ++y) {
                for (int x = 0; x < known.w; ++x) {
                    if (const uint32_t pixel = known.get(x, y)) {
                        ++pixels;
                        equal += covered.get(x, y) == pixel;
                    }
                }
            }
            if (equal * 100 >= 80 * pixels && equal > most_equal) {
                most_equal = equal;
                best = &known;
            }
        }
        return best;
    }

private:
    std::vector<viewer_hud::Sprite> figures;
};

// The free figure, with the small picture that a status puts above the covered one.
inline viewer_hud::Sprite add_status_picture(const viewer_hud::Sprite& free_figure, const viewer_hud::Sprite& covered) {
    viewer_hud::Sprite figure = free_figure;
    int top = std::min(free_figure.oy0, covered.oy0);
    for (int y = 0; y < free_figure.oy0; ++y) {
        for (int x = covered.left; x < covered.w - covered.left; ++x) {
            if (const uint32_t pixel = covered.get(x, y)) {
                set_pixel(figure, x, y, pixel);
                figure.ox0 = std::min(figure.ox0, x);
                figure.ox1 = std::max(figure.ox1, x);
                top = std::min(top, y);
            }
        }
    }
    figure.oy0 = top;
    return figure;
}

} // namespace viewer_names
