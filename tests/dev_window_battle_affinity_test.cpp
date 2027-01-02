// The box "Weak / Half Damage / Immune / Absorb" during a battle (runtime/dev_window_battle_affinity.hpp). Authored pictures
// only (affinity_box_picture.hpp).
#include "affinity_box_picture.hpp"
#include "dev_window_battle_affinity.hpp"
#include "message_window_memory.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x)                                                         \
    do {                                                                 \
        if (!(x)) {                                                      \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);      \
            std::exit(1);                                                \
        }                                                                \
    } while (0)

using namespace viewer_battle_affinity;
using namespace affinity_box_picture;

// What the name label shows (viewer_names::Names has the same three answers).
struct Label {
    int unit = 1;
    bool is_shown = true;
    bool is_old_name = false; // a turn ends: the DS has the next name already

    bool visible() const { return is_shown; }
    bool names_ds_unit() const { return is_shown && !is_old_name; }
    viewer_strip::Tab words() const {
        viewer_strip::Tab tab;
        tab.shown = true;
        tab.fill = static_cast<uint32_t>(unit);
        return tab;
    }
};

static bool has_room(const Rect&) {
    return true;
}

static bool has_no_room(const Rect&) {
    return false;
}

static int count(const Canvas& canvas, uint32_t colour) {
    return static_cast<int>(std::count(canvas.px.begin(), canvas.px.end(), colour));
}

static Box shown_for(const Screen& screen, const Label& label = {}) {
    Box box;
    for (unsigned i = 0; i <= slide_steps; ++i) {
        box.update(screen.data(), label, has_room);
    }
    CHECK(box.step() == slide_steps);
    return box;
}

// Zombie: two lines at the right edge, on the row of the name label, each with its element. Nothing else is drawn.
static void test_place() {
    Box box = shown_for(page(zombie));
    const Canvas& canvas = box.draw();
    CHECK(count(canvas, element_colour(6)) == 6 * 9 && count(canvas, element_colour(7)) == 6 * 9);
    const Rect home = Box::home(box.shown());
    CHECK(home.y == viewer_names::label_y && home.h == 5 + 14 + 14 && home.x + home.w == grid_w);
    for (int y = 0; y < grid_h; ++y) {
        for (int x = 0; x < grid_w; ++x) {
            const bool is_drawn = canvas.px[static_cast<size_t>(y * grid_w + x)] != viewer_roster::clear;
            CHECK(!is_drawn || home.contains(x, y));
        }
    }
    CHECK((box.cover(1920, 1080) == Rect{home.x * 5, home.y * 5, home.w * 5, home.h * 5}));
}

static Unit unit_with(const std::array<int, 4>& elements_in_line) {
    Unit unit;
    int element = 0;
    for (size_t i = 0; i < 4; ++i) {
        for (int n = 0; n < elements_in_line[i]; ++n) {
            unit.elements[i].push_back(element++);
        }
    }
    return unit;
}

// The game has eight elements, and a unit has each of them in one line at most. However they are divided, every element
// stands whole in the box, and the box ends above the bars Config and Unit Info.
static void check_division(const Language& language, const std::array<int, 4>& elements_in_line) {
    constexpr int first_bar_row = 181;
    Box box = shown_for(page(unit_with(elements_in_line), language));
    const Rect home = Box::home(box.shown());
    CHECK(home.y + home.h <= first_bar_row);
    const Canvas& canvas = box.draw();
    for (int i = 0; i < 8; ++i) {
        CHECK(count(canvas, element_colour(i)) == 6 * 9);
    }
}

static void test_all_elements() {
    for (const Language& language : {english, french, spanish}) {
        for (int weak = 0; weak <= 8; ++weak) {
            for (int half = 0; half <= 8 - weak; ++half) {
                for (int immune = 0; immune <= 8 - weak - half; ++immune) {
                    check_division(language, {weak, half, immune, 8 - weak - half - immune});
                }
            }
        }
    }
}

// It comes in step by step from the right edge and leaves the same way. One reading alone shows nothing: the DS fills its
// box over two pictures.
static void test_slides() {
    const Screen with_box = page(zombie);
    const Screen without = page(nobody);
    Box box;
    const Label label;
    box.update(with_box.data(), label, has_room);
    CHECK(!box.visible());
    int last_width = 0;
    for (unsigned i = 1; i <= slide_steps; ++i) {
        box.update(with_box.data(), label, has_room);
        const int width = box.cover(grid_w, grid_h).w;
        CHECK(box.step() == i && width > 0 && width >= last_width); // it slows down at the end
        last_width = width;
    }
    CHECK(last_width == viewer_roster::box_w);
    for (int i = 1; i <= 5; ++i) {
        CHECK(box.visible());
        box.update(without.data(), label, has_room);
        CHECK(box.cover(grid_w, grid_h).w < last_width);
        last_width = box.cover(grid_w, grid_h).w;
    }
    CHECK(!box.visible());
}

