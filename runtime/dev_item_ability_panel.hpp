#pragma once
// The left panel while Item Info (R) and the jobs table (L) are open together: the chosen item, and under it the
// abilities it teaches. The jobs table has the rest of the page (approved by the owner, 2026-12-23).
// The Shop has it for every Item Info. Called by the Item List (dev_item_cards.hpp), the Shop (dev_shop_card_state.hpp)
// and the Fitting Room (dev_fitting_cards.hpp). The names, AP, meters and jobs of the abilities are the game's own lettering, copied from the
// lower DS screen. MASTER is not needed: the game never shows it here.
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace viewer_item_ability_panel {

using viewer_clan::Rect;
using Canvas = std::vector<uint32_t>;
using Screen = const uint32_t*;

constexpr int most_abilities = 3; // an item never teaches more

// Where the DS draws an ability, in rows from the top of its first one. The rows follow each other every 36.
namespace ds {
constexpr int first_row_y = 64;
constexpr int row_step = 36;
constexpr Rect touch{113, 0, 137, 34};
constexpr Rect cursor{112, 0, 12, 13};
constexpr Rect name{124, 0, 131, 14};
constexpr Rect points{138, 12, 26, 12};   // the AP it takes
constexpr Rect meter{163, 14, 64, 7};     // how much of it is earned
constexpr Rect job{188, 19, 66, 12};
} // namespace ds

// Where the panel stands on the card, and the columns of its parts.
struct Place {
    int x;
    int y;
    int width;
    int height;

    constexpr int text_x() const { return x + 5; }
    constexpr int text_end_x() const { return x + width - 3; }
    constexpr int text_width() const { return text_end_x() - text_x(); }
    constexpr int icon_x() const { return x + 5; }
    constexpr int item_name_x() const { return x + 23; }
    // Two columns off the panel's edge, like the item's picture on the other side.
    constexpr int job_tag_end_x() const { return x + width - 5; }
};
constexpr Place on_tall_card{7, 28, 113, 124}; // where the list stands without Item Info

// The heights of the parts of an ability's row.
constexpr int name_line_height = 12;
constexpr int points_height = 8;
constexpr int job_tag_height = 10;
constexpr int largest_gap = 4;

constexpr uint32_t panel_brown = 0xa55e40;
constexpr uint32_t marked_brown = 0xc97445;
constexpr uint32_t tag_brown = 0x793b29;
constexpr uint32_t line_colour = 0xce9363;
constexpr uint32_t text_gold = 0xffe5a6;
constexpr uint32_t text_outline = 0x623a2e;

inline uint32_t pixel_at(Screen screen, int x, int y) {
    return screen[y * 256 + x] & 0xffffffu;
}

// The names are bluish in the Item List and brownish in the shop.
inline bool is_name_letter(uint32_t pixel) { return pixel == 0xcfe7df || pixel == 0xdfd7cf; }
inline bool is_name_ink(uint32_t pixel) { return is_name_letter(pixel) || pixel == 0x1c243c || pixel == 0x3c1c1c; }
inline bool is_job_letter(uint32_t pixel) { return pixel == 0xdfcf75; }

inline bool is_cursor(uint32_t pixel) {
    return pixel == 0xff8600 || pixel == 0xdf4500 || pixel == 0xffcf55 || pixel == 0xffffa6;
}

// The grounds, lines and rims of the DS panel, and the green mark behind the chosen ability.
inline bool is_panel_ground(uint32_t pixel) {
    constexpr std::array<uint32_t, 7> colours{
        0x3c6dd7, 0x2496a6, 0x2cefb6, 0x0cc7b6, 0x145d86, 0x0cdfcf, 0x143c75};
    return std::find(colours.begin(), colours.end(), pixel) != colours.end();
}

inline Rect moved_down(Rect area, int rows) {
    return {area.x, area.y + rows, area.w, area.h};
}

template <class Predicate>
bool has_any(Screen screen, Rect area, Predicate is_wanted) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        for (int x = area.x; x < area.x + area.w; ++x) {
            if (is_wanted(pixel_at(screen, x, y))) {
                return true;
            }
        }
    }
    return false;
}

// Some neighbouring columns of the DS screen: a line of words.
struct Columns {
    int x = 0;
    int width = 0;

    int end() const { return x + width; }
};

