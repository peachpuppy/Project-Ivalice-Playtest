// Status in Unit Info: the list of buffs and debuffs is no part of the portrait card behind it
// (dev_ui_list_over_portrait.hpp). The pieces are places and depths recorded in a battle, in English.
#include "dev_ui_list_over_portrait.hpp"
#include "dev_ui_shift.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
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

struct Box {
    int x0, y0, x1, y1;
};

Card piece(const Box& box, uint32_t picture, int depth, bool see_through = false) {
    Card card{box.x0, box.y0, box.x1, box.y1};
    card.texture = picture;
    card.depth = depth;
    card.see_through = see_through;
    return card;
}

// The list, "Help" below it, some letters of both and of the Unit Menu that waits beyond the edge, and the portrait
// card with its name plate.
const std::vector<Card> status_page{
    piece({129, 73, 224, 84}, 0x6466289, 411136),
    piece({136, 89, 142, 100}, 0x5d66283, 382464),
    piece({143, 89, 224, 100}, 0x5c66283, 378368),
    piece({140, 87, 155, 102}, 0x5a64301, 370176),
    piece({146, 87, 161, 102}, 0x5a64301, 370176),
    piece({140, 103, 155, 118}, 0x5d64301, 382464),
    piece({32, 92, 63, 123}, 0x816828d, 529920),
    piece({0, 92, 31, 123}, 0x81e828d, 531968),
    piece({32, 124, 63, 155}, 0x83e828d, 540160),
    piece({0, 124, 31, 155}, 0x846828d, 542208),
    piece({262, 138, 269, 145}, 0x1e619f, 7680),
    piece({279, 134, 294, 149}, 0x1e4301, 7680),
    piece({285, 134, 298, 149}, 0x1e4301, 7680),
    piece({287, 134, 298, 149}, 0x1e4301, 7680),
    piece({0, 178, 17, 186}, 0x7e66217, 517632),
    piece({97, 179, 104, 186}, 0x70e61af, 462336),
    piece({0, 156, 31, 187}, 0x86e828d, 552448),
    piece({165, 175, 180, 190}, 0x54e618b, 347648),
    piece({181, 175, 196, 190}, 0x54e4301, 347648),
    piece({161, 177, 168, 190}, 0x57661bb, 357888),
    piece({169, 177, 296, 190}, 0x56661bb, 353792),
    piece({-2, 144, 100, 189}, 0x88621c9, 558592, true),
    piece({101, 144, 125, 189}, 0x87621c9, 554496, true),
    piece({106, 184, 122, 187}, 0x6f621cd, 456192, true),
    piece({115, 72, 138, 92}, 0x6b62277, 439808, true),
    piece({139, 69, 298, 89}, 0x6ae2277, 437760, true),
    piece({124, 92, 131, 165}, 0x68e2277, 429568, true),
    piece({132, 85, 298, 165}, 0x6862277, 427520, true),
    piece({124, 166, 131, 173}, 0x66e2277, 421376, true),
    piece({132, 166, 298, 173}, 0x65e2277, 417280, true),
};

bool is_of_portrait_card(const Card& card) {
    constexpr int nearest_piece = 456192;
    return card.depth >= nearest_piece;
}

Result place(const std::vector<Card>& cards, bool with_rule) {
    const int count = static_cast<int>(cards.size());
    std::array<uint8_t, max_cards> window{};
    if (with_rule) {
        mark_list_over_portrait(cards.data(), count, window);
    }
    Result result;
    plan(cards.data(), count, side_width, result, nullptr, 0, nullptr, &window);
    return result;
}

void list_and_portrait_go_to_their_own_edges() {
    const Result before = place(status_page, false);
    const Result result = place(status_page, true);
    for (size_t k = 0; k < status_page.size(); ++k) {
        CHECK(before.dx[k] == 0); // the fault: both stayed where the DS has them
        CHECK(result.dx[k] == (is_of_portrait_card(status_page[k]) ? -side_width : side_width));
    }
}

// While the list slides in from the right it does not reach the card yet, and nothing may change for it.
void nothing_changes_before_they_touch() {
    std::vector<Card> cards = status_page;
    for (Card& card : cards) {
        if (!is_of_portrait_card(card)) {
            card.x0 += 38;
            card.x1 += 38;
        }
    }
    CHECK(place(cards, false).dx == place(cards, true).dx);
}

// A list without a portrait card behind it, and a card in front of the list.
void nothing_changes_without_the_card_behind_the_list() {
    std::vector<Card> alone;
    std::vector<Card> card_in_front = status_page;
    std::copy_if(status_page.begin(), status_page.end(), std::back_inserter(alone),
                 [](const Card& card) { return !is_of_portrait_card(card); });
    for (Card& card : card_in_front) {
        card.depth -= is_of_portrait_card(card) ? 300000 : 0;
    }
    for (const std::vector<Card>& cards : {alone, card_in_front}) {
        const Result before = place(cards, false);
        const Result result = place(cards, true);
        CHECK(before.dx == result.dx && before.group == result.group);
    }
}

} // namespace

int main() {
    list_and_portrait_go_to_their_own_edges();
    nothing_changes_before_they_touch();
    nothing_changes_without_the_card_behind_the_list();
    std::puts("ok");
    return 0;
}
