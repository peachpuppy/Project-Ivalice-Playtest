#pragma once
/* The counter of a unit's status: "01/02" is the first of two. A status with a small white picture, such as Silence,
 * hides a part of the counter's last row on the DS. In our label the picture stands beside the counter, so that row is
 * put back here, from the same figure where we have seen all of it.
 *
 *      DS   ####  ##   / ####  ##        ours   ####  ##   / ####  ##
 *           ## #  ##  /  ## #  ##               ## #  ##  /  ## #  ##
 *           ##(the picture)###  ##              ####  ##  /  ####  ##   (picture) */
#include <array>
#include <cstdint>
#include <vector>
#include "dev_window_strip.hpp"

namespace viewer_names {

class StatusCounter {
public:
    void complete(viewer_strip::Tab& status) {
        viewer_strip::Bits& counter = status.level;
        if (!status.shown || counter.x != counter_x || counter.y != counter_y || counter.h != rows) {
            return;
        }
        for (const int column : behind_slash) {
            learn(cut_figure(counter, column));
        }
        for (const int column : before_slash) {
            if (status.icon.empty()) {
                learn(cut_figure(counter, column));
            } else {
                complete_figure(counter, column);
            }
        }
        if (slash_foot < counter.w) {
            counter.set(slash_foot, last_row, counter.get(slash_foot, last_row - 1));
        }
    }

private:
    // On the DS page.
    static constexpr int counter_x = 20;
    static constexpr int counter_y = 99;
    static constexpr int rows = 6;
    static constexpr int last_row = rows - 1;
    // The first columns of the figures, and the column in which the slash ends, from the counter's first column on. The
    // picture reaches as far as the slash, so the figures behind it are always whole.
    static constexpr std::array<int, 2> before_slash{0, 6};
    static constexpr std::array<int, 2> behind_slash{14, 20};
    static constexpr int slash_foot = 10;
    static constexpr int figure_w = 4;

    using Figure = std::array<std::array<bool, figure_w>, rows>;

    std::vector<Figure> whole_figures;

    static Figure cut_figure(const viewer_strip::Bits& counter, int first_column) {
        Figure figure{};
        for (int row = 0; row < rows; ++row) {
            for (int column = 0; column < figure_w && first_column + column < counter.w; ++column) {
                figure[static_cast<size_t>(row)][static_cast<size_t>(column)] =
                    counter.get(first_column + column, row) != 0;
            }
        }
        return figure;
    }

    static bool is_same_above_last_row(const Figure& a, const Figure& b) {
        for (size_t row = 0; row < last_row; ++row) {
            if (a[row] != b[row]) {
                return false;
            }
        }
        return true;
    }

    const Figure* find_whole(const Figure& figure) const {
        for (const Figure& whole : whole_figures) {
            if (is_same_above_last_row(whole, figure)) {
                return &whole;
            }
        }
        return nullptr;
    }

    void learn(const Figure& figure) {
        if (figure != Figure{} && !find_whole(figure)) {
            whole_figures.push_back(figure);
        }
    }

    // A figure that we have not seen whole yet stays as the DS shows it.
    void complete_figure(viewer_strip::Bits& counter, int first_column) const {
        const Figure* whole = find_whole(cut_figure(counter, first_column));
        if (!whole) {
            return;
        }
        const uint32_t colour = counter.get(first_column, 0);
        for (int column = 0; column < figure_w; ++column) {
            if ((*whole)[last_row][static_cast<size_t>(column)]) {
                counter.set(first_column + column, last_row, colour);
            }
        }
    }
};

} // namespace viewer_names
