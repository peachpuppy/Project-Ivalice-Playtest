#pragma once
// The party's money and the TOTAL of a purchase in one line on the light paper: coin, digits, and the word for the
// currency. The digits and the coin are the DS screen's own picture; the words are drawn in the game's font, and their
// width is measured, because "guiles" is three times as wide as "Gil".
// Used by the Fitting Room (dev_fitting_cards.hpp) and the Shop (dev_shop_list_page.hpp).
#include "dev_picture_limits.hpp"
#include "dev_window_clan.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace viewer_money {

using Canvas = std::vector<uint32_t>;
using viewer_clan::DrawData;
using viewer_shop::px;
using Screen = const uint32_t*; // the lower DS screen

constexpr int text_rows = 10;
constexpr uint32_t strip_red = 0x9e3424; // the ground behind the party's money
constexpr uint32_t strip_edge = 0xcf6d55;
constexpr uint32_t total_orange = 0xc75d24; // the ground behind TOTAL

// The upper edge of the strip with the party's money in the Shop; -1: not there.
inline int gil_y(Screen lower) {
    for (int y = 89; y <= 158; ++y) {
        if (px(lower, 201, y) == strip_edge && px(lower, 255, y) == strip_edge && px(lower, 254, y + 1) == strip_red) {
            return y;
        }
    }
    return -1;
}

// The coin before the party's money, on its middle row: column 164 in English, further left before a longer word for
// the currency (162 French, 156 Spanish). -1: not there.
inline int coin_left(Screen lower, int row) {
    constexpr uint32_t outline = 0x652c0c;
    constexpr uint32_t gold = 0xffcf55;
    for (int x = 168; x >= 148; --x) {
        if (px(lower, x, row) == outline && px(lower, x + 2, row) == gold && px(lower, x + 3, row) == gold &&
            px(lower, x + 7, row) == outline) {
            return x;
        }
    }
    return -1;
}

// The word for the currency stands in its place: its last letter's outline, on two rows. "Gil" ends at column 251,
// "gils" and "guiles" at 254.
inline bool currency_at(Screen lower, int row_a, int row_b) {
    constexpr uint32_t outline = 0x551400;
    const auto ends_at = [&](int x) { return px(lower, x, row_a) == outline && px(lower, x, row_b) == outline; };
    return ends_at(251) || ends_at(254);
}

// One amount as the DS writes it. The party has 99999999 at most.
class Digits {
public:
    // Keeps what it has when no digit stands there, as in the middle of a slide.
    bool read(Screen lower, int first_x, int first_y) {
        constexpr int end_x = 250;
        int left = end_x, right = first_x - 1;
        for (int row = 0; row < text_rows; ++row) {
            for (int x = first_x; x < end_x; ++x) {
                if (is_digit(px(lower, x, first_y + row))) {
                    left = std::min(left, x);
                    right = std::max(right, x);
                }
            }
        }
        if (right < left || right - left >= most_columns) {
            return false;
        }
        used_columns = right + 1 - left;
        for (int row = 0; row < text_rows; ++row) {
            for (int column = 0; column < used_columns; ++column) {
                dots[index(row, column)] = is_digit(px(lower, left + column, first_y + row));
            }
        }
        return true;
    }

    int width() const { return used_columns; } // 0: never read

    void draw(Canvas& canvas, int x, int y) const {
        constexpr uint32_t dark_ink = 0x492923;
        for (int row = 0; row < text_rows; ++row) {
            for (int column = 0; column < used_columns; ++column) {
                if (dots[index(row, column)]) {
                    picture_limits::set_page_pixel(canvas, x + column, y + row, dark_ink);
                }
            }
        }
    }

    bool operator==(const Digits& other) const { return used_columns == other.used_columns && dots == other.dots; }

private:
    static constexpr int most_digits = 8;
    static constexpr int digit_step = 8;
    static constexpr int most_columns = most_digits * digit_step;

    static bool is_digit(uint32_t pixel) { return pixel == 0xffe7a6 || pixel == 0xffefbe || pixel == 0xffffe7; }
    static size_t index(int row, int column) { return static_cast<size_t>(row * most_columns + column); }

    std::array<bool, text_rows * most_columns> dots{};
    int used_columns = 0;
};

class Coin {
public:
    static constexpr int columns = 11;

    void read(Screen lower, int left, int first_y) {
        for (int row = 0; row < text_rows; ++row) {
            for (int column = 0; column < columns; ++column) {
                const uint32_t pixel = px(lower, left + column, first_y + row);
                const bool is_ground = pixel == strip_red || pixel == strip_edge;
                pixels[static_cast<size_t>(row * columns + column)] = is_ground ? 0 : pixel;
            }
        }
    }
    void draw(Canvas& canvas, int x, int y) const {
        for (int row = 0; row < text_rows; ++row) {
            for (int column = 0; column < columns; ++column) {
                if (const uint32_t pixel = pixels[static_cast<size_t>(row * columns + column)]) {
                    picture_limits::set_page_pixel(canvas, x + column, y + row, pixel);
                }
            }
        }
    }

private:
    std::array<uint32_t, text_rows * columns> pixels{}; // 0: not drawn
};

// The last sums that stood whole on the DS screen. They have panels of their own; a list can show only one of them, and
// both slide.
struct Money {
    Digits total, party;
    Coin coin;

    bool has_total() const { return total.width() > 0; }
    bool has_party() const { return party.width() > 0; }

