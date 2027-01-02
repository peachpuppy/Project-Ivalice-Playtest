#pragma once
// Reads words from a picture by the exact shapes of their letters. Used by the check "which words of the two DS
// screens stand nowhere in the 16:9 picture?" (window_watcher.cpp). The letters are pixel art, so no guessing is
// needed: a letter is there when all its ink pixels have one colour and none of the empty pixels around the ink has
// that colour. The same reader works on a picture that was enlarged, also by 3.375 or another number that is not
// whole.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace word_check {

struct Picture {
    const uint32_t* pixels = nullptr;
    int width = 0, height = 0;
    bool contains(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
    uint32_t at(int x, int y) const {
        return pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
    }
};

struct Cell {
    int x, y;
};

// One letter of a font. All cells count from its first ink pixel: the leftmost one in the highest row with ink.
struct Letter {
    std::string text;
    int advance = 0;             // from this letter to the next one
    int first_x = 0, first_y = 0; // the first ink pixel, from the pen and from the top of the line
    std::vector<Cell> ink, empty;
    bool is_letter = true, is_bar = false; // not a mark such as a dash; only one upright bar
};

inline bool is_mark(const std::string& text) {
    const auto first = static_cast<uint8_t>(text[0]);
    if (text.size() == 1) return !std::isalnum(first);
    return first != 0xc3 && first != 0xc5; // the accented letters of French and Spanish begin with these two bytes
}

struct Font {
    std::string name;
    int space = 3;
    std::vector<Letter> letters;
};

// rows: '#' is ink, everything else is empty. The columns right beside the ink count as empty too; one further may
// already belong to the next letter.
inline Letter make_letter(const std::string& text, const std::vector<std::string>& rows, int advance, int top = 0) {
    Letter letter;
    letter.text = text;
    letter.advance = advance;
    const auto is_ink = [&](int x, int y) {
        return x >= 0 && x < static_cast<int>(rows[y].size()) && rows[y][x] == '#';
    };
    int left = 99, right = -1, first_row = -1, last_row = -1;
    for (int y = 0; y < static_cast<int>(rows.size()); ++y) {
        const size_t first = rows[y].find('#'), last = rows[y].rfind('#');
        if (first == std::string::npos) continue;
        if (first_row < 0) first_row = y, letter.first_x = static_cast<int>(first), letter.first_y = top + y;
        left = std::min(left, static_cast<int>(first));
        right = std::max(right, static_cast<int>(last));
        last_row = y;
    }
    for (int y = std::max(0, first_row); y <= last_row; ++y) {
        for (int x = left - 1; x <= right + 1; ++x) {
            (is_ink(x, y) ? letter.ink : letter.empty).push_back({x - letter.first_x, top + y - letter.first_y});
        }
    }
    letter.is_letter = !is_mark(text);
    letter.is_bar = left == right;
    return letter;
}

// One line of letters as it was found.
struct Line {
    std::string text, font;
    int x = 0, y = 0, right = 0, bottom = 0; // in pixels of the picture
    uint32_t colour = 0;
    int letters = 0;           // real letters and digits, not marks
    int ink = 0;               // their ink pixels
    int bars = 0;              // letters that are nothing but one upright bar (l, I, |)
    std::vector<int> left_of; // where each byte of the text begins
    // Stray pixels of a scene look like a mark, a bar or a tiny letter now and then. A real line has more ink.
    bool is_text() const {
        const bool is_number = text.find_first_of("0123456789") != std::string::npos;
        return letters > bars && ink >= (letters > 1 ? 14 : is_number ? 9 : 16);
    }
};

class Reader {
public:
    explicit Reader(std::vector<Font> all_fonts) : fonts(std::move(all_fonts)) {
        for (const Font& font : fonts) {
            for (const Letter& letter : font.letters) {
                if (!letter.ink.empty()) entries.push_back({&font, &letter});
            }
        }
        sort_by_first_rows();
    }
    Reader(const Reader&) = delete;

