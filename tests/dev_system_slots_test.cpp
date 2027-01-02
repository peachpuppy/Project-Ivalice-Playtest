// Our Save and Load page (dev_system_slots.hpp) and how it fades and waits (dev_system_transition.hpp). What the page is
// doing comes from authored game memory; every picture is authored as well and holds only what the page copies.
#include "dev_system_transition.hpp"
#include "slot_page_memory.hpp"

#include <algorithm>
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

namespace slots = viewer_system_slots;
namespace transition = viewer_system_transition;
using slots::Canvas;
using slots::Stage;
using viewer_clan::Layout;
using viewer_clan::Rect;
using Kind = viewer_slot_pages::Kind;
using TransitionPage = transition::Page;

constexpr int width = viewer_clan::width;
constexpr int whole = viewer_prompt::full;
constexpr int ds_width = 256;
constexpr int ds_height = 192;
constexpr int wide_width = 342;
constexpr int wide_margin = (wide_width - ds_width) / 2;

constexpr uint32_t box_colour = 0x963c2c;
constexpr uint32_t letter = 0xdfd7cf;

constexpr uint32_t answerable = windows::phase_question;
constexpr uint32_t closing = windows::phase_question_closing;
constexpr uint32_t standing = 2;

// "Overwrite data in Slot 2?" in English; the same question of Load with two lines; "Saving data" in French.
constexpr Rect short_question{63, 64, 125, 56};
constexpr Rect two_line_question{63, 64, 107, 72};
constexpr Rect saving_message{46, 64, 164, 56};

// The DS picture and the 16:9 picture around it.
struct Screens {
    Canvas lower = Canvas(static_cast<size_t>(ds_width) * ds_height, 0x558e86);
    Canvas wide = Canvas(static_cast<size_t>(wide_width) * ds_height, 0);

    void set(int x, int y, uint32_t colour) {
        lower[static_cast<size_t>(y) * ds_width + x] = colour;
        wide[static_cast<size_t>(y) * wide_width + wide_margin + x] = colour;
    }

    void fill(const Rect& place, uint32_t colour) {
        for (int y = place.y; y < place.y + place.h; ++y) {
            for (int x = place.x; x < place.x + place.w; ++x) {
                set(x, y, colour);
            }
        }
    }
};

// The game's page and ours, one picture after the other.
struct Viewer {
    SlotPageMemory memory;
    Screens screens;
    slots::State state;
    transition::State motion;
    Canvas canvas;
    Layout hits;

    explicit Viewer(Kind kind = Kind::save, int chosen = 0) : memory(kind, chosen) {}

    // Memory is one picture ahead of the screens, so what it says now counts from the second reading on.
    void read() {
        for (int picture = 0; picture < 2; ++picture) {
            slots::update(state, screens.lower.data(), screens.wide.data(), wide_width, memory.view());
        }
    }

    void compose() {
        slots::compose(state, nullptr, screens.lower.data(), canvas, nullptr, {}, hits, screens.wide.data(), wide_width);
    }

    TransitionPage present() {
        read();
        if (slots::active(state)) {
            compose();
        }
        const TransitionPage settled = slots::active(state) ? TransitionPage::slots : TransitionPage::none;
        const uint32_t* lower = screens.lower.data();
        return transition::step(motion, settled, lower, lower, screens.wide.data(), wide_width, canvas, hits, {}, nullptr,
                                {}, state, memory.view());
    }

    uint32_t at(int x, int y) const { return canvas[static_cast<size_t>(y) * width + x]; }
};

void test_the_game_chooses_the_slot() {
    Viewer viewer;
    for (const int slot : {0, 1, 0}) {
        viewer.memory.choose(slot);
        viewer.read();
        CHECK(slots::active(viewer.state) && viewer.state.selected == slot && viewer.state.stage == Stage::pick);
    }
    // The cards stand side by side, the game's slots one above the other.
    CHECK(slots::directions(viewer.state, DEV_BUTTON_RIGHT | DEV_BUTTON_B) == (DEV_BUTTON_DOWN | DEV_BUTTON_B));
    CHECK(slots::directions(viewer.state, DEV_BUTTON_LEFT | DEV_BUTTON_A) == (DEV_BUTTON_UP | DEV_BUTTON_A));

    viewer.memory.leave();
    viewer.read();
    CHECK(!slots::active(viewer.state));
    CHECK(slots::directions(viewer.state, DEV_BUTTON_RIGHT) == DEV_BUTTON_RIGHT);
}

