// When the cards of the menus change (dev_menu_cards.hpp), asked with a small window made for this test. The pages of
// the auction are set here instead of coming from the game.
#include "dev_menu_cards.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_menu_cards;

namespace {

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

struct FakeAuction {
    BiddingPage next = BiddingPage::native;
    bool input_ready = false;
    int light = 16;
    int upper_light = -1;
    int lower_light = -1;

    BiddingPage update(const uint32_t*, const uint32_t*, const uint8_t*) { return next; }
};

struct FakeBiddingCard {
    std::vector<uint32_t> canvas = std::vector<uint32_t>(4, 0x336699);

    template <class... Anything> void draw(const Anything&...) {}
    template <class... Anything> void draw_modal(const Anything&...) {}
    template <class... Anything> void draw_preview(const Anything&...) {}
    template <class... Anything> void draw_watch(const Anything&...) {}
    template <class... Anything> void draw_transition(const Anything&...) {}
};

struct FakeWindow {
    viewer_layout::Options layout{};
    bool wide_mode = true;
    uint64_t frames = 0;
    const uint8_t* guest_ram = nullptr;
    struct { viewer_hud::Page page = viewer_hud::Page::other; } hud;

    bool auction_bidding_enabled = true;
    bool auction_preview_logged = false;
    bool auction_trace = false;
    bool last_input_pad = false;
    struct { viewer_pad::PadMap pad{}; } controls;
    FakeAuction bidding_state;
    BiddingPage bidding_page = BiddingPage::native;
    FakeBiddingCard bidding_card;
    std::vector<uint32_t> bidding_fade;
    bool bidding_current = false;
    bool bidding_has_picture = false;

    bool clan_layer = true;
    struct {
        bool is_up = true;
        bool open = false;
        bool visible() const { return is_up; }
        bool toggle() { open = !open; return true; }
    } clan_page;

    int cancelled_clicks = 0;
    int law_switches = 0;
    void cancel_pointer() { ++cancelled_clicks; }
    void toggle_law() { ++law_switches; }

    FakeWindow() { layout.mode = viewer_layout::Mode::single; }
};

const std::vector<uint32_t> blank_screen(256 * 192, 0);

bool next_auction_page(FakeWindow& window, BiddingPage page) {
    window.bidding_state.next = page;
    return update_bidding_card(&window, blank_screen.data(), blank_screen.data(), window.frames);
}

// A click must not begin on one page of the auction and end on another one with other places.
void test_click_ends_when_the_auction_page_changes() {
    for (int from = 0; from <= static_cast<int>(BiddingPage::both); ++from) {
        for (int to = 0; to <= static_cast<int>(BiddingPage::both); ++to) {
            const auto before = static_cast<BiddingPage>(from);
            const auto after = static_cast<BiddingPage>(to);
            FakeWindow window;
            window.bidding_page = before;
            CHECK(next_auction_page(window, after) == (after != BiddingPage::native));
            const bool has_new_places = before == BiddingPage::native || before == BiddingPage::modal ||
                                        before == BiddingPage::watch || after == BiddingPage::watch;
            CHECK(window.cancelled_clicks == (before != after && has_new_places ? 1 : 0));
            CHECK(window.bidding_page == after);
        }
    }
}

// Between two pages the last card stays, as light as the game's picture. Without a card nothing is made up.
void test_last_auction_card_fades_with_the_game() {
    FakeWindow window;
    CHECK(next_auction_page(window, BiddingPage::hold));
    CHECK(window.bidding_fade.empty() && !window.bidding_has_picture);

    next_auction_page(window, BiddingPage::live);
    CHECK(window.bidding_has_picture);
    next_auction_page(window, BiddingPage::hold);
    CHECK(window.bidding_fade == window.bidding_card.canvas && !window.bidding_current);
    window.bidding_state.light = 0;
    next_auction_page(window, BiddingPage::hold);
    CHECK(window.bidding_fade[0] == viewer_fitting_cards::native_fade(0x336699, 0));

    window.bidding_state.upper_light = 8; // both halves are known, so the card itself is drawn on its way
    window.bidding_state.lower_light = 8;
    next_auction_page(window, BiddingPage::hold);
    CHECK(window.bidding_current);
}

void test_auction_ends_when_a_save_state_is_loaded() {
    FakeWindow window;
    next_auction_page(window, BiddingPage::modal);
    window.cancelled_clicks = 0;
    window.frames = 100;
    update_bidding_card(&window, blank_screen.data(), blank_screen.data(), 5);
    CHECK(window.cancelled_clicks == 1 && window.bidding_page == BiddingPage::native);
}

void test_card_key_opens_the_law_card_or_the_clan_page() {
    FakeWindow window;
    card_key(&window);
    CHECK(window.clan_page.open && window.cancelled_clicks == 1 && window.law_switches == 0);
    card_key(&window); // closing leaves a click alone
    CHECK(!window.clan_page.open && window.cancelled_clicks == 1);

    window.hud.page = viewer_hud::Page::battle;
    card_key(&window);
    CHECK(window.law_switches == 1 && !window.clan_page.open);

    window.hud.page = viewer_hud::Page::other;
    window.clan_layer = false; // the clan page is not in the picture
    card_key(&window);
    CHECK(window.law_switches == 1 && !window.clan_page.open);
}

} // namespace

int main() {
    test_click_ends_when_the_auction_page_changes();
    test_last_auction_card_fades_with_the_game();
    test_auction_ends_when_a_save_state_is_loaded();
    test_card_key_opens_the_law_card_or_the_clan_page();
    std::printf("dev menu cards: all checks passed\n");
    return 0;
}
