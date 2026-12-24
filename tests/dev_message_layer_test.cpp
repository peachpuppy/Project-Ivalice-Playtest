// The layer that shows the game's messages over a page of ours which does not know them (dev_message_layer.hpp), and
// what the pages say of their own messages (dev_page_messages.hpp).
// The shape of the box and its sizes are the game's own; every picture is authored.
#include "dev_message_layer.hpp"
#include "dev_page_messages.hpp"
#include "dev_wide_sheets.hpp"
#include "message_window_memory.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace layer = viewer_message_layer;
using layer::MessageLayer;
using layer::ShownByPage;
using viewer_clan::Layout;
using viewer_clan::Rect;

namespace {

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

constexpr uint32_t ds_background = 0x8e342c;
constexpr uint32_t page_colour = 0x405060;
constexpr uint32_t ground = 0x247d86;
constexpr uint32_t light = 0x75dfd7;
constexpr uint32_t letter = 0xcfe7df;
constexpr uint32_t settled = 2; // a phase in which the words stand

// "You've mastered new abilities!" after a battle, over the list of units.
constexpr Rect mastered{58, 17, 142, 24};
constexpr int letter_x = 100;
constexpr int letter_y = 28;

class DsScreen {
public:
    DsScreen() : pixels_(layer::ds_width * layer::ds_height, ds_background) {}

    void set(int x, int y, uint32_t colour) { pixels_[static_cast<size_t>(y * layer::ds_width + x)] = colour; }

    // As the game draws one that stands: round corners, two black lines at the right and at the bottom.
    void draw_box(const Rect& window) {
        const int right = window.x + window.w - 1;
        const int bottom = window.y + window.h - 1;
        for (int y = window.y + 1; y <= bottom; ++y) {
            const bool is_first = y == window.y + 1;
            const int first = is_first || y == bottom - 1 ? window.x + 2 : y == bottom ? window.x + 3 : window.x + 1;
            const int last = is_first ? right - 2 : y == window.y + 2 || y == bottom ? right - 1 : right;
            for (int x = first; x <= last; ++x) {
                const bool is_outline = is_first || y >= bottom - 1 || x == window.x + 1 || x >= right - 1;
                const bool is_light = y == window.y + 2 || x == window.x + 2;
                set(x, y, is_outline ? 0 : is_light ? light : ground);
            }
        }
    }

    // As the game draws one that opens or closes: it leaves out pixels of the whole box, which stands in `whole`.
    void draw_moving_box(const DsScreen& whole, const Rect& window, const Rect& place) {
        for (int y = 0; y < place.h; ++y) {
            for (int x = 0; x < place.w; ++x) {
                const int from_x = window.x + 2 + x * (window.w - 4) / place.w; // the outline is left out
                const int from_y = window.y + 2 + y * (window.h - 4) / place.h;
                set(place.x + x, place.y + y, whole.view().at(from_x, from_y));
            }
        }
    }

    layer::Screen view() const { return {pixels_.data()}; }

private:
    std::vector<uint32_t> pixels_;
};

struct Scene {
    GameMemory memory;
    DsScreen upper;
    DsScreen lower;
    ShownByPage shown; // stays empty for a page that knows nothing
    layer::Picture page = layer::Picture(viewer_clan::width * viewer_clan::height, page_colour);
    Layout page_hits;
    MessageLayer messages;

    void next_picture() { messages.update(memory.view(), shown, &page, &page_hits, upper.view(), lower.view()); }

    // The game's screens follow its memory by one picture, so a message is on them in the second.
    void open_message(const MessageWindow& window = {mastered, viewer_prompt::full, false, settled}) {
        memory.open({window});
        next_picture();
        lower.draw_box(window.box);
        next_picture();
    }

    uint32_t shown_at(int ds_x, int ds_y) const {
        const int row = (ds_y + layer::top_of_ds) * viewer_clan::width;
        return messages.picture()->at(static_cast<size_t>(row + ds_x + layer::left_of_ds));
    }