template <class Predicate>
Columns used_columns(Screen screen, Rect area, Predicate is_wanted) {
    int first = -1;
    int last = -1;
    for (int x = area.x; x < area.x + area.w; ++x) {
        if (!has_any(screen, {x, area.y, 1, area.h}, is_wanted)) {
            continue;
        }
        if (first < 0) {
            first = x;
        }
        last = x;
    }
    return first < 0 ? Columns{} : Columns{first, last - first + 1};
}

inline std::vector<Columns> find_words(Screen screen, Rect area) {
    constexpr int word_space = 3; // empty columns between two words; the outlines of two letters touch
    std::vector<Columns> words;
    for (int x = area.x; x < area.x + area.w; ++x) {
        if (!has_any(screen, {x, area.y, 1, area.h}, is_name_ink)) {
            continue;
        }
        if (words.empty() || x - words.back().end() >= word_space - 1) {
            words.push_back({x, 1});
        } else {
            words.back().width = x + 1 - words.back().x;
        }
    }
    return words;
}

// The words of a name, as many on a line as the panel has room for.
inline std::vector<Columns> name_lines(Screen screen, Rect area, int text_width) {
    std::vector<Columns> lines;
    for (const Columns& word : find_words(screen, area)) {
        const bool fits = !lines.empty() && word.end() - lines.back().x <= text_width;
        if (fits) {
            lines.back().width = word.end() - lines.back().x;
        } else {
            lines.push_back(word);
        }
    }
    return lines;
}

struct Ability {
    int ds_y = 0;
    bool is_marked = false;
    std::vector<Columns> name;
    Columns job;
    bool has_job_beside_name = false;

    int height() const {
        const int name_height = name_line_height * static_cast<int>(name.size());
        return name_height + points_height + (has_job_beside_name ? 0 : job_tag_height);
    }

    bool can_have_job_beside_name(const Place& place) const {
        constexpr int least_space = 4;
        const int tag_begin = place.job_tag_end_x() - job.width - 4;
        return place.text_x() + name.back().width + least_space <= tag_begin;
    }
};

inline std::vector<Ability> read_abilities(Screen screen, const Place& place) {
    std::vector<Ability> abilities;
    for (int i = 0; i < most_abilities; ++i) {
        const int ds_y = ds::first_row_y + ds::row_step * i;
        Ability ability;
        ability.ds_y = ds_y;
        ability.name = name_lines(screen, moved_down(ds::name, ds_y), place.text_width());
        if (ability.name.empty()) {
            continue;
        }
        ability.is_marked = has_any(screen, moved_down(ds::cursor, ds_y), is_cursor);
        ability.job = used_columns(screen, moved_down(ds::job, ds_y), is_job_letter);
        // A name of two lines leaves room beside its second one, and the row stays as low as the others.
        ability.has_job_beside_name = ability.name.size() > 1 && ability.can_have_job_beside_name(place);
        abilities.push_back(ability);
    }
    return abilities;
}

// copy_ink gives a DS pixel the colour that colour_of says, or leaves the card as it is for no_ink.
constexpr int no_ink = -1;

template <class ColourOf>
void copy_ink(Canvas& canvas, Screen screen, Rect area, int to_x, int to_y, ColourOf colour_of) {
    for (int row = 0; row < area.h; ++row) {
        for (int column = 0; column < area.w; ++column) {
            const int colour = colour_of(pixel_at(screen, area.x + column, area.y + row));
            if (colour != no_ink) {
                const int place = (to_y + row) * viewer_clan::width + to_x + column;
                canvas[static_cast<size_t>(place)] = static_cast<uint32_t>(colour);
            }
        }
    }
}

// One line of an ability's name.
inline void copy_name(Canvas& canvas, Screen screen, const Ability& ability, const Columns& line, int to_x, int to_y) {
    const Rect area{line.x, ability.ds_y, line.width, ds::name.h};
    copy_ink(canvas, screen, area, to_x, to_y, [](uint32_t pixel) {
        if (!is_name_ink(pixel)) {
            return no_ink;
        }
        return static_cast<int>(is_name_letter(pixel) ? text_gold : text_outline);
    });
}

