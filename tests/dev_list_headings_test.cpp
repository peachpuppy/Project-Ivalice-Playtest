// The words over the lists of items (Shop, Fitting Room with both its lists): in every language no word touches the next
// one, and none leaves the band behind them. Each word is a full block as wide as the game's own word, measured on
// recorded DS pictures. Beside the jobs table four Spanish words have no room, so "Nombre" is not there. The words of the
// Item List come from the game's font, so they are not measured here.
#include "dev_fitting_cards.hpp"
#include "dev_shop_cards.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

namespace {

using dev_game_language::Language;
using viewer_shop_cards::Canvas;
using viewer_clan::Rect;

constexpr uint32_t heading_letter = 0xc78665;
constexpr int word_count = 4;

struct Word {
    int x;
    int width;
};
struct Heading {
    Language language;
    std::array<Word, word_count> words; // name, price, equipped, held
};
constexpr std::array<Heading, 3> headings{{
    {Language::english, {{{17, 20}, {147, 22}, {175, 37}, {217, 17}}}},
    {Language::french, {{{17, 15}, {150, 19}, {179, 24}, {212, 25}}}},
    {Language::spanish, {{{17, 30}, {146, 24}, {181, 23}, {212, 25}}}},
}};

int failures = 0;

void check(bool passed, const char* list, const Heading& heading, int word) {
    if (!passed) {
        ++failures;
        std::printf("%s, language %d: word %d touches its neighbour or leaves the band\n", list,
                    static_cast<int>(heading.language), word);
    }
}

Canvas ds_page(const Heading& heading) {
    constexpr int top = 27;
    constexpr int rows = 6;
    Canvas page(256 * 192, 0);
    for (const Word& word : heading.words) {
        for (int y = top; y < top + rows; ++y) {
            std::fill_n(page.begin() + y * 256 + word.x, word.width, heading_letter);
        }
    }
    return page;
}

// The columns that a word covers on our page: the first one and the one behind the last.
template <class Rows>
std::array<int, 2> columns_of_word(const Rows& rows, int word, int x) {
    constexpr int y = 40;
    Canvas canvas(static_cast<size_t>(viewer_clan::width * viewer_clan::height), 0);
    rows.draw_heading(canvas, word, x, y);
    int first = viewer_clan::width;
    int end = 0;
    for (size_t place = 0; place < canvas.size(); ++place) {
        if (canvas[place] != 0) {
            const int column = static_cast<int>(place) % viewer_clan::width;
            first = std::min(first, column);
            end = std::max(end, column + 1);
        }
    }
    return {first, end};
}

template <class Rows>
void test_words_stand_apart(const char* list, const Heading& heading, const Rows& rows,
                            const std::array<int, word_count>& places, const Rect& band, bool has_name = true) {
    constexpr int least_free_columns = 1;
    int end_of_last_word = band.x - least_free_columns;
    if (!has_name) {
        const auto [first, end] = columns_of_word(rows, 0, places[0]);
        check(end < first, list, heading, 0);
    }
    for (int word = has_name ? 0 : 1; word < word_count; ++word) {
        const auto [first, end] = columns_of_word(rows, word, places[static_cast<size_t>(word)]);
        const bool is_whole = end - first == heading.words[static_cast<size_t>(word)].width;
        check(is_whole && first >= end_of_last_word + least_free_columns && end <= band.x + band.w, list, heading, word);
        end_of_last_word = end;
    }
}

void test_language(const Heading& heading) {
    namespace jobs_page = viewer_list_with_jobs;
    const Canvas page = ds_page(heading);
    viewer_law::Assets assets;
    assets.words.language = heading.language;
    viewer_clan::DrawData draw;
    draw.assets = &assets;
    const jobs_page::Motion without_table;
    const jobs_page::Motion beside_table = jobs_page::Motion::with_open_table();
    const bool has_name = heading.language != Language::spanish;

    viewer_shop_cards::StockRows shop(page.data(), page.data(), draw, beside_table);
    test_words_stand_apart("Shop", heading, shop, shop.open_heading_x, jobs_page::open.heading_band, has_name);

    viewer_fitting_cards::FittingRows fitting(page.data(), draw, without_table);
    fitting.set_closed_page(0, jobs_page::list_rows);
    test_words_stand_apart("Fitting Room", heading, fitting, fitting.closed_heading_x, fitting.places.heading_band);
    const viewer_fitting_cards::FittingRows with_jobs(page.data(), draw, beside_table);
    test_words_stand_apart("Fitting Room with the jobs", heading, with_jobs, with_jobs.open_heading_x,
                           jobs_page::open.heading_band, has_name);
}

} // namespace

int main() {
    for (const Heading& heading : headings) {
        test_language(heading);
    }
    if (failures == 0) {
        std::puts("dev_list_headings: PASS");
    }
    return failures == 0 ? 0 : 1;
}
