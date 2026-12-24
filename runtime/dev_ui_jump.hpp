#pragma once
// A self-check of the 16:9 presentation: does a piece of the game's interface jump although it does not jump on
// the DS?
//
// The presentation moves menus, cards and buttons to the edges of the wide picture. How far a piece stands from
// its DS place may change by a few columns a picture only (dev_ui::glide). This file compares every picture
// with the one before it, as it is really drawn, and names each piece whose distance changed faster. It only
// watches: nothing on the screen depends on it. Called by dev_geometry.cpp once per picture, after all pieces
// have their places. Pure logic (tests/dev_ui_jump_test.cpp).
//
// Not covered: a piece that is new in this picture; pictures in which the presentation moves nothing at all,
// and the step to and from them; the big world map and its dial (dev_world_map_jump.hpp); the area map's text,
// which gets its own layout later; and the cards that the window draws itself.
// How to read the lines, and which of them are known: docs/UI_JUMP_LINES.md.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dev_ui_jump {

constexpr int max_pieces = 2048;     // as many as the DS can draw
constexpr int max_lines = 4;         // per picture: a torn page has hundreds of letters
constexpr int allowed_step = 8;      // columns a picture; the glide's own step
constexpr int search_reach = 64;     // the game draws its pieces in nearly the same order every picture
constexpr int same_size_margin = 24; // a window that opens grows by up to this much a picture
constexpr int farthest_move = 160;   // sum over all four edges; farther away it is another piece of the same picture
constexpr int same_window_depth = 16384; // two text boxes in the same place are farther apart in depth
constexpr int ds_last_column = 255;

// One piece. Columns count from the left edge of the DS screen, so the wide picture begins at -43.
struct Piece {
    int left = 0, top = 0, right = 0, bottom = 0; // on the DS
    int wide_left = 0, wide_right = 0;            // as it is drawn
    uint32_t picture = 0;                         // what it is cut from: palette and texture format
    int depth = 0;
    int group = 0;                                // pieces that move together
};

struct Jump {
    Piece before, now;
    bool at_right_edge = false; // which of its edges jumped farther
    int columns = 0;            // how much farther than on the DS
    int pieces = 0;             // of the same group, with it
};

inline int distance_on_ds(const Piece& a, const Piece& b) {
    const int across = std::abs(a.left - b.left) + std::abs(a.right - b.right);
    const int down = std::abs(a.top - b.top) + std::abs(a.bottom - b.bottom);
    return across + down;
}

inline bool share_rows(const Piece& a, const Piece& b) {
    return a.top <= b.bottom + 1 && b.top <= a.bottom + 1;
}

inline bool can_be_the_same(const Piece& a, const Piece& b) {
    if (a.picture != b.picture || std::abs(a.depth - b.depth) > same_window_depth) {
        return false;
    }
    if (!share_rows(a, b)) {
        return false; // all letters are cut from one picture: when a list fills, they are not those of the line below
    }
    const int wider = std::abs((a.right - a.left) - (b.right - b.left));
    const int taller = std::abs((a.bottom - a.top) - (b.bottom - b.top));
    return wider <= same_size_margin && taller <= same_size_margin && distance_on_ds(a, b) <= farthest_move;
}

// How much farther an edge moved than on the DS. While it is outside the DS screen nobody sees it move there:
// the end of a bar that slides in from outside may rest at the wide picture's edge meanwhile. The smaller of
// the two readings counts.
inline int extra_step(int ds_before, int wide_before, int ds_now, int wide_now) {
    const int step = (wide_now - ds_now) - (wide_before - ds_before);
    const int visible_before = std::clamp(ds_before, 0, ds_last_column);
    const int visible_now = std::clamp(ds_now, 0, ds_last_column);
    const int visible_step = (wide_now - visible_now) - (wide_before - visible_before);
    return std::abs(visible_step) < std::abs(step) ? visible_step : step;
}

class Watch {
public:
    void forget() {
        count_ = 0;
    }