// The AP it takes, and the meter beside it. In the Fitting Room an ability that the unit cannot learn has neither, and
// the rim of the job's plate stands in the meter's last row.
inline void copy_points(Canvas& canvas, Screen screen, const Ability& ability, int to_x, int to_y) {
    const auto is_digit = [](uint32_t pixel) { return pixel == 0xffffef; };
    if (!has_any(screen, moved_down(ds::points, ability.ds_y), is_digit)) {
        return;
    }
    copy_ink(canvas, screen, moved_down(ds::points, ability.ds_y), to_x - 1, to_y - 2, [](uint32_t pixel) {
        if (pixel == 0xffffef) {
            return static_cast<int>(text_gold);
        }
        return pixel == 0x002c4d ? static_cast<int>(text_outline) : no_ink;
    });
    copy_ink(canvas, screen, moved_down(ds::meter, ability.ds_y), to_x + 27, to_y, [](uint32_t pixel) {
        return is_panel_ground(pixel) ? no_ink : static_cast<int>(pixel);
    });
}

inline void copy_job(Canvas& canvas, Screen screen, const Ability& ability, int to_x, int to_y) {
    const Rect area{ability.job.x, ability.ds_y + ds::job.y, ability.job.width, ds::job.h};
    copy_ink(canvas, screen, area, to_x, to_y, [](uint32_t pixel) {
        return is_job_letter(pixel) ? static_cast<int>(text_gold) : no_ink;
    });
}

inline int total_height(const std::vector<Ability>& abilities) {
    int height = 0;
    for (const Ability& ability : abilities) {
        height += ability.height();
    }
    return height;
}

inline int words_width(const viewer_clan::DrawData& data, const std::string& words) {
    int width = 0;
    if (data.assets) {
        const auto& font = data.assets->font;
        for (const char letter : words) {
            width += font.advance(font.index(viewer_law::codepoint(letter)));
        }
    }
    return width;
}

// An item's name in lines that fit beside its picture. It may also be broken behind a hyphen ("Hyakushiki-masamune").
inline std::vector<std::string> item_name_lines(const viewer_clan::DrawData& data, const std::string& name,
                                                const Place& place) {
    const int room = place.text_end_x() - place.item_name_x();
    std::vector<std::string> lines{""};
    std::string piece;
    const auto place_piece = [&] {
        const bool fits = words_width(data, lines.back() + piece) <= room;
        if (!fits && !lines.back().empty()) {
            lines.emplace_back();
        }
        lines.back() += piece;
        piece.clear();
    };
    for (const char letter : name) {
        if (letter == ' ') {
            place_piece();
        }
        const bool begins_line = letter == ' ' && lines.back().empty();
        if (!begins_line) {
            piece += letter;
        }
        if (letter == '-') {
            place_piece();
        }
    }
    place_piece();
    for (std::string& line : lines) {
        if (!line.empty() && line.front() == ' ') {
            line.erase(0, 1);
        }
    }
    return lines;
}

class Panel {
public:
    Panel(Canvas& page, viewer_clan::Layout& touch_areas, const viewer_law::Assets* game_assets,
          const Place& panel_place)
        : canvas(page), hits(touch_areas), assets(game_assets), place(panel_place),
          frame{place.x, place.y, place.width, place.height},
          ground{frame.x + 3, frame.y + 3, frame.w - 6, frame.h - 6} {}

    // draw_icon(x, y) puts the item's picture on the card: the page knows where the list shows it.
    // words_for_none stand under ABILITIES when the item teaches nothing.
    template <class DrawIcon>
    void draw(const std::string& item_name, Screen item_info, DrawIcon draw_icon,
              const std::string& words_for_none = "") {
        viewer_clan::card(canvas, frame.x, frame.y, frame.w, frame.h);
        viewer_clan::rounded(canvas, ground.x, ground.y, ground.w, ground.h, 3, panel_brown);
        draw_icon(place.icon_x(), icon_y());
        std::vector<Ability> abilities = read_abilities(item_info, place);
        const std::vector<std::string> name = item_name_lines({assets}, item_name, place);
        make_room(abilities, name.size() > 1);
        const Heading heading = draw_item_name(name, total_height(abilities));
        if (!abilities.empty()) {
            draw_abilities(item_info, abilities, heading.end_y);
        } else {
            draw_text(place.text_x(), heading.end_y, words_for_none);
        }
        // Three abilities stand close under this word: it comes last, so the mark of the first one does not cut it.
        const viewer_clan::DrawData data{assets};
        draw_text(place.text_x(), heading.word_y, data.word(viewer_words::abilities));
    }

private:
    void draw_text(int x, int y, const std::string& words) {
        viewer_clan::label(canvas, {assets}, x, y, words, 0x452620, tag_brown, text_gold);
    }

