// The self-check for jumps of the 16:9 presentation (dev_ui_jump.hpp). Authored pieces only, no game data.
#include "dev_ui_jump.hpp"
#include <cstdio>
#include <vector>

using namespace dev_ui_jump;

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

constexpr uint32_t panel = 0x1c4;
constexpr uint32_t letters = 0x300;

Piece piece(int left, int top, int right, int bottom, int shift, uint32_t picture = panel, int group = 0) {
    constexpr int depth = 400000;
    return {left, top, right, bottom, left + shift, right + shift, picture, depth, group};
}

struct Pictures {
    Watch watch;
    std::array<Jump, max_lines> jumps{};
    uint64_t frame = 100;

    int show(const std::vector<Piece>& pieces) {
        return watch.see(++frame, pieces.data(), static_cast<int>(pieces.size()), jumps);
    }
};

void a_piece_that_glides_or_moves_with_the_ds_is_quiet() {
    Pictures p;
    for (int shift = 0; shift <= 40; shift += allowed_step) {
        CHECK(p.show({piece(60, 40, 150, 90, shift)}) == 0);
    }
    for (int x = 60; x < 200; x += 35) { // fast on the DS as well
        CHECK(p.show({piece(x, 40, x + 90, 90, 40)}) == 0);
    }
}

void a_jump_is_told_once_with_both_places() {
    Pictures p;
    p.show({piece(60, 40, 150, 90, 0)});
    CHECK(p.show({piece(62, 40, 152, 90, 43)}) == 1);
    const Jump& jump = p.jumps[0];
    CHECK(jump.columns == 43 && jump.pieces == 1 && !jump.at_right_edge);
    CHECK(jump.before.wide_left == 60 && jump.now.wide_left == 105 && jump.before.left == 60 && jump.now.left == 62);
    CHECK(p.show({piece(62, 40, 152, 90, 43)}) == 0);
}

void a_stretched_bar_is_judged_at_both_ends() {
    Pictures p;
    Piece bar = piece(6, 12, 249, 17, 0);
    p.show({bar});
    bar.wide_right += 43;
    CHECK(p.show({bar}) == 1 && p.jumps[0].at_right_edge && p.jumps[0].columns == 43);
}

void a_bar_that_waits_at_the_wide_edge_is_quiet_until_it_leaves_it() {
    Pictures p;
    Piece bar = piece(-32, 87, 298, 103, 0);
    for (; bar.left <= 0; bar.left += 9) { // its end comes in from the left, unseen on the DS
        bar.wide_left = -43;
        CHECK(p.show({bar}) == 0);
    }
    bar.wide_left = bar.left; // and then stands 43 columns farther in at once
    CHECK(p.show({bar}) == 1 && p.jumps[0].columns > 30);
}

void letters_of_another_window_in_the_same_place_are_not_compared() {
    Pictures p;
    Piece letter = piece(22, 175, 37, 190, 0, letters);
    p.show({letter});
    letter.wide_left -= 43;
    letter.wide_right -= 43;
    letter.depth -= 60000;
    CHECK(p.show({letter}) == 0);
}

// The Pub's quest list fills in one picture while the line below it stands at the left edge of the 16:9 picture. The game
// hands out its depths anew, so the list then lies where the line below lay.
void letters_of_a_list_that_fills_are_not_those_of_the_line_below() {
    constexpr int depth_before = 411136;
    constexpr int depth_with_a_list = 359936;
    const auto line_of_letters = [](int top, int shift, int depth) {
        std::vector<Piece> line;
        for (int x = 13; x < 80; x += 5) {
            line.push_back(piece(x, top, x + 15, top + 15, shift, letters));
            line.back().depth = depth;
        }
        return line;
    };
    Pictures p;
    p.show(line_of_letters(175, -43, depth_before));
    std::vector<Piece> page = line_of_letters(124, 0, depth_before);
    const std::vector<Piece> line_below = line_of_letters(175, -43, depth_with_a_list);
    page.insert(page.end(), line_below.begin(), line_below.end());
    CHECK(p.show(page) == 0);
}

// A reward's bar comes in by 25 columns a picture on the DS, so its letters never touch their last place.
void a_fast_letter_that_jumps_is_found() {
    Pictures p;
    p.show({piece(6, 78, 21, 93, -43, letters)});
    CHECK(p.show({piece(31, 78, 46, 93, 0, letters)}) == 1);
}

void a_page_that_jumps_gives_one_line() {
    Pictures p;
    std::vector<Piece> page = {piece(20, 20, 200, 150, 0)};
    for (int x = 30; x < 180; x += 6) {
        page.push_back(piece(x, 40, x + 15, 55, 0, letters));
    }
    p.show(page);
    for (Piece& each : page) {
        each.wide_left -= 43;
        each.wide_right -= 43;
    }
    CHECK(p.show(page) == 1 && p.jumps[0].pieces == static_cast<int>(page.size()));
}

void torn_letters_are_found() {
    Pictures p;
    std::vector<Piece> line;
    for (int x = 30; x < 180; x += 6) {
        line.push_back(piece(x, 40, x + 15, 55, 0, letters));
    }
    p.show(line);
    line[7].wide_left -= 43;
    line[7].wide_right -= 43;
    CHECK(p.show(line) == 1 && p.jumps[0].pieces == 1 && p.jumps[0].now.left == line[7].left);
}

void only_neighbouring_pictures_are_compared() {
    Pictures p;
    p.show({piece(60, 40, 150, 90, 0)});
    p.frame += 1; // a picture is missing, or a saved state was loaded
    CHECK(p.show({piece(60, 40, 150, 90, 43)}) == 0);
    p.watch.forget();
    CHECK(p.show({piece(60, 40, 150, 90, 0)}) == 0);
    CHECK(p.show({piece(60, 40, 150, 90, 0, letters)}) == 0); // another picture: another piece
}

void the_number_of_lines_is_limited() {
    Pictures p;
    std::vector<Piece> many;
    for (int i = 0; i < 10; ++i) {
        many.push_back(piece(20 * i, 20, 20 * i + 15, 35, 0, panel + static_cast<uint32_t>(i), i));
    }
    p.show(many);
    for (Piece& each : many) {
        each.wide_left += 43;
        each.wide_right += 43;
    }
    CHECK(p.show(many) == max_lines);
}

} // namespace

int main() {
    a_piece_that_glides_or_moves_with_the_ds_is_quiet();
    a_jump_is_told_once_with_both_places();
    a_stretched_bar_is_judged_at_both_ends();
    a_bar_that_waits_at_the_wide_edge_is_quiet_until_it_leaves_it();
    letters_of_another_window_in_the_same_place_are_not_compared();
    letters_of_a_list_that_fills_are_not_those_of_the_line_below();
    a_fast_letter_that_jumps_is_found();
    a_page_that_jumps_gives_one_line();
    torn_letters_are_found();
    only_neighbouring_pictures_are_compared();
    the_number_of_lines_is_limited();
    std::puts("dev_ui_jump: PASS");
    return 0;
}
