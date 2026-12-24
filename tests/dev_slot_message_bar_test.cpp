// The text bar of the Save and Load pages grows and shrinks with the game's message window
// (dev_slot_message_bar.hpp, dev_message_windows.hpp). The window sizes are the game's own; every picture is authored.
#include "dev_slot_message_bar.hpp"
#include "slot_page_memory.hpp"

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

namespace bar = viewer_slot_message_bar;
namespace windows = viewer_message_windows;
using viewer_clan::Rect;
using viewer_system_slots::Canvas;
using viewer_system_slots::Stage;
using TransitionPage = viewer_system_transition::Page;
using windows::MessageWindow;

constexpr int whole = viewer_prompt::full;
constexpr uint32_t paper = 0xe8cc90;
constexpr uint32_t button_face = 0xe7a634;

// "The Slot 2 data is corrupted. Unable to load data. Please save new data to this slot."
constexpr Rect damaged_slot_window{47, 64, 162, 56};
// "Select a slot to save Game Complete data."
constexpr Rect one_line_window{29, 64, 197, 24};
// "If you return to the title screen without saving, ..." with two answers.
constexpr Rect long_question_window{14, 64, 227, 72};

bool is_same(const Rect& a, const Rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }

Canvas page_with_back_button() {
    Canvas canvas(static_cast<size_t>(viewer_clan::width) * viewer_clan::height, paper);
    const Rect& button = bar::back_button;
    for (int row = 0; row < button.h; ++row) {
        const int inset = viewer_system_slots::back_button_inset[row];
        const uint32_t colour = row == 0 ? bar::back_button_outline : button_face;
        viewer_clan::band(canvas, button.x + inset, button.y + row, button.w - 2 * inset, 1, colour);
    }
    return canvas;
}

uint32_t pixel(const Canvas& canvas, int x, int y) {
    return canvas[static_cast<size_t>(y) * viewer_clan::width + x];
}

// Our page as it is while the game's window stands in memory like this, and no words were drawn.
viewer_system_slots::State page_with_window(const MessageWindow& window) {
    SlotPageMemory memory;
    memory.open({window});
    viewer_system_slots::State slots;
    slots.page = viewer_system_slots::Page::save;
    slots.stage = Stage::message;
    slots.visible = true;
    slots.memory.step(viewer_slot_pages::read_page(memory.view()));
    return slots;
}

void test_windows_are_read_from_the_games_list() {
    GameMemory memory;
    CHECK(windows::read_message_windows({nullptr}).empty());
    CHECK(windows::read_message_windows(memory.view()).empty());

    memory.open({{damaged_slot_window, 1536, false}, {long_question_window, whole, true}});
    const auto found = windows::read_message_windows(memory.view());
    CHECK(found.size() == 2);
    CHECK(is_same(found[0].box, damaged_slot_window) && found[0].size == 1536 && !found[0].has_answers);
    CHECK(is_same(found[1].box, long_question_window) && found[1].size == whole && found[1].has_answers);

    // A closed window stays in the list for a moment.
    memory.open({{damaged_slot_window, 0, false}});
    CHECK(windows::read_message_windows(memory.view()).empty());

    // The second window does not point back to the first: the game is just changing the list.
    memory.open({{damaged_slot_window, whole, false}, {one_line_window, whole, false}});
    memory.write(GameMemory::address(1), 0x02009000);
    CHECK(windows::read_message_windows(memory.view()).empty());
}

void test_only_long_messages_and_questions_need_the_tall_bar() {
    CHECK(bar::needs_tall_bar({damaged_slot_window, whole, false}));
    CHECK(!bar::needs_tall_bar({one_line_window, whole, false}));
    CHECK(bar::needs_tall_bar({long_question_window, whole, true}));

    constexpr Rect overwrite_in_english{65, 64, 125, 56};
    constexpr Rect overwrite_in_french{54, 64, 148, 72};
    constexpr Rect return_to_title_in_spanish{20, 64, 218, 88};
    CHECK(!bar::needs_tall_bar({overwrite_in_english, whole, true}));
    CHECK(!bar::needs_tall_bar({overwrite_in_french, whole, true}));
    CHECK(bar::needs_tall_bar({return_to_title_in_spanish, whole, true}));
}