    // The lines of real text. scale: how many pixels of the picture are one pixel of the letters.
    std::vector<Line> read(const Picture& picture, double scale) const {
        std::vector<Hit> hits;
        for (int y = 0; y < picture.height; ++y) {
            for (int x = 0; x < picture.width; ++x) {
                const uint32_t colour = picture.at(x, y);
                const bool starts_here = (x == 0 || picture.at(x - 1, y) != colour) &&
                                         (y == 0 || picture.at(x, y - 1) != colour);
                if (starts_here) look_at(picture, scale, x, y, colour, hits);
            }
        }
        return without_double_readings(lines_of(hits, scale));
    }

    // How many ink pixels of the letter are missing; -1 when it is not this letter. The outline of the next letter can
    // cover one pixel of a large letter.
    static int misses(const Picture& picture, double scale, int x, int y, uint32_t colour, const Letter& letter) {
        constexpr size_t large = 12;
        const int allowed = letter.ink.size() >= large ? 1 : 0;
        int missing = 0;
        for (const Cell& cell : letter.ink) {
            if (!has_colour(picture, scale, x, y, cell, colour) && ++missing > allowed) return -1;
        }
        for (const Cell& cell : letter.empty) {
            if (has_colour(picture, scale, x, y, cell, colour)) return -1;
        }
        return missing;
    }

private:
    struct Entry {
        const Font* font;
        const Letter* letter;
    };
    struct Hit {
        const Entry* entry;
        uint32_t colour;
        int pen, top; // the letter's pen position and the top of its line, in pixels of the picture
    };
    // The first two rows of a letter as 16 cells: 0..7 to the right of the first ink pixel, below it -3..4.
    static constexpr int row_cells = 8, below_left = 3;

    std::vector<Font> fonts;
    std::vector<Entry> entries;
    std::vector<uint32_t> begin; // for each of the 65536 patterns: where its letters begin in `sorted`
    std::vector<uint32_t> sorted;

    static int bit_of(Cell cell) {
        if (cell.y == 0 && cell.x >= 0 && cell.x < row_cells) return cell.x;
        const bool is_below = cell.y == 1 && cell.x >= -below_left && cell.x < row_cells - below_left;
        if (is_below) return row_cells + cell.x + below_left;
        return -1;
    }
    void sort_by_first_rows() {
        // The cells that count, and which of them are ink.
        std::vector<std::pair<uint32_t, uint32_t>> known(entries.size());
        for (size_t i = 0; i < entries.size(); ++i) {
            for (const Cell& cell : entries[i].letter->ink) {
                if (const int bit = bit_of(cell); bit >= 0) known[i].first |= 1u << bit, known[i].second |= 1u << bit;
            }
            for (const Cell& cell : entries[i].letter->empty) {
                if (const int bit = bit_of(cell); bit >= 0) known[i].first |= 1u << bit;
            }
        }
        for (uint32_t pattern = 0; pattern < 65536; ++pattern) {
            begin.push_back(static_cast<uint32_t>(sorted.size()));
            for (size_t i = 0; i < entries.size(); ++i) {
                if ((pattern & known[i].first) == known[i].second) sorted.push_back(static_cast<uint32_t>(i));
            }
        }
        begin.push_back(static_cast<uint32_t>(sorted.size()));
    }
    // The middle of a cell, from the first pixel that has the pure colour of cell 0. When the scale is not whole, the
    // edges of the cells are blended, so that first pixel lies half a pixel inside its cell on average.
    static int centre(int cell, double scale) { return static_cast<int>(std::floor((cell + 0.5) * scale - 0.5)); }

