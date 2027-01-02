#pragma once
// The B button at the right edge of the Pub's pages, whole also where the game's Gil bar lies over it.
//
// After a party was dispatched, the game comes back to the Quest Roster and leaves its Gil bar at the bottom of the DS
// lower screen. The bar covers the button from its eighth row on, and our cards copy the button from that screen. The
// button looks the same on every page and in every language, so the last whole one is kept, and the covered rows are
// put back before a card is drawn. How far in the button is, is read from the rows above the bar: they are never
// covered, so this holds too while the button or the bar slides. A state saved under the bar has the button with it
// (dev_pub_resume.hpp), so a new session that begins there knows it as well.
#include <algorithm>
#include <array>
#include <vector>

#include "dev_pub_footers.hpp"
#include "dev_pub_resume.hpp"

namespace viewer_pub_cards {

class BackButton {
public:
    // The DS lower screen with the whole button in it: `lower` itself when nothing covers the button. `frame`: the
    // number of this picture, or 0.
    const uint32_t* uncover(const uint32_t* lower, uint64_t frame = 0) {
        take_from_saved_state();
        const FooterPiece piece = find_footer_piece(lower, true);
        if (is_whole(piece)) {
            keep(lower, piece);
            return lower;
        }
        const int hidden_columns = find_place(lower, piece);
        if (hidden_columns < 0 || !is_covered(lower, hidden_columns)) {
            return lower;
        }
        pub_resume::covered_button.button = button;
        pub_resume::covered_button.shown = frame;
        picture.assign(lower, lower + 256 * 192);
        for (int row = 0; row < rows; ++row) {
            for (int column = hidden_columns; column < reach_of(row); ++column) {
                picture[index_of(row, column - hidden_columns)] = button_at(row, column);
            }
        }
        return picture.data();
    }

private:
    static constexpr int rows = static_cast<int>(pub_resume::button_rows);
    static constexpr int columns = static_cast<int>(pub_resume::button_columns);
    static constexpr int shortest_row = 24;
    static constexpr int top = 192 - rows;
    static constexpr int rows_over_bar = 7; // the bar begins at row 180

    pub_resume::Button button;
    bool is_known = false;
    std::vector<uint32_t> picture;

    static size_t index_of(int row, int column) { return static_cast<size_t>((top + row) * 256 + 255 - column); }

    int reach_of(int row) const { return static_cast<int>(button.reach[static_cast<size_t>(row)]); }

    uint32_t button_at(int row, int column) const {
        return button.pixels[static_cast<size_t>(row * columns + column)];
    }

    void take_from_saved_state() {
        auto& saved = pub_resume::covered_button;
        const auto is_length = [](uint32_t reach) { return reach >= shortest_row && reach <= columns; };
        if (saved.is_loaded && !is_known) {
            is_known = std::all_of(saved.button.reach.begin(), saved.button.reach.end(), is_length);
            button = saved.button;
        }
        saved.is_loaded = false;
    }

    // At rest, with all its rows. The bar has none of the button's colours, so a covered row is empty.
    static bool is_whole(const FooterPiece& piece) {
        const bool has_all_rows = std::all_of(piece.reach.begin() + top, piece.reach.end(),
                                              [](int count) { return count >= shortest_row; });
        return piece.first_row == top && piece.max_reach == columns && has_all_rows;
    }

    void keep(const uint32_t* lower, const FooterPiece& piece) {
        std::transform(piece.reach.begin() + top, piece.reach.end(), button.reach.begin(),
                       [](int count) { return static_cast<uint32_t>(count); });
        for (int row = 0; row < rows; ++row) {
            for (int column = 0; column < columns; ++column) {
                button.pixels[static_cast<size_t>(row * columns + column)] = lower[index_of(row, column)] & 0xffffffu;
            }
        }
        is_known = true;
    }

    // How many of the button's columns are still outside the screen; -1 when the rows above the bar are not its own.
    int find_place(const uint32_t* lower, const FooterPiece& piece) const {
        constexpr int widest = rows_over_bar - 1;
        const int seen = piece.reach[static_cast<size_t>(top + widest)];
        const int hidden_columns = reach_of(widest) - seen;
        if (!is_known || !seen || hidden_columns < 0) {
            return -1;
        }
        return is_same(lower, hidden_columns, 0, rows_over_bar) ? hidden_columns : -1;
    }

    bool is_covered(const uint32_t* lower, int hidden_columns) const {
        return !is_same(lower, hidden_columns, rows_over_bar, rows);
    }

    bool is_same(const uint32_t* lower, int hidden_columns, int first_row, int end_row) const {
        for (int row = first_row; row < end_row; ++row) {
            for (int column = hidden_columns; column < reach_of(row); ++column) {
                if ((lower[index_of(row, column - hidden_columns)] & 0xffffffu) != button_at(row, column)) {
                    return false;
                }
            }
        }
        return true;
    }
};

} // namespace viewer_pub_cards