void test_bar_changes_in_the_games_steps() {
    Rect before = bar::growing_bar({damaged_slot_window, 0, false});
    CHECK(is_same(before, bar::low_bar));
    for (int size = viewer_prompt::step; size < whole; size += viewer_prompt::step) {
        const Rect now = bar::growing_bar({damaged_slot_window, size, false});
        CHECK(now.h > before.h && now.h - before.h <= 6);
        CHECK(now.y <= before.y && now.y + now.h > before.y + before.h);
        CHECK(now.x == before.x && now.w == before.w);
        before = now;
    }
    // The finished bar of a message is two rows taller than the inside of its window, which starts two rows further in.
    CHECK(is_same(bar::growing_bar({damaged_slot_window, whole, false}), {15, 137, 354, 54}));
    CHECK(is_same(bar::growing_bar({long_question_window, whole, true}), {15, 137, 354, 54}));
}

void test_bright_bar_of_a_dark_page_comes_out_of_the_middle() {
    const Rect half = bar::growing_lit_bar({one_line_window, whole / 2, false});
    CHECK(is_same(half, {104, 149, 176, 14}));
    CHECK(is_same(bar::growing_lit_bar({one_line_window, whole, false}), bar::lit_low_bar));
}

void test_bar_grows_and_leaves_the_back_button() {
    const Canvas page = page_with_back_button();
    const MessageWindow growing{damaged_slot_window, 3072, false};
    Canvas canvas = page;
    bar::draw(page_with_window(growing), TransitionPage::slots, canvas);
    const Rect grown = bar::growing_bar(growing);
    CHECK(pixel(canvas, 100, grown.y) == bar::save_bar_colour);
    CHECK(pixel(canvas, 100, grown.y - 1) == paper);
    CHECK(pixel(canvas, 100, grown.y + grown.h - 1) == bar::save_bar_colour);
    CHECK(pixel(canvas, 100, grown.y + grown.h) == paper);
    CHECK(pixel(canvas, 350, 174) == bar::back_button_outline);
    CHECK(pixel(canvas, 350, 180) == button_face);
    CHECK(pixel(canvas, bar::back_button.x, 174) == bar::save_bar_colour); // beside its round corner

    canvas = page;
    bar::draw(page_with_window({damaged_slot_window, whole, false}), TransitionPage::slots, canvas);
    CHECK(pixel(canvas, 100, 137) == bar::save_bar_colour);
}

void test_finished_bars_are_left_alone() {
    const Canvas page = page_with_back_button();
    const MessageWindow message{damaged_slot_window, whole, false};
    Canvas canvas = page;
    viewer_system_slots::State slots = page_with_window(message);
    slots.dialog = {49, 66, 158, 52};
    bar::draw(slots, TransitionPage::slots, canvas);
    CHECK(canvas == page);

    // A question that has its words, a page kept from the picture before, another page, no window.
    viewer_system_slots::State question = page_with_window({long_question_window, whole, true});
    question.stage = Stage::confirm;
    bar::draw(question, TransitionPage::slots, canvas);
    bar::draw(page_with_window(message), TransitionPage::cover, canvas);
    bar::draw(page_with_window(message), TransitionPage::menu, canvas);
    bar::draw(page_with_window({}), TransitionPage::slots, canvas);
    CHECK(canvas == page);
}

} // namespace

int main() {
    test_windows_are_read_from_the_games_list();
    test_only_long_messages_and_questions_need_the_tall_bar();
    test_bar_changes_in_the_games_steps();
    test_bright_bar_of_a_dark_page_comes_out_of_the_middle();
    test_bar_grows_and_leaves_the_back_button();
    test_finished_bars_are_left_alone();
    std::puts("slot message bar ok");
}
