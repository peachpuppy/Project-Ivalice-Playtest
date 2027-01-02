#pragma once
// Where the parts of a unit's page stand on our page, and how its words are placed so that every language and every
// long name fits. Used with dev_unit_page.hpp, which draws them.
#include "dev_jobs_ornaments.hpp"
#include "dev_jobs_sheet.hpp"

#include <algorithm>
#include <array>
#include <numeric>
#include <string>
#include <vector>

namespace viewer_jobs_cards::accept {

// The panels of the page. The column at the right begins far enough from the roster for the ornaments over its panels,
// and the box with HP and MP is high enough for the disc behind the head.
constexpr Rect band_box{3, 3, 261, 44};
constexpr Rect vitals_box{270, 3, 113, 37};
constexpr Rect gear_box{270, 40, 113, 94};
constexpr Rect skills_box{270, 136, 113, 77};
// The boxes at the right reach three columns further left than their headings, for longer names.
constexpr int column_grow = 3;

inline Rect grown(Rect place) {
    return {place.x - column_grow, place.y, place.w + column_grow, place.h};
}

// The room of the stats inside the band's border.
constexpr int band_left = 8;
constexpr int band_right = 259;
constexpr int row_shift = 5;  // the rows of the grown column begin right behind its rim ...
constexpr int name_end = 380; // ... and end right before the other: 95 columns for a name
// The icon and the name of a slot, the letter and the name of an ability.
constexpr int icon_x = gear_box.x + decor::row_icon - row_shift;
constexpr int name_x = gear_box.x + decor::row_name - row_shift;
constexpr int mvp_x = 233;
constexpr int meter_end = 228;
constexpr int medallion_x = 272; // the head of the race on its disc
constexpr int vitals_x = 301;
constexpr int vitals_right = 378; // the last column of the HP and MP numbers
constexpr int figure_x = 228;     // the faint figure at the right end of the band

// How far each letter of a name moves on, so that the whole name fits into `room` columns. The spaces between words get
// narrower first, down to 2 columns; only then the letters stand one column closer. Of the game's own names only
// "Intensification magique" needs it.
inline std::vector<int> name_steps(const DrawData& data, const std::string& words, int room) {
    std::vector<int> steps;
    int extra_columns = -room;
    for (const char letter : words) {
        steps.push_back(viewer_shop_cards::advance(data, std::string(1, letter)));
        extra_columns += steps.back();
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < words.size() && extra_columns > 0; ++i) {
            const int min_step = pass ? 1 : 2;
            if ((words[i] == ' ') == !pass && steps[i] > min_step) {
                const int columns_less = pass ? 1 : std::min(extra_columns, steps[i] - min_step);
                steps[i] -= columns_less;
                extra_columns -= columns_less;
            }
        }
    }
    return steps;
}

// Draws a name in one line, never cut (name_steps).
inline void whole_name(Canvas& canvas, const DrawData& data, int x, int y, int room, const std::string& words,
                       uint32_t colour = 0xcfe7df) {
    if (viewer_shop_cards::advance(data, words) <= room) {
        text(canvas, data, x, y, words, colour);
        return;
    }
    // Letters one column closer stand in each other's outline: all outlines go first, or each letter loses its last
    // column.
    constexpr uint32_t outline = 0x182038;
    const auto steps = name_steps(data, words, room);
    viewer_clan::letters(canvas, data, x, y, words, viewer_clan::outline_layer, outline, &steps);
    viewer_clan::letters(canvas, data, x, y, words, viewer_clan::shadow_layer, outline, &steps);
    viewer_clan::letters(canvas, data, x, y, words, viewer_clan::ink_layer, colour, &steps);
}

inline std::string signed_change(int change) {
    return (change > 0 ? "+" : "") + std::to_string(change);
}

// Where the words of the header begin: number and name, job, level, experience and its meter. Long names with a high
// level leave less than 16 columns for the meter. Then the words stand closer together, and the meter may be as short
// as 8. The name of the hero can have nine wide letters: then the gaps are 3 columns, the meter has 4, and if even that
// is too little, the name gets less room than it needs and is drawn closer (whole_name).
struct HeaderPlaces {
    int job_x = 0;
    int level_x = 0;
    int exp_x = 0;
    int meter_x = 0;
    int name_room = 0; // for number and name
    bool ok = false;
};

// Also returns the words. end: the last column of the meter.
inline HeaderPlaces header_places(const DrawData& data, const Sheet& sheet, std::string& number_and_name,
                                  std::string& level, std::string& exp, int end = meter_end) {
    number_and_name = (sheet.number < 10 ? "0" : "") + std::to_string(sheet.number) + " " + sheet.name;
    level = data.word(viewer_words::level) + (" " + std::to_string(sheet.level));
    exp = data.word(viewer_words::exp) + (" " + std::to_string(sheet.exp));
    constexpr int name_x = 10;
    constexpr int usual_job_x = 66;
    constexpr int usual_level_x = 124;
    const int name_width = viewer_shop_cards::advance(data, number_and_name);
    const int job_width = viewer_shop_cards::advance(data, sheet.job);
    const int level_width = viewer_shop_cards::advance(data, level);
    const int exp_width = viewer_shop_cards::advance(data, exp);

    HeaderPlaces places;
    places.name_room = name_width;
    // Returns how many columns are left for the meter.
    const auto place = [&](int job_x, int first_level_x, int gap, int gap_before_meter) {
        places.job_x = job_x;
        places.level_x = std::max(first_level_x, job_x + job_width + gap);
        places.exp_x = places.level_x + level_width + gap;
        places.meter_x = places.exp_x + exp_width + gap_before_meter;
        return end - places.meter_x;
    };
    places.ok = place(std::max(usual_job_x, name_x + name_width + 8), usual_level_x, 8, 5) >= 16;
    if (!places.ok) {
        places.ok = place(name_x + name_width + 4, 0, 4, 3) >= 8;
    }
    if (places.ok) {
        return places;
    }
    constexpr int least_gap = 3;
    constexpr int least_gap_before_meter = 1;
    constexpr int least_meter = 4;
    const int other_columns =
        job_width + level_width + exp_width + 3 * least_gap + least_gap_before_meter + least_meter;
    places.name_room = std::min(name_width, end - name_x - other_columns);
    place(name_x + places.name_room + least_gap, 0, least_gap, least_gap_before_meter);
    const auto steps = name_steps(data, number_and_name, places.name_room);
    places.ok = std::accumulate(steps.begin(), steps.end(), 0) <= places.name_room;
    return places;
}

