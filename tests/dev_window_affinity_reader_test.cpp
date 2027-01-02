// The reader of the box "Weak / Half Damage / Immune / Absorb" (runtime/dev_window_affinity_reader.hpp) and what two of its
// users make of it: the band beside the attack preview (dev_window_weak.hpp) and the box while units are placed
// (dev_window_affinity.hpp). Authored pictures only (affinity_box_picture.hpp).
#include "affinity_box_picture.hpp"
#include "dev_window_affinity.hpp"
#include "dev_window_affinity_reader.hpp"
#include "dev_window_weak.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#define CHECK(x)                                                         \
    do {                                                                 \
        if (!(x)) {                                                      \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);      \
            std::exit(1);                                                \
        }                                                                \
    } while (0)

using namespace affinity_box_picture;
using viewer_affinity::Affinity;

constexpr int word_rows = 7;
constexpr int element_width = 8;
constexpr int element_rows = 11;

// It names what the DS names, in every language and on both pages, with whole words and all elements. The round corners of
// the frame are no part of them.
static void test_reads_every_language() {
    const Unit many{{{{0, 1, 2, 3, 4, 5}, {7}, {6, 7}, {0, 5, 7}}}};
    for (const Language& language : {english, french, spanish}) {
        for (const bool is_teal : {false, true}) {
            const Affinity affinity = viewer_affinity::read(page(many, language, is_teal).data());
            CHECK(affinity.is_teal == is_teal);
            for (size_t i = 0; i < 4; ++i) {
                const int elements = static_cast<int>(many.elements[i].size());
                const auto& [label, icons] = affinity.lines[i];
                CHECK(label.x == language.words[i].left && label.w == language.words[i].columns && label.h == word_rows);
                CHECK(icons.w == viewer_affinity::element_step * elements - 1 && icons.h == element_rows);
            }
        }
    }
    CHECK(!viewer_affinity::read(page(nobody).data()).names_something());
}

// A Mimic is weak to all eight elements, a Tonberry halves them all. The left lines then go on over the middle of the box.
static void test_reads_all_elements_in_one_line() {
    for (const Language& language : {english, french, spanish}) {
        for (size_t line = 0; line < 4; ++line) {
            Unit unit;
            unit.elements[line] = {0, 1, 2, 3, 4, 5, 6, 7};
            const Screen screen = page(unit, language);
            const Affinity affinity = viewer_affinity::read(screen.data());
            for (size_t i = 0; i < 4; ++i) {
                const viewer_strip::Bits& icons = affinity.lines[i].icons;
                CHECK(icons.w == (i == line ? 8 * viewer_affinity::element_step - 1 : 0));
                CHECK(icons.h == (i == line ? element_rows : 0));
            }
            CHECK(viewer_weak::read(screen.data()).rows[line].elements.size() == 8);
        }
    }
}

// The box while units are placed shows the element in one piece beside the whole word, also after the long Spanish words.
static void test_draws_whole_pieces() {
    const Unit unit{{{{3}, {}, {}, {}}}};
    for (const Language& language : {english, french, spanish}) {
        viewer_roster::Canvas canvas;
        viewer_roster::draw_affinity(canvas, viewer_affinity::read(page(unit, language).data()));
        const auto columns_with = [&](uint32_t colour) {
            int columns = 0;
            for (int x = 0; x < viewer_roster::box_w; ++x) {
                bool is_in_column = false;
                for (int y = 0; y < viewer_roster::affinity_line_h; ++y) {
                    is_in_column |= canvas.px[static_cast<size_t>(y * viewer_roster::grid_w + x)] == colour;
                }
                columns += is_in_column;
            }
            return columns;
        };
        CHECK(columns_with(viewer_affinity::usual_colours.letter) == language.words[0].columns - 2);
        CHECK(columns_with(element_outline) == element_width);
    }
}

int main() {
    test_reads_every_language();
    test_reads_all_elements_in_one_line();
    test_draws_whole_pieces();
    std::puts("dev_window_affinity_reader_test: ok");
}
