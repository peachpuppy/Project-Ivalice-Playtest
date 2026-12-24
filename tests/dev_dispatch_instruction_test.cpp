// The text of the first Dispatch's instructions fits into the bar below the board in every language.
#include "../runtime/dev_dispatch_instruction.hpp"

#include <cstdio>
#include <vector>

using namespace viewer_dispatch;

namespace {

constexpr uint32_t paper = 0x963c2c, ink = 0xffffff, bar_background = 0x123456;
constexpr int screen_width = 256, screen_height = 192;
constexpr int word_height = 10;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            std::printf("line %d: %s\n", __LINE__, #condition);             \
            return false;                                                   \
        }                                                                   \
    } while (false)

struct GameScreen {
    std::vector<uint32_t> pixels = std::vector<uint32_t>(screen_width * screen_height, 0x224422);

    void fill(Rect area, uint32_t colour) {
        for (int y = area.y; y < area.y + area.h; ++y) {
            for (int x = area.x; x < area.x + area.w; ++x) pixels[y * screen_width + x] = colour;
        }
    }

    // One block of ink for each word, as wide as `word_widths` says.
    void write_line(Rect window, int line, const std::vector<int>& word_widths) {
        int x = window.x + instruction_frame + 3;
        const int y = window.y + instruction_frame + line * instruction_line_height + 2;
        for (int width : word_widths) {
            fill({x, y, width, word_height}, ink);
            x += width + instruction_word_gap;
        }
    }
};

int ink_columns(const Canvas& canvas, int bar_line) {
    const int y = instruction_bar_y + bar_line * instruction_line_height + 2;
    int count = 0;
    for (int x = 0; x < viewer_clan::width; ++x) count += canvas[y * viewer_clan::width + x] == ink;
    return count;
}

int last_ink_column(const Canvas& canvas) {
    int last = -1;
    for (int y = 0; y < viewer_clan::height; ++y) {
        for (int x = 0; x < viewer_clan::width; ++x) {
            if (canvas[y * viewer_clan::width + x] == ink) last = std::max(last, x);
        }
    }
    return last;
}

Canvas empty_canvas() {
    return Canvas(static_cast<size_t>(viewer_clan::width) * viewer_clan::height, bar_background);
}

bool windows_of_every_language_are_known() {
    CHECK(is_instruction_window({8, 76, 240, 40}));    // English, choosing a leader
    CHECK(is_instruction_window({6, 76, 243, 40}));    // English, placing the party
    CHECK(is_instruction_window({20, 76, 216, 40}));   // French, choosing a leader
    CHECK(is_instruction_window({17, 68, 221, 56}));   // French, placing the party
    CHECK(is_instruction_window({12, 68, 231, 56}));   // Spanish, choosing a leader
    CHECK(is_instruction_window({5, 68, 246, 56}));    // Spanish, placing the party
    CHECK(is_instruction_window({82, 76, 92, 40}));    // English, "Dispatching party."
    CHECK(is_instruction_window({54, 76, 148, 40}));   // Spanish, the same message
    CHECK(is_instruction_window({19, 84, 217, 24}));   // French, the same message in one line
    CHECK(is_instruction_window({7, 68, 242, 56}));    // English, over the finished party
    CHECK(is_instruction_window({21, 76, 213, 40}));   // French, over the finished party
    CHECK(is_instruction_window({39, 68, 178, 56}));   // Spanish, over the finished party

    CHECK(!is_instruction_window({}));
    CHECK(!is_instruction_window({20, 92, 216, 8}));   // no line at all
    CHECK(!is_instruction_window({20, 60, 216, 72}));  // more lines than the game uses
    CHECK(!is_instruction_window({40, 76, 216, 40}));  // not in the middle
    CHECK(!is_instruction_window({20, 90, 216, 40}));
    CHECK(!is_instruction_window({20, 72, 216, 48}));  // no whole number of lines
    return true;
}

