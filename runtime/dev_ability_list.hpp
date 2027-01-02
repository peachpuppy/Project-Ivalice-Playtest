#pragma once
// The abilities a unit has learned of one set, as the DS lists them on its upper screen: two columns, each name with its
// AP bar or MASTER sign below it. Our cards show one column with the bar or sign beside the name. The list is only
// rearranged here; which abilities it has, their bars and their signs are the game's. Called by dev_ability_cards.hpp.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace viewer_ability_list {
constexpr int pitch=256, height=192, top=96, line=12;
// Each cell is 24 rows high: a name and, below it, its bar or mark. The accent of a French or Spanish capital ("Étourdir")
// begins in the last row of the cell above it, where nothing of that cell's own bar or mark touches it. For the first two
// names that is the row above the list, where the page's heading ends; the heading has another colour than the letters.
inline bool is_accent_of_next_name(const uint32_t* screen,int x,int y,uint32_t background){
    const bool is_last_row_of_cell = y>=top-1 && (y-top+2*line)%(2*line)==2*line-1;
    if(!is_last_row_of_cell || y+1>=height)return false;
    const auto has_ink=[&](int column,int row){return (screen[row*pitch+column]&0xffffffu)!=background;};
    const auto has_ink_near=[&](int row){return has_ink(x-1,row) || has_ink(x,row) || has_ink(x+1,row);};
    const auto is_same_colour=[&](int column){return ((screen[(y+1)*pitch+column]^screen[y*pitch+x])&0xffffffu)==0;};
    const bool goes_on_below = is_same_colour(x-1) || is_same_colour(x) || is_same_colour(x+1);
    const bool stands_free_above = y<top || !has_ink_near(y-1); // over the first two names stand the heading's letters
    return has_ink(x,y) && stands_free_above && goes_on_below;
}

// ---- Names and marks -------------------------------------------------------------------------------------------------

// The tails of low letters (g, j, p, q, y, the cedilla, a comma) reach two rows into the half of the cell that holds the
// bar or the sign. A name is read with them, and with the row above the cell, where the accents of capitals begin.
constexpr int tail_rows = 2, accent_rows = 1;
constexpr int cell_columns = 127;

// Some rows of one cell with only the name or only the mark in them; everything else is `empty`.
struct Layer {
    static constexpr int max_rows = accent_rows + line + tail_rows;
    static constexpr uint32_t empty = 0xffffffffu;
    std::array<uint32_t, static_cast<size_t>(max_rows) * cell_columns> pixels;

    Layer() { pixels.fill(empty); }
    uint32_t& at(int column, int row) { return pixels[static_cast<size_t>(row * cell_columns + column)]; }
    uint32_t at(int column, int row) const { return pixels[static_cast<size_t>(row * cell_columns + column)]; }
};

// The part of a cell's width that has something in it.
struct Columns {
    int x = 0;
    int w = 0;
};

// The colours of the letters, learned from the rows of the name itself: no bar or sign reaches there. So it does not
// matter whether the page is bright or in the middle of a fade.
struct LetterColours {
    static constexpr int max_count = 4;
    std::array<uint32_t, max_count> colours{};
    int count = 0;
    bool has_too_many = false;

    bool contains(uint32_t colour) const {
        return std::find(colours.begin(), colours.begin() + count, colour) != colours.begin() + count;
    }
    void add(uint32_t colour) {
        if (contains(colour)) {
            return;
        }
        if (count == max_count) {
            has_too_many = true;
            return;
        }
        colours[static_cast<size_t>(count++)] = colour;
    }
    static uint32_t brightness(uint32_t colour) {
        return (colour >> 16 & 255u) + (colour >> 8 & 255u) + (colour & 255u);
    }
    // The game writes in two colours, a light one for the strokes and a dark one around them.
    bool has_stroke_and_outline() const { return count == 2; }
    uint32_t stroke() const { return brightness(colours[0]) > brightness(colours[1]) ? colours[0] : colours[1]; }
    uint32_t outline() const { return brightness(colours[0]) > brightness(colours[1]) ? colours[1] : colours[0]; }
};