    static bool has_colour(const Picture& picture, double scale, int x, int y, Cell cell, uint32_t colour) {
        const int px = x + centre(cell.x, scale), py = y + centre(cell.y, scale);
        return picture.contains(px, py) && picture.at(px, py) == colour;
    }
    void look_at(const Picture& picture, double scale, int x, int y, uint32_t colour, std::vector<Hit>& hits) const {
        uint32_t pattern = 0;
        for (int i = 0; i < row_cells; ++i) {
            if (has_colour(picture, scale, x, y, {i, 0}, colour)) pattern |= 1u << i;
            if (has_colour(picture, scale, x, y, {i - below_left, 1}, colour)) pattern |= 1u << (row_cells + i);
        }
        // Each font for itself: some letters look the same in two of them.
        std::map<const Font*, std::pair<const Entry*, int>> best;
        for (uint32_t i = begin[pattern]; i < begin[pattern + 1]; ++i) {
            const Entry& entry = entries[sorted[i]];
            const int missing = misses(picture, scale, x, y, colour, *entry.letter);
            if (missing < 0) continue;
            auto& [chosen, chosen_missing] = best[entry.font];
            const bool has_more_ink = chosen && entry.letter->ink.size() > chosen->letter->ink.size();
            const bool is_better = !chosen || missing < chosen_missing || (missing == chosen_missing && has_more_ink);
            if (is_better) chosen = &entry, chosen_missing = missing;
        }
        for (const auto& [font, choice] : best) {
            const Letter& letter = *choice.first->letter;
            hits.push_back({choice.first, colour, x - static_cast<int>(std::lround(letter.first_x * scale)),
                            y - static_cast<int>(std::lround(letter.first_y * scale))});
        }
    }

    // Where two fonts read something at the same place, the line with more ink is the right one.
    static std::vector<Line> without_double_readings(std::vector<Line> lines) {
        std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.ink > b.ink; });
        std::vector<Line> kept;
        for (const Line& line : lines) {
            if (!line.is_text()) continue;
            const int x = (line.x + line.right) / 2, y = (line.y + line.bottom) / 2;
            const bool is_read = std::any_of(kept.begin(), kept.end(), [&](const Line& other) {
                return other.colour == line.colour && x >= other.x && x <= other.right && y >= other.y &&
                       y <= other.bottom;
            });
            if (!is_read) kept.push_back(line);
        }
        return kept;
    }

    // Letters of one font and colour that follow each other on one height make a line.
    static std::vector<Line> lines_of(std::vector<Hit>& hits, double scale) {
        std::map<std::tuple<const Font*, uint32_t, int>, std::vector<const Hit*>> rows;
        std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.pen < b.pen; });
        for (const Hit& hit : hits) {
            // An enlarged picture that begins between two pixels moves a letter by one.
            auto row = rows.end();
            const int reach = scale > 1 ? 1 : 0;
            for (int near_top = hit.top - reach; near_top <= hit.top + reach && row == rows.end(); ++near_top) {
                row = rows.find({hit.entry->font, hit.colour, near_top});
            }
            if (row == rows.end()) {
                const auto place = std::make_tuple(hit.entry->font, hit.colour, hit.top);
                row = rows.emplace(place, std::vector<const Hit*>{}).first;
            }
            row->second.push_back(&hit);
        }
        std::vector<Line> lines;
        for (const auto& [key, row] : rows) {
            Line line;
            double expected = 0; // where the next letter begins when no space is between
            for (const Hit* hit : row) {
                const double gap = (hit->pen - expected) / scale;
                const int space = hit->entry->font->space;
                const bool follows = !line.text.empty() && gap > -1.7 && gap < 2 * space + 2.5;
                if (!line.text.empty() && gap <= -1.7) continue; // inside the letter before it
                if (!follows) {
                    if (!line.text.empty()) lines.push_back(line);
                    line = Line{};
                    line.font = hit->entry->font->name;
                    line.colour = hit->colour;
                    line.x = hit->pen;
                    line.y = hit->top;
                } else if (gap > space - 1.3) {
                    line.text += ' ';
                    line.left_of.push_back(static_cast<int>(expected));
                }
                const Letter& letter = *hit->entry->letter;
                for (size_t i = 0; i < letter.text.size(); ++i) line.left_of.push_back(hit->pen);
                line.text += letter.text;
                if (letter.is_letter) {
                    ++line.letters;
                    line.bars += letter.is_bar;
                    line.ink += static_cast<int>(letter.ink.size());
                }
                expected = hit->pen + letter.advance * scale;
                line.right = static_cast<int>(expected);
                for (const Cell& cell : letter.ink) {
                    const int below_cell = static_cast<int>((letter.first_y + cell.y + 1) * scale);
                    line.bottom = std::max(line.bottom, hit->top + below_cell);
                }
            }
            if (!line.text.empty()) lines.push_back(line);
        }
        return lines;
    }
};

} // namespace word_check
