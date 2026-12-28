// Two equal panels side by side stay together in the middle (dev_ui_panel_pair.hpp). Authored cards only, no game data.
#include "dev_ui_shift.hpp"
#include "dev_ui_panel_pair.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace dev_ui;

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

constexpr int side_width = 43; // of the 16:9 picture, beside the DS screen
constexpr uint32_t panel_picture = 0x6247;
constexpr uint32_t letter_picture = 0x4301;
constexpr uint32_t level_up_picture = 0x6259;
constexpr int left_column = 5;
constexpr int right_column = 132;

using Page = std::vector<Card>;

void add(Page& page, int left, int top, int right, int bottom, uint32_t picture) {
    Card card{left, top, right, bottom};
    card.texture = static_cast<uint32_t>(page.size()) << 16 | picture;
    card.see_through = true;
    card.depth = 500000 - 2048 * static_cast<int>(page.size());
    page.push_back(card);
}

enum class NewLevel { none, english, french };

// One unit of the Results page: a panel in three pieces and a name on it. "LEVEL UP!" hangs over its lower edge. The
// French word reaches across the gap to the next column.
void add_unit(Page& page, int left, int top, NewLevel new_level) {
    add(page, left, top, left + 7, top + 46, panel_picture);
    add(page, left + 8, top, left + 110, top + 46, panel_picture);
    add(page, left + 111, top, left + 121, top + 46, panel_picture);
    for (int letter = 0; letter < 4; ++letter) {
        add(page, left + 11 + 5 * letter, top + 1, left + 26 + 5 * letter, top + 16, letter_picture);
    }
    if (new_level != NewLevel::none) {
        const int right = left + (new_level == NewLevel::french ? 125 : 118);
        add(page, left + 58, top + 41, right, top + 50, level_up_picture);
    }
}

Page results_page(int units, bool fills_rows_first, NewLevel new_level) {
    Page page;
    for (int unit = 0; unit < units; ++unit) {
        const int column = fills_rows_first ? unit % 2 : unit / 3;
        const int row = fills_rows_first ? unit / 2 : unit % 3;
        add_unit(page, column ? right_column : left_column, 29 + 56 * row, new_level);
    }
    return page;
}

Result placed(const Page& page) {
    static Result result;
    plan(page.data(), static_cast<int>(page.size()), side_width, result);
    keep_panel_pairs_together(page.data(), static_cast<int>(page.size()), result);
    return result;
}

bool stays(const Page& page) {
    const Result result = placed(page);
    for (size_t k = 0; k < page.size(); ++k) {
        if (result.dx[k] != 0) {
            return false;
        }
    }
    return true;
}

// The Results page stands in the middle with any number of units: no column goes to the edge without the other.
void results_page_stays_in_the_middle() {
    for (int units = 1; units <= 6; ++units) {
        for (const bool fills_rows_first : {true, false}) {
            for (const NewLevel new_level : {NewLevel::none, NewLevel::english, NewLevel::french}) {
                CHECK(stays(results_page(units, fills_rows_first, new_level)));
            }
        }
    }
}

// A panel without an equal one beside it still goes to its edge.
void other_panels_still_go_to_the_edge() {
    Page alone;
    add_unit(alone, right_column, 29, NewLevel::none);
    CHECK(placed(alone).dx[0] == side_width);

    Page other_height = alone;
    add(other_height, left_column, 29, left_column + 121, 90, panel_picture);
    CHECK(placed(other_height).dx[0] == side_width);

    Page other_picture = alone;
    add(other_picture, left_column, 29, left_column + 121, 75, panel_picture + 1);
    CHECK(placed(other_picture).dx[0] == side_width);
}

// Two equal panels that together stand at one side of the screen are no page of their own.
void pair_at_one_side_still_goes_to_the_edge() {
    Page page;
    add(page, 90, 40, 169, 80, panel_picture);
    add(page, 176, 40, 255, 80, panel_picture);
    CHECK(placed(page).dx[1] == side_width);
}

// The two sides of an attack's preview are equal panels as well, and each belongs to its own edge.
void both_sides_of_an_attack_preview_go_outward() {
    Page page;
    add(page, 0, 88, 121, 189, panel_picture);
    add(page, 134, 88, 255, 189, panel_picture);
    const Result result = placed(page);
    CHECK(result.dx[0] == -side_width && result.dx[1] == side_width);
}

} // namespace

int main() {
    results_page_stays_in_the_middle();
    other_panels_still_go_to_the_edge();
    pair_at_one_side_still_goes_to_the_edge();
    both_sides_of_an_attack_preview_go_outward();
    std::puts("ok");
}
