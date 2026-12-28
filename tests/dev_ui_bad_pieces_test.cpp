// The 16:9 layout takes the pieces that the game draws. Here it gets bad ones: without height or width, turned round, far
// outside of the picture, drawn several times, in long columns, and more of them than there is room for. Whatever comes
// in, each picture must be finished, and quickly. (v0.4.7 ended by itself over one piece without height.)
// Authored pieces only, no game data. The numbers come from a fixed start, so each run tests the same pictures.
#include "dev_ui_bar_ends.hpp"
#include "dev_ui_glide.hpp"
#include "dev_ui_height_readout.hpp"
#include "dev_ui_panel_pair.hpp"
#include "dev_ui_shift.hpp"
#include "dev_ui_whole_frame.hpp"
#include "dev_ui_windows.hpp"

#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using dev_ui::Card;

namespace {

constexpr int pictures = 400;
constexpr int side_columns = 43; // of the 16:9 picture, on each side of the DS picture
constexpr auto longest_picture = std::chrono::seconds(10); // milliseconds as a rule; much more under a sanitizer

class Dice {
public:
    explicit Dice(unsigned start) : numbers(start) {}

    int up_to(int highest) {
        return static_cast<int>(numbers() % static_cast<unsigned>(highest + 1));
    }
    int between(int lowest, int highest) {
        return lowest + up_to(highest - lowest);
    }
    bool one_in(int count) {
        return up_to(count - 1) == 0;
    }

private:
    std::mt19937 numbers;
};

Card good_piece(Dice& dice) {
    constexpr int tile = 8;
    Card piece{};
    piece.x0 = dice.between(-5, 36) * tile;
    piece.y0 = dice.between(0, 23) * tile;
    piece.x1 = piece.x0 + dice.between(1, dice.one_in(6) ? 32 : 5) * tile - 1;
    piece.y1 = piece.y0 + dice.between(1, 5) * tile - 1;
    piece.texture = static_cast<uint32_t>(dice.between(0, 4)); // 0: no picture on it
    piece.see_through = dice.one_in(3);
    piece.depth = 60000 + dice.up_to(3) * 8192;
    return piece;
}

void spoil(Card& piece, Dice& dice) {
    constexpr int far_out = 5000;
    switch (dice.up_to(5)) {
    case 0:
        piece.y1 = piece.y0 - 1; // no height
        break;
    case 1:
        piece.x1 = piece.x0 - 1; // no width
        break;
    case 2:
        std::swap(piece.x0, piece.x1);
        std::swap(piece.y0, piece.y1);
        break;
    case 3:
        piece.x0 += dice.between(-far_out, far_out);
        break;
    case 4:
        piece.y1 += dice.between(-far_out, far_out);
        break;
    default:
        piece.pointer = true;
        break;
    }
}

// Rows of tiles down the whole screen, each row there more than once, in front of a bar.
void add_doubled_column(std::vector<Card>& pieces, Dice& dice) {
    const int copies = dice.between(1, 3);
    const int rows_high = dice.between(1, 8);
    Card tile = good_piece(dice);
    tile.texture = 1;
    tile.see_through = false;
    tile.x1 = tile.x0 + 63;
    for (int top = 0; top < 192; top += rows_high) {
        tile.y0 = top;
        tile.y1 = top + rows_high - 1;
        pieces.insert(pieces.end(), static_cast<size_t>(copies), tile);
    }
    Card bar{0, 40, 255, 90};
    bar.texture = 9;
    bar.depth = tile.depth;
    pieces.push_back(bar);
}

std::vector<Card> bad_picture(Dice& dice) {
    std::vector<Card> pieces;
    const int wanted = dice.one_in(4) ? dev_ui::max_cards : dice.up_to(120);
    if (dice.one_in(3)) {
        add_doubled_column(pieces, dice);
    }
    while (static_cast<int>(pieces.size()) < wanted) {
        Card piece = good_piece(dice);
        if (dice.one_in(4)) {
            spoil(piece, dice);
        }
        pieces.insert(pieces.end(), dice.one_in(8) ? 3u : 1u, piece);
    }
    return pieces;
}

std::array<dev_ui::Window, dev_ui::max_windows> bad_windows(Dice& dice) {
    std::array<dev_ui::Window, dev_ui::max_windows> windows{};
    for (dev_ui::Window& window : windows) {
        window = {dice.between(-300, 300), dice.between(-300, 300), dice.between(-10, 260), dice.between(-10, 200),
                  dice.one_in(4)};
    }
    return windows;
}

// The same calls in the same order as lay_out_displays() in dev_geometry.cpp.
void lay_out(const std::vector<Card>& pieces, Dice& dice, dev_ui::LastPicture& last_picture) {
    static dev_ui::Result result;
    const auto windows = bad_windows(dice);
    const int window_count = dice.up_to(dev_ui::max_windows);
    const Card* cards = pieces.data();
    const int count = static_cast<int>(pieces.size());
    const auto readout = dev_ui::find_covered_readout(cards, count, windows.data(), window_count);
    dev_ui::plan(cards, count, side_columns, result, last_picture.cards.data(), last_picture.count, &readout);
    dev_ui::place_windows(cards, count, side_columns, result, windows.data(), window_count);
    dev_ui::keep_centred_cards(cards, count, result);
    dev_ui::keep_panel_pairs_together(cards, count, result);
    dev_ui::keep_frames_whole(cards, count, result);
    dev_ui::glide(cards, count, result, last_picture);
    dev_ui::widen_name_band(cards, count, side_columns, result);
}

} // namespace

int main() {
    using Clock = std::chrono::steady_clock;
    Dice dice(20261223);
    static dev_ui::LastPicture last_picture;
    for (int picture = 0; picture < pictures; ++picture) {
        const std::vector<Card> pieces = bad_picture(dice);
        const auto start = Clock::now();
        lay_out(pieces, dice, last_picture);
        if (Clock::now() - start > longest_picture) {
            std::printf("FAIL picture %d with %zu pieces took too long\n", picture, pieces.size());
            return 1;
        }
    }
    std::printf("dev_ui_bad_pieces: %d pictures PASS\n", pictures);
    return 0;
}