// L / R: while the strip on the DS scrolls there is neither a name nor a box. The elements of the unit before are gone
// before the next name comes, and the next ones come after it.
static void test_steps_to_next_unit() {
    Box box = shown_for(page(zombie), {1});
    const Affinity of_zombie = box.shown();
    for (int i = 0; i < 10; ++i) {
        box.update(page(nobody).data(), Label{1, false}, has_room);
    }
    CHECK(!box.visible());
    for (int i = 0; i < 12; ++i) {
        box.update(page(jelly).data(), Label{2}, has_room);
        CHECK(!box.visible() || !(box.shown() == of_zombie));
    }
    CHECK(box.step() == slide_steps);
}

// A turn ends: the DS writes the next name and elements at once, the label keeps the old name for five pictures. The old
// box leaves beside the old name, and the new one waits for the new name.
static void test_turn_ends() {
    Box box = shown_for(page(zombie), {1});
    const Affinity of_zombie = box.shown();
    for (int i = 0; i < 5; ++i) {
        box.update(page(jelly).data(), Label{1, true, true}, has_room);
        CHECK(!box.visible() || box.shown() == of_zombie);
    }
    CHECK(!box.visible());
    for (unsigned i = 1; i <= slide_steps; ++i) {
        box.update(page(jelly).data(), Label{2}, has_room);
        CHECK(box.step() == i && !(box.shown() == of_zombie));
    }
}

// Even if another name comes without any pause, the old elements never stand beside it.
static void test_never_beside_another_name() {
    for (const Unit& next : {jelly, nobody}) {
        Box box = shown_for(page(zombie), {1});
        const Affinity of_zombie = box.shown();
        for (int i = 0; i < 12; ++i) {
            box.update(page(next).data(), Label{2}, has_room);
            CHECK(!box.visible() || !(box.shown() == of_zombie));
        }
    }
}

// Two units with the same elements: the box stays where it is, with L / R and at the end of a turn.
static void test_stays_for_same_elements() {
    const Screen screen = page(zombie);
    Box box = shown_for(screen, {1});
    box.update(screen.data(), Label{2}, has_room);
    CHECK(box.step() == slide_steps);
    for (int i = 0; i < 5; ++i) {
        box.update(screen.data(), Label{2, true, true}, has_room);
        CHECK(box.step() == slide_steps);
    }
    box.update(screen.data(), Label{3}, has_room);
    CHECK(box.step() == slide_steps);
    // The next one has others. The box is new, although the words have changed since it came in.
    box.update(page(jelly).data(), Label{4}, has_room);
    CHECK(!box.visible());
}

// The attack preview shows the words itself. If the attack begins, the DS takes its box away soon afterwards, and ours has
// not come back in between. If the player goes back to aiming, it comes back.
static void test_waits_after_preview() {
    constexpr int longest_rest = 35; // recorded: 33 to 35 pictures
    const Screen screen = page(zombie);
    for (const bool is_attack : {true, false}) {
        Box box = shown_for(screen);
        for (int i = 0; i < 30; ++i) {
            box.give_way_to_preview();
            box.update(screen.data(), Label{}, has_room);
        }
        CHECK(!box.visible());
        for (int i = 0; i < longest_rest; ++i) {
            box.update(screen.data(), Label{}, has_room);
            CHECK(!box.visible());
        }
        for (int i = 0; i < 20; ++i) {
            box.update(page(is_attack ? nobody : zombie).data(), Label{}, has_room);
        }
        CHECK(box.visible() == !is_attack);
    }
}

// It slides away while something else stands in its place, and comes back afterwards.
static void test_makes_room() {
    const Screen screen = page(zombie);
    Box box = shown_for(screen);
    for (int i = 0; i < 5; ++i) {
        box.update(screen.data(), Label{}, has_no_room);
    }
    CHECK(!box.visible());
    box.update(screen.data(), Label{}, has_room);
    CHECK(box.step() == 1);
}

// The menu closes when another unit is marked already: the box comes back with that unit's elements, however long the menu
// was open. The old ones do not come back for a moment.
static void test_menu_closes_on_next_unit() {
    for (int pictures_open = 1; pictures_open <= 12; ++pictures_open) {
        Box box = shown_for(page(zombie), {1});
        const Affinity of_zombie = box.shown();
        box.update(page(zombie).data(), Label{1}, has_no_room);
        for (int i = 0; i < pictures_open; ++i) {
            box.update(page(jelly).data(), Label{2}, has_no_room);
            CHECK(!box.visible());
        }
        for (unsigned i = 1; i <= slide_steps; ++i) {
            box.update(page(jelly).data(), Label{2}, has_room);
            CHECK(!box.visible() || !(box.shown() == of_zombie));
        }
        CHECK(box.visible());
    }
}

