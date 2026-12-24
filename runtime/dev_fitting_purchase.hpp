#pragma once
// The purchase window of the Fitting Room. After A on an item the game lays it over the list: name, price x number =
// total. It is the same window as on the Shop's Buy page, so the page draws the Shop's card for it. This file says
// where the rows, the card and the description stand while it is open. Called by dev_fitting_cards.hpp.

namespace viewer_fitting_purchase {

constexpr int heading_top = 63;       // ITEM, PRICE, EQUIPPED, HELD
constexpr int first_row_top = 74;
constexpr int row_height = 16;
constexpr int card_height = 52;       // viewer_shop_cards::PurchaseCard
constexpr int card_shift = 4;         // this pane begins four columns further right than the Shop's
constexpr int line_height = 13;       // of the description, and of the line with the item's type above it
constexpr int description_end = 179;  // the pane's lower edge
constexpr int most_rows = 2;

struct Places {
    int rows = 0;        // rows of the list above the card; the chosen one is the last of them
    int card_top = 0;
    int rule_top = 0;    // the thin line between the card and the description
};

inline int description_bottom(int rule_top, int description_lines) {
    return rule_top + line_height + description_lines * line_height;
}

// The description is never cut: a long one takes the room of the rows. The card itself names the chosen item, so
// without a row the heading above the rows goes too.
inline Places places(int description_lines) {
    for (int rows = most_rows; rows > 0; --rows) {
        const int card_top = first_row_top + rows * row_height + 1;
        const int rule_top = card_top + card_height + 1;
        if (description_bottom(rule_top, description_lines) <= description_end) {
            return {rows, card_top, rule_top};
        }
    }
    const int card_top = heading_top - 2;
    return {0, card_top, card_top + card_height + 1};
}

} // namespace viewer_fitting_purchase