    // `pieces[0..count)`: this picture. Returns how many jumps were put into `jumps`.
    int see(uint64_t frame, const Piece* pieces, int count, std::array<Jump, max_lines>& jumps) {
        count = std::min(count, max_pieces);
        const bool follows = count_ > 0 && frame == frame_ + 1;
        int found = 0;
        if (follows) {
            find_partners(pieces, count);
            for (int i = 0; i < count; ++i) {
                add(pieces, i, jumps, found);
            }
        }
        std::copy(pieces, pieces + count, before_.begin());
        count_ = count;
        frame_ = frame;
        return found;
    }

private:
    std::array<Piece, max_pieces> before_{};
    std::array<int, max_pieces> partner_{};  // for each piece of this picture: the same one in the picture before, or -1
    std::array<int, max_pieces> claimed_{};  // for each piece of the picture before: who claims it, or -1
    int count_ = 0;
    uint64_t frame_ = 0;

    // Two letters can look alike to us, so a pair counts only if each is the nearest one for the other.
    void find_partners(const Piece* pieces, int count) {
        std::fill(claimed_.begin(), claimed_.begin() + count_, -1);
        int expected = 0;
        for (int i = 0; i < count; ++i) {
            partner_[slot(i)] = nearest_before(pieces[i], expected);
            const int found = partner_[slot(i)];
            if (found < 0) {
                continue;
            }
            expected = found + 1;
            int& owner = claimed_[slot(found)];
            const Piece& was = before_[slot(found)];
            if (owner < 0 || distance_on_ds(pieces[i], was) < distance_on_ds(pieces[owner], was)) {
                owner = i;
            }
        }
    }

    int nearest_before(const Piece& piece, int expected) const {
        const int first = std::max(0, expected - search_reach);
        const int last = std::min(count_, expected + search_reach);
        int nearest = -1;
        int shortest = farthest_move + 1;
        if (expected < count_ && can_be_the_same(piece, before_[slot(expected)])) {
            nearest = expected;
            shortest = distance_on_ds(piece, before_[slot(expected)]);
        }
        for (int i = first; i < last && shortest > 0; ++i) {
            const Piece& was = before_[slot(i)];
            if (can_be_the_same(piece, was) && distance_on_ds(piece, was) < shortest) {
                nearest = i;
                shortest = distance_on_ds(piece, was);
            }
        }
        return nearest;
    }

    void add(const Piece* pieces, int i, std::array<Jump, max_lines>& jumps, int& found) const {
        const int partner = partner_[slot(i)];
        if (partner < 0 || claimed_[slot(partner)] != i) {
            return;
        }
        const Piece& was = before_[slot(partner)];
        const Piece& now = pieces[i];
        const int left_step = extra_step(was.left, was.wide_left, now.left, now.wide_left);
        const int right_step = extra_step(was.right, was.wide_right, now.right, now.wide_right);
        const bool at_right_edge = std::abs(right_step) > std::abs(left_step);
        const int columns = at_right_edge ? right_step : left_step;
        if (std::abs(columns) <= allowed_step) {
            return;
        }
        for (int k = 0; k < found; ++k) {
            Jump& known = jumps[slot(k)];
            if (known.now.group == now.group && known.columns == columns) {
                ++known.pieces;
                return;
            }
        }
        if (found < max_lines) {
            jumps[slot(found++)] = {was, now, at_right_edge, columns, 1};
        }
    }

    static size_t slot(int i) {
        return static_cast<size_t>(i);
    }
};

inline void print(std::FILE* file, uint64_t frame, const Jump& jump) {
    const Piece& was = jump.before;
    const Piece& now = jump.now;
    const bool right = jump.at_right_edge;
    std::fprintf(file, "DEV_UI_JUMP frame=%llu card=%d,%d..%d,%d edge=%s from=%d to=%d ds_from=%d ds_to=%d columns=%d pieces=%d\n",
                 static_cast<unsigned long long>(frame), now.left, now.top, now.right, now.bottom, right ? "right" : "left",
                 right ? was.wide_right : was.wide_left, right ? now.wide_right : now.wide_left,
                 right ? was.right : was.left, right ? now.right : now.left, jump.columns, jump.pieces);
}

} // namespace dev_ui_jump