    void observe(Screen lower) {
        constexpr int first_y = 87;
        constexpr int last_y = 182;
        constexpr int after_total_title = 170;
        for (int y = first_y; y <= last_y; ++y) {
            const bool is_total = px(lower, 253, y) == total_orange && px(lower, 247, y) == total_orange;
            if (is_total && stands_at(lower, y, total_orange)) {
                total.read(lower, after_total_title, y);
            }
            if (px(lower, 253, y - 1) == strip_edge && stands_at(lower, y, strip_red)) {
                observe_party(lower, y);
            }
        }
    }

private:
    static bool stands_at(Screen lower, int y, uint32_t ground) {
        return px(lower, 199, y) == ground && px(lower, 199, y + text_rows - 1) == ground &&
            currency_at(lower, y + 2, y + 7);
    }
    void observe_party(Screen lower, int y) {
        constexpr int usual_coin_x = 164;
        const int found = coin_left(lower, y + 4);
        const int coin_x = (found < 0 ? usual_coin_x : found) - 1;
        if (party.read(lower, coin_x + Coin::columns, y)) {
            coin.read(lower, coin_x, y);
        }
    }
};

inline int word_width(const DrawData& draw, const char* word) {
    int columns = 0;
    if (draw.assets) {
        const auto& font = draw.assets->font;
        for (const char* letter = word; *letter; ++letter) {
            columns += font.advance(font.index(viewer_law::codepoint(static_cast<unsigned char>(*letter))));
        }
    }
    return columns;
}

inline const char* total_title(const DrawData& draw) { // as this DS page writes it
    return draw.language() == dev_game_language::Language::french ? "Total" : "TOTAL";
}

struct Line {
    bool has_total = false, has_party = false;
    bool is_total_named = true, is_party_named = true; // by the word for the currency
    bool is_tight = false;
    int width = 0;
};

struct Gaps {
    int after_title;
    int after_digits;
    int between_sums;
    int coin_step; // from the coin to its digits
};
inline Gaps gaps_of(const Line& line) { return line.is_tight ? Gaps{3, 0, 4, 11} : Gaps{5, 4, 7, 13}; }

inline int line_width(const DrawData& draw, const Money& money, const Line& line) {
    const int currency = word_width(draw, draw.word(viewer_words::gil));
    const Gaps gaps = gaps_of(line);
    int columns = 0;
    if (line.has_total) {
        columns += word_width(draw, total_title(draw)) + gaps.after_title + money.total.width() + gaps.after_digits;
        columns += line.is_total_named ? currency : 0;
    }
    if (line.has_total && line.has_party) {
        columns += gaps.between_sums;
    }
    if (line.has_party) {
        columns += gaps.coin_step + money.party.width() + gaps.after_digits + (line.is_party_named ? currency : 0);
    }
    return columns;
}

// Whether TOTAL and the party's money can stand beside each other, for every TOTAL that a page's list can bring: the
// dearest item costs 35844. TOTAL changes from item to item, so asking only for the one of the moment would let the
// party's money come and go under the cursor.
inline bool has_room_for_both(const DrawData& draw, const Money& money, int room) {
    constexpr int widest_total = 5 * 8 - 2; // five digits
    Line line;
    line.has_total = line.has_party = true;
    line.is_total_named = line.is_party_named = false;
    line.is_tight = true;
    const int without_total = line_width(draw, money, line) - money.total.width();
    return without_total + std::max(money.total.width(), widest_total) <= room;
}

// Where the sums leave the words no room, the currency's word is left out, first behind the total and then behind the
// party's money, whose coin says it. Then all moves together. The sums themselves are always whole: a line can still be
// wider than `room`.
inline Line line_that_fits(const DrawData& draw, const Money& money, bool with_total, int room) {
    Line line;
    line.has_total = with_total && money.has_total();
    line.has_party = money.has_party();
    line.width = line_width(draw, money, line);
    if (line.width > room && line.has_total) {
        line.is_total_named = false;
        line.width = line_width(draw, money, line);
    }
    if (line.width > room) {
        line.is_party_named = false;
        line.width = line_width(draw, money, line);
    }
    if (line.width > room) {
        line.is_tight = true;
        line.width = line_width(draw, money, line);
    }
    return line;
}

// `y` is the first row of the words' cells, as everywhere on our pages.
inline void draw_line(Canvas& canvas, const DrawData& draw, const Money& money, const Line& line, int x, int y) {
    constexpr int digits_down = 3;
    const Gaps gaps = gaps_of(line);
    const auto draw_word = [&](const char* word) {
        x = viewer_clan::label(canvas, draw, x, y, word, 0xe8cc90, 0xb38c5f, 0x492923);
    };
    const auto draw_sum = [&](const Digits& sum, bool is_named) {
        sum.draw(canvas, x, y + digits_down);
        x += sum.width() + gaps.after_digits;
        if (is_named) {
            draw_word(draw.word(viewer_words::gil));
        }
    };
    if (line.has_total) {
        draw_word(total_title(draw));
        x += gaps.after_title;
        draw_sum(money.total, line.is_total_named);
        x += gaps.between_sums;
    }
    if (line.has_party) {
        money.coin.draw(canvas, x, y + digits_down);
        x += gaps.coin_step;
        draw_sum(money.party, line.is_party_named);
    }
}

} // namespace viewer_money
