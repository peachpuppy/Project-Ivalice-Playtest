// A page of ours that goes: did the player leave it, or did it lose its way (dev_page_leaving.hpp)?
// The game's list of open parts decides. Authored memory only, no game data.
#include "dev_page_leaving.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

using viewer_last_step::Kind;
using viewer_last_step::Page;
using viewer_last_step::View;
using viewer_page_leaving::End;
using viewer_page_leaving::Report;
using viewer_page_leaving::Watch;

const View card{Kind::card, Page::shop};
const View other_card{Kind::card, Page::items};
const View scene{Kind::scene, Page::none};
const View scene_between_parts{Kind::scene, Page::pub, false, true};

constexpr uint32_t part_object = 0x02200000u;
constexpr uint32_t state_at_rest = 7;
constexpr uint32_t state_moving = 0x107;
constexpr uint32_t state_closing = 0x127;
constexpr uint32_t question_object = 0x02200200u; // a second part, in the list only when a test opens it
constexpr uint8_t arriving = 2;
constexpr uint8_t standing = 3;
constexpr uint8_t leaving = 4;

// Game memory with one open part, and the watch that looks at it.
struct Game {
    std::vector<uint8_t> memory = std::vector<uint8_t>(viewer_shop::ram_size);
    Watch watch;

    Game() {
        write(viewer_parts::list_count, 1);
        write(viewer_parts::list, part_object);
        write(part_object, 0x020c0000u); // its kind: any address will do
        set_state(state_at_rest);
    }

    void write(uint32_t address, uint32_t value) {
        for (uint32_t i = 0; i < 4; ++i) {
            memory[address - viewer_shop::ram_base + i] = static_cast<uint8_t>(value >> (8 * i));
        }
    }

    void set_state(uint32_t state) { write(part_object + 0x78, state); }

    void set_direction(uint32_t object, uint8_t direction) {
        memory[object + 0x62 - viewer_shop::ram_base] = direction;
    }

    void send_away() {
        set_state(state_moving);
        set_direction(part_object, leaving);
    }

    void open_question() {
        write(viewer_parts::list_count, 2);
        write(viewer_parts::list + 4, question_object);
        write(question_object, 0x020d0000u);
        write(question_object + 0x78, state_moving);
        set_direction(question_object, arriving);
    }

    void question_stands() {
        write(question_object + 0x78, state_at_rest);
        set_direction(question_object, standing);
    }

    Report show(const View& view, bool is_screen_dark = false) {
        return watch.see(view, {memory.data()}, is_screen_dark);
    }
};

void test_the_player_leaves() {
    Game game;
    game.show(card);
    game.send_away();
    const Report report = game.show(scene);
    CHECK(report.end == End::game_moved && report.pictures == 0 && report.page == Page::shop);
    CHECK(game.show(scene).end == End::none); // told once
}

// The Shop's Buy: its list closes and is gone while our page is still up.
void test_the_page_stays_longer_than_its_parts() {
    Game game;
    game.show(card);
    game.set_state(state_closing);
    game.show(card);
    game.write(viewer_parts::list, 0);
    for (int i = 0; i < Watch::shortly_before - 1; ++i) {
        game.show(card);
    }
    CHECK(game.show(scene).end == End::game_closed);
    CHECK(game.show(scene).end == End::none); // told once
}

void test_the_parts_moved_shortly_before() {
    Game game;
    game.show(card);
    game.send_away();
    game.show(card);
    CHECK(game.show(scene).end == End::moved_before);
}

// A part that only arrives is no way out: a page that loses its way just as a question opens is told as lost.
void test_the_page_loses_its_way_as_a_question_opens() {
    Game game;
    game.show(card);
    game.open_question();
    CHECK(game.show(scene).end == End::none);
    game.question_stands();
    CHECK(game.show(scene).end == End::none);
    const Report report = game.show(card);
    CHECK(report.end == End::page_returned && report.pictures == 2 && report.page == Page::shop);
}

// The same when the question began to open while the page was still up.
void test_the_page_loses_its_way_after_a_question_opened() {
    Game game;
    game.show(card);
    game.open_question();
    game.show(card);
    game.question_stands();
    game.show(card);
    CHECK(game.show(scene).end == End::none);
    CHECK(game.show(card).end == End::page_returned);
}

// The question goes and the page's own part stays: the answer took the player further.
void test_a_question_that_closes_is_a_way_on() {
    Game game;
    game.open_question();
    game.question_stands();
    game.show(card);
    game.write(viewer_parts::list + 4, 0);
    CHECK(game.show(scene).end == End::game_moved);
}

void test_what_was_long_ago_does_not_count() {
    Game game;
    game.show(card);
    game.set_state(state_closing);
    game.show(card);
    game.set_state(state_at_rest);
    for (int i = 0; i <= Watch::shortly_before; ++i) {
        game.show(card);
    }
    CHECK(game.show(scene).end == End::none);
    CHECK(game.show(card).end == End::page_returned);
}

void test_the_page_goes_before_the_game_moves() {
    Game game;
    game.show(card);
    CHECK(game.show(scene).end == End::none);
    CHECK(game.show(scene).end == End::none);
    game.write(viewer_parts::list, 0);
    const Report report = game.show(scene);
    CHECK(report.end == End::game_moved && report.pictures == 2);
}

void test_the_page_lost_its_way() {
    Game game;
    game.show(card);
    game.show(scene);
    game.show(scene);
    game.show(scene);
    const Report report = game.show(card);
    CHECK(report.end == End::page_returned && report.pictures == 3 && report.page == Page::shop);
}

void test_another_page_comes_up() {
    Game game;
    game.show(card);
    game.show(scene);
    CHECK(game.show(other_card).end == End::other_view);
}

void test_a_page_the_list_does_not_know() {
    Game game;
    game.show(card);
    for (int i = 1; i < Watch::longest_look; ++i) {
        CHECK(game.show(scene).end == End::none);
    }
    CHECK(game.show(scene).end == End::nothing);
    CHECK(game.show(scene).end == End::none);
}

// Leaving the Auction House: room and card fade out together, and the page goes in the first black picture.
void test_the_page_goes_in_the_dark() {
    Game game;
    game.show(card);
    game.show(card, true);
    const Report report = game.show(scene, true);
    CHECK(report.end == End::screen_dark && report.pictures == 0 && report.page == Page::shop);
    CHECK(game.show(scene, true).end == End::none); // told once

    // What the game did with its parts says more than the dark.
    game.show(card);
    game.set_state(state_closing);
    CHECK(game.show(scene, true).end == End::game_moved);
}

void test_the_games_own_bare_pictures_are_no_question() {
    Game game;
    game.show(card);
    game.show(scene_between_parts);
    CHECK(game.show(card).end == End::none);
}

} // namespace

int main() {
    test_the_player_leaves();
    test_the_page_stays_longer_than_its_parts();
    test_the_parts_moved_shortly_before();
    test_the_page_loses_its_way_as_a_question_opens();
    test_the_page_loses_its_way_after_a_question_opened();
    test_a_question_that_closes_is_a_way_on();
    test_what_was_long_ago_does_not_count();
    test_the_page_goes_before_the_game_moves();
    test_the_page_lost_its_way();
    test_another_page_comes_up();
    test_a_page_the_list_does_not_know();
    test_the_page_goes_in_the_dark();
    test_the_games_own_bare_pictures_are_no_question();
    std::puts("dev_page_leaving: PASS");
    return 0;
}