// The screens show the slot page while memory already has the next one, and the other way round.
void test_the_page_follows_the_screens_and_not_memory() {
    Viewer viewer;
    viewer.read();
    viewer.memory.choose(1);
    const auto update_once = [&] {
        slots::update(viewer.state, viewer.screens.lower.data(), viewer.screens.wide.data(), wide_width,
                      viewer.memory.view());
    };
    update_once();
    CHECK(viewer.state.selected == 0);
    update_once();
    CHECK(viewer.state.selected == 1);
}

void test_the_instruction_strip_is_no_second_header() {
    Viewer viewer;
    viewer.screens.set(0, 8, 0x964534);
    viewer.read();
    viewer.compose();
    CHECK(viewer.at(width / 2, 9) == 0xae7d3c);
}

// The game marks the chosen answer with two orange colours. Only our Save page keeps them.
void test_answers_of_a_question() {
    for (const Kind kind : {Kind::save, Kind::load}) {
        for (const int chosen_answer : {0, 1}) {
            Viewer viewer(kind, 1);
            viewer.read();
            viewer.memory.open({{short_question, whole, true, answerable}});
            viewer.screens.fill(slots::inside_of(short_question), box_colour);
            for (const int row : {0, 1}) {
                const bool is_chosen = row == chosen_answer;
                viewer.screens.set(80, 84 + 16 * row, is_chosen ? 0xff4d0c : 0x3c1c1c);
                viewer.screens.set(81, 84 + 16 * row, is_chosen ? 0xffcf6d : letter);
            }
            viewer.read();
            CHECK(viewer.state.stage == Stage::confirm && viewer.state.selected == 1);
            CHECK(slots::directions(viewer.state, DEV_BUTTON_B) == DEV_BUTTON_B);
            viewer.compose();
            for (const int row : {0, 1}) {
                const bool is_orange = kind == Kind::save && row == chosen_answer;
                const int x = row ? 307 : 173;
                CHECK(viewer.at(x, 149) == (is_orange ? 0xff4d0cu : 0x3c1c1cu));
                CHECK(viewer.at(x + 1, 149) == (is_orange ? 0xffcf6du : letter));
            }
        }
    }
}

// Two lines in another language go on one line of our bar; the answers stand one row lower in the game's box.
void test_question_of_two_lines() {
    Viewer viewer(Kind::load, 1);
    viewer.read();
    viewer.memory.open({{two_line_question, whole, true, answerable}});
    viewer.screens.fill(slots::inside_of(two_line_question), box_colour);
    viewer.screens.fill({68, 75, 86, 1}, letter);
    viewer.screens.fill({69, 91, 63, 1}, 0xe0e0e0);
    viewer.screens.set(80, 105, 0x112233);
    viewer.screens.set(80, 121, 0x445566);
    viewer.read();
    CHECK(viewer.state.stage == Stage::confirm && viewer.state.dialog.h == 68);
    viewer.compose();
    CHECK(viewer.at(22, 155) == letter && viewer.at(107, 155) == letter && viewer.at(108, 155) != letter);
    CHECK(viewer.at(112, 155) == 0xe0e0e0 && viewer.at(174, 155) == 0xe0e0e0 && viewer.at(175, 155) != 0xe0e0e0);

    constexpr int answers[] = {184, 289};
    CHECK(viewer.at(answers[0] + 18, 154) == 0x112233 && viewer.at(answers[1] + 18, 154) == 0x445566);
    for (const int row : {0, 1}) {
        const auto touched = viewer_clan::touch(viewer.hits, width, viewer_clan::height, answers[row] + 30, 155);
        CHECK(touched.y >= 192 + 100 + 16 * row && touched.y < 192 + 114 + 16 * row);
    }
    CHECK(viewer_clan::touch(viewer.hits, width, viewer_clan::height, 170, 155).x < 0);
}

