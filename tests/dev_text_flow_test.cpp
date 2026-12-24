// A DS text in lines of another width: whole words, no short rests, paragraphs stay apart. Authored pixels only.
#include "dev_text_flow.hpp"

#include <cstdio>
#include <vector>

namespace flow = viewer_text_flow;

namespace {

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

constexpr uint32_t letter = 0xcfe7df;
constexpr int line_step = 13;
constexpr int first_x = 4;
constexpr int first_y = 135;
constexpr int panel_width = 246;
constexpr int indent = 2; // the DS leaves these columns free before a line

// A text of these word widths on each DS line, three empty columns apart, in lines `width` wide.
// A last word of `dot` ends with a full stop.
constexpr int dot = 3;
std::vector<flow::Piece> flow_text(const std::vector<std::vector<int>>& words_of_lines, int width,
                                   int text_line = flow::lines_as_on_ds, int most_lines = 1000) {
    std::vector<uint32_t> screen(256 * 192, 0);
    std::vector<flow::Rect> lines;
    int y = first_y;
    for (const std::vector<int>& words : words_of_lines) {
        int x = first_x + indent;
        for (const int word_width : words) {
            for (int column = 0; column < word_width; ++column) {
                screen[static_cast<size_t>((y + 3) * 256 + x + column)] = word_width == dot ? 0 : letter;
                for (int row = 10; word_width == dot && row < 13; ++row) {
                    screen[static_cast<size_t>((y + row) * 256 + x + column)] = letter;
                }
            }
            x += word_width + flow::word_gap;
        }
        lines.push_back({first_x, y, panel_width, line_step});
        y += line_step;
    }
    const auto is_letter = [](uint32_t pixel) { return pixel == letter; };
    return flow::flow_within(screen.data(), lines, width, text_line, most_lines, is_letter);
}

// Two full DS lines are broken anew as one text: the rest of the first stands before the words of the second.
void test_a_paragraph_goes_on_behind_a_rest() {
    const auto pieces = flow_text({{100, 90, 40}, {60, 50}}, 200);
    CHECK(pieces.size() == 3 && flow::line_count(pieces) == 2);
    CHECK(pieces[0].source.w == 100 + 3 + 90 && pieces[0].line == 0 && pieces[0].x == indent);
    CHECK(pieces[1].source.w == 40 && pieces[1].line == 1 && pieces[1].x == indent && pieces[1].ds_line == 0);
    CHECK(pieces[2].source.w == 60 + 3 + 50 && pieces[2].line == 1 && pieces[2].x == indent + 40 + 3);
    CHECK(pieces[2].ds_line == 1);
}

// A DS line that ends although the next word had room is the end of a paragraph ("Immune: Most debuffs").
void test_a_paragraph_begins_on_its_own_line() {
    const auto pieces = flow_text({{50, 40}, {60, 50}}, 240);
    CHECK(pieces.size() == 2 && pieces[1].line == 1 && pieces[1].x == indent);
}

// "This short spear can be swung much as one would / swing a sword.": the DS line ends although "swing" had room. The
// word that has no room here must not stand alone.
void test_a_line_of_the_text_ends_inside_a_sentence() {
    const std::vector<std::vector<int>> short_spear = {{60}, {180, 30}, {23, 42}};
    const auto pieces = flow_text(short_spear, 200, flow::first_text_line(false));
    CHECK(flow::line_count(pieces) == 3 && pieces.size() == 4);
    CHECK(pieces[2].source.w == 30 && pieces[2].line == 2 && pieces[3].line == 2 && pieces[3].x == indent + 30 + 3);
}
void test_a_full_stop_ends_a_paragraph() {
    const auto pieces = flow_text({{60}, {100, dot}, {50}}, 200, flow::first_text_line(false));
    CHECK(pieces.size() == 3 && pieces[1].line == 1 && pieces[2].line == 2);
}
void test_the_line_about_an_effect_stays_alone() {
    const auto pieces = flow_text({{60}, {80}, {50}}, 200, flow::first_text_line(true));
    CHECK(pieces.size() == 3 && pieces[1].line == 1 && pieces[2].line == 2);
}

void test_lines_that_fit_stay_as_they_are() {
    const auto pieces = flow_text({{100, 90, 40}, {60}}, panel_width);
    CHECK(pieces.size() == 2 && pieces[0].source.w == 236 && pieces[1].line == 1);
}

// A line about an effect and two sentences, each with one word left over.
void test_a_text_that_is_too_long_gives_up_its_paragraphs() {
    const std::vector<std::vector<int>> text{{60}, {100, 60, 50, dot}, {15, 90, 80, 40, dot}};
    const int text_line = flow::first_text_line(true) - 1;
    CHECK(flow::line_count(flow_text(text, 200, text_line)) == 5);
    CHECK(flow::line_count(flow_text(text, 200, text_line, 5)) == 5);
    const auto pieces = flow_text(text, 200, text_line, 4);
    CHECK(flow::line_count(pieces) == 4);
    CHECK(pieces[0].source.w == 60 && pieces[1].line == 1); // the effect stays alone
    int columns = 0;
    for (const auto& piece : pieces) {
        columns += piece.source.w;
    }
    const int inner_gaps = 5 * flow::word_gap; // between words that stayed together
    CHECK(columns == 60 + 100 + 60 + 50 + dot + 15 + 90 + 80 + 40 + dot + inner_gaps);
    CHECK(flow::line_count(flow_text({{60}, {100, 60, 50, dot}}, 200, text_line, 4)) == 3);
}

void test_no_text_has_no_lines() {
    CHECK(flow::line_count(flow_text({}, 200)) == 0);
    CHECK(flow::line_count(flow_text({{}, {}}, 200)) == 0);
}

} // namespace

int main() {
    test_a_paragraph_goes_on_behind_a_rest();
    test_a_paragraph_begins_on_its_own_line();
    test_a_line_of_the_text_ends_inside_a_sentence();
    test_a_full_stop_ends_a_paragraph();
    test_the_line_about_an_effect_stays_alone();
    test_lines_that_fit_stay_as_they_are();
    test_a_text_that_is_too_long_gives_up_its_paragraphs();
    test_no_text_has_no_lines();
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_text_flow: PASS");
    return 0;
}
