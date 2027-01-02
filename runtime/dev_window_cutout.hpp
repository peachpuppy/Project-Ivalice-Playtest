#pragma once
/* Pieces cut out of the picture on a DS screen: lettering, badges, figures. The picture has 256 x 192 pixels of
 * 0x00RRGGBB. No game art is stored here: every piece comes from the picture that the game has just drawn. */
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <vector>

namespace viewer_strip {

constexpr int screen_w = 256;
constexpr int screen_h = 192;
constexpr uint32_t opaque = 0xff000000u; // a pixel of a piece is 0xFFRRGGBB, or 0 where the piece is clear

// A piece, trimmed to what it holds.
struct Bits {
    // where it was on the DS screen
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    std::vector<uint32_t> px;

    bool empty() const { return w <= 0 || h <= 0; }

    uint32_t get(int column, int row) const {
        return px[static_cast<size_t>(row) * static_cast<size_t>(w) + static_cast<size_t>(column)];
    }

    void resize(int columns, int rows) {
        w = columns;
        h = rows;
        px.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0u);
    }

    void set(int column, int row, uint32_t pixel) {
        px[static_cast<size_t>(row) * static_cast<size_t>(w) + static_cast<size_t>(column)] = pixel;
    }

    bool operator==(const Bits& other) const {
        return x == other.x && y == other.y && w == other.w && h == other.h && px == other.px;
    }
};

inline uint32_t at(const uint32_t* screen, int x, int y) {
    return screen[y * screen_w + x] & 0xffffffu;
}

// One of the three colours of a pixel. `shift` is 16 for red, 8 for green and 0 for blue.
inline int channel(uint32_t rgb, int shift) {
    return static_cast<int>((rgb >> shift) & 255);
}

inline bool near_rgb(uint32_t a, uint32_t b, int tolerance = 10) {
    for (int shift = 0; shift < 24; shift += 8) {
        if (std::abs(channel(a, shift) - channel(b, shift)) > tolerance) {
            return false;
        }
    }
    return true;
}

inline bool is_one_of(uint32_t rgb, std::initializer_list<uint32_t> colours, int tolerance) {
    for (const uint32_t colour : colours) {
        if (near_rgb(rgb, colour, tolerance)) {
            return true;
        }
    }
    return false;
}

// Calls `visit(place)` for each of the eight neighbours of a pixel that lie inside a picture. A place is row * width +
// column.
template <class Visit>
void visit_neighbours(int place, int width, int height, Visit&& visit) {
    const int x = place % width;
    const int y = place / width;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (x + dx >= 0 && y + dy >= 0 && x + dx < width && y + dy < height) {
                visit((y + dy) * width + x + dx);
            }
        }
    }
}

// The pixels of the columns x0 to x1 - 1 and the rows y0 to y1 - 1 that `keep(rgb, x, y)` accepts.
template <class Keep>
Bits cut(const uint32_t* screen, int x0, int y0, int x1, int y1, Keep&& keep) {
    x0 = std::max(0, x0);
    y0 = std::max(0, y0);
    x1 = std::min(screen_w, x1);
    y1 = std::min(screen_h, y1);
    int left = x1;
    int top = y1;
    int right = x0 - 1;
    int bottom = y0 - 1;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            if (keep(at(screen, x, y), x, y)) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    Bits piece;
    if (right < left) {
        return piece;
    }
    piece.x = left;
    piece.y = top;
    piece.resize(right - left + 1, bottom - top + 1);
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            const uint32_t rgb = at(screen, x, y);
            if (keep(rgb, x, y)) {
                piece.set(x - left, y - top, opaque | rgb);
            }
        }
    }
    return piece;
}

// Whether the piece has a pixel at this place of the DS screen.
inline bool covers(const Bits& piece, int x, int y) {
    return !piece.empty() && x >= piece.x && x < piece.x + piece.w && y >= piece.y && y < piece.y + piece.h &&
           piece.get(x - piece.x, y - piece.y) != 0;
}

// Clears groups of fewer than `least` pixels that hang together.
inline void drop_specks(Bits& piece, int least) {
    std::vector<char> done(piece.px.size(), 0);
    std::vector<int> group;
    for (size_t i = 0; i < piece.px.size(); ++i) {
        if (!piece.px[i] || done[i]) {
            continue;
        }
        group.assign(1, static_cast<int>(i));
        done[i] = 1;
        for (size_t k = 0; k < group.size(); ++k) {
            visit_neighbours(group[k], piece.w, piece.h, [&](int place) {
                const auto next = static_cast<size_t>(place);
                if (piece.px[next] && !done[next]) {
                    done[next] = 1;
                    group.push_back(place);
                }
            });
        }
        if (static_cast<int>(group.size()) < least) {
            for (const int place : group) {
                piece.px[static_cast<size_t>(place)] = 0;
            }
        }
    }
}