// "Saving data" with three lines is as high as a question. Memory knows that it has no answers.
void test_message_of_three_lines() {
    Viewer viewer;
    viewer.read();
    viewer.memory.open({{saving_message, whole, false, standing}});
    viewer.screens.fill(slots::inside_of(saving_message), box_colour);
    for (int line = 0; line < 3; ++line) {
        viewer.screens.set(58, 75 + 16 * line, 0x123450u + static_cast<uint32_t>(line));
    }
    viewer.read();
    CHECK(viewer.state.stage == Stage::message && viewer.state.wide_message && viewer.state.dialog.h == 52);
    viewer.compose();
    for (int line = 0; line < 3; ++line) {
        CHECK(viewer.at(122, 146 + 16 * line) == 0x123450u + static_cast<uint32_t>(line));
    }
    CHECK(viewer.hits.pieces.empty());
}

// No message of the game has more than four lines. For a taller one our page has no room, and the game's own picture shows.
void test_message_that_is_too_tall() {
    for (const auto& [rows, has_room] : {std::pair{72, true}, {81, true}, {82, false}, {150, false}}) {
        Viewer viewer;
        viewer.read();
        viewer.memory.open({{{saving_message.x, 20, saving_message.w, rows}, whole, false, standing}});
        viewer.read();
        CHECK(viewer.state.visible == has_room);
    }
}

// While a box moves, the page stays and its bar has no words. No picture shows the game's own page.
void test_no_picture_without_our_page() {
    for (const bool has_answers : {false, true}) {
        Viewer viewer;
        CHECK(viewer.present() == TransitionPage::slots);
        const uint32_t closing_phase = has_answers ? closing : standing;
        const windows::MessageWindow steps[] = {
            {saving_message, 768, has_answers, 0},   {saving_message, whole, has_answers, 0},
            {saving_message, whole, has_answers, 1}, {saving_message, 3328, has_answers, closing_phase},
            {saving_message, 256, has_answers, closing_phase},
        };
        for (const auto& step : steps) {
            viewer.memory.open({step});
            CHECK(viewer.present() == TransitionPage::slots && viewer.state.stage == Stage::message);
            const bool has_words = !has_answers && step.shows_words();
            CHECK((viewer.state.dialog.w > 0) == has_words);
        }
        viewer.memory.open({});
        CHECK(viewer.present() == TransitionPage::slots && viewer.state.stage == Stage::pick);
    }
}

// After the answer the game takes its pointer away, some pictures before the question goes. Ours keeps it, and no touch
// reaches the game in between.
void test_question_keeps_its_pointer_until_it_goes() {
    Viewer viewer;
    viewer.present();
    viewer.memory.open({{short_question, whole, true, answerable}});
    viewer.screens.fill(slots::inside_of(short_question), box_colour);
    viewer.screens.set(68, 90, 0xffcf55);
    CHECK(viewer.present() == TransitionPage::slots && !viewer.hits.pieces.empty());
    const Canvas asked = viewer.canvas;

    viewer.memory.open({{short_question, whole, true, closing}});
    viewer.screens.set(68, 90, box_colour);
    CHECK(viewer.present() == TransitionPage::cover);
    CHECK(viewer.canvas == asked && viewer.hits.pieces.empty());
}

// The page fades with the game from its first picture, without having been seen before.
void test_fading_page() {
    for (const Kind kind : {Kind::save, Kind::load}) {
        Viewer viewer(kind, 1);
        viewer.memory.set_games(true, false);
        viewer.memory.set_light(0);
        CHECK(viewer.present() == TransitionPage::none);

        viewer.memory.set_light(viewer_slot_pages::full_light);
        viewer.present();
        const Canvas bright = viewer.canvas;
        constexpr int half_light = 8;
        viewer.memory.set_light(half_light);
        for (uint32_t& pixel : viewer.screens.lower) {
            pixel = transition::shade(pixel, half_light);
        }
        viewer.motion = {};
        CHECK(viewer.present() == TransitionPage::cover && viewer.hits.pieces.empty());
        // The edge of the chosen slot and the ground of the empty one, in the same places.
        for (const auto [x, y] : {std::pair{196, 90}, std::pair{198, 90}, std::pair{16, 90}}) {
            CHECK(viewer.at(x, y) == transition::shade(bright[static_cast<size_t>(y) * width + x], half_light));
        }
    }
}

