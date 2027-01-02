// The check for missing words (tools/word_check): it reads letters by their exact shapes on any ground, also in an
// enlarged picture, and a word counts as missing only when it stays away from the 16:9 picture. All letters here are
// made up.
#include "fonts.hpp"
#include "lettering.hpp"
#include <cstdio>
#include <source_location>

using namespace word_check;

namespace {
int failures = 0;

// Not assert(): a release build leaves that out.
void check(bool is_right, std::source_location place = std::source_location::current()) {
    if (is_right) return;
    std::printf("line %u is wrong: %s\n", static_cast<unsigned>(place.line()), place.function_name());
    ++failures;
}

const char* const made_up_letters =
    "name plain\n"
    "space 3\n"
    "letter H 5 0\n#..#\n#..#\n####\n#..#\n#..#\n"
    "letter e 5 0\n....\n.##.\n####\n#...\n.##.\n"
    "letter l 3 0\n.#\n.#\n.#\n.#\n.#\n"
    "letter p 5 0\n....\n###.\n#..#\n###.\n#...\n"
    "letter 4 5 0\n#..#\n#..#\n####\n...#\n...#\n"
    "letter É 5 0\n.##.\n####\n###.\n#...\n####\n";

struct Canvas {
    int width, height;
    std::vector<uint32_t> pixels;
    Canvas(int w, int h) : width(w), height(h), pixels(static_cast<size_t>(w) * h) {
        for (int y = 0; y < h; ++y) { // a restless ground, as under the letters on a battle map
            for (int x = 0; x < w; ++x) at(x, y) = static_cast<uint32_t>(0x304050 + (x * 7 + y * 13) % 5 * 0x010203);
        }
    }
    uint32_t& at(int x, int y) { return pixels[static_cast<size_t>(y) * width + x]; }
    Picture picture() const { return {pixels.data(), width, height}; }
};

void write(Canvas& canvas, const Font& font, int x, int y, const std::string& text, uint32_t colour) {
    for (const std::string& letter : split_letters(text)) {
        if (letter == " ") x += font.space;
        for (const Letter& shape : font.letters) {
            if (shape.text != letter) continue;
            for (const Cell& cell : shape.ink) {
                canvas.at(x + shape.first_x + cell.x, y + shape.first_y + cell.y) = colour;
            }
            x += shape.advance;
        }
    }
}
Canvas enlarged(const Canvas& small, double scale) {
    Canvas big(static_cast<int>(small.width * scale), static_cast<int>(small.height * scale));
    for (int y = 0; y < big.height; ++y) {
        for (int x = 0; x < big.width; ++x) {
            big.at(x, y) = small.pixels[static_cast<size_t>(y / scale) * small.width + static_cast<size_t>(x / scale)];
        }
    }
    return big;
}
bool reads(const Reader& reader, const Canvas& canvas, double scale, const std::string& text) {
    for (const Line& line : reader.read(canvas.picture(), scale)) {
        if (line.text == text) return true;
    }
    return false;
}

void letters_are_read_on_any_ground_and_at_any_size() {
    const std::vector<Font> fonts = fonts_from_text(made_up_letters);
    const Reader reader(fonts);
    Canvas canvas(80, 30);
    write(canvas, fonts[0], 10, 8, "Help 44", 0xffffff);
    check(reads(reader, canvas, 1, "Help 44"));
    for (const double scale : {2.0, 3.0, 3.375, 3.75}) check(reads(reader, enlarged(canvas, scale), scale, "Help 44"));
}
void a_covered_letter_is_not_read() {
    const std::vector<Font> fonts = fonts_from_text(made_up_letters);
    const Reader reader(fonts);
    Canvas canvas(80, 30);
    write(canvas, fonts[0], 10, 8, "Help", 0xffffff);
    for (int y = 0; y < 30; ++y) {
        for (int x = 0; x < 14; ++x) canvas.at(x, y) = 0x123456; // a panel over the first letter
    }
    check(!reads(reader, canvas, 1, "Help"));
    check(reads(reader, canvas, 1, "elp"));
}
void a_letter_that_two_fonts_share_does_not_break_a_word() {
    std::vector<Font> fonts = fonts_from_text("name other\nspace 3\nletter H 5 0\n#..#\n#..#\n####\n#..#\n#..#\n");
    fonts.push_back(fonts_from_text(made_up_letters)[0]);
    const Reader reader(fonts);
    Canvas canvas(80, 30);
    write(canvas, fonts[1], 10, 8, "Help HH", 0xffffff);
    check(reads(reader, canvas, 1, "Help HH"));
    check(reader.read(canvas.picture(), 1).size() == 1); // not once more in the other font
}
Line line_of(const std::string& text) {
    Line line;
    line.text = text;
    line.left_of.assign(text.size(), 0);
    return line;
}
void words_compare_without_accents_capitals_and_marks() {
    const std::vector<Word> words = words_of(line_of("ÉPÉE d'Or 25/139"));
    check(words.size() == 4);
    if (words.size() != 4) return;
    check(words[0].key == "epee" && words[1].key == "dor" && words[2].key == "25" && words[3].key == "l39");
    check(words[0].line == "ÉPÉE d'Or 25/139");
    check(words_of(line_of("A - b")).empty()); // single letters are often a part of a picture
}
void a_short_word_beside_a_long_one_is_not_looked_for() {
    const std::vector<Word> words = words_to_find(line_of("Robe de lin 12"));
    check(words.size() == 2 && words[0].key == "robe" && words[1].key == "l2"); // numbers always count
    check(words_to_find(line_of("Rod MP")).size() == 2);
}
WideWords wide(const std::string& text) {
    WideWords words;
    words.add(line_of(text));
    return words;
}
Word word_at(const std::string& key, int x, int right) {
    Word word;
    word.key = key;
    word.x = x;
    word.right = right;
    return word;
}
void a_word_is_found_in_spite_of_small_reading_errors() {
    check(wide("A small village").has(word_at("small", 40, 70)));
    check(wide("A small vill ge").has(word_at("vlllage", 40, 70)));  // one letter not read
    check(!wide("A small village").has(word_at("slow", 40, 70)));
    check(!wide("HP 25/139").has(word_at("24", 40, 50)));            // numbers must be right
    check(wide("HP 25/139").has(word_at("39", 40, 50)));              // a long number read in two parts
    check(wide("Main Menu").has(word_at("mal", 242, 256)));          // cut by the edge of the DS screen
    check(!wide("Main Menu").has(word_at("mal", 100, 114)));
}
void only_a_word_that_stays_away_is_missing() {
    Tracker tracker(60, 40);
    std::vector<Word> ds[2] = {{word_at("help", 40, 60), word_at("slow", 70, 90)}, {}};
    check(tracker.look(100, ds, wide("Help")).empty());
    check(tracker.look(130, ds, wide("Help")).empty());
    const std::vector<Finding> found = tracker.look(160, ds, wide("Help"));
    check(found.size() == 1 && found[0].word.key == "slow" && found[0].first == 100);
    check(tracker.look(190, ds, wide("Help")).empty()); // told once
    tracker.look(220, ds, wide("Help Slow"));            // now it is there
    check(tracker.finished.size() == 1 && tracker.finished[0].last == 190);
}
void the_place_of_a_missing_word_is_its_last_one() {
    Tracker tracker(60, 40);
    std::vector<Word> outside[2] = {{word_at("slow", 200, 220)}, {}}, inside[2] = {{word_at("slow", 70, 90)}, {}};
    tracker.look(100, outside, wide("Help")); // the list still slides in
    const std::vector<Finding> found = tracker.look(160, inside, wide("Help"));
    check(found.size() == 1 && found[0].word.x == 70 && found[0].first == 100);
}
void missing_words_belong_to_their_screen_and_line() {
    Tracker tracker(60, 40);
    Word goal = word_at("foes", 77, 97);
    goal.line = "Find the foes.";
    Word note = goal;
    note.line = "Magic slows foes.";
    std::vector<Word> ds[2] = {{goal}, {}};
    check(tracker.look(100, ds, {}).empty());
    const auto first = tracker.look(160, ds, {});
    check(first.size() == 1 && first[0].screen == 0);
    check(tracker.is_missing(0, goal));
    check(!tracker.is_missing(1, goal) && !tracker.is_missing(0, note));
    ds[0] = {note};
    ds[1] = {goal};
    check(tracker.look(180, ds, {}).empty());
    check(tracker.look(210, ds, {}).empty());
    check(tracker.finished.size() == 1 && tracker.finished[0].last == 160 &&
          tracker.finished[0].screen == 0 && tracker.finished[0].word.line == goal.line);
    const auto next = tracker.look(240, ds, {});
    check(next.size() == 2 && next[0].first == 180 && next[1].first == 180);
    tracker.look(260, ds, wide("Foes"));
    check(tracker.finished.size() == 3);
}
void a_word_that_comes_late_is_not_missing() {
    Tracker tracker(60, 40);
    std::vector<Word> ds[2] = {{}, {word_at("slow", 70, 90)}};
    check(tracker.look(100, ds, wide("")).empty());
    check(tracker.look(150, ds, wide("Slow")).empty());
    check(tracker.look(170, ds, wide("")).empty());
    check(tracker.look(220, ds, wide("Slow")).empty());
    tracker.finish();
    check(tracker.finished.empty());
}
void a_heading_without_a_font_is_found_by_its_shapes() {
    const std::vector<Font> fonts = fonts_from_text(made_up_letters);
    Canvas ds(80, 30), wide(80, 30);
    for (uint32_t& pixel : ds.pixels) pixel = 0x101010; // lettering has an outline of one colour
    write(ds, fonts[0], 10, 8, "HHÉ4H", 0x40ff40);
    write(wide, fonts[0], 30, 12, "4HÉ", 0xff4040);
    const Canvas large = enlarged(wide, 3.2), nothing = enlarged(Canvas(80, 30), 3.2);
    ShapeFinder finder;
    const std::vector<std::vector<Shape>> rows = rows_of_shapes(finder.find(ds.picture(), {}));
    check(rows.size() == 1 && rows[0].size() == 5);
    if (rows.empty()) return;
    const std::vector<double> scales{3, 3.2};
    check(LetteringSearch(large.picture(), scales).has(rows[0]));
    check(!LetteringSearch(nothing.picture(), scales).has(rows[0]));
}
} // namespace

int main() {
    letters_are_read_on_any_ground_and_at_any_size();
    a_covered_letter_is_not_read();
    a_letter_that_two_fonts_share_does_not_break_a_word();
    words_compare_without_accents_capitals_and_marks();
    a_short_word_beside_a_long_one_is_not_looked_for();
    a_word_is_found_in_spite_of_small_reading_errors();
    only_a_word_that_stays_away_is_missing();
    the_place_of_a_missing_word_is_its_last_one();
    missing_words_belong_to_their_screen_and_line();
    a_word_that_comes_late_is_not_missing();
    a_heading_without_a_font_is_found_by_its_shapes();
    if (failures) return 1;
    std::puts("word check: ok");
}