static std::vector<GameWindow> windows_with(const viewer_hud::UiGroup& menu) {
    viewer_hud::UiLayout moved;
    moved.valid = true;
    moved.extra = 43;
    moved.g[0] = menu;
    moved.n = 1;
    return game_windows({nullptr}, moved);
}

static bool is_menu_in(const viewer_hud::UiGroup& menu, const Rect& place) {
    return is_one_in(windows_with(menu), place);
}

// Whole or not at all: wherever a menu begins or ends, the box is sent away exactly when the two share a part of a row. The
// wide picture has 192 rows and the card grid 216, that is 8 to 9.
static void test_never_half_under_menu() {
    for (const Language& language : {english, french, spanish}) {
        for (const auto& elements_in_line : std::vector<std::array<int, 4>>{
                 {1, 0, 0, 0}, {1, 0, 0, 1}, {2, 1, 0, 1}, {1, 3, 0, 1}, {1, 1, 1, 1}, {8, 0, 0, 0}, {2, 2, 2, 2}}) {
            const Rect home = Box::home(viewer_affinity::read(page(unit_with(elements_in_line), language).data()));
            for (int first_row = 0; first_row < 192; ++first_row) {
                for (int last_row = first_row; last_row < 192; ++last_row) {
                    const bool is_above_box = (last_row + 1) * 9 <= home.y * 8;
                    const bool is_below_box = first_row * 9 >= (home.y + home.h) * 8;
                    CHECK(is_menu_in({184, first_row, 255, last_row, 43}, home) == (!is_above_box && !is_below_box));
                }
            }
        }
    }
}

// The X menu slides in while the box slides out: in every one of these pictures the menu lies on top, and beside it the box
// is drawn as it would be without the menu. The screen shows the menu one picture after the game has moved it.
static void test_menu_lies_on_top_while_moving() {
    const Screen screen = page(unit_with({1, 3, 0, 1}), spanish); // three lines, the tallest of a real unit (Asp)
    Box box = shown_for(screen);
    Box alone = box;
    std::vector<GameWindow> on_screen;
    int crossed = 0;
    for (int first_column = 255; first_column > 160; first_column -= 12) {
        const std::vector<GameWindow> windows = windows_with({first_column, 72, 255, 170, 43});
        CHECK(windows.size() == 1);
        const auto has_room_beside = [&](const Rect& place) { return !is_one_in(windows, place); };
        alone.update(screen.data(), Label{}, has_room_beside);
        box.update(screen.data(), Label{}, has_room_beside);
        box.stay_under(windows);
        const Canvas& whole = alone.draw();
        const Canvas& drawn = box.draw();
        for (int y = 0; y < grid_h; ++y) {
            for (int x = 0; x < grid_w; ++x) {
                const size_t i = static_cast<size_t>(y * grid_w + x);
                const bool is_under_menu = is_one_in(on_screen, {x, y, 1, 1});
                CHECK(drawn.px[i] == (is_under_menu ? viewer_roster::clear : whole.px[i]));
                crossed += is_under_menu && whole.px[i] != viewer_roster::clear;
            }
        }
        on_screen = windows;
    }
    CHECK(crossed > 0 && !box.visible());
}

// No unit of the game has all four lines. If a mod makes one, its box would end one row inside COMMANDS: then it stays away
// while COMMANDS is there. Without COMMANDS it is there as a whole, and nothing is drawn beside it.
static void test_four_lines() {
    constexpr viewer_hud::UiGroup commands{184, 88, 255, 157, 43};
    const Screen screen = page(unit_with({1, 1, 1, 1}));
    Box box = shown_for(screen);
    const Rect home = Box::home(box.shown());
    CHECK(is_menu_in(commands, home));
    const Canvas& whole = box.draw();
    for (int y = 0; y < grid_h; ++y) {
        for (int x = 0; x < grid_w; ++x) {
            CHECK(whole.px[static_cast<size_t>(y * grid_w + x)] == viewer_roster::clear || home.contains(x, y));
        }
    }
    for (int i = 0; i < 20; ++i) {
        box.update(screen.data(), Label{}, [&](const Rect& place) { return !is_menu_in(commands, place); });
    }
    CHECK(count(box.draw(), viewer_roster::clear) == grid_w * grid_h);
}