// The B button in a real fade of Save and of Load: three of its colours in the game's 16:9 picture, measured at every
// light. Our page shows the same button in its own place.
void test_back_button_fades_with_the_page() {
    struct Measured {
        uint32_t outline, rim, face;
    };
    constexpr Measured at_light[] = {
        {0x080400, 0x100c04, 0x100c04}, {0x0c0400, 0x20180c, 0x1c1408}, {0x140804, 0x302810, 0x2c2008},
        {0x180c04, 0x413414, 0x38280c}, {0x200c04, 0x51411c, 0x493410}, {0x241004, 0x614d20, 0x553c14},
        {0x2c1404, 0x715924, 0x654918}, {0x341808, 0x82692c, 0x75551c}, {0x381808, 0x8e7530, 0x825d1c},
        {0x411c08, 0x9e8234, 0x926920}, {0x452008, 0xae8e38, 0x9e7124}, {0x4d2008, 0xbe9a41, 0xae7d28},
        {0x512408, 0xcfa645, 0xba862c}, {0x59280c, 0xdfb649, 0xcb922c}, {0x5d280c, 0xefc351, 0xd79a30},
        {0x652c0c, 0xffcf55, 0xe7a634},
    };
    constexpr int top = 173;
    constexpr int first = 231;      // the outline's first column in the right 256 of the 16:9 picture
    constexpr int our_column = 350; // inside our button
    for (const Kind kind : {Kind::save, Kind::load}) {
        for (int light = 1; light <= viewer_slot_pages::full_light; ++light) {
            const Measured& button = at_light[light - 1];
            Viewer viewer(kind);
            viewer.memory.set_light(light);
            for (uint32_t& pixel : viewer.screens.lower) {
                pixel = transition::shade(pixel, light);
            }
            for (int y = top; y < ds_height; ++y) {
                const uint32_t colour = y == top ? button.outline : y == top + 1 ? button.rim : button.face;
                for (int x = first; x < ds_width; ++x) {
                    viewer.screens.wide[static_cast<size_t>(y) * wide_width + (wide_width - ds_width) + x] = colour;
                }
            }
            const bool is_settled = light == viewer_slot_pages::full_light;
            CHECK(viewer.present() == (is_settled ? TransitionPage::slots : TransitionPage::cover));
            CHECK(viewer.hits.pieces.empty() == !is_settled);
            CHECK(viewer.at(our_column, slots::back_button_y) == button.outline);
            CHECK(viewer.at(our_column, slots::back_button_y + 1) == button.rim);
            CHECK(viewer.at(our_column, slots::back_button_y + 2) == button.face);
        }
    }
}

// A game is written into the empty second slot. Memory has it from the first picture of "Saving data", the game's card
// says "No data." until that box is gone.
void test_a_slot_that_was_empty() {
    constexpr uint32_t old_card = 0x112233;
    constexpr uint32_t new_card = 0x445566;
    constexpr int row_below_the_box = 150;
    constexpr Rect lower_card{17, 110, 200, 60};
    constexpr Rect saved_message{73, 64, 109, 24};
    const auto kept = [](const Viewer& viewer) {
        return viewer.state.cards[static_cast<size_t>(row_below_the_box) * ds_width + 100];
    };
    Viewer viewer(Kind::save, 1);
    viewer.memory.set_games(true, false);
    viewer.screens.fill(lower_card, old_card);
    viewer.read();
    CHECK(!viewer.state.empty[0] && viewer.state.empty[1]);

    viewer.memory.open({{saving_message, whole, false, standing}});
    viewer.memory.set_games(true, true);
    viewer.read();
    CHECK(viewer.state.empty[1]);
    viewer.screens.fill(lower_card, new_card);
    viewer.read();
    CHECK(viewer.state.empty[1] && kept(viewer) == old_card); // else its card would be half old and half new

    viewer.memory.open({{saved_message, whole, false, standing}});
    viewer.read();
    CHECK(!viewer.state.empty[1] && kept(viewer) == new_card);

    // In a slot that had a game, whatever changes beside the box is shown at once.
    viewer.memory.open({{saving_message, whole, false, standing}});
    viewer.screens.fill(lower_card, old_card);
    viewer.read();
    CHECK(kept(viewer) == old_card);
}

