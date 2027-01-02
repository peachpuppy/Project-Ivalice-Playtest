// A on an entry of the Quest List, the Quest Report or the Clan Primer opens the whole text on our wide page, with
// every piece of the DS page, moving in and out with it. It used to be the DS screen in the middle of our paper.
#include "dev_clan_transition.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_clan;
using viewer_quest_text::NoticeHeader;
using viewer_quest_text::QuestText;

static void check(bool ok, int line) {
    if (ok) return;
    std::fprintf(stderr, "Clan quest text check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(x) check((x), __LINE__)

constexpr uint32_t letter = 0xdfd7cf, cream = 0xffffe7, header_ground = 0xa24938, text_ground = 0xa65138;
constexpr uint32_t heading_ground = 0x4d1c1c, heading = 0xc78665, outline = 0x1c0c00, green_tab = 0x2c9e7d;
constexpr uint32_t sign_dark = 0x652c34, sign_light = 0xdfb686, sign_like_ground = 0xae5134;
constexpr uint32_t message_edge = 0xef6545, message_ground = 0x963c2c, footer = 0xff9614;
constexpr int added_columns = 128; // between the title and the numbers, and between the text and its bar

// Game memory with the parts of the page. `way` is how far they are in: 0 to 4096.
struct GameMemory {
    static constexpr uint32_t base = 0x02000000u, first_part = 0x021e0000u, part_size = 0x400;
    std::vector<uint8_t> bytes = std::vector<uint8_t>(4 * 1024 * 1024);
    uint32_t parts = 0;

    void write32(uint32_t address, uint32_t value) {
        for (uint32_t i = 0; i < 4; ++i) bytes[address - base + i] = static_cast<uint8_t>(value >> 8 * i);
    }
    void add_part(uint32_t kind, int way) {
        const uint32_t part = first_part + parts * part_size;
        write32(viewer_parts::list + 4 * parts, part);
        write32(part, kind);
        write32(part + 0x60, static_cast<uint32_t>(way));
        write32(part + 0x78, way == viewer_parts::in_place ? 7 : 0x107);
        const uint32_t table = part + 0x200, piece = part + 0x240; // one piece, which is drawn
        write32(part + 0x28, table);
        write32(part + 0x2c, 1);
        write32(table, piece);
        write32(piece + 0x08, 0x00501f1f);
        write32(viewer_parts::list_count, ++parts);
    }
    static GameMemory with_page(NoticeHeader kind, int header_way, int text_way) {
        GameMemory memory;
        memory.add_part(viewer_pub_cards::notice_page_part, viewer_parts::in_place);
        memory.add_part(viewer_pub_cards::notice_header_part, header_way);
        if (kind == NoticeHeader::quest) memory.add_part(viewer_quest_text::page_number_part, header_way);
        if (text_way >= 0) memory.add_part(viewer_pub_cards::notice_text_part, text_way);
        return memory;
    }
    static constexpr uint32_t window = 0x021ddc60u;
    void open_message(Rect box) {
        constexpr uint32_t manager = 0x021d6920u;
        write32(viewer_message_windows::window_manager_pointer, manager);
        write32(manager, window);
        write32(window + 0x10, static_cast<uint32_t>(box.x | box.y << 16));
        write32(window + 0x14, static_cast<uint32_t>(box.w | box.h << 16));
        write32(window + 0x1a8, 4096);
        write32(window + 0x270, 0x26);
        write32(window + 0x274, window);
        write32(window + 0x320, viewer_message_windows::no_answers);
    }
    viewer_parts::Ram ram() const { return {bytes.data()}; }
};

// The two DS screens with the page `header_rows` too high and `text_rows` too low.
struct Screens {
    std::vector<uint32_t> upper = std::vector<uint32_t>(256 * 192);
    std::vector<uint32_t> lower = std::vector<uint32_t>(256 * 192, 0xb9874f);

    void fill(int x, int y, int columns, int rows, uint32_t colour) {
        for (int row = std::max(y, 0); row < std::min(y + rows, 192); ++row) {
            std::fill_n(lower.begin() + row * 256 + x, columns, colour);
        }
    }
    uint32_t at(int x, int y) const { return lower[static_cast<size_t>(y * 256 + x)]; }

    Screens() {
        // The marks by which the clan's figures on the upper screen are known.
        upper[42 * 256 + 123] = 0xc3d392;
        upper[21 * 256 + 226] = 0xd3c379;
        upper[21 * 256 + 62] = 0x189279;
        upper[164] = 0x283830;
        // The marks of the Clan Menu's paper.
        fill(124, 0, 1, 1, 0xe7ae5d);
        fill(208, 0, 1, 1, 0x9e6d34);
        fill(145, 20, 1, 1, 0xd7964d);
        fill(187, 21, 1, 1, 0xc7863c);
        fill(254, 36, 1, 1, 0x6d3c14);
    }
    void draw_page(NoticeHeader kind, int header_rows, int text_rows) {
        const int text_y = 32 + text_rows, y = -header_rows;
        fill(4, text_y, 249, 142, text_ground);
        fill(12, text_y + 8, 150, 6, letter);
        fill(12, text_y + 112, 90, 6, letter);
        fill(240, text_y + 6, 8, 90, 0xffae24);

        fill(4, y + 2, 249, 28, header_ground);
        fill(4, y + 7, 244, 6, heading_ground);
        fill(4, y + 31, 249, 1, 0);
        if (kind == NoticeHeader::quest) {
            fill(0, y, 87, 15, 0xb9874f);
            fill(1, y + 1, 84, 12, green_tab);
            for (int row = 0; row < 15; ++row) {
                const auto& shape = viewer_pub_cards::tab_shape[row];
                fill(shape.first, y + row, 1, 1, outline);
                fill(shape.last, y + row, 1, 1, outline);
            }
            for (const int x : {150, 190, 220}) fill(x, y + 7, 20, 5, heading);
            for (const int x : {160, 195, 225}) fill(x, y + 18, 12, 8, cream);
            fill(12, y + 18, 80, 9, letter);
        } else {
            fill(11, y + 7, 31, 5, heading);
            fill(18, y + 15, 12, 14, sign_dark);
            fill(19, y + 16, 10, 12, sign_light);
            fill(22, y + 20, 3, 3, sign_like_ground);
            fill(35, y + 18, 200, 9, letter); // as long as the longest title
        }
        fill(0, 167, 70, 12, footer); // PAGE
        fill(224, 173, 32, 19, 0xe7a634); // B
    }
    void draw_message(Rect box) {
        fill(box.x + 2, box.y + 2, box.w - 4, box.h - 4, message_edge);
        fill(box.x + 3, box.y + 3, box.w - 6, box.h - 6, message_ground);
        fill(box.x + 8, box.y + 8, box.w - 16, 6, letter);
    }
};

static uint32_t page_pixel(const viewer_clan_transition::State& state, int x, int y) {
    return state.canvas[static_cast<size_t>(y * width + x)];
}
static void show(viewer_clan_transition::State& state, const Screens& screens, const GameMemory& memory) {
    const uint32_t* lower = screens.lower.data();
    state.update(screens.upper.data(), lower, nullptr, 256, true, lower, {}, memory.ram());
}
// The screens are one picture behind the memory, and our page dissolves in over eight pictures.
static void show_until_it_stands(viewer_clan_transition::State& state, const Screens& screens,
                                 const GameMemory& memory) {
    for (int picture = 0; picture < 12; ++picture) show(state, screens, memory);
}

// Recorded on the way in: the parts' way, and the rows the header and the text still had to go in the picture after it.
static void check_reading() {
    struct Step { int way, header_rows, text_rows; };
    constexpr Step recorded[] = {{0, 40, 144}, {799, 33, 116}, {1567, 25, 89}, {2276, 18, 64},
                                 {2896, 12, 43}, {3406, 7, 25}, {3784, 4, 11}, {4096, 0, 0}};
    for (const NoticeHeader kind : {NoticeHeader::quest, NoticeHeader::article}) {
        for (const Step& step : recorded) {
            const QuestText text = viewer_quest_text::read(GameMemory::with_page(kind, step.way, step.way).ram());
            CHECK(text.open && text.kind == kind && text.header.on && text.text.on);
            CHECK(text.header.dy == -step.header_rows && text.text.dy == step.text_rows);
        }
    }
    CHECK(!viewer_quest_text::read({}).open);
    CHECK(!viewer_quest_text::read(GameMemory{}.ram()).open);

    GameMemory pub = GameMemory::with_page(NoticeHeader::quest, 4096, 4096);
    pub.add_part(0x020f8434u, viewer_parts::in_place); // the Pub's room
    CHECK(!viewer_quest_text::read(pub.ram()).open);
}

static void test_every_piece_is_on_the_page() {
    for (const NoticeHeader kind : {NoticeHeader::quest, NoticeHeader::article}) {
        Screens screens;
        screens.draw_page(kind, 0, 0);
        viewer_clan_transition::State state;
        show_until_it_stands(state, screens, GameMemory::with_page(kind, 4096, 4096));
        CHECK(state.visible && !state.hits.pieces.empty());

        const auto is_copied = [&](int ds_x, int ds_y, int right, int down) {
            return page_pixel(state, ds_x + right, ds_y + down) == screens.at(ds_x, ds_y);
        };
        constexpr int text_down = 4;
        CHECK(is_copied(12, 40, 0, text_down) && is_copied(161, 45, 0, text_down) && is_copied(101, 149, 0, text_down));
        CHECK(is_copied(244, 60, added_columns - 1, text_down)); // the bar
        CHECK(page_pixel(state, 10, 175 + 24) == footer && page_pixel(state, 380, 210) == 0xe7a634);
        if (kind == NoticeHeader::quest) {
            CHECK(is_copied(0, 7, 0, 0) && is_copied(40, 7, 0, 0) && is_copied(84, 7, 0, 0) && is_copied(12, 18, 0, 0));
            CHECK(is_copied(225, 20, added_columns - 1, 0) && is_copied(220, 9, added_columns - 1, 0));
        } else {
            CHECK(is_copied(11, 9, 0, 0) && is_copied(41, 9, 0, 0) && is_copied(35, 18, 0, 0) && is_copied(234, 26, 0, 0));
            CHECK(is_copied(18, 15, 0, 0) && is_copied(29, 28, 0, 0) && is_copied(23, 21, 0, 0)); // the sign, whole
        }
        // A touch on the text reaches the DS at the same place.
        const viewer_layout::Point touched = touch(state.hits, width, height, 60, 100 + text_down);
        CHECK(touched.x == 60 && touched.y == 192 + 100);
    }
}

static void test_page_moves_with_the_game() {
    struct Step { int way, header_rows, text_rows; };
    constexpr Step way_in[] = {{2896, 12, 43}, {3406, 7, 25}, {3784, 4, 11}, {4096, 0, 0}};
    viewer_clan_transition::State state;
    Screens before;
    before.draw_page(NoticeHeader::quest, 18, 64);
    show(state, before, GameMemory::with_page(NoticeHeader::quest, 2276, 2276));
    show(state, before, GameMemory::with_page(NoticeHeader::quest, 2896, 2896));
    for (size_t i = 0; i < std::size(way_in); ++i) {
        const Step& now = way_in[i];
        const int next_way = i + 1 < std::size(way_in) ? way_in[i + 1].way : viewer_parts::in_place;
        Screens screens;
        screens.draw_page(NoticeHeader::quest, now.header_rows, now.text_rows);
        show(state, screens, GameMemory::with_page(NoticeHeader::quest, next_way, next_way));

        CHECK(state.visible);
        const viewer_pub_cards::Offset header{true, 0, -now.header_rows}, text{true, 0, now.text_rows};
        CHECK(page_pixel(state, 20, 26 + header.card_dy()) == letter);
        CHECK(page_pixel(state, 20, 44 + text.card_rise()) == letter);
    }
}

static void test_message_stands_over_the_page() {
    constexpr Rect box{26, 79, 204, 24};
    constexpr int right = 64, down = 12;
    Screens page, with_message;
    page.draw_page(NoticeHeader::quest, 0, 0);
    page.fill(12, 88, 180, 6, letter); // a line of the text where the message comes up
    with_message = page;
    with_message.draw_message(box);

    const GameMemory memory = GameMemory::with_page(NoticeHeader::quest, 4096, 4096);
    GameMemory message_memory = memory;
    message_memory.open_message(box);

    viewer_clan_transition::State state;
    show_until_it_stands(state, page, memory);
    CHECK(!state.messages.has(GameMemory::window));
    show(state, page, message_memory);
    show(state, with_message, message_memory);
    CHECK(state.messages.has(GameMemory::window)); // so the layer over all pages does not show it a second time
    CHECK(page_pixel(state, box.x + 10 + right, box.y + 9 + down) == letter);
    CHECK(page_pixel(state, box.x + 4 + right, box.y + 5 + down) == message_ground);
    CHECK(page_pixel(state, 14, 88 + 4) == letter); // the line goes on under it
    CHECK(touch(state.hits, width, height, 14, 60).x < 0);
    CHECK(touch(state.hits, width, height, box.x + 20 + right, box.y + 9 + down).x == box.x + 20);

    show(state, with_message, memory);
    show(state, page, memory);
    CHECK(!state.messages.has(GameMemory::window));
    CHECK(page_pixel(state, 14, 88 + 4) == letter && page_pixel(state, 190, 88 + 4) == letter);
    CHECK(page_pixel(state, box.x + 4 + right, box.y + 5 + down) != message_ground);
}

static void test_nothing_stays_when_it_closes() {
    Screens screens;
    screens.draw_page(NoticeHeader::quest, 0, 0);
    viewer_clan_transition::State state;
    show_until_it_stands(state, screens, GameMemory::with_page(NoticeHeader::quest, 4096, 4096));

    const Screens bare_paper;
    const GameMemory closed;
    show(state, screens, closed);
    for (int picture = 0; picture < 20; ++picture) {
        show(state, bare_paper, closed);
        CHECK(state.visible && state.hits.pieces.empty());
        CHECK(std::count(state.canvas.begin(), state.canvas.end(), letter) == 0);
    }
}

// A trial has the Pub's page for trials: the DS lower screen in a frame, with the clan's talents beside it.
static void test_trial_has_the_talents() {
    constexpr uint32_t records = 0x02300000u, talent = 0x3c4d24;
    constexpr uint32_t trial = 95, quest = 180;
    const auto memory_of = [&](uint32_t number, uint32_t kind) {
        GameMemory memory = GameMemory::with_page(NoticeHeader::quest, 4096, 4096);
        memory.write32(viewer_pub_notice::record_table_pointer, records);
        memory.write32(records + trial * viewer_pub_notice::record_bytes, viewer_pub_notice::trial_type);
        memory.write32(records + quest * viewer_pub_notice::record_bytes, 2);
        memory.write32(GameMemory::first_part + viewer_pub_notice::kind_field, number << 16 | kind);
        return memory;
    };
    Screens screens;
    screens.draw_page(NoticeHeader::quest, 0, 0);
    const auto& sheet = viewer_pub_trials::sheet;
    screens.upper[static_cast<size_t>((sheet.y + 50) * 256 + sheet.x + 60)] = talent;
    const auto is_trial_page = [&](const viewer_clan_transition::State& state) {
        return page_pixel(state, viewer_pub_trials::sheet_x + 60, viewer_pub_trials::sheet_y + 50) == talent;
    };

    for (const uint32_t kind : {4u, 5u, 9u}) { // Accepted, Dispatched, Quest Report
        viewer_clan_transition::State state;
        show_until_it_stands(state, screens, memory_of(quest, kind));
        CHECK(state.visible && !is_trial_page(state));
        const std::vector<uint32_t> quest_page = state.canvas;

        show_until_it_stands(state, screens, memory_of(trial, kind)); // L or R
        CHECK(state.visible && is_trial_page(state));
        viewer_pub_trials::Card card;
        card.draw(screens.upper.data(), screens.lower.data(), true);
        CHECK(state.canvas == card.canvas);
        const auto point = touch(state.hits, width, height, viewer_pub_trials::page_x + 40, viewer_pub_trials::page_y + 50);
        CHECK(point.x == 40 && point.y == 192 + 50);

        show_until_it_stands(state, screens, memory_of(quest, kind));
        CHECK(state.canvas == quest_page);

        // It closes: the page stays until the next one is there, and takes no touch.
        show_until_it_stands(state, screens, memory_of(trial, kind));
        const Screens bare_paper;
        show(state, screens, GameMemory{});
        for (int picture = 0; picture < 5; ++picture) {
            show(state, bare_paper, GameMemory{});
            CHECK(state.visible && state.hits.pieces.empty());
            CHECK(page_pixel(state, 1, 40) == card.canvas[40 * width + 1]);
        }
    }
}

int main() {
    test_trial_has_the_talents();
    check_reading();
    test_every_piece_is_on_the_page();
    test_page_moves_with_the_game();
    test_message_stands_over_the_page();
    test_nothing_stays_when_it_closes();
    std::puts("Clan quest text passed");
}