// The game lays the sign over the name, and the tip of its star can hide a stroke of a tail. In the game's font there are
// only these tails. Each is seen from its stroke in the name's last row: three columns to the left up to one to the
// right. '#' stroke, 'o' outline, '.' nothing or outline, '?' may belong to the letter before.
struct Tail {
    const char* above; // the row above the name's last row
    const char* below; // the first row of the tail
};
constexpr Tail tails[] = {
    {"?###.", "o##oo"}, // g
    {"?###.", "..o#o"}, // q
    {"??.##", "??o#o"}, // p
    {"??..#", "?o#oo"}, // y
    {"??.#.", "?o#oo"}, // j and the comma
    {"?.###", "?o##o"}, // the cedilla
};
constexpr int tail_columns = 5, stroke_column = 3;

// One ability of the DS list.
class Cell {
public:
    Layer name; // row 0 is the row above the cell
    Layer mark;
    Columns name_columns, mark_columns;
    bool is_readable = true;

    Cell(const uint32_t* screen, int left, int right, int y, uint32_t background)
        : screen_(screen), left_(left), width_(right - left), y_(y), background_(background) {
        read_name();
        read_tails_and_mark();
        restore_hidden_tails();
        name_columns = columns_of(name, accent_rows, Layer::max_rows);
        mark_columns = columns_of(mark, 0, line);
    }

private:
    const uint32_t* screen_;
    int left_, width_, y_;
    uint32_t background_;
    LetterColours letters_;

    uint32_t pixel(int column, int row) const { return screen_[(y_ + row) * pitch + left_ + column]; }
    uint32_t colour(int column, int row) const { return pixel(column, row) & 0xffffffu; }
    bool is_accent(int column, int row) const {
        return is_accent_of_next_name(screen_, left_ + column, y_ + row, background_);
    }
    // Something of the bar or the sign is here, so a tail below it cannot be seen.
    bool is_hidden(int column, int row) const {
        return colour(column, row) != background_ && !letters_.contains(colour(column, row));
    }
    uint32_t& name_at(int column, int row) { return name.at(column, accent_rows + row); }

    void read_name() {
        for (int column = 0; column < width_; ++column) {
            if (is_accent(column, -1)) {
                name_at(column, -1) = pixel(column, -1);
            }
            for (int row = 0; row < line; ++row) {
                if (colour(column, row) != background_) {
                    name_at(column, row) = pixel(column, row);
                    letters_.add(colour(column, row));
                }
            }
        }
        is_readable = !letters_.has_too_many;
    }

    void read_tails_and_mark() {
        for (int row = line; row < 2 * line; ++row) {
            for (int column = 0; column < width_; ++column) {
                if (colour(column, row) == background_ || is_accent(column, row)) {
                    continue;
                }
                const bool is_tail = row < line + tail_rows && letters_.contains(colour(column, row));
                (is_tail ? name_at(column, row) : mark.at(column, row - line)) = pixel(column, row);
            }
        }
    }

    bool is_stroke(int column, int row) const {
        return column >= 0 && column < width_ && row >= 0 &&
               (name.at(column, accent_rows + row) & 0xffffffu) == letters_.stroke();
    }

    // Do the pixels that can be seen agree with this tail, for a stroke of the name's last row in this column?
    bool fits(const Tail& tail, int stroke_x) const {
        for (int i = 0; i < tail_columns; ++i) {
            const int column = stroke_x - stroke_column + i;
            if (tail.above[i] != '?' && is_stroke(column, line - 2) != (tail.above[i] == '#')) {
                return false;
            }
            if (tail.below[i] == '?' || column < 0 || column >= width_ || is_hidden(column, line)) {
                continue;
            }
            const char seen = colour(column, line) == background_ ? '.' : is_stroke(column, line) ? '#' : 'o';
            if (seen != tail.below[i]) {
                return false;
            }
        }
        return true;
    }

    bool touches_stroke(int column, int row) const {
        for (int y = row - 1; y <= row + 1 && y < line + tail_rows; ++y) {
            if (is_stroke(column - 1, y) || is_stroke(column, y) || is_stroke(column + 1, y)) {
                return true;
            }
        }
        return false;
    }

