// A page of the Clan Menu that we do not know brings up both DS screens. It used to be the DS lower screen in the
// middle of our paper, so half of what the DS shows was missing.
#include "dev_clan_transition.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

using viewer_clan_transition::State;

static void check(bool ok, int line) {
    if (ok) return;
    std::fprintf(stderr, "Clan unknown page check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(x) check((x), __LINE__)

constexpr uint32_t unknown_page_colour = 0x4080c0;

struct Screens {
    std::vector<uint32_t> upper = std::vector<uint32_t>(256 * 192);
    std::vector<uint32_t> lower = std::vector<uint32_t>(256 * 192);

    Screens() {
        // The marks by which the clan's figures on the upper screen are known.
        upper[42 * 256 + 123] = 0xc3d392;
        upper[21 * 256 + 226] = 0xd3c379;
        upper[21 * 256 + 62] = 0x189279;
        upper[164] = 0x283830;
    }
    static Screens with_quest_board() {
        Screens screens;
        for (int x = 16; x <= 240; x += 16) {
            screens.lower[static_cast<size_t>(139 * 256 + x)] = 0x862c1c;
            screens.lower[static_cast<size_t>(152 * 256 + x)] = 0x9e3c2c;
        }
        return screens;
    }
    static Screens with_bare_paper() {
        Screens screens;
        std::fill(screens.lower.begin(), screens.lower.end(), 0xb9874fu);
        screens.lower[124] = 0xe7ae5d; // the points by which the paper is known
        screens.lower[208] = 0x9e6d34;
        screens.lower[20 * 256 + 145] = 0xd7964d;
        screens.lower[21 * 256 + 187] = 0xc7863c;
        screens.lower[36 * 256 + 254] = 0x6d3c14;
        return screens;
    }
    static Screens with_unknown_page() {
        Screens screens;
        std::fill(screens.lower.begin(), screens.lower.end(), unknown_page_colour);
        return screens;
    }
};

constexpr uint32_t paper_kind = 0x020e40bcu, unknown_kind = 0x02100000u;
constexpr uint32_t standing = 7, on_its_way = 0x107, holder = 0xc07;

struct GamePart {
    uint32_t kind, state;
};

// Game memory with these parts, beside the paper that is always there.
static std::vector<uint8_t> memory_with(std::vector<GamePart> parts) {
    constexpr uint32_t base = 0x02000000u, first_object = 0x021e0000u;
    parts.push_back({paper_kind, standing});
    std::vector<uint8_t> memory(4 * 1024 * 1024);
    const auto write32 = [&](uint32_t address, uint32_t value) {
        for (uint32_t i = 0; i < 4; ++i) memory[address - base + i] = static_cast<uint8_t>(value >> 8 * i);
    };
    write32(viewer_parts::list_count, static_cast<uint32_t>(parts.size()));
    for (uint32_t i = 0; i < parts.size(); ++i) {
        const uint32_t object = first_object + 0x200 * i;
        write32(viewer_parts::list + 4 * i, object);
        write32(object, parts[i].kind);
        write32(object + 0x78, parts[i].state);
    }
    return memory;
}

static void show(State& state, const Screens& screens, const std::vector<uint8_t>& memory) {
    state.update(screens.upper.data(), screens.lower.data(), nullptr, 256, true, nullptr, {}, {memory.data()});
}
static bool has_unknown_page(const State& state) {
    return std::count(state.canvas.begin(), state.canvas.end(), unknown_page_colour) > 0;
}

static void test_unknown_page_brings_both_screens() {
    const Screens board = Screens::with_quest_board(), unknown = Screens::with_unknown_page();
    const auto memory = memory_with({{unknown_kind, standing}});
    State state;
    show(state, board, memory);
    CHECK(state.visible && !state.native_pair);

    // It is asked for at once. The page guard after it keeps our last page for a moment, in case the game only turns a page.
    show(state, unknown, memory);
    CHECK(state.native_pair);
    CHECK(!has_unknown_page(state));
    CHECK(state.hits.pieces.empty()); // no touch goes to a page that the player does not see
    show(state, unknown, memory);
    CHECK(state.native_pair);
    show(state, board, memory);
    CHECK(!state.native_pair && state.visible);
}

static void show_for_a_second(State& state, const Screens& screens, const std::vector<uint8_t>& memory) {
    for (int picture = 0; picture < 60; ++picture) {
        show(state, screens, memory);
        CHECK(state.visible && !state.native_pair && !has_unknown_page(state));
    }
}

static void test_a_long_slide_is_no_unknown_page() {
    State state;
    const auto moving = memory_with({{unknown_kind, on_its_way}});
    show(state, Screens::with_quest_board(), moving);
    show_for_a_second(state, Screens::with_unknown_page(), moving);
}

// Between two pages, and for 13 pictures after the menu has come in from the map, nothing is on the paper.
static void test_bare_paper_is_known() {
    State between_pages, from_the_map;
    const auto empty = memory_with({{0x0210624cu, holder}});
    show(between_pages, Screens::with_quest_board(), empty);
    show_for_a_second(between_pages, Screens::with_unknown_page(), empty);
    show_for_a_second(from_the_map, Screens::with_bare_paper(), empty);
}

// The windows of Laws and Clan Privileges grow for 12 pictures. The game marks no part as moving then.
static void test_laws_on_their_way_are_no_unknown_page() {
    const auto opening = memory_with({{viewer_law_list::page_part_kind, standing}, {viewer_law_list::list_part_kind, standing}});
    State state;
    show(state, Screens::with_quest_board(), opening);
    show_for_a_second(state, Screens::with_unknown_page(), opening);
}

static void test_nothing_is_left_after_the_menu() {
    const auto memory = memory_with({{unknown_kind, standing}});
    State state;
    show(state, Screens::with_quest_board(), memory);
    show(state, Screens::with_unknown_page(), memory);
    CHECK(state.native_pair);
    state.reset();
    CHECK(!state.native_pair && !state.visible);
}

int main() {
    test_unknown_page_brings_both_screens();
    test_a_long_slide_is_no_unknown_page();
    test_bare_paper_is_known();
    test_laws_on_their_way_are_no_unknown_page();
    test_nothing_is_left_after_the_menu();
    std::puts("Clan unknown page passed");
}
