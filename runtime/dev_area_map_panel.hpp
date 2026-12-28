#pragma once
// The panel at the bottom of the area map with the place's name and its description. Called by dev_geometry.cpp.
//
// The DS shows a picture at the left, the name in a strip of its own, and up to four rows of text. In 16:9 the name
// stands in the first row of the panel and the text runs over the whole width. A short text leaves the panel as high
// as on the DS; for a longer one the panel grows upwards, row by row.
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace dev_ui {

constexpr int panel_line_pitch = 13;    // from one row of text to the next
constexpr int panel_ds_rows = 3;        // text rows of a panel as high as on the DS
constexpr int panel_max_extra_rows = 6; // higher, and it would cover the map's frame
constexpr int panel_cell_size = 16;     // every letter is drawn in a cell of this size

// The DS's fourth row of text begins so low that the screen's end cuts its cells. They are text like the rest.
inline bool is_panel_text_cell(const Card& card) {
    const int height = height_of(card);
    const bool is_cut_by_screen = card.y1 == 191 && height >= 8 && height < panel_cell_size;
    return width_of(card) == panel_cell_size && (height == panel_cell_size || is_cut_by_screen);
}

// ---- The panel's picture, made higher without stretching it

// The upper part of the picture, down to panel_split_row, stands at the new top. Copies fill the rest: first the plain
// rows from the panel's middle, as often as needed, and at last the panel's own lower rows.
constexpr int panel_split_row = 40;
constexpr int panel_plain_row = 14; // the plain rows begin here and end at the split
struct PanelCopy {
    int y = 0;           // below the new top
    int texture_row = 0; // its first row in the panel's picture
    int rows = 0;
};
constexpr int max_panel_copies = 4;

// `height`: the rows of the DS panel; `added_height`: the pixels to add. Returns the number of copies; 0: keep the DS
// panel.
inline int fill_grown_panel(int height, int added_height, PanelCopy* copies) {
    if (added_height <= 0 || height <= panel_split_row) {
        return 0;
    }
    const int plain_rows = panel_split_row - panel_plain_row;
    const int last_texture_row = added_height <= plain_rows ? panel_split_row - added_height : panel_plain_row;
    const int last_y = added_height + last_texture_row;
    int count = 0;
    int y = panel_split_row;
    while (y < last_y && count < max_panel_copies - 1) {
        const int rows = std::min(plain_rows, last_y - y);
        copies[count++] = {y, panel_plain_row, rows};
        y += rows;
    }
    if (y < last_y) {
        return 0; // too high
    }
    copies[count++] = {last_y, last_texture_row, height - last_texture_row};
    return count;
}

// ---- The text in its new rows

struct PanelGlyph {
    int x = 0, y = 0; // the corner of its cell
    bool space = false;
    int advance = 0;   // to the next letter, measured from its ink; only for one that ends a row (0: unknown)
    bool mark = false; // a narrow mark such as . ! , that ends a sentence
};

struct PanelFlow {
    int rows = 0;       // of text
    int extra_rows = 0; // that the panel has to grow by
    bool has_separator = false; // a dot between the place's name and the title of a quest in the same row
    int separator_x = 0, separator_y = 0; // the dot's column, and the top of its row
};
constexpr int panel_separator_size = 2;
constexpr int panel_separator_drop = 7; // from the top of the row

template <size_t N> using PanelPlaces = std::array<std::array<int, 2>, N>; // x and y of each letter

// The letters in the game's order.
struct PanelText {
    const PanelGlyph* glyphs;
    int count;

    // From a letter to the next one.
    int advance(int i) const {
        constexpr int unknown_advance = 5;
        if (i + 1 < count && glyphs[i + 1].y == glyphs[i].y) {
            return glyphs[i + 1].x - glyphs[i].x;
        }
        return glyphs[i].advance > 0 ? glyphs[i].advance : unknown_advance;
    }

    // Where the letter ends, and so where the next one could stand.
    int end_of(int i) const {
        return glyphs[i].x + advance(i);
    }

    int width(int first, int last) const {
        return end_of(last) - glyphs[first].x;
    }

    // As far to the right as the game itself has written.
    int right_end() const {
        int right = 0;
        for (int i = 0; i < count; ++i) {
            if (!glyphs[i].space) {
                right = std::max(right, end_of(i));
            }
        }
        return right;
    }
};

struct PanelWord {
    int first = 0, last = 0;  // letters
    bool breaks_line = false; // the game begins a new row here although the word had room in the one before
};

template <size_t N> struct PanelWords {
    std::array<PanelWord, N> list{};
    int count = 0;
    int space_advance = 4;

    PanelWord& operator[](int i) { return list[static_cast<size_t>(i)]; }
    const PanelWord& operator[](int i) const { return list[static_cast<size_t>(i)]; }
};

template <size_t N> inline PanelWords<N> split_into_words(const PanelText& text) {
    PanelWords<N> words;
    for (int i = 0; i < text.count;) {
        if (text.glyphs[i].space) {
            words.space_advance = text.advance(i);
            ++i;
            continue;
        }
        int last = i;
        while (last + 1 < text.count && !text.glyphs[last + 1].space && text.glyphs[last + 1].y == text.glyphs[i].y) {
            ++last;
        }
        if (words.count < static_cast<int>(N)) {
            words[words.count++] = {i, last, false};
        }
        i = last + 1;
    }
    return words;
}

// Most rows end because the next word has no room; those breaks go. One where it had room is meant, and stays.
template <size_t N> inline void find_line_breaks(const PanelText& text, PanelWords<N>& words) {
    const int ds_right = text.right_end();
    for (int i = 1; i < words.count; ++i) {
        const PanelWord& previous = words[i - 1];
        PanelWord& word = words[i];
        if (text.glyphs[word.first].y != text.glyphs[previous.last].y) {
            const int start = text.end_of(previous.last) + words.space_advance;
            word.breaks_line = start + text.width(word.first, word.last) <= ds_right;
        }
    }
}

// The title of a quest: a first row that the game ends itself, such as "Pearls in the Deep". A sentence ends with a
// mark and is none. Returns the number of its words, 0 without a title.
template <size_t N> inline int count_title_words(const PanelText& text, const PanelWords<N>& words) {
    for (int i = 1; i < words.count; ++i) {
        if (text.glyphs[words[i].first].y != text.glyphs[words[0].first].y) {
            const bool ends_with_mark = text.glyphs[words[i - 1].last].mark;
            return words[i].breaks_line && !ends_with_mark ? i : 0;
        }
    }
    return 0;
}

struct PanelCursor {
    int x, row;
};

// Puts the words into rows between `left_x` and `right_x`, beginning at the cursor, and returns where the text ends.
// The first `title_words` stand in the row of the place's name; what follows them begins a new row.
template <size_t N>
inline PanelCursor place_words(const PanelText& text, const PanelWords<N>& words, int title_words, int left_x,
                               int right_x, PanelCursor cursor, PanelPlaces<N>& places) {
    for (int i = 0; i < words.count; ++i) {
        const PanelWord& word = words[i];
        const int width = text.width(word.first, word.last);
        const bool ends_title = title_words > 0 && i == title_words;
        const bool has_no_room = cursor.x != left_x && (word.breaks_line || cursor.x + width > right_x);
        if (ends_title || has_no_room) {
            cursor = {left_x, cursor.row + 1};
        }
        for (int letter = word.first; letter <= word.last && letter < static_cast<int>(N); ++letter) {
            const int x_in_word = text.glyphs[letter].x - text.glyphs[word.first].x;
            places[static_cast<size_t>(letter)] = {cursor.x + x_in_word, cursor.row};
        }
        cursor.x += width + words.space_advance;
    }
    return cursor;
}

// Spaces draw nothing. Each stands behind the last letter before it; without one, at the end of the text.
template <size_t N> inline void place_spaces(const PanelText& text, PanelCursor end, PanelPlaces<N>& places) {
    const int count = std::min(text.count, static_cast<int>(N));
    PanelCursor place = end;
    for (int i = 0; i < count; ++i) {
        const std::array<int, 2>& letter = places[static_cast<size_t>(i)];
        if (text.glyphs[i].space) {
            places[static_cast<size_t>(i)] = {place.x, place.row};
        } else {
            place = {letter[0] + text.advance(i), letter[1]};
        }
    }
}

// Lays the text out anew. `origin_x`, `right_x`: the first column for a cell and the end for the ink; `top`: the
// panel's first row on the DS. Writes the new corner of each cell.
template <size_t N>
inline PanelFlow flow_panel(const PanelGlyph* name, int name_count, const PanelGlyph* description,
                            int description_count, int origin_x, int right_x, int top, PanelPlaces<N>& name_places,
                            PanelPlaces<N>& description_places) {
    const PanelText name_text{name, name_count};
    const PanelText text{description, description_count};
    const bool has_name = name_count > 0;
    PanelWords<N> words = split_into_words<N>(text);
    find_line_breaks(text, words);

    // The title goes behind the name if there is room: "Larva Den · Pearls in the Deep".
    const int title_words = has_name ? count_title_words(text, words) : 0;
    const int name_end = origin_x + (has_name ? name_text.width(0, name_count - 1) : 0);
    const int title_x = name_end + words.space_advance + panel_separator_size + words.space_advance;
    const int title_width = title_words ? text.width(words[0].first, words[title_words - 1].last) : 0;
    const bool title_fits = title_words > 0 && title_x + title_width <= right_x;

    const PanelCursor start = title_fits ? PanelCursor{title_x, 0} : PanelCursor{origin_x, has_name ? 1 : 0};
    const PanelCursor end =
        place_words(text, words, title_fits ? title_words : 0, origin_x, right_x, start, description_places);
    place_spaces(text, end, description_places);

    PanelFlow flow;
    flow.rows = words.count > 0 ? end.row + 1 : has_name ? 1 : 0;
    flow.extra_rows = std::clamp(flow.rows - panel_ds_rows, 0, panel_max_extra_rows);
    const int first_row_y = top - flow.extra_rows * panel_line_pitch + 1;
    for (int i = 0; i < description_count && i < static_cast<int>(N); ++i) {
        int& y = description_places[static_cast<size_t>(i)][1];
        y = first_row_y + y * panel_line_pitch; // it was the number of the row until now
    }
    for (int i = 0; i < name_count && i < static_cast<int>(N); ++i) {
        name_places[static_cast<size_t>(i)] = {origin_x + name[i].x - name[0].x, first_row_y};
    }
    flow.has_separator = title_fits;
    flow.separator_x = title_fits ? name_end + words.space_advance : 0;
    flow.separator_y = first_row_y;
    return flow;
}

} // namespace dev_ui