    void restore_hidden_tails() {
        if (!letters_.has_stroke_and_outline()) {
            return;
        }
        for (int x = 0; x < width_; ++x) {
            if (!is_stroke(x, line - 1)) {
                continue;
            }
            const auto fits_here = [&](const Tail& tail) { return fits(tail, x); };
            const auto tail = std::find_if(std::begin(tails), std::end(tails), fits_here);
            for (int i = 0; tail != std::end(tails) && i < tail_columns; ++i) {
                const int column = x - stroke_column + i;
                if (tail->below[i] == '#' && column >= 0 && column < width_ && is_hidden(column, line)) {
                    name_at(column, line) = letters_.stroke();
                }
            }
        }
        for (int row = line; row < line + tail_rows; ++row) {
            for (int column = 0; column < width_; ++column) {
                if (is_hidden(column, row) && !is_stroke(column, row) && touches_stroke(column, row)) {
                    name_at(column, row) = letters_.outline();
                }
            }
        }
    }

    Columns columns_of(const Layer& layer, int first_row, int end_row) const {
        int first = width_, last = -1;
        for (int row = first_row; row < end_row; ++row) {
            for (int column = 0; column < width_; ++column) {
                if (layer.at(column, row) != Layer::empty) {
                    first = std::min(first, column);
                    last = std::max(last, column);
                }
            }
        }
        return {first, std::max(0, last - first + 1)};
    }
};

// ---- The list in one column ------------------------------------------------------------------------------------------

constexpr int max_cells = 8;
constexpr int list_x = 15, list_columns = 240, name_x = 18, marks_end_x = 250, min_gap = 4;

// Is this the page of a set's abilities, with its blue ground and its edges, and nothing across both columns?
inline bool is_ability_page(const uint32_t* screen) {
    const auto colour = [&](int x, int y) { return screen[y * pitch + x] & 0xffffffu; };
    const uint32_t surround = colour(13, top), edge = colour(14, top), background = colour(15, top);
    const uint32_t red = background >> 16, green = background >> 8 & 255u, blue = background & 255u;
    if (!(red < green && green < blue) || edge == background || surround == edge || surround == background) {
        return false;
    }
    for (int y = top; y < height; ++y) {
        if (colour(13, y) != surround || colour(14, y) != edge || colour(255, y) != edge ||
            colour(142, y) != background || colour(143, y) != background) {
            return false;
        }
    }
    return true;
}

inline void draw_layer(const Layer& layer, Columns columns, int rows, uint32_t* to) {
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns.w; ++column) {
            const uint32_t pixel = layer.at(columns.x + column, row);
            if (pixel != Layer::empty) {
                to[row * pitch + column] = pixel;
            }
        }
    }
}

// The game puts six abilities on a page and turns to the next one for more. The lines of a fuller page would be lower.
constexpr int abilities_on_a_page = 6;
constexpr int line_height = 16;

// The caller knows from the game's state that this is the list of a set. Gives back `screen` itself when the list has to
// stay as the DS shows it: on another page, or if a name and its mark had no room side by side.
inline const uint32_t* compose(const uint32_t* screen, std::vector<uint32_t>& out) {
    if (!screen || !is_ability_page(screen)) {
        return screen;
    }
    const uint32_t background = screen[top * pitch + list_x] & 0xffffffu;
    std::vector<Cell> cells;
    cells.reserve(max_cells);
    for (int y = top; y < height; y += 2 * line) {
        for (const auto [left, right] : {std::array{15, 142}, std::array{144, 255}}) {
            const Cell cell(screen, left, right, y, background);
            if (!cell.name_columns.w && !cell.mark_columns.w) {
                continue;
            }
            const bool has_room = name_x + cell.name_columns.w + min_gap <= marks_end_x - cell.mark_columns.w;
            if (!cell.name_columns.w || !cell.is_readable || !has_room) {
                return screen;
            }
            cells.push_back(cell);
        }
    }
    if (cells.empty()) {
        return screen;
    }
    out.assign(screen, screen + pitch * height);
    for (int y = top - accent_rows; y < height; ++y) {
        std::fill_n(out.data() + y * pitch + list_x, list_columns, screen[top * pitch + list_x]);
    }
    const bool is_overfull = cells.size() > abilities_on_a_page;
    int y = top;
    for (const Cell& cell : cells) {
        const int name_rows = std::min(Layer::max_rows, height - y + accent_rows);
        draw_layer(cell.name, cell.name_columns, name_rows, out.data() + (y - accent_rows) * pitch + name_x);
        draw_layer(cell.mark, cell.mark_columns, line, out.data() + y * pitch + marks_end_x - cell.mark_columns.w);
        y += is_overfull ? line : line_height;
    }
    return out.data();
}
} // namespace viewer_ability_list
