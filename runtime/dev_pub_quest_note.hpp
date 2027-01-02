#pragma once
// The paper beside the quest list: title, beginning of the text, rank, fee and days of the selected quest. The words
// come from the player's catalogue, the numbers from the row on the DS screen.
#include <array>
#include <string>

#include "dev_clan_name.hpp"
#include "dev_pub_drawing.hpp"
#include "dev_pub_tabs.hpp"
#include "dev_quest_numbers.hpp"

namespace viewer_pub_cards {

struct BoardData {
    const uint32_t* upper = nullptr;
    const viewer_law::Font* font = nullptr;
    const viewer_clan::QuestCatalog* catalog = nullptr;
    dev_quest_numbers::ListInView list{}; // the quests in view
    std::string clan_name{};              // for the texts that name the clan
    bool is_current = false;              // the list is Current Quests: a sign stands in the place of the fee
    TabWords tabs{};                      // the words of its tabs
};

// The texts are in the game's font codes: 1 is a space, 0 the end of a paragraph, and a letter is its place in the font
// plus one.
constexpr char space_code = 1;

inline int width_of(const viewer_law::Font& font, const std::string& text) {
    return viewer_clan::quest_run_width(font, text, 0, text.size());
}

struct Word {
    std::string letters; // empty: no word is left
    bool begins_paragraph = false;
};

// The next word from `position` on, which goes behind it.
inline Word next_word(const std::string& text, size_t& position) {
    const auto is_gap = [&](size_t place) { return static_cast<unsigned char>(text[place]) <= space_code; };
    Word word;
    while (position < text.size() && is_gap(position)) {
        word.begins_paragraph |= text[position] == 0;
        ++position;
    }
    const size_t start = position;
    while (position < text.size() && !is_gap(position)) {
        ++position;
    }
    word.letters = text.substr(start, position - start);
    return word;
}

// Three dots behind the last word that leaves room for them. Never four: a full stop before them goes.
inline void add_dots(const viewer_law::Font& font, std::vector<std::string>& lines, int max_width) {
    const int full_stop = font.index('.');
    if (full_stop < 0 || full_stop >= 191) {
        return;
    }
    const std::string dots(3, static_cast<char>(full_stop + 1));
    if (width_of(font, dots) > max_width) {
        return;
    }
    if (lines.empty()) {
        lines.emplace_back();
    }
    std::string& last_line = lines.back();
    const auto drop_full_stop = [&] {
        last_line.resize(viewer_clan::before_full_stop(last_line, 0, last_line.size(), dots[0]));
    };
    drop_full_stop();
    while (!last_line.empty() && width_of(font, last_line) + width_of(font, dots) > max_width) {
        const size_t last_space = last_line.rfind(space_code);
        last_line.resize(last_space == std::string::npos ? 0 : last_space);
        drop_full_stop();
    }
    last_line += dots;
}

// The beginning of a text in whole lines, with dots at the end if words are left over. `is_complete` is false when
// nobody knows how the text goes on (an older catalogue, or a name that is missing): then only a text that is too long
// anyway is shown, and otherwise there are no lines.
inline std::vector<std::string> excerpt_lines(const viewer_law::Font& font, const std::string& text, int max_width,
                                              int max_lines, bool is_complete = true) {
    std::vector<std::string> lines;
    if (max_width <= 0 || max_lines <= 0 || !font.ok()) {
        return lines;
    }
    size_t position = 0;
    for (Word word = next_word(text, position); !word.letters.empty(); word = next_word(text, position)) {
        const bool goes_on = !lines.empty() && !word.begins_paragraph;
        const std::string longer_line = goes_on ? lines.back() + space_code + word.letters : std::string{};
        const bool is_word_too_wide = width_of(font, word.letters) > max_width;
        if (!is_word_too_wide && goes_on && width_of(font, longer_line) <= max_width) {
            lines.back() = longer_line;
            continue;
        }
        if (is_word_too_wide || static_cast<int>(lines.size()) == max_lines) {
            add_dots(font, lines, max_width);
            return lines;
        }
        lines.push_back(word.letters);
    }
    return is_complete ? lines : std::vector<std::string>{};
}

// The words on the parchment, drawn at its settled place: the board pastes them where the panel stands, so they come
// and go with it. `row` is the selected row, `ds_y` its place on the DS and `down_by` the panel's way to go, in DS
// pixels.
struct Note {
    Canvas layer;
    int row = -1;
};

constexpr uint32_t note_colour = 0x512e27;
constexpr uint32_t note_heading_colour = 0x75462c;

inline bool is_list_letter(uint32_t pixel) {
    return pixel == 0xdfd7cf || pixel == 0xffffe7 || pixel == 0x6d6965;
}

template <class IsWanted>
inline void copy_to_paper(const DsPicture& ds, Canvas& canvas, Rect source, int x, int y, uint32_t colour,
                          IsWanted is_wanted) {
    for (int row = 0; row < source.h; ++row) {
        for (int column = 0; column < source.w; ++column) {
            if (is_wanted(ds.at(source.x + column, source.y + row))) {
                picture_limits::set_page_pixel(canvas, x + column, y + row, colour);
            }
        }
    }
}

// The quest's rank, fee and days at the foot of the paper, under their headings.
// Current Quests has no fee.
inline void draw_note_numbers(const DsPicture& ds, Canvas& canvas, int ds_y, int down_by, bool has_fee) {
    constexpr int heading_y = 158;
    constexpr int number_y = 165;

    struct Number {
        Rect ds_heading;
        int heading_x;
        int ds_x;
        int columns;
        int x;
    };

    constexpr int fee = 1;
    constexpr Number numbers[] = {{{149, 30, 28, 10}, 238, 151, 25, 238},
                                  {{206, 30, 32, 10}, 273, 210, 28, 278},
                                  {{177, 30, 29, 10}, 323, 178, 27, 323}};
    fill_rect(canvas, 237, 157, 127, 1, 0xc49d66);
    for (const Number& number : numbers) {
        if (!has_fee && &number == &numbers[fee]) {
            continue;
        }
        Rect heading = number.ds_heading;
        heading.y += down_by;
        copy_to_paper(ds, canvas, heading, number.heading_x, heading_y, note_heading_colour,
                      [](uint32_t pixel) { return pixel == heading_colour; });
        const Rect digits{number.ds_x, ds_y, number.columns, row_step};
        copy_to_paper(ds, canvas, digits, number.x, number_y, note_colour, is_list_letter);
    }
}

// The title of a quest whose text we do not know, whole, as it stands in the list. It can be a little wider than the
// paper: then its last word goes into a second line.
inline void copy_title(const DsPicture& ds, Canvas& canvas, int ds_y) {
    const auto is_empty = [&](int x) {
        for (int row = 0; row < row_step; ++row) {
            if (is_list_letter(ds.at(x, ds_y + row))) {
                return false;
            }
        }
        return true;
    };
    int first_x = 12;
    int end_x = 149;
    while (first_x < end_x && is_empty(first_x)) {
        ++first_x;
    }
    while (end_x > first_x && is_empty(end_x - 1)) {
        --end_x;
    }
    const int max_columns = viewer_clan::centre_room(first_x, 126); // the same break as before the centre fix
    const int widest_x = std::min(first_x + max_columns, end_x);
    int split_x = widest_x;
    while (widest_x < end_x && split_x > first_x && !is_empty(split_x)) {
        --split_x;
    }
    if (split_x == first_x) {
        split_x = widest_x;
    }
    const auto copy_line = [&](int x, int line_end, int y) {
        copy_to_paper(ds, canvas, {x, ds_y, line_end - x, row_step}, 238, y, note_colour, is_list_letter);
    };
    copy_line(first_x, split_x, 47);
    if (split_x < end_x) {
        copy_line(split_x, end_x, 61);
    }
}

// The title and the beginning of the text from the player's catalogue.
inline void write_note(Canvas& canvas, const viewer_law::Font& font, const viewer_clan::QuestCatalog::Entry& entry,
                       const std::string& clan_name) {
    constexpr int line_width = 125;
    constexpr int line_step = 13;
    constexpr int text_end_y = 156;
    int y = 41;
    const auto write = [&](const std::vector<std::string>& lines) {
        for (const std::string& line : lines) {
            viewer_clan::quest_run(canvas, font, 239, y, line, 0, line.size(), 365, note_colour);
            y += line_step;
        }
    };
    write(excerpt_lines(font, entry.title, line_width, 2));
    fill_rect(canvas, 239, y + 3, 124, 1, 0xc5a36c);
    y += 6;
    // Only record zero is present here. Paragraph breaks in that record appear
    // on the same scrollable original notice, including its signature.
    const dev_clan_name::Text article = dev_clan_name::put_into(entry.body, clan_name);
    const bool is_complete = article.is_whole && entry.end == viewer_clan::QuestCatalog::End::complete;
    const int max_lines = (text_end_y - y - 16) / line_step + 1;
    write(excerpt_lines(font, article.words, line_width, max_lines, is_complete));
}

inline void draw_note(const DsPicture& ds, Canvas& canvas, int row, int ds_y, int down_by, const BoardData& data) {
    canvas.assign(static_cast<size_t>(width) * height, clear);
    draw_note_numbers(ds, canvas, ds_y, down_by, !data.is_current);
    const uint64_t key = viewer_clan::quest_title_key(ds.pixels, ds_y, 12, 149);
    const auto* entry = key && data.catalog ? data.catalog->lookup(false, key, data.list.at(row)) : nullptr;
    if (entry && data.font && data.font->ok()) {
        write_note(canvas, *data.font, *entry, data.clan_name);
    } else {
        copy_title(ds, canvas, ds_y);
    }
}

} // namespace viewer_pub_cards