    viewer_layout::Point click(int x, int y) const {
        return viewer_clan::touch(messages.hits(), viewer_clan::width, viewer_clan::height, x, y);
    }
};

void test_nothing_is_drawn_without_a_message() {
    Scene scene;
    scene.next_picture();
    scene.next_picture();
    CHECK(scene.messages.picture() == nullptr);
    CHECK(!scene.messages.has_unreadable_message());
}

void test_a_page_that_knows_nothing_shows_the_whole_box() {
    Scene scene;
    scene.memory.open({{mastered, viewer_prompt::full, false, settled}});
    scene.next_picture();
    CHECK(scene.messages.picture() == nullptr); // the screens do not have it yet

    scene.lower.draw_box(mastered);
    scene.lower.set(letter_x, letter_y, letter);
    scene.next_picture();
    CHECK(scene.messages.picture() != nullptr);
    CHECK(scene.shown_at(letter_x, letter_y) == letter);
    CHECK(scene.shown_at(mastered.x + 1, mastered.y + 10) == 0);
    CHECK(scene.shown_at(mastered.x + 2, mastered.y + 10) == light);
    CHECK(scene.shown_at(mastered.x + 3, mastered.y + 10) == ground);
    CHECK(scene.shown_at(mastered.x + mastered.w - 1, mastered.y + 10) == 0);
    CHECK(scene.shown_at(100, mastered.y + mastered.h - 1) == 0);
}

// What the DS shows beside the round corners is not ours. The page must be there.
void test_no_pixel_of_the_ds_screen_comes_along() {
    Scene scene;
    scene.open_message();
    int count_of_box = 0;
    for (const uint32_t pixel : *scene.messages.picture()) {
        CHECK(pixel != ds_background);
        count_of_box += pixel != page_colour;
    }
    const int whole = (mastered.w - 1) * (mastered.h - 1);
    CHECK(count_of_box < whole && count_of_box > whole - 12); // only the corners are missing
}

// The box while it opens or closes, to its last pixel. The size in memory is that of the coming picture.
void check_moving_box(int size, int aside, int narrower) {
    DsScreen whole;
    whole.draw_box(mastered);
    Scene scene;
    Rect place = viewer_prompt::grown(mastered, size);
    place = {place.x + aside, place.y, place.w - narrower, std::max(1, place.h - 1)};
    scene.memory.open({{mastered, size, false}});
    scene.next_picture();
    scene.lower.draw_moving_box(whole, mastered, place);
    scene.memory.open({});
    scene.next_picture();
    CHECK(scene.messages.picture() != nullptr);
    int count_of_box = 0;
    for (const uint32_t pixel : *scene.messages.picture()) {
        CHECK(pixel != ds_background);
        count_of_box += pixel != page_colour;
    }
    CHECK(count_of_box == place.w * place.h);
}

// It can be a pixel beside the place that its size says, and the DS leaves out the outline or some more columns. The
// box of the French message is three columns narrower in one picture.
void test_the_box_moves_with_the_game() {
    for (const int size : {768, 1536, 2304, 3072, 3840, 3328, 2560, 1792, 1024, 256}) {
        for (const int aside : {-1, 0, 1}) {
            check_moving_box(size, aside, 0);
        }
    }
    check_moving_box(3328, 0, 3);
}

// The colours behind the Item List's hint, as the DS shows them: 109 becomes 48, 150 becomes 69, 239 becomes 109.
void test_the_page_gets_dark_when_the_ds_darkens() {
    Scene scene;
    scene.page.assign(scene.page.size(), 0x6d96ef);
    scene.page.front() = layer::not_drawn;
    MessageWindow window{mastered, viewer_prompt::full, false, settled};
    scene.open_message(window);
    CHECK(scene.messages.picture()->back() == 0x6d96ef);

    window.darkens_page = true;
    scene.memory.open({window});
    scene.next_picture();
    CHECK(scene.messages.picture()->back() == 0x6d96ef); // the screens get dark one picture after memory says so
    window.size = 256; // the last size: a line of one pixel, which is not found
    scene.memory.open({window});
    scene.next_picture();
    CHECK(scene.messages.picture()->back() == 0x30456d);
    CHECK(scene.messages.picture()->front() == layer::not_drawn);
    CHECK(scene.shown_at(mastered.x + 3, mastered.y + 10) == ground); // the box itself stays bright

    scene.memory.open({});
    scene.next_picture();
    CHECK(scene.messages.picture()->back() == 0x30456d);
    scene.next_picture();
    CHECK(scene.messages.picture() == nullptr);
}

void test_a_message_that_the_page_shows_is_left_to_it() {
    Scene scene;
    scene.shown.add(GameMemory::address(0));
    scene.open_message();
    CHECK(scene.messages.picture() == nullptr);

    // A second message, which the page does not name.
    const Rect other{40, 80, 180, 40};
    scene.memory.open({{mastered, viewer_prompt::full, false, settled}, {other, viewer_prompt::full, true, settled}});
    scene.next_picture();
    scene.lower.draw_box(other);
    scene.next_picture();
    CHECK(scene.messages.drawn().size() == 1);
    CHECK(scene.shown_at(100, 100) == ground);
    CHECK(scene.shown_at(100, 30) == page_colour);
}

void test_a_page_with_all_messages_is_out_of_the_net() {
    Scene scene;
    scene.shown.add_all();
    scene.open_message();
    CHECK(scene.messages.picture() == nullptr);
}

// The page leaves while the box it has shown closes: the box must not appear at another place.
void test_a_closing_box_does_not_change_its_place() {
    Scene scene;
    scene.shown.add(GameMemory::address(0));
    scene.open_message();
    scene.shown.clear();
    for (int size = 3328; size > 0; size -= viewer_prompt::step) {
        scene.memory.open({{mastered, size, false, settled}});
        scene.next_picture();
        CHECK(scene.messages.picture() == nullptr);
    }
}

// The page stops showing a message that stays open. The layer takes it over, but not for one missing picture.
void test_a_forgotten_message_is_taken_over() {
    Scene scene;
    scene.shown.add(GameMemory::address(0));
    scene.open_message();
    scene.shown.clear();
    scene.next_picture();
    CHECK(scene.messages.picture() == nullptr);
    for (int i = 0; i < MessageLayer::patience_with_page; ++i) {
        scene.next_picture();
    }
    CHECK(scene.messages.picture() != nullptr);
}

void test_clicks_reach_the_box_and_nothing_under_it() {
    Scene scene;
    scene.page_hits.map({60, 20, 30, 10}, 5, 5);    // a place that lies under the box on the DS
    scene.page_hits.map({10, 150, 30, 10}, 5, 100); // one that does not
    scene.open_message({mastered, viewer_prompt::full, true, 7});
    const auto on_box = scene.click(layer::left_of_ds + 100, layer::top_of_ds + 30);
    CHECK(on_box.x == 100 && on_box.y == viewer_layout::screen_h + 30);
    CHECK(scene.messages.covers(layer::left_of_ds + 100, layer::top_of_ds + 30));
    CHECK(!scene.messages.covers(6, 6));
    CHECK(scene.click(6, 6).x < 0);
    CHECK(scene.click(6, 101).x == 11);
}

void test_a_message_on_the_upper_screen_takes_no_clicks() {
    Scene scene;
    scene.memory.open({{mastered, viewer_prompt::full, false, settled}});
    scene.next_picture();
    scene.upper.draw_box(mastered);
    scene.next_picture();
    CHECK(scene.messages.picture() != nullptr);
    CHECK(scene.shown_at(100, 30) == ground);
    CHECK(scene.click(layer::left_of_ds + 100, layer::top_of_ds + 30).x < 0);
}

void test_a_message_that_is_nowhere_asks_for_both_screens() {
    Scene scene;
    scene.memory.open({{mastered, viewer_prompt::full, false, settled}});
    for (int i = 0; i < MessageLayer::longest_search; ++i) {
        scene.next_picture();
        CHECK(!scene.messages.has_unreadable_message());
    }
    scene.next_picture();
    CHECK(scene.messages.has_unreadable_message());
    CHECK(scene.messages.picture() == nullptr);

    scene.memory.open({});
    scene.next_picture();
    CHECK(!scene.messages.has_unreadable_message());
}

// The page came back for six pictures and went away again, for as long as the message stood: with both DS screens up,
// the game's own picture lies under the page, and every message counts as shown there.
void test_both_screens_stay_until_the_message_closes() {
    Scene scene;
    scene.memory.open({{mastered, viewer_prompt::full, false, settled}});
    for (int i = 0; i <= MessageLayer::longest_search; ++i) {
        scene.next_picture();
    }
    CHECK(scene.messages.has_unreadable_message());
    scene.shown.add_all();
    for (int i = 0; i < 3 * MessageLayer::longest_search; ++i) {
        scene.next_picture();
        CHECK(scene.messages.has_unreadable_message());
    }
    scene.memory.open({});
    scene.next_picture();
    CHECK(!scene.messages.has_unreadable_message());
}

// The host of an Auction House speaks in a balloon with a portrait, which is no box that we could find. His words stay
// behind the menu and wait for nothing. Both DS screens came up for them, again and again.
void test_a_text_that_waits_for_nothing_never_asks_for_both_screens() {
    constexpr uint32_t phase_of_a_standing_text = 8;
    const MessageWindow speech{{8, 18, 248, 64}, viewer_prompt::full, false, phase_of_a_standing_text};
    Scene scene;
    scene.memory.open({speech});
    for (int i = 0; i < 3 * MessageLayer::longest_search; ++i) {
        scene.next_picture();
        CHECK(!scene.messages.has_unreadable_message());
    }
}

// A description stands for as long as its row is chosen, and the player does something else meanwhile. The layer draws
// it over a page that does not show it. A box that is not on the screens must not bring both of them.
void test_a_description_is_drawn_and_never_asks_for_both_screens() {
    MessageWindow description{{2, 4, 252, 56}, viewer_prompt::full, false, settled};
    description.is_description = true;
    Scene scene;
    scene.open_message(description);
    CHECK(scene.messages.picture() != nullptr);

    Scene without_box;
    without_box.memory.open({description});
    for (int i = 0; i < 3 * MessageLayer::longest_search; ++i) {
        without_box.next_picture();
        CHECK(!without_box.messages.has_unreadable_message());
    }
}

void test_no_layer_without_a_page_of_ours() {
    Scene scene;
    scene.open_message();
    scene.messages.update(scene.memory.view(), scene.shown, nullptr, nullptr, scene.upper.view(), scene.lower.view());
    CHECK(scene.messages.picture() == nullptr);
}

struct AuthoredPage {
    bool holding_parent = false;
    bool visible = false;
    ShownByPage messages;
};

// The pages that name their messages, as both windows have them.
constexpr int rows_without_windows = 1;

struct AuthoredWindow {
    AuthoredPage jobs_cards, ability_cards, party_equipment, item_cards, selected_unit, bazaar_cards, dispatch, shop_cards,
        fitting_cards, pub_cards, clan_transition;
    int frame_presented = rows_without_windows;
    viewer_system_transition::Page system_page = viewer_system_transition::Page::none;
    viewer_system_slots::State system_slots;
    viewer_quick_save::State quick_save;
    viewer_wide_sheets::NamePrompt name_prompt;
};

void test_only_pages_that_are_up_are_believed() {
    using viewer_last_step::Page;
    constexpr uint32_t named = 0x02002000;
    constexpr uint32_t unknown = 0x02003000;
    AuthoredWindow window;
    const GameMemory memory;
    const auto of_pages = [&](Page front) { return viewer_page_messages::of_pages(window, front, memory.view()); };
    window.jobs_cards.messages.add(named);
    CHECK(!of_pages(Page::jobs).has(named)); // left over from an earlier picture
    window.jobs_cards.visible = true;
    CHECK(of_pages(Page::jobs).has(named));
    CHECK(of_pages(Page::unit_view).has(named));
    CHECK(!of_pages(Page::jobs).has(unknown));
    CHECK(!of_pages(Page::shop).has(unknown));
    CHECK(!of_pages(Page::pub).has(unknown));
    CHECK(of_pages(Page::house).has(unknown)); // the game's whole lower screen is on it
    CHECK(!of_pages(Page::roster).has(unknown));
    // The description came for two pictures in its place on the DS, before the Unit Menu was there with it.
    constexpr uint32_t description = 0x02004000;
    window.selected_unit.messages.add(description);
    CHECK(!of_pages(Page::unit_view).has(description));
    window.selected_unit.holding_parent = true;
    CHECK(of_pages(Page::unit_view).has(description));
}

// Save and Load show the one message that they have, Config the help of the chosen setting. All others are the layer's.
void test_the_system_pages_name_their_own_messages() {
    using viewer_last_step::Page;
    using SystemPage = viewer_system_transition::Page;
    constexpr Rect other_box{20, 60, 200, 40};
    AuthoredWindow window;
    GameMemory memory;
    const auto of_pages = [&] { return viewer_page_messages::of_pages(window, Page::system, memory.view()); };
    MessageWindow help{{2, 128, 252, 40}, viewer_prompt::full, false, settled};
    help.is_description = true;
    memory.open({help, {other_box, viewer_prompt::full, false, settled}});
    window.system_page = SystemPage::config;
    CHECK(of_pages().has(GameMemory::address(0)));
    CHECK(!of_pages().has(GameMemory::address(1)));

    window.system_page = SystemPage::slots;
    window.system_slots.memory.now.window.address = GameMemory::address(1);
    CHECK(of_pages().has(GameMemory::address(1)));
    window.system_slots.memory.now.window.address = 0;
    CHECK(!of_pages().has(GameMemory::address(1)));

}

// The quick save and the page for a name each draw one question. A message they do not know must reach the layer.
void test_the_quick_save_and_the_name_page_name_their_question() {
    using viewer_last_step::Page;
    using SystemPage = viewer_system_transition::Page;
    constexpr uint32_t question = 0x02002000;
    constexpr uint32_t unknown = 0x02003000;
    AuthoredWindow window;
    const GameMemory memory;
    const auto of_pages = [&] { return viewer_page_messages::of_pages(window, Page::system, memory.view()); };
    window.system_page = SystemPage::quick_save;
    CHECK(!of_pages().has(question));
    window.quick_save.last.node = question;
    CHECK(of_pages().has(question));
    CHECK(!of_pages().has(unknown));

    window.system_page = SystemPage::wide_sheet;
    CHECK(!of_pages().has(question)); // it belongs to the other page
    window.name_prompt.question = question;
    CHECK(of_pages().has(question));
    CHECK(!of_pages().has(unknown));
}

// The box came twice for three pictures: once in the game's picture under the unit list, once from the layer.
void test_a_box_in_the_games_picture_gets_no_second() {
    using viewer_last_step::Page;
    constexpr uint32_t message = 0x02003000;
    AuthoredWindow window;
    const GameMemory memory;
    const auto of_pages = [&](Page front) { return viewer_page_messages::of_pages(window, front, memory.view()); };
    CHECK(!of_pages(Page::unit_view).has(message));
    for (const int rows : {viewer_page_messages::rows_of_the_game, viewer_page_messages::rows_of_the_roster}) {
        window.frame_presented = rows;
        CHECK(of_pages(Page::unit_view).has(message));
        CHECK(of_pages(Page::roster).has(message));
        CHECK(!of_pages(Page::items).has(message)); // covers that picture whole
    }
}

// The Laws had their description twice: in our panel, and in the game's box over it.
void test_the_clan_menu_shows_descriptions_itself() {
    using viewer_last_step::Page;
    MessageWindow law{{4, 112, 248, 56}, viewer_prompt::full, false, settled};
    law.is_description = true;
    GameMemory memory;
    memory.open({law, {mastered, viewer_prompt::full, false, settled}});
    const auto shown = viewer_page_messages::of_pages(AuthoredWindow{}, Page::clan, memory.view());
    CHECK(shown.has(GameMemory::address(0)));
    CHECK(!shown.has(GameMemory::address(1)));
}

// A page that nobody thought about would get the layer by accident, over its own messages.
void test_every_kind_of_page_has_an_answer() {
    using viewer_page_messages::Answer;
    for (int i = 0; i < viewer_last_step::page_count; ++i) {
        const auto page = static_cast<viewer_last_step::Page>(i);
        if (viewer_page_messages::answer_of(page) == Answer::missing) {
            std::fprintf(stderr, "no answer for the page: %s\n", viewer_last_step::name(page));
            CHECK(false);
        }
    }
}

void test_an_auction_house_shows_all_messages() {
    constexpr uint32_t speech = 0x02003000;
    const GameMemory memory;
    const auto shown = viewer_page_messages::of_pages(AuthoredWindow{}, viewer_last_step::Page::house, memory.view());
    CHECK(shown.has(speech));
}

} // namespace

