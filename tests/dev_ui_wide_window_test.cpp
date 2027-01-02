// Help over a page: a window as wide as the DS screen is no part of what it touches (dev_ui_wide_window.hpp). The pieces
// are places and depths recorded in a battle: View Equipment of Unit Info, in English.
#include "dev_ui_shift.hpp"
#include "dev_ui_wide_window.hpp"

#include <algorithm>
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

constexpr Window help{2, 4, 252, 72};
constexpr Window waiting_menu{256, 120, 89, 68}; // the Unit Menu, beyond the right edge while the page is open
constexpr uint32_t help_picture = 0x164329;
constexpr int help_depth = 5632;

// The nine pieces of the box, with corners of `corner` columns and rows.
std::vector<Card> help_box(const Box& box, int corner) {
    std::vector<Card> pieces;
    const int columns[] = {box.x0, box.x0 + corner, box.x1 - corner + 1, box.x1 + 1};
    const int rows[] = {box.y0, box.y0 + corner, box.y1 - corner + 1, box.y1 + 1};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const Box part{columns[column], rows[row], columns[column + 1] - 1, rows[row + 1] - 1};
            pieces.push_back(piece(part, help_picture, help_depth));
        }
    }
    return pieces;
}

const std::vector<Card> help_text{
    piece({10, 8, 25, 23}, 0x64301, 1536),
    piece({16, 8, 31, 23}, 0x64301, 1536),
    piece({10, 24, 25, 39}, 0x64301, 1536),
};

// The list with its title, which begins in row 70, the button "Y Help" that hangs on it, and the first letters of the
// waiting menu.
const std::vector<Card> equipment_list{
    piece({122, 70, 145, 90}, 0x686226f, 427520, true),
    piece({146, 70, 295, 90}, 0x676226f, 423424, true),
    piece({131, 91, 138, 165}, 0x65e226f, 417280, true),
    piece({139, 91, 293, 165}, 0x656226f, 415232, true),
    piece({131, 166, 138, 173}, 0x63e226f, 409088, true),
    piece({139, 166, 293, 173}, 0x62e226f, 404992, true),
    piece({139, 73, 210, 84}, 0x6166289, 398848),
    piece({166, 89, 298, 100}, 0x5966285, 366080),
    piece({165, 175, 180, 190}, 0x4fe618b, 327168),
    piece({161, 177, 168, 190}, 0x52661bb, 337408),
    piece({169, 177, 296, 190}, 0x51e61bb, 335360),
    piece({262, 138, 269, 145}, 0x1e619f, 7680),
    piece({279, 134, 294, 149}, 0x1e4309, 7680),
};

const std::vector<Card> name_plate{
    piece({-2, 144, 100, 189}, 0x88621c9, 558592, true),
    piece({101, 144, 125, 189}, 0x87621c9, 554496, true),
};

struct Picture {
    std::vector<Card> cards;
    std::vector<size_t> ends; // of each part

    void add(const std::vector<Card>& part, int rows_down = 0) {
        for (Card card : part) {
            card.y0 += rows_down;
            card.y1 += rows_down;
            cards.push_back(card);
        }
        ends.push_back(cards.size());
    }
};

Result place(const Picture& picture, bool with_rule, const std::vector<Window>& windows = {waiting_menu, help}) {
    const int count = static_cast<int>(picture.cards.size());
    const int window_count = static_cast<int>(windows.size());
    const auto window = find_wide_window_pieces(picture.cards.data(), count, windows.data(), window_count);
    Result result;
    plan(picture.cards.data(), count, side_width, result, nullptr, 0, nullptr, with_rule ? &window : nullptr);
    place_windows(picture.cards.data(), count, side_width, result, windows.data(), window_count);
    if (with_rule) {
        keep_wide_windows_centred(window, window_count, result);
    }
    return result;
}

bool has_moved_by(const Picture& picture, const Result& result, size_t part, int columns) {
    const auto first = result.dx.begin() + static_cast<std::ptrdiff_t>(part ? picture.ends[part - 1] : 0);
    const auto last = result.dx.begin() + static_cast<std::ptrdiff_t>(picture.ends[part]);
    return std::all_of(first, last, [&](int dx) { return dx == columns; });
}