// French and Spanish have other label widths, and cards one row higher or lower than in English.
void test_cards_of_other_languages() {
    Canvas page(static_cast<size_t>(ds_width) * ds_height, 0xbe653c);
    const auto fill = [&](const Rect& place, uint32_t colour) {
        for (int y = place.y; y < place.y + place.h; ++y) {
            std::fill_n(page.begin() + static_cast<ptrdiff_t>(y) * ds_width + place.x, place.w, colour);
        }
    };
    fill({17, 39, 146, 12}, 0x864534);  // the tab of the first slot in Spanish
    fill({17, 106, 146, 13}, 0x864534); // and of the second one in French, chosen
    CHECK(slots::card_drop(page.data(), 0, false) == 1);
    CHECK(slots::card_drop(page.data(), 1, true) == -1);

    constexpr int second_card = 69;
    fill({20, 42 + second_card, 56, 1}, 0x4d1c24); // a long heading and its number
    fill({83, 42 + second_card, 4, 1}, 0x4d1c24);
    fill({97, 42 + second_card, 29, 1}, 0x2ccfe7); // the difficulty
    fill({49, 80 + second_card, 8, 1}, 0xe7e7ae);  // both icons
    fill({143, 80 + second_card, 9, 1}, 0xe7e7ae);
    fill({131, 80 + second_card, 1, 1}, 0xffffe7); // the last digit of both numbers
    fill({231, 80 + second_card, 1, 1}, 0xffffe7);
    const slots::Parts parts = slots::find_parts(page.data(), second_card, false);
    CHECK(parts.heading == 19 && parts.heading_w == 69 && parts.difficulty == 96 && parts.difficulty_w == 31);
    CHECK(parts.icon[0] == 46 && parts.icon[1] == 139);

    slots::State state;
    state.page = slots::Page::save;
    state.selected = 1;
    state.cards = page;
    Canvas canvas(static_cast<size_t>(width) * viewer_clan::height, 0);
    slots::draw_slot(state, canvas, 1, 195);
    const auto at = [&](int x, int y) { return canvas[static_cast<size_t>(y) * width + x]; };
    CHECK(at(195 + 23 + 67, 60) == 0x4d1c24 && at(195 + 129, 61) == 0x2ccfe7);
    CHECK(at(195 + 157, 103) == 0xffffe7 && at(195 + 157, 120) == 0xffffe7);

    // The lower edge of the strip at the top is in row 23, 25 or 26.
    for (const int drop : {0, 2, 3}) {
        std::fill(page.begin(), page.end(), 0x964534);
        fill({9, 23 + drop, 1, 1}, 0x141414);
        CHECK(slots::strip_drop(page.data()) == drop);
    }
}

} // namespace

int main() {
    test_the_game_chooses_the_slot();
    test_the_page_follows_the_screens_and_not_memory();
    test_the_instruction_strip_is_no_second_header();
    test_answers_of_a_question();
    test_question_of_two_lines();
    test_message_of_three_lines();
    test_message_that_is_too_tall();
    test_no_picture_without_our_page();
    test_question_keeps_its_pointer_until_it_goes();
    test_fading_page();
    test_back_button_fades_with_the_page();
    test_a_slot_that_was_empty();
    test_cards_of_other_languages();
    std::puts("system slots ok");
}
