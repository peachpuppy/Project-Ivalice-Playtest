// The glowing dot at the chosen row is whole on the Change Jobs list and on the Config page.
// All pictures here are made up; the places and colours are those of the DS screens.
#include "dev_jobs_cards.hpp"
#include "dev_system_config.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(condition)                                                         \
    do {                                                                         \
        if (!(condition)) {                                                      \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);         \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

constexpr int screen_width = 256;
constexpr int screen_height = 192;
constexpr int dot_size = 8;
constexpr int first_dot_column[dot_size] = {2, 1, 0, 0, 0, 0, 1, 2}; // the dot is round
constexpr size_t pixels_in_dot = 52;

using Picture = std::vector<uint32_t>;

void fill(Picture& screen, int x, int y, int w, int h, uint32_t colour) {
    for (int row = y; row < y + h; ++row) {
        std::fill_n(screen.begin() + row * screen_width + x, w, colour);
    }
}

// A dot of 8 x 8 with its middle in another colour, as the lists look for it.
void put_dot(Picture& screen, int x, int y, uint32_t edge, uint32_t middle) {
    for (int row = 0; row < dot_size; ++row) {
        const int first = first_dot_column[row];
        fill(screen, x + first, y + row, dot_size - 2 * first, 1, edge);
    }
    fill(screen, x + 3, y + 3, 2, 2, middle);
}

size_t dot_pixels_on_page(const Picture& page, uint32_t edge, uint32_t middle) {
    return static_cast<size_t>(std::count(page.begin(), page.end(), edge) +
                               std::count(page.begin(), page.end(), middle));
}

void test_change_jobs() {
    constexpr uint32_t list_ground = 0x2486a6;
    constexpr uint32_t dot_edge = 0xdf4500, dot_middle = 0xffffa6;
    constexpr int dot_x = 72, row_height = 16, first_dot_y = 57;
    constexpr int rows = 5;

    for (int chosen = 0; chosen < rows; ++chosen) {
        Picture screen(screen_width * screen_height, list_ground);
        put_dot(screen, dot_x, first_dot_y + row_height * chosen, dot_edge, dot_middle);
        viewer_jobs::UnitMenuState menu;
        menu.length = rows;
        menu.row = chosen;

        Picture page(viewer_clan::width * viewer_clan::height);
        viewer_clan::Layout hits;
        viewer_jobs_cards::RowMarks marks;
        marks.follow(screen.data(), rows, 71, {});
        viewer_jobs_cards::draw_list(page, {}, hits, menu, {{"A"}, {"B"}, {"C"}, {"D"}, {"E"}}, marks, false);
        CHECK(dot_pixels_on_page(page, dot_edge, dot_middle) == pixels_in_dot);
    }
}

void test_config() {
    constexpr uint32_t dot_edge = 0xff4d0c, dot_middle = 0xffffa6, letter = 0xdfd7cf;
    constexpr viewer_clan::Rect box{19, 24, viewer_system_config::english_w, 81};
    constexpr int dot_x = 24, row_height = 16, first_dot_y = 41;
    constexpr int value_x = 143;

    for (int chosen = 0; chosen < 4; ++chosen) {
        Picture screen(screen_width * screen_height, viewer_system_config::ground);
        put_dot(screen, dot_x, first_dot_y + row_height * chosen, dot_edge, dot_middle);
        for (int row = 0; row < 4; ++row) {
            fill(screen, box.x + 16, 42 + row_height * row, 60, 7, letter);
            fill(screen, value_x, 42 + row_height * row, 30, 7, letter);
        }

        Picture page(viewer_clan::width * viewer_clan::height);
        viewer_clan::Layout hits;
        viewer_law::Assets assets;
        viewer_system_config::settings_page(screen.data(), box, chosen, nullptr, {&assets}, page, hits);
        CHECK(dot_pixels_on_page(page, dot_edge, dot_middle) == pixels_in_dot);
    }
}

} // namespace

int main() {
    test_change_jobs();
    test_config();
    std::puts("dev round marks: all checks passed");
}