// For each column of a piece: whether it has a pixel.
inline std::vector<char> filled_columns(const Bits& piece) {
    std::vector<char> is_filled(static_cast<size_t>(piece.w), 0);
    for (int y = 0; y < piece.h; ++y) {
        for (int x = 0; x < piece.w; ++x) {
            if (piece.get(x, y)) {
                is_filled[static_cast<size_t>(x)] = 1;
            }
        }
    }
    return is_filled;
}

// The columns `left` to `right` of a piece, without the empty rows above and below. One of them must have a pixel.
inline Bits keep_columns(const Bits& piece, int left, int right) {
    int top = piece.h;
    int bottom = -1;
    for (int y = 0; y < piece.h; ++y) {
        for (int x = left; x <= right; ++x) {
            if (piece.get(x, y)) {
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    Bits kept;
    kept.x = piece.x + left;
    kept.y = piece.y + top;
    kept.resize(right - left + 1, bottom - top + 1);
    for (int y = 0; y < kept.h; ++y) {
        for (int x = 0; x < kept.w; ++x) {
            kept.set(x, y, piece.get(left + x, top + y));
        }
    }
    return kept;
}

// Keeps the word around column `middle` of the screen. What is farther from it than a word space is no lettering.
inline void keep_word(Bits& piece, int middle) {
    if (piece.empty()) {
        return;
    }
    constexpr int word_space = 8; // the widest gap inside a name is 3 columns
    const std::vector<char> is_filled = filled_columns(piece);
    int start = -1;
    for (int distance = 0; start < 0 && distance <= word_space; ++distance) {
        for (const int x : {middle - piece.x - distance, middle - piece.x + distance}) {
            if (x >= 0 && x < piece.w && is_filled[static_cast<size_t>(x)]) {
                start = x;
            }
        }
    }
    if (start < 0) {
        return;
    }
    int left = start;
    int right = start;
    for (int x = start - 1; x >= 0 && left - x <= word_space; --x) {
        if (is_filled[static_cast<size_t>(x)]) {
            left = x;
        }
    }
    for (int x = start + 1; x < piece.w && x - right <= word_space; ++x) {
        if (is_filled[static_cast<size_t>(x)]) {
            right = x;
        }
    }
    piece = keep_columns(piece, left, right);
}

// Whether the game drew this piece with every pixel doubled. Then nearly every pixel has an equal one beside it and
// another above or below it, even if two layers (a figure and the crossed swords over it) start on different grids.
// Measured: at least 94.4% when doubled, at most 93.8% while a figure grows or shrinks, under 20% at its small size.
inline bool is_doubled(const Bits& piece) {
    int pixels = 0;
    int paired = 0;
    for (int y = 0; y < piece.h; ++y) {
        for (int x = 0; x < piece.w; ++x) {
            const uint32_t pixel = piece.get(x, y);
            if (!pixel) {
                continue;
            }
            const bool has_equal_beside =
                (x > 0 && piece.get(x - 1, y) == pixel) || (x + 1 < piece.w && piece.get(x + 1, y) == pixel);
            const bool has_equal_above_or_below =
                (y > 0 && piece.get(x, y - 1) == pixel) || (y + 1 < piece.h && piece.get(x, y + 1) == pixel);
            ++pixels;
            paired += has_equal_beside && has_equal_above_or_below;
        }
    }
    return pixels > 0 && paired * 1000 >= pixels * 941;
}

// How many blocks of 2 x 2 equal pixels there are on the grid that starts at this column and row.
inline int count_equal_blocks(const Bits& piece, int first_column, int first_row) {
    int count = 0;
    for (int y = first_row; y + 1 < piece.h; y += 2) {
        for (int x = first_column; x + 1 < piece.w; x += 2) {
            const uint32_t pixel = piece.get(x, y);
            count += pixel && pixel == piece.get(x + 1, y) && pixel == piece.get(x, y + 1) &&
                     pixel == piece.get(x + 1, y + 1);
        }
    }
    return count;
}

// A doubled piece at its real size. Every second pixel is exact for each layer, also when two layers start on different
// grids. We use the grid that most blocks agree with.
inline Bits halve(const Bits& piece) {
    int most = -1;
    int first_column = 0;
    int first_row = 0;
    for (int row = 0; row < 2; ++row) {
        for (int column = 0; column < 2; ++column) {
            const int count = count_equal_blocks(piece, column, row);
            if (count > most) {
                most = count;
                first_column = column;
                first_row = row;
            }
        }
    }
    Bits half;
    half.x = piece.x + first_column;
    half.y = piece.y + first_row;
    half.resize((piece.w - first_column + 1) / 2, (piece.h - first_row + 1) / 2);
    for (int y = 0; y < half.h; ++y) {
        for (int x = 0; x < half.w; ++x) {
            half.set(x, y, piece.get(first_column + 2 * x, first_row + 2 * y));
        }
    }
    return half;
}

} // namespace viewer_strip
