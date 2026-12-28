// Stripes and sheets of plain colour belong to the whole 16:9 picture (runtime/dev_ui_plain_band.hpp).
#include "dev_ui_haze.hpp"
#include "dev_ui_shift.hpp"
#include "dev_ui_plain_band.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace dev_ui;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #condition); \
            return 1; \
        } \
    } while (0)

namespace {
constexpr int side = 43; // columns that 16:9 adds on each side

constexpr int stripe_depth = 65024;

Card see_through(int x0, int y0, int x1, int y1, int depth = stripe_depth) {
    Card piece{x0, y0, x1, y1};
    piece.see_through = true;
    piece.depth = depth;
    piece.texture = 0x12345 + static_cast<uint32_t>(y0);
    piece.band = is_band_place(piece, side);
    return piece;
}

// The dark sheet behind a quest's reward covers the DS screen; in 16:9 it reaches both edges.
int sheet_covers_the_wide_picture() {
    const Card sheet = see_through(0, 0, 255, 191);
    CHECK(sheet.band);
    CHECK(band_left(sheet, side) == -side && band_right(sheet, side) == 255 + side);
    const Card longer = see_through(-1, 0, 258, 191); // a few columns to spare, as the game draws it
    CHECK(band_left(longer, side) == -side && band_right(longer, side) == 255 + side);
    // It holds no display back: what stands at the edges still moves there.
    const std::array<Card, 2> page{sheet, see_through(0, 20, 60, 60)};
    std::array<bool, max_cards> is_sheet{};
    CHECK(find_haze(page.data(), 2, is_sheet) && is_sheet[0] && !is_sheet[1]);
    return 0;
}

// A band that shrinks around the middle keeps its share of the width: no end ever moves much faster than on the DS.
int centred_band_shrinks_evenly() {
    int last_right = 255 + side;
    for (int out = 16; out <= 140; out += 4) {
        const Card band = see_through(-16 + out, 90, 271 - out, 120);
        const int right = band_right(band, side);
        CHECK(right <= last_right && last_right - right <= 8);
        CHECK(band_left(band, side) == 255 - right);
        last_right = right;
    }
    const Card small = see_through(64, 90, 191, 120); // half the DS screen's width
    CHECK(!small.band && band_right(small, side) == 191);
    return 0;
}

// A line that runs in from the left edge was moved aside like a display until it was wide enough for a bar, and then
// jumped to its own place. It stays there from the first picture on.
int line_from_one_edge_never_moves_aside() {
    int last_right = -side;
    for (int right = -10; right <= 255; right += 8) {
        const std::array<Card, 1> line{see_through(-side, 95, right, 95)};
        static Result result;
        plan(line.data(), 1, side, result);
        CHECK(line[0].band && result.bar[0] && result.dx[0] == 0);
        CHECK(band_right(line[0], side) >= last_right);
        last_right = band_right(line[0], side);
    }
    return 0;
}

// The slanted end of a stripe goes with it, and so does a word that lies on it.
int stripe_keeps_its_end_and_its_word() {
    std::array<Card, 3> pieces{see_through(-side, 96, 68, 103), see_through(69, 96, 76, 103), see_through(10, 98, 40, 102)};
    pieces[2].texture = 0x777;
    static Result result;
    plan(pieces.data(), 3, side, result);
    CHECK(pieces[0].band && !pieces[1].band);
    CHECK(result.dx[0] == 0 && result.dx[1] == 0 && result.dx[2] == 0);
    return 0;
}

// A plain piece of a display at the edge of the DS screen is no band: the display moves to the 16:9 edge as before.
int display_at_the_edge_still_moves() {
    const std::array<Card, 1> display{see_through(0, 150, 150, 191)};
    static Result result;
    plan(display.data(), 1, side, result);
    CHECK(!display[0].band && result.dx[0] == -side);
    // The middle pieces of a menu and of a unit's display, both still sliding in from outside the picture.
    CHECK(!see_through(270, 88, 298, 101, 11776).band);
    CHECK(!see_through(-side, 144, 35, 189, 392704).band);
    CHECK(!see_through(106, 64, 298, 127).band); // the banner with the battle's goal
    CHECK(!see_through(11, 38, 244, 149, 478720).band); // the middle of a panel, between its corners
    CHECK(see_through(5, 80, 250, 112).band);           // the band behind GAME OVER on its way out
    CHECK(!see_through(0, 189, 255, 191, 2659840).band); // rows of a cloud layer behind the scene that happen to be plain
    return 0;
}

// Only rows of one colour can be drawn out.
int plain_rows_are_recognised() {
    constexpr int width = 8;
    std::vector<uint8_t> texels(width * 4, 3);
    std::fill(texels.begin() + width, texels.begin() + 2 * width, uint8_t{7}); // the second row has another colour
    CHECK(has_plain_rows(texels.data(), width, 4, {0, 256, 0, 4}));            // longer than the texture: it repeats
    texels[2 * width + 5] = 9;
    CHECK(!has_plain_rows(texels.data(), width, 4, {0, 8, 0, 4}));
    CHECK(has_plain_rows(texels.data(), width, 4, {0, 8, 0, 2}));
    CHECK(has_plain_rows(texels.data(), width, 4, {0, 5, 0, 4}));
    CHECK(!has_plain_rows(texels.data(), width, 4, {3, 3, 0, 4}));
    return 0;
}
} // namespace

int main() {
    const int failures = sheet_covers_the_wide_picture() + centred_band_shrinks_evenly() +
                         line_from_one_edge_never_moves_aside() + stripe_keeps_its_end_and_its_word() +
                         display_at_the_edge_still_moves() + plain_rows_are_recognised();
    if (failures == 0) {
        std::puts("dev_ui_plain_band: sheet, centred band, line from one edge, slanted end, display, plain rows PASS");
    }
    return failures;
}