// The menus of the game: COMMANDS (row 88 of the DS screen and below) and Back (above row 20) leave it its place. A long
// list or a message in the place does not.
static void test_game_windows() {
    const Affinity affinity = viewer_affinity::read(page(zombie).data());
    const Rect home = Box::home(affinity);
    CHECK(!is_menu_in({184, 88, 255, 157, 43}, home));
    CHECK(!is_menu_in({222, 0, 255, 19, 43}, home));
    CHECK(is_menu_in({184, 50, 255, 157, 43}, home));
    CHECK(!is_menu_in({0, 20, 160, 60, -43}, home)); // moved to the left edge

    viewer_hud::UiLayout moved;
    moved.valid = true;
    moved.extra = 43;
    GameMemory memory;
    const auto is_message_in = [&](const viewer_clan::Rect& place) {
        MessageWindow message;
        message.box = place;
        message.size = viewer_prompt::full;
        message.phase = windows::phase_message;
        memory.open({message});
        return is_one_in(game_windows(memory.view(), moved), home);
    };
    CHECK(!is_message_in({20, 120, 216, 48}));
    CHECK(is_message_in({40, 24, 216, 48}));
}

// Help opens in the middle and grows to the box's place. The box leaves as soon as it opens, and it is whole beside the
// window as long as that is small.
static void test_help_opens() {
    const Screen screen = page(zombie);
    Box box = shown_for(screen);
    Box alone = box;
    viewer_hud::UiLayout moved;
    moved.valid = true;
    moved.extra = 43;
    GameMemory memory;
    for (const int size : {768, 1536}) {
        MessageWindow help;
        help.box = {2, 4, 252, 56};
        help.size = size;
        help.phase = windows::phase_opening;
        memory.open({help});
        const auto game = game_windows(memory.view(), moved);
        const auto has_room_beside = [&](const Rect& place) { return !is_one_in(game, place); };
        box.update(screen.data(), Label{}, has_room_beside);
        alone.update(screen.data(), Label{}, has_room_beside);
        box.stay_under(game);
        CHECK(box.visible() && box.step() < slide_steps);
        CHECK(box.draw().px == alone.draw().px);
    }
}

// The attack preview comes from below and from both sides. The game has it in its list of parts before anything of it can
// be seen.
static void open_preview(GameMemory& memory, bool is_open) {
    constexpr uint32_t part = 0x02020000;
    constexpr uint32_t state_offset = 0x78;
    constexpr uint32_t state_on_its_way = 0x104;
    memory.write(viewer_parts::list_count, 1);
    memory.write(viewer_parts::list, is_open ? part : 0);
    memory.write(part, viewer_judge_card::attack_preview_part);
    memory.write(part + state_offset, state_on_its_way);
}

// The DS names the elements of the target two pictures before the preview stands still. The box does not come in for these
// two (Spanish, Hielo on a Lobo warg).
static void test_does_not_peek_in_before_preview() {
    GameMemory memory;
    open_preview(memory, true);
    CHECK(is_preview_open(memory.view()));
    const Screen screen = page(zombie);
    Box box;
    for (int i = 0; i < 4; ++i) {
        if (is_preview_open(memory.view())) {
            box.give_way_to_preview();
        }
        box.update(screen.data(), Label{}, has_room);
        CHECK(!box.visible());
    }
    open_preview(memory, false);
    CHECK(!is_preview_open(memory.view()) && !is_preview_open({nullptr}));
}

// The portrait of the target has a rectangle that reaches into the box, with nothing in it there. The box leaves whole.
static void test_leaves_whole_before_preview() {
    viewer_hud::UiLayout moved;
    moved.valid = true;
    moved.extra = 43;
    moved.g[0] = {170, 66, 255, 191, 43};
    moved.n = 1;
    GameMemory memory;
    const Screen screen = page(unit_with({1, 3, 0, 1}), spanish);
    Box box = shown_for(screen);
    CHECK(is_one_in(game_windows(memory.view(), moved), Box::home(box.shown())));
    open_preview(memory, true);
    Box alone = box;
    for (unsigned i = 0; i < slide_steps / steps_away; ++i) {
        for (Box* each : {&box, &alone}) {
            each->give_way_to_preview();
            each->update(screen.data(), Label{}, has_room);
        }
        box.stay_under(windows_on_top(memory.view(), moved));
        CHECK(box.draw().px == alone.draw().px);
    }
    CHECK(!box.visible());

    open_preview(memory, false);
    CHECK(windows_on_top(memory.view(), moved).size() == 1); // a menu in the same place does lie on top
}

int main() {
    test_place();
    test_all_elements();
    test_slides();
    test_steps_to_next_unit();
    test_turn_ends();
    test_never_beside_another_name();
    test_stays_for_same_elements();
    test_waits_after_preview();
    test_makes_room();
    test_menu_closes_on_next_unit();
    test_never_half_under_menu();
    test_menu_lies_on_top_while_moving();
    test_four_lines();
    test_game_windows();
    test_help_opens();
    test_does_not_peek_in_before_preview();
    test_leaves_whole_before_preview();
    std::puts("dev_window_battle_affinity_test: ok");
}
