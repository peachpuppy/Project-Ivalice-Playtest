// A card is copied in solid pieces: together they are the whole card, without its see-through corners.
#include "dev_window_bands.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

void check(bool is_true, const char* what) {
    if (!is_true) {
        std::fprintf(stderr, "Failed: %s\n", what);
        std::exit(1);
    }
}

constexpr uint32_t clear = 0x00ff00ff;
constexpr uint32_t paper = 0x00ebd38a;

using viewer_bands::Band;
using viewer_bands::Picture;

std::vector<Band> bands_of(const Picture& picture, int hidden_columns) {
    std::vector<Band> bands;
    viewer_bands::each_band(picture, hidden_columns, [&](const Band& band) { bands.push_back(band); });
    return bands;
}

bool is_same(const Band& band, int top, int bottom, int left, int right) {
    return band.top == top && band.bottom == bottom && band.left == left && band.right == right;
}

// Six columns and five rows. The first and the last row are one pixel shorter at each end.
std::vector<uint32_t> rounded_card() {
    std::vector<uint32_t> card(6 * 5, paper);
    for (int corner : {0, 5, 24, 29}) {
        card[static_cast<size_t>(corner)] = clear;
    }
    return card;
}

void check_corners_stay_free() {
    const auto card = rounded_card();
    const auto bands = bands_of({card.data(), 6, 5, clear}, 0);
    check(bands.size() == 3, "the rows in the middle are one band");
    check(is_same(bands[0], 0, 1, 1, 5), "the first row is shorter");
    check(is_same(bands[1], 1, 4, 0, 6), "the middle has the full width");
    check(is_same(bands[2], 4, 5, 1, 5), "the last row is shorter");
}

void check_hidden_columns_are_left_out() {
    const auto card = rounded_card();
    const auto bands = bands_of({card.data(), 6, 5, clear}, 2);
    check(bands.size() == 3, "the right corners still end two bands");
    check(is_same(bands[1], 1, 4, 2, 6), "nothing left of the edge");
    check(bands_of({card.data(), 6, 5, clear}, 6).empty(), "a card that is still outside draws nothing");
}

void check_empty_rows_draw_nothing() {
    auto card = rounded_card();
    std::fill(card.begin() + 6, card.begin() + 12, clear);
    const auto bands = bands_of({card.data(), 6, 5, clear}, 0);
    check(bands.size() == 3, "the empty row is no band");
    check(is_same(bands[1], 2, 4, 0, 6), "the next band starts below it");
}

// A hole inside a row belongs to the card: only the ends are cut off.
void check_copy_has_the_pixels_of_the_band() {
    auto card = rounded_card();
    card[2 * 6 + 3] = clear;
    card[3 * 6 + 4] = 0x00123456;
    const Picture picture{card.data(), 6, 5, clear};
    std::vector<uint32_t> copy;
    viewer_bands::copy_band(picture, {2, 4, 3, 6}, copy);
    check(copy == std::vector<uint32_t>{clear, paper, paper, paper, 0x00123456, paper}, "two rows of three pixels");
}

} // namespace

int main() {
    check_corners_stay_free();
    check_hidden_columns_are_left_out();
    check_empty_rows_draw_nothing();
    check_copy_has_the_pixels_of_the_band();
    std::puts("Cards are cut into solid bands: PASS");
    return 0;
}
