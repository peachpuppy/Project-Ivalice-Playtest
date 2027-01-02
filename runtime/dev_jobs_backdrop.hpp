#pragma once
// The game's roster (the floor with the units on it) behind every Unit Info page of ours: where it stands on our page,
// how to tell that the lower screen shows it, and how to read the pattern of its floor.

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace viewer_jobs {

// The floor is a pattern of diamonds in two colours, 32 columns wide and 16 rows high, shaded row by row. The top left
// corner of the picture always shows it, so its 16 rows are read there. Further down each row shows the next row of the
// pattern, but at row 96 the floor stands still for one row. So the pattern row and the two colours are read from each
// row itself: the first 32 columns that show the expected pattern row (or the one after it) in two colours close to
// those of the row above. A flat or two-coloured window of the game is never taken for the floor. A row that shows no
// floor anywhere goes on in the order of the pattern.
struct Floor {
    static constexpr int pattern_width = 32;
    static constexpr int pattern_rows = 16;
    static constexpr int pattern_size = pattern_width * pattern_rows;
    static constexpr int frame_rows = 192;

    std::array<bool, pattern_size> light{}; // pattern place is the light diamond colour
    std::array<uint8_t, frame_rows> row_pattern{};
    std::array<uint32_t, frame_rows> row_light{};
    std::array<uint32_t, frame_rows> row_dark{};

    bool at(int x, int y) const {
        return light[static_cast<size_t>(row_pattern[static_cast<size_t>(y)] * pattern_width + x % pattern_width)];
    }
};

// The two colours of a floor row. unset: not seen.
struct FloorColours {
    static constexpr uint32_t unset = 0xff000000u;
    uint32_t light = unset;
    uint32_t dark = unset;

    void take(const FloorColours& found) {
        if (found.light != unset) {
            light = found.light;
        }
        if (found.dark != unset) {
            dark = found.dark;
        }
    }
};

inline int brightness(uint32_t pixel) {
    return static_cast<int>(((pixel >> 16) & 255) + ((pixel >> 8) & 255) + (pixel & 255));
}

// No channel is more than `most` away.
inline bool is_close(uint32_t pixel, uint32_t expected, int most) {
    for (int shift = 0; shift < 24; shift += 8) {
        const int difference = static_cast<int>((pixel >> shift) & 255u) - static_cast<int>((expected >> shift) & 255u);
        if (difference < -most || difference > most) {
            return false;
        }
    }
    return true;
}

// Could this row be the next one of the same floor? A colour that one of the two rows does not show says nothing.
inline bool can_follow(const FloorColours& row, const FloorColours& above) {
    constexpr int most = 24;
    constexpr uint32_t unset = FloorColours::unset;
    return (row.light == unset || above.light == unset || is_close(row.light, above.light, most)) &&
           (row.dark == unset || above.dark == unset || is_close(row.dark, above.dark, most));
}

// The first colour of the row's first 32 columns, and the first other one. The same twice: there is only one.
inline std::array<uint32_t, 2> first_two_colours(const uint32_t* row) {
    const uint32_t first = row[0] & 0xffffffu;
    uint32_t second = first;
    for (int x = 1; x < Floor::pattern_width && second == first; ++x) {
        second = row[x] & 0xffffffu;
    }
    return {first, second};
}

// Which places of the frame's top left corner have the light colour of their row.
inline std::array<bool, Floor::pattern_size> read_diamonds(const uint32_t* wide, int stride) {
    int darkest = 1 << 30;
    int brightest = -1;
    for (int y = 0; y < Floor::pattern_rows; ++y) {
        for (int x = 0; x < Floor::pattern_width; ++x) {
            const int value = brightness(wide[static_cast<size_t>(y) * stride + x] & 0xffffffu);
            darkest = std::min(darkest, value);
            brightest = std::max(brightest, value);
        }
    }
    std::array<bool, Floor::pattern_size> is_light{};
    for (int y = 0; y < Floor::pattern_rows; ++y) {
        const uint32_t* row = wide + static_cast<size_t>(y) * stride;
        const auto [first, second] = first_two_colours(row);
        uint32_t light = brightness(first) > brightness(second) ? first : second;
        if (first == second) {
            // A row of one colour (the diamonds' tips meet) is all light or all dark: the nearer end of the corner's
            // range.
            const bool is_nearer_to_light = brightest - brightness(first) < brightness(first) - darkest;
            light = is_nearer_to_light ? first : FloorColours::unset;
        }
        for (int x = 0; x < Floor::pattern_width; ++x) {
            is_light[static_cast<size_t>(y * Floor::pattern_width + x)] = (row[x] & 0xffffffu) == light;
        }
    }
    return is_light;
}

// Do 32 columns of a row, from `left` on, show this row of the pattern in two colours?
inline bool read_floor_colours(const uint32_t* row, int left, const bool* is_light, FloorColours& found) {
    found = {};
    for (int x = left; x < left + Floor::pattern_width; ++x) {
        const uint32_t pixel = row[x] & 0xffffffu;
        uint32_t& colour = is_light[x % Floor::pattern_width] ? found.light : found.dark;
        if (colour == FloorColours::unset) {
            colour = pixel;
        } else if (pixel != colour) {
            return false;
        }
    }
    return found.light != found.dark;
}

// The first such place of the row whose colours can follow the row above.
inline bool find_floor(const uint32_t* row, int stride, const bool* is_light, const FloorColours& above,
                       FloorColours& found) {
    for (int left = 0; left + Floor::pattern_width <= stride; ++left) {
        if (read_floor_colours(row, left, is_light, found) && can_follow(found, above)) {
            return true;
        }
    }
    return false;
}

// Rows before the first one with a colour take that colour.
inline void fill_first_rows(std::array<uint32_t, Floor::frame_rows>& colours) {
    const auto is_set = [](uint32_t colour) { return colour != FloorColours::unset; };
    const auto first = std::find_if(colours.begin(), colours.end(), is_set);
    std::fill(colours.begin(), first, first == colours.end() ? FloorColours::unset : *first);
}

inline Floor floor_of(const uint32_t* wide, int stride) {
    Floor floor;
    floor.light = read_diamonds(wide, stride);
    FloorColours colours;
    int pattern = Floor::pattern_rows - 1; // the first row of the frame is the first of the pattern
    for (int y = 0; y < Floor::frame_rows; ++y) {
        const uint32_t* row = wide + static_cast<size_t>(y) * stride;
        const bool is_in_corner = y < Floor::pattern_rows;
        const int expected = (pattern + 1) % Floor::pattern_rows;
        pattern = expected;
        const int most_slip = is_in_corner ? 0 : 1;
        for (int slip = 0; slip <= most_slip; ++slip) {
            const int pattern_row = (expected + slip) % Floor::pattern_rows;
            const bool* is_light = floor.light.data() + pattern_row * Floor::pattern_width;
            FloorColours found;
            if (find_floor(row, stride, is_light, is_in_corner ? FloorColours{} : colours, found)) {
                pattern = pattern_row;
                colours.take(found);
                break;
            }
        }
        const auto place = static_cast<size_t>(y);
        floor.row_pattern[place] = static_cast<uint8_t>(pattern);
        floor.row_light[place] = colours.light;
        floor.row_dark[place] = colours.dark;
    }
    fill_first_rows(floor.row_light);
    fill_first_rows(floor.row_dark);
    return floor;
}

// Every page shows the game's 16:9 picture of the roster at this one place, whole, so nothing moves when one page takes
// over from another: at the left edge, its last row on our last row. Over it (24 rows) and at its right (42 columns)
// the game's own floor goes on (dev_roster_floor.hpp). Where that is not known, our page is black there.
constexpr int roster_x = 0;
constexpr int roster_y = 24;
constexpr uint32_t outside_frame = 0x000000;

// The floor around the picture on the screen, as large as our page. The windows set it before the pages are drawn.
// frame: how many columns the game's picture has. No pixels: not known.
struct FloorBeyond {
    const uint32_t* pixel = nullptr;
    int frame = 0;
};

inline FloorBeyond floor_beyond;

inline void roster_scene(std::vector<uint32_t>& canvas, const uint32_t* wide, int stride) {
    constexpr int width = 384;
    constexpr int height = 216;
    canvas.assign(static_cast<size_t>(width) * height, outside_frame);
    if (!wide || stride < 256) {
        return;
    }
    const int left = roster_x;
    for (int frame_y = 0; frame_y < 192; ++frame_y) {
        const int y = frame_y + roster_y;
        if (y < 0 || y >= height) {
            continue;
        }
        const uint32_t* row = wide + static_cast<size_t>(frame_y) * stride;
        uint32_t* to = canvas.data() + static_cast<size_t>(y) * width;
        for (int frame_x = 0; frame_x < stride; ++frame_x) {
            const int x = frame_x + left;
            if (x >= 0 && x < width) {
                to[x] = row[frame_x] & 0xffffffu;
            }
        }
    }
    const FloorBeyond beyond = floor_beyond;
    if (!beyond.pixel || beyond.frame != stride) {
        return;
    }
    std::copy_n(beyond.pixel, static_cast<size_t>(roster_y) * width, canvas.data());
    for (int y = roster_y; y < height && stride < width; ++y) {
        std::copy_n(beyond.pixel + static_cast<size_t>(y) * width + stride, width - stride,
                    canvas.data() + static_cast<size_t>(y) * width + stride);
    }
}

// Of a row's first 32 columns. -1: there is a third colour.
inline int count_light_pixels(const uint32_t* row, uint32_t light, uint32_t dark) {
    int count = 0;
    for (int x = 0; x < Floor::pattern_width; ++x) {
        const uint32_t pixel = row[x] & 0xffffffu;
        if (pixel != light && pixel != dark) {
            return -1;
        }
        count += pixel == light;
    }
    return count;
}

// Is the roster on the lower screen? Its floor is in the top left corner then: the two colours of the diamonds, whose
// light part is 0, 4, ..., 28, 30, 28, ..., 4 pixels wide in the 16 rows. A dark picture between two pages, the Item
// List or a battle has something else there. The shading can change inside the corner, so each row has its own two
// colours, close to those of the row above.
inline bool roster_floor(const uint32_t* wide, int stride) {
    if (!wide || stride < Floor::pattern_width) {
        return false;
    }
    static constexpr int light_widths[Floor::pattern_rows] = {0,  4,  8,  12, 16, 20, 24, 28,
                                                              30, 28, 24, 20, 16, 12, 8,  4};
    constexpr int most = 8; // the shading from one row to the next
    uint32_t light = 0;
    uint32_t dark = wide[0] & 0xffffffu;
    for (int y = 0; y < Floor::pattern_rows; ++y) {
        const uint32_t* row = wide + static_cast<size_t>(y) * stride;
        const auto [first, second] = first_two_colours(row);
        const bool has_one_colour = first == second;
        const bool is_first_row = y == 0; // the diamonds' tips meet: one colour, the dark one
        if (has_one_colour != is_first_row) {
            return false;
        }
        if (is_first_row) {
            continue;
        }
        const uint32_t row_light = brightness(first) > brightness(second) ? first : second;
        const uint32_t row_dark = row_light == first ? second : first;
        if (!is_close(row_dark, dark, most) || (y > 1 && !is_close(row_light, light, most))) {
            return false;
        }
        if (count_light_pixels(row, row_light, row_dark) != light_widths[y]) {
            return false;
        }
        light = row_light;
        dark = row_dark;
    }
    return true;
}

} // namespace viewer_jobs
