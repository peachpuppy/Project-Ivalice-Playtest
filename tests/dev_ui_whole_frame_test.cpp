// A window's frame never stands at two places (dev_ui_whole_frame.hpp). Authored cards only, no game data.
#include "dev_ui_shift.hpp"
#include "dev_ui_whole_frame.hpp"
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

constexpr int side = 43; // columns that the 16:9 picture has beside the DS screen
constexpr uint32_t frame_palette = 0x21df;
constexpr uint32_t row_palette = 0x61cd;
constexpr uint32_t footer_palette = 0x61bb;
constexpr int depth_step = 4096;

Card card(int left, int top, int right, int bottom, uint32_t palette, int depth, bool clear = false) {
    Card made{left, top, right, bottom};
    made.texture = static_cast<uint32_t>(depth / depth_step) << 16 | palette;
    made.depth = depth;
    made.see_through = clear;
    return made;
}

constexpr int first_frame_piece = 5;

// A shop's list on its way in from below: the heading, a chosen row, and the see-through frame around both. The
// frame's ends touch the screen's edge, its middle lies behind the heading.
std::vector<Card> list_coming_in() {
    Card heading = card(6, 130, 249, 139, 0, 437760);
    heading.texture = 0;
    return {
        heading,
        card(6, 144, 11, 159, row_palette, 394752),
        card(12, 144, 230, 159, row_palette, 392704),
        card(231, 144, 236, 159, row_palette, 388608),
        card(36, 146, 51, 157, 0x4301, 386560),
        card(3, 127, 12, 136, frame_palette, 466432, true),
        card(243, 127, 252, 136, frame_palette, 462336, true),
        card(13, 127, 242, 136, frame_palette, 452096, true),
        card(3, 137, 12, 191, frame_palette, 445952, true),
        card(243, 137, 252, 191, frame_palette, 443904, true),
        card(13, 137, 242, 191, frame_palette, 439808, true),
    };
}

Result planned(const std::vector<Card>& cards) {
    static Result result;
    plan(cards.data(), static_cast<int>(cards.size()), side, result);
    return result;
}

void keep_whole(const std::vector<Card>& cards, Result& result) {
    keep_frames_whole(cards.data(), static_cast<int>(cards.size()), result);
}

void a_list_that_comes_in_stays_with_its_heading() {
    const std::vector<Card> cards = list_coming_in();
    Result result = planned(cards);
    CHECK(result.dx[first_frame_piece] == -side); // what plan() wants alone: the frame in two parts
    CHECK(result.dx[cards.size() - 1] == 0);
    keep_whole(cards, result);
    for (size_t k = 0; k < cards.size(); ++k) {
        CHECK(result.dx[k] == 0);
    }
}

// The letters on a strip touch the footer for one picture, and plan() takes them along to the edge. The strip stays
// with its letters, the footer goes on standing at the edge.
void a_footer_that_touches_the_frame_keeps_its_place() {
    const std::vector<Card> cards = {
        card(6, 144, 13, 159, row_palette, 427520),
        card(14, 144, 190, 159, row_palette, 423424),
        card(20, 145, 35, 158, 0x4301, 415232),
        card(-43, 175, 48, 190, footer_palette, 366080),
    };
    Result result{};
    result.group = {0, 1, 1, 1};
    result.dx = {0, -side, -side, -side};
    keep_whole(cards, result);
    CHECK(result.dx[0] == 0);
    CHECK(result.dx[1] == 0);
    CHECK(result.dx[2] == 0);
    CHECK(result.dx[3] == -side);
}

// The area map's preview plate comes in from the left. It is still outside the DS screen when its end touches the
// strip beside it, which is a bar.
void a_frame_outside_the_screen_goes_to_its_edge() {
    const std::vector<Card> cards = {
        card(-42, 137, -35, 191, frame_palette, 570880),
        card(-34, 137, -7, 191, frame_palette, 562688),
    };
    Result result{};
    result.group = {0, 1};
    result.dx = {-side, 0};
    result.bar = {false, true};
    keep_whole(cards, result);
    CHECK(result.dx[0] == -side && result.dx[1] == -side);
    CHECK(!result.bar[0] && !result.bar[1]);
}

void a_frame_that_goes_to_one_place_is_left_alone() {
    const std::vector<Card> cards = {
        card(1, 20, 10, 60, row_palette, 427520),
        card(11, 20, 60, 60, row_palette, 423424),
    };
    Result result = planned(cards);
    keep_whole(cards, result);
    CHECK(result.dx[0] == -side);
    CHECK(result.dx[1] == -side);
}

} // namespace

int main() {
    a_list_that_comes_in_stays_with_its_heading();
    a_footer_that_touches_the_frame_keeps_its_place();
    a_frame_outside_the_screen_goes_to_its_edge();
    a_frame_that_goes_to_one_place_is_left_alone();
    std::puts("ok");
    return 0;
}