// Box and text stay in the middle, the list goes to the right edge, the portrait card to the left one.
void help_takes_nothing_with_it() {
    Picture picture;
    picture.add(help_box({2, 4, 253, 75}, 6));
    picture.add(help_text);
    picture.add(equipment_list);
    picture.add(name_plate);
    const Result before = place(picture, false);
    CHECK(has_moved_by(picture, before, 2, 0)); // the fault: the list stayed where the DS has it
    const Result result = place(picture, true);
    CHECK(has_moved_by(picture, result, 0, 0) && has_moved_by(picture, result, 1, 0));
    CHECK(has_moved_by(picture, result, 2, side_width));
    CHECK(has_moved_by(picture, result, 3, -side_width));
}

// Pictures of the opening box. In the last one it touches the list for the first time.
void help_grows_in_the_middle() {
    struct Step {
        Box box;
        int corner;
    };
    for (const Step& step : {Step{{104, 33, 150, 45}, 1}, Step{{57, 19, 197, 57}, 3}, Step{{9, 6, 243, 71}, 5}}) {
        Picture picture;
        picture.add(help_box(step.box, step.corner));
        picture.add(equipment_list);
        const Result result = place(picture, true);
        CHECK(has_moved_by(picture, result, 0, 0) && has_moved_by(picture, result, 1, side_width));
    }
}

// Messages of a battle's tutorial over the portrait: the frame ends before the right edge, and with the next text it
// begins after the left one. Neither is a display at an edge.
void message_stays_in_the_middle() {
    constexpr Window message{2, 66, 252, 36};
    for (const Box& box : {Box{3, 67, 250, 100}, Box{5, 67, 253, 100}}) {
        Picture picture;
        picture.add(help_box(box, 4));
        picture.add(name_plate);
        CHECK(!has_moved_by(picture, place(picture, false, {message}), 0, 0));
        const Result result = place(picture, true, {message});
        CHECK(has_moved_by(picture, result, 0, 0) && has_moved_by(picture, result, 1, -side_width));
    }
}

// Long speech bubbles of two scenes: the portrait stands at the right edge, and there the bubble is open. It belongs to
// that edge of the 16:9 picture too, and a speaker on the left to the left one (mirrored, not recorded).
void speech_bubble_stays_at_its_edge() {
    struct Side {
        Window window;
        Box bubble;
        int columns;
    };
    CHECK(is_as_wide_as_the_screen(help) && is_as_wide_as_the_screen({4, 16, 247, 56})); // the last: Set Abilities
    for (const Side& side : {Side{{4, 18, 252, 64}, {5, 22, 255, 77}, side_width},
                             Side{{5, 128, 251, 64}, {6, 132, 255, 187}, side_width},
                             Side{{0, 18, 252, 64}, {0, 18, 251, 81}, -side_width}}) {
        CHECK(!is_as_wide_as_the_screen(side.window));
        Picture picture;
        picture.add(help_box(side.bubble, 8));
        CHECK(has_moved_by(picture, place(picture, true, {side.window}), 0, side.columns));
    }
}

// View Abilities: its list begins lower, and Help over it has always been right.
void nothing_changes_where_help_touches_nothing() {
    Picture picture;
    picture.add(help_box({2, 4, 253, 75}, 6));
    picture.add(help_text);
    picture.add(equipment_list, 12);
    picture.add(name_plate);
    const Result before = place(picture, false);
    const Result result = place(picture, true);
    CHECK(has_moved_by(picture, before, 2, side_width));
    CHECK(before.dx == result.dx && before.group == result.group && before.bar == result.bar);
}

// The same pieces without such a window in the game's memory: a picture of the page, or a narrow window.
void nothing_changes_without_a_wide_window() {
    Picture picture;
    picture.add(help_box({2, 4, 253, 75}, 6));
    picture.add(equipment_list);
    for (const std::vector<Window>& windows : {std::vector<Window>{}, std::vector<Window>{{8, 4, 240, 72}}}) {
        const Result before = place(picture, false, windows);
        const Result result = place(picture, true, windows);
        CHECK(before.dx == result.dx && before.group == result.group);
    }
}

} // namespace

int main() {
    help_takes_nothing_with_it();
    help_grows_in_the_middle();
    message_stays_in_the_middle();
    speech_bubble_stays_at_its_edge();
    nothing_changes_where_help_touches_nothing();
    nothing_changes_without_a_wide_window();
    std::puts("ok");
    return 0;
}