// Where the eight stats stand in four columns and two rows: the word, and the column in which the number ends. The Sort
// question of Unit Info shows them like this above its choices. Spanish has other columns: the long words share one
// with short numbers.
struct StatPlaces {
    bool ok = false;
    std::array<int, 8> x{};
    std::array<int, 8> row{};
    std::array<int, 8> value{};
};

// The widths of the eight stats' words, numbers and changes, and which of the four columns each stat is in.
struct StatWidths {
    std::array<size_t, 8> column{};
    std::array<int, 8> label{};
    std::array<int, 8> number{};
    std::array<int, 8> usual_number{}; // with as many digits as the stat can have in the game
    std::array<int, 8> change{};
    std::array<int, 8> usual_change{};
};

constexpr int stat_columns = 4;
constexpr int stats_with_change = 4; // Move, Jump, Evasion and Speed

inline StatWidths stat_widths(const DrawData& data, const Sheet& sheet, const std::array<size_t, 8>& column) {
    constexpr int digits[8] = {1, 1, 2, 3, 3, 3, 3, 3};
    constexpr int digits_of_change[stats_with_change] = {1, 1, 2, 1};
    constexpr int gap_after_label = 3;
    constexpr int gap_before_change = 2;
    const auto words = stat_words(data);
    const auto measure = [&](const std::string& text) { return viewer_shop_cards::advance(data, text); };
    const int digit = measure("8");
    const int sign = std::max(measure("+"), measure("-"));
    StatWidths widths;
    widths.column = column;
    for (size_t i = 0; i < column.size(); ++i) {
        widths.label[i] = measure(words[i]) + gap_after_label;
        widths.number[i] = sheet.stat[i] >= 0 ? measure(std::to_string(sheet.stat[i])) : 0;
        widths.usual_number[i] = std::max(widths.number[i], digits[i] * digit);
        widths.change[i] = sheet.change[i] ? gap_before_change + measure(signed_change(sheet.change[i])) : 0;
        widths.usual_change[i] = widths.change[i];
        if (i < stats_with_change) {
            const int usual = gap_before_change + sign + digits_of_change[i] * digit;
            widths.usual_change[i] = std::max(widths.change[i], usual);
        }
    }
    return widths;
}

// Puts the four columns side by side and shares out the space that is left. False: there is not enough of it.
inline bool place_stat_columns(const StatWidths& widths, bool has_usual_room, int left, int right, StatPlaces& places) {
    const auto& numbers = has_usual_room ? widths.usual_number : widths.number;
    const auto& changes = has_usual_room ? widths.usual_change : widths.change;
    std::array<int, stat_columns> value_edge{};
    std::array<int, stat_columns> column_width{};
    for (size_t i = 0; i < widths.column.size(); ++i) {
        const size_t column = widths.column[i];
        const int end = widths.label[i] + numbers[i];
        value_edge[column] = std::max(value_edge[column], end);
        column_width[column] = std::max(column_width[column], end + changes[i]);
    }
    constexpr int gaps = stat_columns - 1;
    constexpr int least_gap = 2;
    const int spare = right - left - std::accumulate(column_width.begin(), column_width.end(), 0);
    if (spare < least_gap * gaps) {
        return false;
    }
    std::array<int, stat_columns> start{left};
    for (size_t i = 1; i < start.size(); ++i) {
        start[i] = start[i - 1] + column_width[i - 1] + spare / gaps;
    }
    for (size_t i = 0; i < widths.column.size(); ++i) {
        const size_t column = widths.column[i];
        places.x[i] = start[column];
        places.value[i] = start[column] + std::min(value_edge[column], column_width[column] - changes[i]);
    }
    return true;
}

inline StatPlaces stat_places(const DrawData& data, const Sheet& sheet, int left = band_left, int right = band_right) {
    constexpr std::array<size_t, 8> usual_column{0, 1, 2, 3, 0, 1, 2, 3};
    constexpr std::array<int, 8> usual_row{0, 0, 0, 0, 1, 1, 1, 1};
    constexpr std::array<size_t, 8> spanish_column{0, 1, 1, 0, 2, 2, 3, 3};
    constexpr std::array<int, 8> spanish_row{0, 0, 1, 1, 0, 1, 0, 1};
    const bool is_spanish = data.language() == dev_game_language::Language::spanish;
    StatPlaces places;
    places.row = is_spanish ? spanish_row : usual_row;
    const auto widths = stat_widths(data, sheet, is_spanish ? spanish_column : usual_column);
    places.ok =
        place_stat_columns(widths, true, left, right, places) || place_stat_columns(widths, false, left, right, places);
    return places;
}

} // namespace viewer_jobs_cards::accept
