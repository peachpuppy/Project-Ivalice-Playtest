// Which page of a battle's Unit Info is open (runtime/dev_battle_unit_state.hpp), read from a made-up memory with the
// words that the game sets. No game data.
#include "dev_battle_unit_state.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {

using viewer_battle_unit::Page;
using viewer_battle_unit::State;

constexpr uint32_t manager = 0x02200000;
constexpr uint32_t command_window = 0x02201000;
constexpr uint32_t lines = 0x02202000;
constexpr uint32_t label = 0x02203000;
constexpr uint32_t page_part = 0x02204000;
constexpr uint32_t page_list = 0x02205000;

// A battle with the Unit Menu open.
class Game {
public:
    Game() : memory(viewer_shop::ram_size) {
        set32(0x0212ee24, 0x01000000); // the battle's part of the game
        set32(viewer_battle_unit::window_manager, manager);
        set32(manager, command_window);
        set32(viewer_battle_unit::active_window, command_window);
        set16(command_window + 0x10, 256 - 100);
        set16(command_window + 0x12, viewer_battle_unit::command_list_y);
        set32(command_window + 0x14, viewer_battle_unit::command_list_height << 16 | 100);
        set32(command_window + 0x270, 0x616);
        set16(command_window + 0x68c, 0x0303);
        set8(command_window + 0x68e, 1);
        set32(command_window + 0x69c, 0x00040002);
        set16(command_window + 0x6a0, 9);
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t line = lines + i * 0x200;
            set32(command_window + 0x274 + 4 * i, line);
            set32(line + 0x11c, label);
            set32(line + 0x120, command_window);
            set16(line + 0x124, 0x7fff);
        }
    }

    // One of the three pages lies over the menu, which waits beyond the right edge.
    void open_page(uint32_t texture_place) {
        set32(viewer_battle_unit::active_window, 0);
        set32(command_window + 0x270, 0x600);
        set16(command_window + 0x10, 256);
        set32(viewer_parts::list + 4 * 5, page_part); // the places have gaps
        set32(viewer_parts::list_count, 1);
        set32(page_part, 0x021367e4);
        set32(page_part + 8, page_list);
        set32(page_part + 0x38, texture_place);
        set32(page_part + 0x78, 7);
        set32(page_list, 0x020b31e8);
        set16(page_list + 0x9c, 12);
        set16(page_list + 0xa4, 4);
        set16(page_list + 0xa6, 3);
        set32(page_list + 0xc4, 0x10);
    }

    State read() const { return viewer_battle_unit::read({memory.data()}); }
    // The upper screen shows a unit's page, but is Unit Info's menu there too?
    bool is_unreadable() const { return viewer_battle_unit::read({memory.data()}, true).is_unreadable; }

    void set8(uint32_t address, uint8_t value) { memory[address - viewer_shop::ram_base] = value; }
    void set16(uint32_t address, uint32_t value) {
        set8(address, static_cast<uint8_t>(value));
        set8(address + 1, static_cast<uint8_t>(value >> 8));
    }
    void set32(uint32_t address, uint32_t value) {
        set16(address, value);
        set16(address + 2, value >> 16);
    }

private:
    std::vector<uint8_t> memory;
};

void test_the_unit_menu() {
    const Game game;
    const State state = game.read();
    CHECK(state.page == Page::menu && state.interactive);
    CHECK(state.row == 1 && state.length == 3);
    CHECK(state.menu.enabled[0] && state.menu.enabled[2]);
}

void test_the_menu_on_its_way_takes_nothing() {
    Game game;
    game.set16(command_window + 0x10, 200);
    CHECK(game.read().page == Page::menu && !game.read().interactive);
}

void test_the_three_pages() {
    constexpr std::array<std::pair<uint32_t, Page>, 3> pages{
        {{0, Page::equipment}, {0x10000, Page::abilities}, {0x48000, Page::status}}};
    for (const auto& [place, page] : pages) {
        Game game;
        game.open_page(place);
        const State state = game.read();
        CHECK(state.page == page && state.interactive);
        CHECK(state.length == 12 && state.row == 4 && state.first == 3);
    }
}

void test_a_page_that_was_left_is_not_open() {
    Game game;
    game.open_page(0x48000);
    game.set32(page_part + 0x78, 3);
    CHECK(game.read().page != Page::status);
}

void test_a_list_without_focus_takes_nothing() {
    Game game;
    game.open_page(0);
    game.set32(page_list + 0xc4, 0);
    CHECK(game.read().page == Page::equipment && !game.read().interactive);
}

void test_nothing_is_open() {
    CHECK(viewer_battle_unit::read({nullptr}).page == Page::none);

    Game outside;
    outside.set32(0x0212ee24, 0);
    CHECK(outside.read().page == Page::none && !outside.is_unreadable());

    Game field;
    field.set32(manager, 0);
    CHECK(field.read().page == Page::none);

    Game broken;
    broken.set32(command_window + 0x274, 0x12345678); // a line of the menu that is not there
    CHECK(broken.read().page == Page::none);
    CHECK(broken.is_unreadable() && !broken.read().is_unreadable && !Game().is_unreadable());
}

} // namespace

int main() {
    test_the_unit_menu();
    test_the_menu_on_its_way_takes_nothing();
    test_the_three_pages();
    test_a_page_that_was_left_is_not_open();
    test_a_list_without_focus_takes_nothing();
    test_nothing_is_open();
    std::printf("dev battle unit state: all checks passed\n");
    return 0;
}
