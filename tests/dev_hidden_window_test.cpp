// A page of ours that stays exactly as it was while the game opens a window hides that window (dev_hidden_window.hpp).
// The window sizes are the game's own; every picture is authored.
#include "dev_hidden_window.hpp"
#include "message_window_memory.hpp"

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

namespace hidden = viewer_hidden_window;
using viewer_clan::Rect;

constexpr int whole = viewer_prompt::full;
constexpr uint32_t paper = 0xe8cc90;
constexpr uint32_t ink = 0x563323;

// "Changing jobs will remove some abilities and equipment..." with two answers.
constexpr Rect question_box{19, 16, 218, 72};

hidden::Picture empty_page() {
    return hidden::Picture(static_cast<size_t>(viewer_clan::width) * viewer_clan::height, paper);
}

void fill(hidden::Picture& page, const Rect& area, uint32_t colour) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        for (int x = area.x; x < area.x + area.w; ++x) {
            page[static_cast<size_t>(y) * viewer_clan::width + x] = colour;
        }
    }
}

// The DS's lower screen with nothing on it, and one word as the game writes it.
constexpr uint32_t game_letter = 0xcfe7df;
constexpr uint32_t game_outline = 0x1c243c;
using Screen = std::vector<uint32_t>;

Screen empty_screen() { return Screen(256u * 192u, 0x247d86); }

// Three letters like "HIL", 20 columns wide, with the colours given. `width`: of the picture that is drawn into.
void write_word(std::vector<uint32_t>& picture, int width, int left, int top, uint32_t letter, uint32_t outline) {
    static const char* const rows[] = {"##...##..##..##.....", "##...##..##..##.....", "#######..##..##.....",
                                       "##...##..##..##.....", "##...##..##..#######"};
    for (int y = -1; y <= 5; ++y) {
        for (int x = -1; x <= 20; ++x) {
            const bool is_letter = y >= 0 && y < 5 && x >= 0 && x < 20 && rows[y][x] == '#';
            picture[static_cast<size_t>(top + y) * width + left + x] = is_letter ? letter : outline;
        }
    }
}

const Screen no_words = empty_screen();

// The game opens the question over `before`, and our page is `after` from then on. How often is it told as hidden?
int count_findings(const hidden::Picture& before, const hidden::Picture& after, int pictures = 60,
                   const Screen& screen = no_words) {
    GameMemory memory;
    memory.open({});
    hidden::Watch watch;
    int found = watch.see(memory.view(), &before, screen.data()).is_hidden;
    for (const int size : {whole / 4, whole / 2}) {
        memory.open({{question_box, size, true}});
        found += watch.see(memory.view(), &before, screen.data()).is_hidden;
    }
    memory.open({{question_box, whole, true}});
    for (int i = 0; i < pictures; ++i) {
        found += watch.see(memory.view(), &after, screen.data()).is_hidden;
    }
    return found;
}

void test_page_without_the_question_is_told_once() {
    CHECK(count_findings(empty_page(), empty_page()) == 1);
}

void test_a_walking_unit_is_not_the_question() {
    hidden::Picture page = empty_page();
    fill(page, {40, 120, 24, 32}, ink);
    CHECK(count_findings(empty_page(), page) == 1);
}

void test_page_that_shows_the_question_is_right() {
    hidden::Picture with_box = empty_page();
    fill(with_box, {150, 130, question_box.w, question_box.h}, ink);
    CHECK(count_findings(empty_page(), with_box) == 0);

    hidden::Picture with_words_only = empty_page();
    fill(with_words_only, {150, 130, 200, 11}, ink);
    CHECK(count_findings(empty_page(), with_words_only) == 0);
}

