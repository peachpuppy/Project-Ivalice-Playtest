// While a page of ours is unsure, the last finished picture stays; a long doubt still brings up both DS screens
// (dev_page_guard.hpp). Authored views only, no game data.
#include "dev_page_guard.hpp"

#include <cstdio>
#include <cstdlib>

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
using viewer_page_guard::Guard;
using viewer_page_guard::Report;

const View card{Kind::card, Page::dispatch};
const View both_screens{Kind::both, Page::dispatch};
const View chosen_by_player{Kind::both, Page::none, true};

struct Game {
    Guard guard;
    uint64_t number = 100;
    bool has_blank_screens = false;
    bool has_last_picture = true;

    Report show(const View& view) {
        return guard.see({++number, view, has_blank_screens, has_last_picture});
    }
};

void test_a_short_doubt_is_not_seen() {
    Game game;
    game.show(card);
    CHECK(!game.guard.is_holding());
    for (int i = 0; i < 3; ++i) {
        CHECK(!game.show(both_screens).is_finished);
        CHECK(game.guard.is_holding());
    }
    const Report report = game.show(card);
    CHECK(!game.guard.is_holding());
    CHECK(report.is_finished && !report.has_shown_both);
    CHECK(report.held_pictures == 3 && report.page == Page::dispatch);
    CHECK(!game.show(card).is_finished); // told once
}

void test_a_long_doubt_shows_both_screens() {
    Game game;
    game.show(card);
    for (int i = 0; i < Guard::patience_pictures; ++i) {
        game.show(both_screens);
        CHECK(game.guard.is_holding());
    }
    const Report report = game.show(both_screens);
    CHECK(report.is_finished && report.has_shown_both);
    for (int i = 0; i < 100; ++i) {
        CHECK(!game.guard.is_holding());
        CHECK(!game.show(both_screens).is_finished);
    }
}

void test_each_doubt_has_its_own_patience() {
    Game game;
    for (int i = 0; i <= Guard::patience_pictures; ++i) {
        game.show(both_screens);
    }
    CHECK(!game.guard.is_holding());
    CHECK(!game.show(card).is_finished); // its end was told when both screens came up
    game.show(both_screens);
    CHECK(game.guard.is_holding());
}

void test_the_player_gets_both_screens_at_once() {
    Game game;
    game.show(card);
    game.show(chosen_by_player);
    CHECK(!game.guard.is_holding());
    game.show(both_screens);
    CHECK(game.guard.is_holding());
    game.show(chosen_by_player);
    CHECK(!game.guard.is_holding());
}

void test_black_and_white_of_the_game_pass() {
    Game game;
    game.show(card);
    game.show(both_screens);
    game.has_blank_screens = true;
    game.show(both_screens);
    CHECK(!game.guard.is_holding());
}

void test_nothing_is_held_without_a_picture() {
    Game game;
    game.has_last_picture = false;
    game.show(both_screens);
    CHECK(!game.guard.is_holding());
}

void test_a_loaded_state_starts_anew() {
    Game game;
    for (int i = 0; i <= Guard::patience_pictures; ++i) {
        game.show(both_screens);
    }
    game.number = 10;
    game.show(both_screens);
    CHECK(game.guard.is_holding());
}

void test_a_doubt_without_a_name_gets_the_page_before() {
    Game game;
    game.show({Kind::card, Page::shop});
    game.show({Kind::both, Page::other});
    CHECK(game.show(card).page == Page::shop);
    game.show(both_screens);
    CHECK(game.show(card).page == Page::dispatch);
}

void test_the_same_picture_counts_once() {
    Game game;
    game.show(both_screens);
    for (int i = 0; i < 100; ++i) {
        game.guard.see({game.number, both_screens, false, true});
    }
    CHECK(game.guard.is_holding());
}

} // namespace

int main() {
    test_a_short_doubt_is_not_seen();
    test_a_long_doubt_shows_both_screens();
    test_each_doubt_has_its_own_patience();
    test_the_player_gets_both_screens_at_once();
    test_black_and_white_of_the_game_pass();
    test_nothing_is_held_without_a_picture();
    test_a_loaded_state_starts_anew();
    test_a_doubt_without_a_name_gets_the_page_before();
    test_the_same_picture_counts_once();
    std::puts("dev_page_guard: PASS");
    return 0;
}