bool two_lines_keep_their_line_break() {
    const Rect window{20, 76, 216, 40};
    GameScreen screen;
    screen.fill(window, paper);
    screen.write_line(window, 0, {40, 50});
    screen.write_line(window, 1, {30});

    Canvas canvas = empty_canvas();
    Layout hits;
    CHECK(draw_instruction(canvas, hits, screen.pixels.data(), window, 328));
    CHECK(ink_columns(canvas, 0) == 90);
    CHECK(ink_columns(canvas, 1) == 30);
    return true;
}

bool a_single_line_stands_in_the_middle_of_the_bar() {
    const Rect window{19, 84, 217, 24};
    GameScreen screen;
    screen.fill(window, paper);
    screen.write_line(window, 0, {90, 100});

    Canvas canvas = empty_canvas();
    Layout hits;
    CHECK(draw_instruction(canvas, hits, screen.pixels.data(), window, 328));
    const int first_row = instruction_bar_y + instruction_line_height / 2 + 2;
    const auto is_ink = [&](int y) { return canvas[y * viewer_clan::width + instruction_bar_x + 3] == ink; };
    CHECK(!is_ink(first_row - 1) && is_ink(first_row));
    CHECK(is_ink(first_row + word_height - 1) && !is_ink(first_row + word_height));
    return true;
}

bool three_lines_are_wrapped_into_two() {
    const Rect window{17, 68, 221, 56};
    GameScreen screen;
    screen.fill(window, paper);
    screen.write_line(window, 0, {60, 60, 60});
    screen.write_line(window, 1, {100, 80});
    screen.write_line(window, 2, {90, 90});

    Canvas canvas = empty_canvas();
    Layout hits;
    CHECK(draw_instruction(canvas, hits, screen.pixels.data(), window, 372));
    CHECK(ink_columns(canvas, 0) == 60 + 60 + 60 + 100);
    CHECK(ink_columns(canvas, 1) == 80 + 90 + 90);
    CHECK(last_ink_column(canvas) < 372);

    // A touch on the text reaches the same word on the game's own screen.
    const int first_word_of_second_bar_line = instruction_bar_x + 3;
    const auto touched = viewer_clan::touch(hits, viewer_clan::width, viewer_clan::height,
                                            first_word_of_second_bar_line,
                                            instruction_bar_y + instruction_line_height + 4);
    CHECK(touched.x == window.x + instruction_frame + 3 + 100 + instruction_word_gap);
    CHECK(touched.y == screen_height + window.y + instruction_frame + instruction_line_height + 4);
    return true;
}

bool text_that_does_not_fit_is_refused() {
    const Rect window{6, 68, 243, 56};
    GameScreen screen;
    screen.fill(window, paper);
    for (int line = 0; line < 3; ++line) screen.write_line(window, line, {110, 110});

    Canvas canvas = empty_canvas();
    Layout hits;
    CHECK(!draw_instruction(canvas, hits, screen.pixels.data(), window, 328));
    return true;
}

bool an_empty_window_leaves_the_bar_empty() {
    const Rect window{17, 68, 221, 56};
    GameScreen screen;
    screen.fill(window, paper);

    Canvas canvas = empty_canvas();
    Layout hits;
    CHECK(draw_instruction(canvas, hits, screen.pixels.data(), window, 372));
    CHECK(canvas == empty_canvas());
    return true;
}

}  // namespace

int main() {
    const bool passed = windows_of_every_language_are_known() && two_lines_keep_their_line_break() &&
                        a_single_line_stands_in_the_middle_of_the_bar() &&
                        three_lines_are_wrapped_into_two() && text_that_does_not_fit_is_refused() &&
                        an_empty_window_leaves_the_bar_empty();
    std::puts(passed ? "dev_dispatch_instruction: PASS" : "dev_dispatch_instruction: FAIL");
    return passed ? 0 : 1;
}
