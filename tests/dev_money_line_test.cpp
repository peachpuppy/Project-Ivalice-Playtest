// The line with TOTAL and the party's money: large sums stay whole, and the words go when they have no room.
// Authored pixels only.
#include "dev_money_line.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace money = viewer_money;

namespace {

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

constexpr uint32_t digit_colour = 0xffe7a6;
constexpr uint32_t word_outline = 0x551400;
constexpr int digit_width = 6;
constexpr int digit_step = 8;
constexpr int party_y = 181;
constexpr int total_y = 168;

// Where the DS screen has the parts of the strip in one language.
struct Place {
    int coin_x;
    int digits_end;
    int word_end;
};
constexpr Place english{164, 236, 251};
constexpr Place french{162, 235, 254};
constexpr Place spanish{156, 229, 254};

class DsScreen {
public:
    void write_party(const Place& place, int digit_count) {
        fill(140, party_y - 1, 116, 1, money::strip_edge);
        fill(140, party_y, 116, money::text_rows, money::strip_red);
        write_digits(place, digit_count, party_y);
        const int middle = party_y + 4;
        set(place.coin_x, middle, 0x652c0c);
        set(place.coin_x + 2, middle, 0xffcf55);
        set(place.coin_x + 3, middle, 0xffcf55);
        set(place.coin_x + 7, middle, 0x652c0c);
    }
    void write_total(const Place& place, int digit_count) {
        fill(140, total_y, 116, money::text_rows, money::total_orange);
        write_digits(place, digit_count, total_y);
    }
    void set(int x, int y, uint32_t colour) { pixels[static_cast<size_t>(y * 256 + x)] = colour; }
    const uint32_t* data() const { return pixels.data(); }

private:
    void fill(int x, int y, int w, int h, uint32_t colour) {
        for (int row = y; row < y + h; ++row) {
            for (int column = x; column < x + w; ++column) {
                set(column, row, colour);
            }
        }
    }
    void write_digits(const Place& place, int count, int y) {
        for (int digit = 0; digit < count; ++digit) {
            fill(place.digits_end - digit_width - digit * digit_step, y + 1, digit_width, 8, digit_colour);
        }
        set(place.word_end, y + 2, word_outline);
        set(place.word_end, y + 7, word_outline);
    }
    std::vector<uint32_t> pixels = std::vector<uint32_t>(256 * 192);
};

constexpr int columns_of(int digit_count) { return digit_count * digit_step - (digit_step - digit_width); }

viewer_law::Assets letters_five_wide(dev_game_language::Language language) {
    viewer_law::Assets assets;
    for (uint32_t character = ' '; character < 127; ++character) {
        assets.font.chars.push_back(character);
        assets.font.width.push_back(5);
    }
    assets.font.image.assign(16, 0);
    assets.words.language = language;
    return assets;
}

void test_every_digit_is_read() {
    for (const Place& place : {english, french, spanish}) {
        for (int digit_count = 1; digit_count <= 8; ++digit_count) {
            DsScreen screen;
            screen.write_party(place, digit_count);
            money::Money sums;
            sums.observe(screen.data());
            CHECK(sums.party.width() == columns_of(digit_count) && !sums.has_total());
        }
        for (int digit_count = 1; digit_count <= 7; ++digit_count) {
            DsScreen screen;
            screen.write_total(place, digit_count);
            money::Money sums;
            sums.observe(screen.data());
            CHECK(sums.total.width() == columns_of(digit_count) && !sums.has_party());
        }
    }
}

void test_a_sliding_strip_changes_nothing() {
    DsScreen screen;
    screen.write_party(english, 5);
    money::Money sums;
    sums.observe(screen.data());
    const money::Digits before = sums.party;
    screen.write_party(english, 7);
    screen.set(english.word_end, party_y + 2, money::strip_red); // the word is not in its place yet
    sums.observe(screen.data());
    CHECK(sums.party == before);
}

money::Money sums_of(int total_digits, int party_digits) {
    DsScreen screen;
    screen.write_total(english, total_digits);
    screen.write_party(english, party_digits);
    money::Money sums;
    sums.observe(screen.data());
    return sums;
}

void test_words_go_one_after_the_other() {
    const auto assets = letters_five_wide(dev_game_language::Language::english);
    const viewer_clan::DrawData draw{&assets};
    const money::Money sums = sums_of(4, 6);
    const int currency = money::word_width(draw, draw.word(viewer_words::gil));
    CHECK(currency == 15);
    const int full = money::line_that_fits(draw, sums, true, 384).width;
    CHECK(full == 25 + 5 + columns_of(4) + 4 + currency + 7 + 13 + columns_of(6) + 4 + currency);
    const auto fitting = money::line_that_fits(draw, sums, true, full);
    CHECK(fitting.is_total_named && fitting.is_party_named);
    const auto first = money::line_that_fits(draw, sums, true, full - 1);
    CHECK(!first.is_total_named && first.is_party_named && first.width == full - currency);
    const auto second = money::line_that_fits(draw, sums, true, full - currency - 1);
    CHECK(!second.is_total_named && !second.is_party_named && second.width == full - 2 * currency);
    CHECK(!second.is_tight);
    const auto third = money::line_that_fits(draw, sums, true, second.width - 1);
    CHECK(third.is_tight && third.width == 25 + 3 + columns_of(4) + 4 + 11 + columns_of(6));
    const auto party_only = money::line_that_fits(draw, sums, false, 384);
    CHECK(!party_only.has_total && party_only.width == 13 + columns_of(6) + 4 + currency);
}

void test_room_for_both_does_not_depend_on_a_short_total() {
    const auto assets = letters_five_wide(dev_game_language::Language::english);
    const viewer_clan::DrawData draw{&assets};
    const int needed = 25 + 3 + columns_of(5) + 4 + 11 + columns_of(7);
    for (int digit_count = 1; digit_count <= 5; ++digit_count) {
        const money::Money sums = sums_of(digit_count, 7);
        CHECK(money::has_room_for_both(draw, sums, needed));
        CHECK(!money::has_room_for_both(draw, sums, needed - 1));
    }
    CHECK(!money::has_room_for_both(draw, sums_of(6, 7), needed));
}

void test_the_line_is_as_wide_as_it_says() {
    const auto assets = letters_five_wide(dev_game_language::Language::english);
    const viewer_clan::DrawData draw{&assets};
    const money::Money sums = sums_of(7, 8);
    constexpr int x = 40, y = 100;
    const auto line = money::line_that_fits(draw, sums, true, 0);
    money::Canvas canvas(viewer_clan::width * viewer_clan::height);
    money::draw_line(canvas, draw, sums, line, x, y);
    int first_x = viewer_clan::width, last_x = -1;
    for (size_t i = 0; i < canvas.size(); ++i) {
        if (canvas[i]) {
            first_x = std::min(first_x, static_cast<int>(i) % viewer_clan::width);
            last_x = std::max(last_x, static_cast<int>(i) % viewer_clan::width);
        }
    }
    CHECK(first_x == x + 25 + 3); // the authored letters are empty: the total's first digit
    CHECK(last_x == x + line.width - 1);
}

} // namespace

int main() {
    test_every_digit_is_read();
    test_a_sliding_strip_changes_nothing();
    test_words_go_one_after_the_other();
    test_room_for_both_does_not_depend_on_a_short_total();
    test_the_line_is_as_wide_as_it_says();
    if (failures) {
        return 1;
    }
    std::puts("dev_money_line: PASS");
}
