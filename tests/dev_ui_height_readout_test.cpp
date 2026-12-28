// A window of the game over the height of the ground is no part of it (dev_ui_height_readout.hpp). Authored cards only.
#include "dev_ui_shift.hpp"
#include "dev_ui_height_readout.hpp"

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

constexpr int side_width = 43;
constexpr Window help_box{2, 4, 252, 56};

Card piece(int left, int top, int right, int bottom, uint32_t picture) {
    Card card{left, top, right, bottom};
    card.texture = picture;
    return card;
}

constexpr int english_readout = 48; // columns
constexpr int french_readout = 77;

// Ground, one digit and the point of the readout, then the box in three pieces.
std::vector<Card> readout_and_box(int left, int right, int readout_columns = english_readout) {
    return {
        piece(0, 0, readout_columns - 1, readout_columns == french_readout ? 13 : 12, 0x101),
        piece(20, 2, 28, 9, 0x103),
        piece(29, 7, 32, 11, 0x103),
        piece(left, 4, left + 7, 59, 0x201),
        piece(left + 8, 4, right - 8, 59, 0x201),
        piece(right - 7, 4, right, 59, 0x201),
    };
}

Result place(const std::vector<Card>& cards, const std::vector<Window>& windows) {
    const int count = static_cast<int>(cards.size());
    const int window_count = static_cast<int>(windows.size());
    Result result;
    const auto readout = find_covered_readout(cards.data(), count, windows.data(), window_count);
    plan(cards.data(), count, side_width, result, nullptr, 0, &readout);
    place_windows(cards.data(), count, side_width, result, windows.data(), window_count);
    return result;
}

// While the box grows and when it is open: the readout stays at the left edge of the wide picture, the box in the middle.
void readout_stays_at_the_edge_and_the_box_in_the_middle() {
    for (const int readout_columns : {english_readout, french_readout}) {
        for (const int left : {60, 40, 26, 10, 2}) {
            const std::vector<Card> cards = readout_and_box(left, 255 - left, readout_columns);
            const Result result = place(cards, {help_box});
            for (size_t k = 0; k < cards.size(); ++k) {
                const bool is_readout = k < 3;
                CHECK(result.dx[k] == (is_readout ? -side_width : 0));
            }
        }
    }
}

// Without a window of the game at that place, what touches is one card, as before.
void nothing_changes_without_a_window() {
    for (const std::vector<Window>& windows : {std::vector<Window>{}, std::vector<Window>{{8, 18, 248, 64}}}) {
        const std::vector<Card> cards = readout_and_box(26, 200);
        const Result result = place(cards, windows);
        for (size_t k = 0; k < cards.size(); ++k) {
            CHECK(result.dx[k] == -side_width);
        }
    }
}

} // namespace

int main() {
    readout_stays_at_the_edge_and_the_box_in_the_middle();
    nothing_changes_without_a_window();
    std::puts("ok");
}