    int icon_y() const { return frame.y + 4; }
    int ground_end_y() const { return ground.y + ground.h; }

    // Under two lines one row stays free for low letters such as g.
    int line_y(bool has_long_name) const { return icon_y() + (has_long_name ? 24 : 15); }

    // Three abilities under a long name are too high. A job that fits beside its ability's name saves its line.
    void make_room(std::vector<Ability>& abilities, bool has_long_name) const {
        const int room = ground_end_y() - line_y(has_long_name) - line_to_abilities + most_missing_rows;
        for (auto ability = abilities.rbegin(); ability != abilities.rend() && total_height(abilities) > room; ++ability) {
            ability->has_job_beside_name = ability->can_have_job_beside_name(place);
        }
    }

    struct Heading {
        int word_y; // of the word ABILITIES
        int end_y;  // the first row under it
    };

    // The item's name and a line. The word ABILITIES has its place under them.
    Heading draw_item_name(const std::vector<std::string>& name, int height_of_abilities) {
        constexpr int second_line = 11;
        const bool is_long = name.size() > 1;
        int name_y = is_long ? icon_y() - 2 : icon_y();
        for (const std::string& line : name) {
            draw_text(place.item_name_x(), name_y, line);
            name_y += second_line;
        }
        // The free row under a long name and the space under the word ABILITIES make up for a few rows too many.
        const int wanted_y = line_y(is_long);
        const int missing_rows = std::clamp(wanted_y + line_to_abilities + height_of_abilities - ground_end_y(), 0,
                                            most_missing_rows);
        const int drawn_line_y = is_long && missing_rows > 0 ? wanted_y - 1 : wanted_y;
        viewer_clan::band(canvas, place.text_x(), drawn_line_y, frame.w - 10, 1, line_colour);
        return {drawn_line_y + 1, wanted_y + line_to_abilities - missing_rows};
    }

    void draw_abilities(Screen screen, const std::vector<Ability>& abilities, int top) {
        constexpr int most_free_rows_above = 3;
        const int count = static_cast<int>(abilities.size());
        const int free_rows = ground_end_y() - top - total_height(abilities);
        const int gap = std::clamp(free_rows / (count + 1), 0, largest_gap);
        const int first_y = top + std::clamp(free_rows - gap * (count - 1), 0, most_free_rows_above);

        // The mark first: it must not cover the job of the ability above it.
        int y = first_y;
        for (const Ability& ability : abilities) {
            const int height = std::min(ability.height() + 1, ground_end_y() - y + 1);
            if (ability.is_marked) {
                viewer_clan::rounded(canvas, ground.x + 1, y - 1, ground.w - 2, height, 3, marked_brown);
            }
            hits.map({ds::touch.x, ds::touch.y + ability.ds_y, ground.w, std::min(height, ds::touch.h)}, ground.x, y - 1);
            y += ability.height() + gap;
        }
        y = first_y;
        for (const Ability& ability : abilities) {
            draw_ability(screen, ability, y);
            y += ability.height() + gap;
        }
    }

    void draw_ability(Screen screen, const Ability& ability, int y) {
        for (const Columns& line : ability.name) {
            copy_name(canvas, screen, ability, line, place.text_x(), y - 1);
            y += name_line_height;
        }
        copy_points(canvas, screen, ability, place.text_x(), y);
        draw_job(screen, ability, ability.has_job_beside_name ? y - name_line_height + 1 : y + points_height);
    }

    void draw_job(Screen screen, const Ability& ability, int y) {
        if (ability.job.width == 0) {
            return;
        }
        const int tag_x = place.job_tag_end_x() - ability.job.width - 4;
        viewer_clan::rounded(canvas, tag_x, y, ability.job.width + 4, job_tag_height - 1, 2, tag_brown);
        copy_job(canvas, screen, ability, tag_x + 2, y - 3);
    }

    static constexpr int line_to_abilities = 13;
    static constexpr int most_missing_rows = 4;

    Canvas& canvas;
    viewer_clan::Layout& hits;
    const viewer_law::Assets* assets;
    const Place place;
    const Rect frame;
    const Rect ground;
};

} // namespace viewer_item_ability_panel