int main() {
    test_nothing_is_drawn_without_a_message();
    test_a_page_that_knows_nothing_shows_the_whole_box();
    test_no_pixel_of_the_ds_screen_comes_along();
    test_the_box_moves_with_the_game();
    test_the_page_gets_dark_when_the_ds_darkens();
    test_a_message_that_the_page_shows_is_left_to_it();
    test_a_page_with_all_messages_is_out_of_the_net();
    test_a_closing_box_does_not_change_its_place();
    test_a_forgotten_message_is_taken_over();
    test_clicks_reach_the_box_and_nothing_under_it();
    test_a_message_on_the_upper_screen_takes_no_clicks();
    test_a_message_that_is_nowhere_asks_for_both_screens();
    test_both_screens_stay_until_the_message_closes();
    test_a_text_that_waits_for_nothing_never_asks_for_both_screens();
    test_a_description_is_drawn_and_never_asks_for_both_screens();
    test_no_layer_without_a_page_of_ours();
    test_a_box_in_the_games_picture_gets_no_second();
    test_the_clan_menu_shows_descriptions_itself();
    test_every_kind_of_page_has_an_answer();
    test_an_auction_house_shows_all_messages();
    test_only_pages_that_are_up_are_believed();
    test_the_system_pages_name_their_own_messages();
    test_the_quick_save_and_the_name_page_name_their_question();
    std::puts("dev_message_layer: PASS");
    return 0;
}