// The Shop's "I'm sorry, but you haven't enough gil.": the page made room for it, and the room stayed empty.
void test_room_without_the_words_is_told() {
    Screen screen = empty_screen();
    write_word(screen, 256, 40, 30, game_letter, game_outline);
    hidden::Picture page = empty_page();
    fill(page, {150, 130, question_box.w, question_box.h}, ink);
    CHECK(count_findings(empty_page(), page, 60, screen) == 1);

    // Our page may put the word elsewhere and in other colours.
    hidden::Picture with_words = page;
    write_word(with_words, viewer_clan::width, 201, 166, paper, 0x101010);
    CHECK(count_findings(empty_page(), with_words, 60, screen) == 0);

    // The same word was on the page before, and only there: the message is still missing.
    hidden::Picture before = empty_page();
    write_word(before, viewer_clan::width, 20, 20, ink, 0xffffff);
    hidden::Picture after = before;
    fill(after, {150, 130, question_box.w, question_box.h}, ink);
    CHECK(count_findings(before, after, 60, screen) == 1);
}

// "You've mastered new abilities!" stands over the unit list before our page of the units comes up.
void test_a_message_that_was_there_first() {
    Screen screen = empty_screen();
    write_word(screen, 256, 40, 30, game_letter, game_outline);
    hidden::Picture with_words = empty_page();
    write_word(with_words, viewer_clan::width, 104, 42, game_letter, game_outline);
    const hidden::Picture without_words = empty_page();
    GameMemory memory;
    memory.open({{question_box, whole, false}});
    for (const bool has_words : {false, true}) {
        const hidden::Picture& page = has_words ? with_words : without_words;
        hidden::Watch watch;
        int found = watch.see(memory.view(), nullptr, screen.data()).is_hidden;
        for (int i = 0; i < 60; ++i) {
            found += watch.see(memory.view(), &page, screen.data()).is_hidden;
        }
        CHECK(found == (has_words ? 0 : 1));
    }
}

void test_words_get_time_to_be_written() {
    Screen screen = empty_screen();
    write_word(screen, 256, 40, 30, game_letter, game_outline);
    hidden::Picture page = empty_page();
    fill(page, {150, 130, question_box.w, question_box.h}, ink);
    CHECK(count_findings(empty_page(), page, 2 * hidden::patient_pictures - 1, screen) == 0);
}

void test_a_window_gets_time_to_appear() {
    CHECK(count_findings(empty_page(), empty_page(), hidden::patient_pictures - 1) == 0);
}

void test_nothing_is_told_without_a_page_of_ours() {
    GameMemory memory;
    memory.open({{question_box, whole, true}});
    hidden::Watch watch;
    for (int i = 0; i < 60; ++i) {
        CHECK(!watch.see(memory.view(), nullptr, no_words.data()).is_hidden);
    }
    // The page comes up with the window already there: there is no picture from before to compare with.
    const hidden::Picture page = empty_page();
    for (int i = 0; i < 60; ++i) {
        CHECK(!watch.see(memory.view(), &page, no_words.data()).is_hidden);
    }
}

void test_second_window_is_judged_by_itself() {
    const hidden::Picture page = empty_page();
    hidden::Picture with_first = page;
    fill(with_first, {10, 10, 200, 60}, ink);
    GameMemory memory;
    memory.open({});
    hidden::Watch watch;
    watch.see(memory.view(), &page, no_words.data());
    const MessageWindow first{{2, 4, 252, 72}, whole, false};
    memory.open({first});
    int found = 0;
    for (int i = 0; i < 20; ++i) {
        found += watch.see(memory.view(), &with_first, no_words.data()).is_hidden;
    }
    CHECK(found == 0);
    memory.open({first, {question_box, whole, true}});
    for (int i = 0; i < 20; ++i) {
        found += watch.see(memory.view(), &with_first, no_words.data()).is_hidden;
    }
    CHECK(found == 1);
}

} // namespace

int main() {
    test_page_without_the_question_is_told_once();
    test_a_walking_unit_is_not_the_question();
    test_page_that_shows_the_question_is_right();
    test_room_without_the_words_is_told();
    test_a_message_that_was_there_first();
    test_words_get_time_to_be_written();
    test_a_window_gets_time_to_appear();
    test_nothing_is_told_without_a_page_of_ours();
    test_second_window_is_judged_by_itself();
    std::puts("dev_hidden_window: PASS");
    return 0;
}
