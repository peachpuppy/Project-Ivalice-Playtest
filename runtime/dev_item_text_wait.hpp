#pragma once
// A step of the cursor in a stock list (dev_shop_card_state.hpp, dev_fitting_cards.hpp). The game's memory has the next
// item at once, but the DS screen moves the cursor one picture later and writes the item's text two pictures later. Our
// page shows both at the same time, so it waits until the screen has caught up. Otherwise it is of two items for two
// pictures.
#include "dev_window_shop.hpp"
#include <cstdint>

namespace viewer_item_text {

constexpr uint32_t shop_letter = 0xdfd7cf;
constexpr uint32_t fitting_room_letter = 0xcfe7df;

// Tells whether two pictures have the same text below `first_row`. Only the letters count: the room moves behind them.
inline uint32_t letters_key(const uint32_t* lower, int first_row, uint32_t light_letter) {
    constexpr int text_end_row = 176;
    constexpr int text_first_column = 4;
    constexpr int text_end_column = 249;
    uint32_t key = 2166136261u; // FNV-1a over the places of the letters
    for (int y = first_row; y < text_end_row; ++y) {
        for (int x = text_first_column; x < text_end_column; ++x) {
            if (viewer_shop::px(lower, x, y) == light_letter) {
                key = (key ^ static_cast<uint32_t>(y * 256 + x)) * 16777619u;
            }
        }
    }
    return key;
}

class TextWait {
public:
    // Two items may have the same text, or none: then no change can be seen, and the page goes on after this.
    static constexpr int most_pictures = 3;

    // Once for every picture. True while the screen still has the text of the item before.
    bool is_text_behind(int item, uint32_t text) {
        const bool is_same_item = item == shown_item || shown_item == 0;
        if (is_same_item || text != shown_text || waited == most_pictures) {
            shown_item = item;
            shown_text = text;
            waited = 0;
            return false;
        }
        ++waited;
        return true;
    }
    void forget() { *this = {}; }

private:
    int shown_item = 0;
    uint32_t shown_text = 0;
    int waited = 0;
};

} // namespace viewer_item_text
