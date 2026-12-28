// Which cards hang together (dev_ui_card_window.hpp), and that such a window has one shift in every picture
// (dev_ui_glide.hpp). Authored cards only, no game data.
#include "dev_ui_glide.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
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

constexpr uint32_t bar_palette = 0x6197;
constexpr uint32_t icon_palette = 0x6199;
constexpr uint32_t letter_palette = 0x4301;
constexpr int depth_step = 4096; // from one card of a window to the next

Card card(int left, int top, int right, int bottom, uint32_t palette, int depth) {
    Card made{left, top, right, bottom};
    made.texture = static_cast<uint32_t>(depth / depth_step) << 16 | palette;
    made.depth = depth;
    return made;
}

bool always(int, int) {
    return true;
}

// The bar that names a reward: two round ends, the middle, an icon and a line of letters.
std::vector<Card> reward_bar(int left, int depth) {
    std::vector<Card> bar = {
        card(left, 77, left + 21, 96, bar_palette, depth),
        card(left + 22, 77, left + 131, 96, bar_palette, depth - depth_step),
        card(left + 132, 77, left + 142, 96, bar_palette, depth - 2 * depth_step),
        card(left + 9, 78, left + 24, 93, icon_palette, depth - 3 * depth_step),
    };
    for (int x = left + 26; x < left + 85; x += 5) {
        bar.push_back(card(x, 78, x + 15, 93, letter_palette, depth - 4 * depth_step));
    }
    return bar;
}

Result one_group_going_to(int shift, size_t count) {
    Result result{};
    for (size_t k = 0; k < count; ++k) {
        result.dx[k] = shift;
    }
    return result;
}

// Two thin lines behind "Commence!" grow at different speeds, and for one picture both are equally long.
void two_lines_with_a_row_between_them_are_no_window() {
    const std::vector<Card> lines = {
        card(31, 94, 223, 96, bar_palette, 52736),
        card(31, 98, 223, 100, bar_palette, 52736),
    };
    const CardWindows windows(lines.data(), static_cast<int>(lines.size()), always);
    CHECK(windows.of(0) != windows.of(1));
}

void a_bar_with_its_icon_and_letters_is_one_window() {
    const std::vector<Card> bar = reward_bar(22, 488960);
    const CardWindows windows(bar.data(), static_cast<int>(bar.size()), always);
    for (size_t k = 1; k < bar.size(); ++k) {
        CHECK(windows.of(static_cast<int>(k)) == windows.of(0));
    }
}

void a_box_that_reaches_over_a_banner_is_another_window() {
    const Card cards[] = {
        card(28, 64, 165, 127, 0x2247, 65024),
        card(87, 127, 166, 128, 0x4329, 5632), // the box's upper edge lies on the banner's last row
        card(87, 129, 166, 146, 0x4329, 5632),
    };
    const CardWindows windows(cards, 3, always);
    CHECK(windows.of(1) == windows.of(2));
    CHECK(windows.of(0) != windows.of(1));
}

void lines_that_only_come_close_are_no_window() {
    const Card cards[] = {
        card(67, 94, 187, 96, 0x2247, 52736),
        card(180, 90, 298, 92, 0x2247, 52736),
    };
    const CardWindows windows(cards, 2, always);
    CHECK(windows.of(0) != windows.of(1));
}

void text_in_front_of_a_figure_is_a_window_of_its_own() {
    Card cards[] = {
        card(-25, 8, 126, 191, 0x40c0, 2358784),
        card(60, 28, 75, 43, letter_palette, 574976),
    };
    cards[0].behind_displays = true;
    const CardWindows windows(cards, 2, always);
    CHECK(windows.of(0) != windows.of(1));
}

// A reward's bar comes in by up to 25 columns a picture, and the game changes its depth on the way: neither its ends
// nor its icon touch their last place, and for a picture not one letter is known. The plate above it rests in the same
// group and has nothing to say about the bar.
void a_fast_bar_keeps_together() {
    LastPicture memory;
    constexpr int edge = -43; // while it touches the edge of the DS screen it stands at the edge of the 16:9 picture
    struct Step {
        int left, depth, planned, wanted;
    };
    for (const Step& step : {Step{-3, 488960, edge, edge}, Step{22, 488960, 0, edge + ease_step},
                             Step{40, 480768, 0, edge + 2 * ease_step}}) {
        std::vector<Card> page = reward_bar(step.left, step.depth);
        page.insert(page.begin(), card(40, 44, 200, 70, 0x6111, 500000));
        Result result = one_group_going_to(step.planned, page.size());
        result.dx[0] = 0;
        glide(page.data(), static_cast<int>(page.size()), result, memory);
        CHECK(result.dx[0] == 0);
        for (size_t k = 1; k < page.size(); ++k) {
            CHECK(result.dx[k] == step.wanted);
        }
    }
}

// Whatever is remembered of the pieces, right or wrong: they go together, and they arrive.
void the_window_decides_when_its_pieces_disagree() {
    std::mt19937 random(7);
    std::uniform_int_distribution<int> any_shift(-43, 43);
    const std::vector<Card> bar = reward_bar(60, 480768);
    for (int round = 0; round < 200; ++round) {
        LastPicture memory;
        for (const Card& piece : bar) {
            if (random() % 3 != 0) {
                memory.cards[static_cast<size_t>(memory.count++)] = {piece.x0, piece.y0, piece.x1, piece.y1,
                                                                piece.texture, any_shift(random), 0, 0};
            }
        }
        Result result{};
        for (int picture = 0; picture < 7; ++picture) {
            result = one_group_going_to(0, bar.size());
            glide(bar.data(), static_cast<int>(bar.size()), result, memory);
            for (size_t k = 1; k < bar.size(); ++k) {
                CHECK(result.dx[k] == result.dx[0]);
            }
        }
        CHECK(result.dx[0] == 0);
    }
}

// The Pub's header strip: its largest piece lay where a piece of the page had been that rests.
void one_piece_that_was_taken_for_another_does_not_lead() {
    std::vector<Card> strip = {card(4, 0, 251, 9, bar_palette, 460288)};
    for (int x = 18; x < 80; x += 5) {
        strip.push_back(card(x, 0, x + 15, 15, letter_palette, 429568));
    }
    LastPicture memory;
    for (const Card& piece : strip) {
        const int remembered = piece.texture == strip[0].texture ? 0 : 43;
        memory.cards[static_cast<size_t>(memory.count++)] = {piece.x0, piece.y0 + 5, piece.x1, piece.y1 + 5,
                                                        piece.texture, remembered, remembered, 0};
    }
    Result result = one_group_going_to(43, strip.size());
    glide(strip.data(), static_cast<int>(strip.size()), result, memory);
    for (size_t k = 0; k < strip.size(); ++k) {
        CHECK(result.dx[k] == 43);
    }
}

} // namespace

int main() {
    two_lines_with_a_row_between_them_are_no_window();
    a_bar_with_its_icon_and_letters_is_one_window();
    a_box_that_reaches_over_a_banner_is_another_window();
    lines_that_only_come_close_are_no_window();
    text_in_front_of_a_figure_is_a_window_of_its_own();
    a_fast_bar_keeps_together();
    one_piece_that_was_taken_for_another_does_not_lead();
    the_window_decides_when_its_pieces_disagree();
    std::puts("dev_ui_card_window: PASS");
    return 0;
}
