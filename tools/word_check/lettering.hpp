#pragma once
// Words that the game has only as pictures (headings such as those of a card, GUEST, MARK): no font knows their
// letters. They are found on a DS screen as a row of small shapes, each of one colour with a thin outline, and looked
// for in the 16:9 picture by the same shapes. Nobody has to say which letters they are.
#include "missing_words.hpp"

namespace word_check {

struct Shape {
    Letter letter; // its text is the rows of the shape, so equal shapes have equal names
    uint32_t colour = 0;
    int x = 0, y = 0, right = 0, bottom = 0;
};

class ShapeFinder {
public:
    // known: lines that a font has read already; nothing is looked for there.
    std::vector<Shape> find(const Picture& screen, const std::vector<Line>& known) {
        picture = screen;
        done.assign(static_cast<size_t>(screen.width) * screen.height, 0);
        for (const Line& line : known) {
            for (int y = std::max(0, line.y); y < std::min(screen.height, line.bottom); ++y) {
                for (int x = std::max(0, line.x); x < std::min(screen.width, line.right); ++x) done[place(x, y)] = 1;
            }
        }
        std::vector<Shape> shapes;
        for (int y = 0; y < screen.height; ++y) {
            for (int x = 0; x < screen.width; ++x) {
                Shape shape;
                if (!done[place(x, y)] && shape_at(x, y, shape)) shapes.push_back(shape);
            }
        }
        return shapes;
    }

private:
    static constexpr int max_width = 14, min_height = 5, max_height = 13, max_outline_colours = 3;
    static constexpr size_t min_ink = 6;

    Picture picture;
    std::vector<char> done;
    size_t place(int x, int y) const { return static_cast<size_t>(y) * picture.width + x; }

    bool shape_at(int x, int y, Shape& shape) {
        const uint32_t colour = picture.at(x, y);
        std::vector<Cell> cells{{x, y}};
        done[place(x, y)] = 1;
        int left = x, right = x, top = y, bottom = y;
        std::set<uint32_t> outline;
        bool touches_edge = false;
        for (size_t i = 0; i < cells.size(); ++i) {
            for (int step = 0; step < 9; ++step) {
                const int nx = cells[i].x + step % 3 - 1, ny = cells[i].y + step / 3 - 1;
                if (!picture.contains(nx, ny)) {
                    touches_edge = true;
                } else if (picture.at(nx, ny) != colour) {
                    outline.insert(picture.at(nx, ny));
                } else if (!done[place(nx, ny)]) {
                    done[place(nx, ny)] = 1;
                    cells.push_back({nx, ny});
                    left = std::min(left, nx), right = std::max(right, nx);
                    top = std::min(top, ny), bottom = std::max(bottom, ny);
                }
            }
        }
        const int width = right - left + 1, height = bottom - top + 1;
        const bool is_letter = !touches_edge && width <= max_width && height >= min_height && height <= max_height &&
                               cells.size() >= min_ink && outline.size() <= max_outline_colours;
        if (!is_letter) return false;
        std::vector<std::string> rows(height, std::string(width, '.'));
        for (const Cell& cell : cells) rows[cell.y - top][cell.x - left] = '#';
        std::string name;
        for (const std::string& row : rows) name += row + "/";
        shape.letter = make_letter(name, rows, width + 1);
        shape.colour = colour;
        shape.x = left, shape.y = top, shape.right = right + 1, shape.bottom = bottom + 1;
        return true;
    }
};

// Shapes side by side in one colour and on one ground line are a word; fewer than three are too often a part of a
// scene.
inline std::vector<std::vector<Shape>> rows_of_shapes(std::vector<Shape> shapes) {
    constexpr int max_gap = 5;
    constexpr size_t min_letters = 3;
    std::sort(shapes.begin(), shapes.end(), [](const Shape& a, const Shape& b) {
        return std::tie(a.colour, a.bottom, a.x) < std::tie(b.colour, b.bottom, b.x);
    });
    std::vector<std::vector<Shape>> rows;
    for (const Shape& shape : shapes) {
        const Shape* last = rows.empty() ? nullptr : &rows.back().back();
        const bool follows = last && last->colour == shape.colour && last->bottom == shape.bottom &&
                             std::abs(last->y - shape.y) <= 1 && shape.x - last->right <= max_gap;
        if (follows) rows.back().push_back(shape);
        else rows.push_back({shape});
    }
    std::erase_if(rows, [](const std::vector<Shape>& row) { return row.size() < min_letters; });
    return rows;
}

// Does the letter stand anywhere in the picture? Its colour may be another one there.
inline bool stands_in(const Picture& picture, const std::vector<double>& scales, const Letter& letter) {
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            const uint32_t colour = picture.at(x, y);
            if ((x > 0 && picture.at(x - 1, y) == colour) || (y > 0 && picture.at(x, y - 1) == colour)) continue;
            for (const double scale : scales) {
                if (Reader::misses(picture, scale, x, y, colour, letter) >= 0) return true;
            }
        }
    }
    return false;
}

// Remembers for one wide picture which letters stand in it, because a heading repeats its letters.
class LetteringSearch {
public:
    LetteringSearch(const Picture& wide_picture, const std::vector<double>& all_scales)
        : wide(wide_picture), scales(all_scales) {}
    // A word is there when most of its letters are. One can be cut or touch its neighbour.
    bool has(const std::vector<Shape>& row) {
        size_t there = 0;
        for (const Shape& shape : row) {
            const auto [known, is_new] = answers.emplace(shape.letter.text, false);
            if (is_new) known->second = stands_in(wide, scales, shape.letter);
            there += known->second;
        }
        return there * 3 >= row.size() * 2;
    }

private:
    Picture wide;
    const std::vector<double>& scales;
    std::map<std::string, bool> answers;
};

inline Word word_of(const std::vector<Shape>& row) {
    Word word;
    for (const Shape& shape : row) word.key += shape.letter.text + "|";
    word.line = "(lettering, " + std::to_string(row.size()) + " letters)";
    word.x = row.front().x, word.y = row.front().y, word.right = row.back().right, word.bottom = row.front().bottom;
    return word;
}

} // namespace word_check
