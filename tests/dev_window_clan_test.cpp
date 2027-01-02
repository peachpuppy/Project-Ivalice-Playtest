#include "dev_window_clan.hpp"
#include "dev_clan_transition.hpp"
#include "dev_territory_resume.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <tuple>

using namespace viewer_clan;
static void check(bool ok,int line){
    if(!ok){std::fprintf(stderr,"Clan card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(x) check((x),__LINE__)

// The scroll bar of Loot: its arrows are two columns wider than the rail on each side. All of it is there, inside the card.
static void check_loot_scroll_bar_is_whole() {
    constexpr uint32_t arrow = 0xf7961c, thumb = 0xffae24;
    constexpr int arrow_x = 238, rail_x = 240, first_row = 37, last_row = 116;
    std::vector<uint32_t> lower(256 * 192, 0xa24d38);
    const auto fill = [&](int x, int y, int w, uint32_t color) { std::fill_n(lower.begin() + y * 256 + x, w, color); };
    fill(0, 4, 256, 0);
    fill(0, 20, 256, 0);
    fill(3, 26, 1, 0x1c1004);
    fill(7, 122, 1, 0xc7823c);
    fill(248, 122, 1, 0xc7823c);
    for (int y = first_row + 7; y < last_row - 6; ++y) {
        fill(rail_x, y, 8, thumb);
    }
    constexpr int half_widths[] = {1, 2, 3, 3, 4, 5, 6}; // measured, from the tip to the widest row
    for (int row = 0; row < 7; ++row) {
        const int half = half_widths[row];
        fill(arrow_x + 6 - half, first_row + row, 2 * half, arrow);
        fill(arrow_x + 6 - half, last_row - row, 2 * half, arrow);
    }
    CHECK(loot_ledger(lower.data()));

    std::vector<uint32_t> canvas(static_cast<size_t>(width) * height);
    Layout hits;
    draw_ledger(nullptr, lower.data(), canvas, hits, {});
    CHECK(std::count(canvas.begin(), canvas.end(), arrow) == std::count(lower.begin(), lower.end(), arrow));
    CHECK(std::count(canvas.begin(), canvas.end(), thumb) == std::count(lower.begin(), lower.end(), thumb));

    // The arrow ends with the panel, as in Laws, and does not lie on the card's rim.
    constexpr uint32_t rim = 0xe8cc90;
    constexpr int widest_row = 73 + 6;
    const uint32_t* row = canvas.data() + widest_row * width;
    int end_of_arrow = 0;
    for (int x = 0; x < width; ++x) {
        end_of_arrow = row[x] == arrow ? x + 1 : end_of_arrow;
    }
    CHECK(row[end_of_arrow] == rim);
}

// A piece that begins or ends outside of a picture is cut there. The next row and what lies behind the picture stay.
static void check_drawing_stays_inside() {
    constexpr uint32_t paper_color = 0x112233, ink = 0xdfd7cf;
    const std::vector<uint32_t> screen(256 * 192, ink);
    std::vector<uint32_t> canvas(static_cast<size_t>(width) * height, paper_color);
    const auto count_ink = [&] { return std::count(canvas.begin(), canvas.end(), ink); };

    copy(screen.data(), {{0, 0, 20, 4}, width - 5, height - 2}, canvas);
    CHECK(count_ink() == 5 * 2);
    copy(screen.data(), {{250, 190, 20, 4}, 100, 100}, canvas);
    CHECK(count_ink() == 5 * 2 + 6 * 2);
    band(canvas, -3, -1, 8, 2, ink);
    CHECK(count_ink() == 5 * 2 + 6 * 2 + 5);
    ledger_ink(screen.data(), {0, 0, 30, 1}, width - 1, 50, canvas, [](uint32_t) { return true; });
    CHECK(count_ink() == 5 * 2 + 6 * 2 + 5 + 1);
}

// Pieces right of the screen centre are read at their DS column, and a line across the centre keeps
// the break it had when the 16:9 picture left out column 128 (dev_wide_clip.hpp).
static void check_ds_columns(){
    constexpr uint32_t ink=0xdfd7cf,seam=0x3c1c1c;
    std::vector<uint32_t> lower(256*192,0xb25538),canvas(static_cast<size_t>(width)*height);
    Layout hits;
    const auto put=[&](int x,int y,uint32_t c){lower[static_cast<size_t>(y)*256+x]=c;};
    const auto at=[&](int x,int y){return canvas[static_cast<size_t>(y)*width+x];};
    // Loot: the first and last column of the amounts.
    put(3,26,0x1c1004);put(7,122,0xc7823c);put(248,122,0xc7823c);
    for(int x=0;x<256;++x){put(x,4,0);put(x,20,0);}
    for(int y=37;y<119;++y){put(174,y,0x123456);put(175,y,0xabcdef);put(240,y,0xabcdef);}
    CHECK(loot_ledger(lower.data()));
    draw_ledger(nullptr,lower.data(),canvas,hits,{});
    const int tail=112+11;
    CHECK(at(tail,80)==0xabcdef && at(tail+65,80)==0xabcdef);
    for(const uint32_t c:canvas)CHECK(c!=0x123456);
    // An item name across the centre: the amounts keep the place they had, 11 past the old name end.
    for(int x=36;x<131;++x)put(x,40,ink); // 94 columns in the old picture, 95 now
    std::fill(canvas.begin(),canvas.end(),0);draw_ledger(nullptr,lower.data(),canvas,hits,{});
    CHECK(at(130+11,100)==0xabcdef && at(48+94,76)==ink);
    // A description: 40 + 3 + 52 columns filled a line of 95 in the old picture; the second word
    // crosses the centre and is 53 columns wide now. A word that never fitted still moves down.
    for(const int extra:{0,1}){
        std::fill(lower.begin(),lower.end(),0);std::fill(canvas.begin(),canvas.end(),0);
        for(int x=40;x<80;++x)put(x,130,ink);
        for(int x=84;x<137+extra;++x)put(x,130,ink);
        ledger_description(lower.data(),{6,129,244,48},loot_line_pitch,100,50,95,canvas);
        CHECK(at(100,50)==ink && (at(100+43+52,50)==ink)==!extra && (at(100,66)==ink)==!!extra);
    }
    // Quest Report: the rank and the right-hand reward at their DS place, whatever the B button shows.
    std::fill(lower.begin(),lower.end(),0);std::fill(canvas.begin(),canvas.end(),0);
    for(int x=16;x<=240;x+=16){put(x,139,0x862c1c);put(x,152,0x9e3c2c);}
    for(int x=7;x<30;++x)put(x,145,seam);
    put(200,145,0xc78665);put(201,145,0xffffe7);put(130,160,0x223344);put(134,160,0x445566);put(146,160,ink);
    CHECK(report_page(lower.data()));
    draw_report(nullptr,lower.data(),canvas,hits,{});
    int white=0,wrong=0;
    for(const uint32_t c:canvas){white+=c==0xffffe7;wrong+=c==0xc78665;}
    CHECK(white==0 && wrong==0 && at(276,51+12+145-139)==0x3c1c1c); // white is for the DS bar: dark on our paper
}

// Words of two DS lines that share a line of the card stand on one height, though only one of the DS lines has an accent.
static void check_words_of_two_lines_share_a_baseline() {
    constexpr uint32_t ink = 0xdfd7cf;
    constexpr int card_x = 100;
    constexpr int card_y = 50;
    constexpr int word_width = 40;
    constexpr int space = 3;
    constexpr int second_word = card_x + word_width + space;

    struct Line {
        int first_row;
        int last_row;
    };
    const auto draw_two_lines = [&](Line first, Line second, int line_pitch) {
        std::vector<uint32_t> lower(256 * 192);
        std::vector<uint32_t> canvas(static_cast<size_t>(width * height));
        for (const Line& line : {first, second}) {
            for (int y = line.first_row; y <= line.last_row; ++y) {
                for (int x = 10; x < 10 + word_width; ++x) lower[y * 256 + x] = ink;
            }
        }
        ledger_description(lower.data(), {5, 115, 246, 49}, line_pitch, card_x, card_y, 200, canvas);
        return canvas;
    };
    const auto last_row_at = [&](const std::vector<uint32_t>& canvas, int x) {
        int last = -1;
        for (int y = 0; y < height; ++y) {
            if (canvas[y * width + x] == ink) last = y;
        }
        return last;
    };

    // French "Armes a distance": the first DS line has an apostrophe, the second starts with a capital.
    auto canvas = draw_two_lines({118, 130}, {135, 146}, law_line_pitch);
    CHECK(last_row_at(canvas, card_x) == card_y + 12);
    CHECK(last_row_at(canvas, second_word) == card_y + 12);

    // The other way round, at the pitch of the Loot page.
    canvas = draw_two_lines({133, 144}, {147, 159}, loot_line_pitch);
    CHECK(last_row_at(canvas, card_x) == card_y + 11);
    CHECK(last_row_at(canvas, second_word) == card_y + 11);

    // English: both start alike, and both are drawn from the first row as before.
    canvas = draw_two_lines({119, 130}, {135, 146}, law_line_pitch);
    CHECK(canvas[card_y * width + card_x] == ink && canvas[card_y * width + second_word] == ink);
    CHECK(last_row_at(canvas, second_word) == card_y + 11);
}

// A font of three characters: a space, a full stop and an "a" of one ink pixel in row 5.
constexpr int ink_row = 5;
static viewer_law::Font small_font() {
    viewer_law::Font font;
    font.chars = {' ', '.', 'a'};
    font.width = {2, 1, 3};
    font.image = {3, 0, 14, 0, 0, 0, 18, 0, 0, 0, 22, 0, 0, 0,        // where the three characters begin
                  4, 0, 0, 0, 4, 0, 0, 0, 8, ink_row << 4, 0, 0, 3, 0, 0, 0};
    return font;
}

// Two quests with one title in the Quest List: the article is the one of the quest at the cursor, by the game's number.
// Memory is one picture ahead of the screen.
static void check_article_by_number() {
    using namespace dev_quest_numbers;
    constexpr uint32_t block = 0x02210000, record = block + block_records;
    constexpr uint32_t ink = 0x573b2e;
    constexpr int article_x = 219, article_y = 72;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    const auto put = [&](uint32_t address, uint32_t value, size_t bytes) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, bytes);
    };
    put(clan_block_pointer, block, 4);
    put(record + record_count, 9, 2);
    put(record + record_items, block + block_items, 4);
    for (uint32_t i = 0; i < 9; ++i) put(block + block_items + 2 * i, i % 2 ? 300 : 40, 2);

    const std::vector<uint32_t> upper(256 * 192);
    std::vector<uint32_t> lower(256 * 192, 0x965234);
    const auto pixel = [&](int x, int y, uint32_t colour) { lower[static_cast<size_t>(y) * 256 + x] = colour; };
    pixel(1, 38, 0x1c1004);
    pixel(2, 54, 0xc7823c);
    pixel(148, 33, 0x4d1c1c);
    pixel(160, 35, 0xc78665); // a heading: the Quest List, not the Primer
    for (int x = 12; x < 142; ++x) pixel(x, 51, 0xff7d4d); // the cursor is on the first row
    pixel(20, 48, 0xdfd7cf);

    viewer_law::Assets assets;
    assets.font = small_font();
    QuestCatalog catalog;
    const uint64_t key = quest_title_key(lower.data(), 44, 4, 146);
    const std::string letter(1, 3), two_letters(2, 3);
    using End = QuestCatalog::End;
    catalog.entries = {{false, key, letter, letter, End::complete, {Kind::quest, 40}},
                       {false, key, letter, two_letters, End::complete, {Kind::quest, 300}}};

    viewer_clan_transition::State state;
    const auto letters = [&] {
        state.update(upper.data(), lower.data(), nullptr, 256, true, nullptr, {&assets, &catalog}, {ram.data()});
        const size_t first = static_cast<size_t>(article_y + ink_row) * width + article_x;
        return (state.canvas[first] == ink) + (state.canvas[first + 3] == ink);
    };
    letters();
    CHECK(letters() == 1);
    put(record + record_first_row, 1, 2); // the list goes up by one entry: memory first, then the screen
    CHECK(letters() == 1);
    CHECK(letters() == 2);

    // The clan's name stands where the text has its mark. Without a name the text ends there.
    catalog.entries[1].body = dev_clan_name::mark + letter;
    CHECK(letters() == 0);
    put(dev_clan_name::name_address, 3, 1);
    CHECK(letters() == 2);
    catalog.entries[1].body = two_letters;

    put(clan_block_pointer, 0, 4);
    letters();
    CHECK(letters() == 0);
}

// The Quest List of the DS with a title, a rank and the days in each row. The colours, the shapes and the places of the
// signs are measured on the DS (runs en-acc4 and en-dsp7).
struct QuestScreen {
    static constexpr uint32_t ground = 0xb65938, letter = 0xdfd7cf, outline = 0x3c1c1c, digit = 0xffffe7;
    static constexpr uint32_t heading = 0xc78665, tick_edge = 0x7d2424, tick_gold = 0xffbe24;
    static constexpr uint32_t dark_bird = 0x753c34, golden_bird = 0xffe700, bird_edge = 0x14140c;
    static constexpr uint32_t arrow = 0xf7961c, thumb = 0xffae24, track = 0x552424, cursor = 0xff7d4d;
    static constexpr int longest_title = 121; // with its outline, in all three languages
    std::vector<uint32_t> pixels = std::vector<uint32_t>(256 * 192, ground);

    void fill(int x, int y, int w, int h, uint32_t color) {
        for (int row = y; row < y + h; ++row) std::fill_n(pixels.begin() + row * 256 + x, w, color);
    }
    explicit QuestScreen(int cursor_row) {
        fill(154, 33, 19, 6, heading);
        fill(181, 33, 24, 6, heading); // the French word
        for (int row = 0; row < 7; ++row) {
            const int y = 44 + 16 * row;
            if (row == cursor_row) fill(8, y + 2, 226, 12, cursor);
            fill(13, y + 3, longest_title, 10, outline);
            fill(14, y + 4, longest_title - 2, 8, letter);
            fill(158, y + 4, 13, 8, digit);
            fill(184, y + 4, 15, 8, digit);
        }
    }
    void add_tick(int row) {
        const int y = 44 + 16 * row;
        fill(15, y - 2, 2, 1, tick_edge);
        fill(8, y - 1, 2, 11, tick_gold);
        fill(6, y + 5, 1, 4, tick_edge);
        fill(15, y - 1, 3, 1, tick_edge);
    }
    void add_bird(int row, uint32_t color) {
        const int y = 44 + 16 * row;
        fill(213, y - 1, 10, 16, color);
        fill(211, y + 4, 1, 1, bird_edge);
        fill(224, y, 1, 1, bird_edge);
    }
    void add_bar() {
        constexpr int half_widths[] = {1, 2, 3, 3, 4, 5, 6};
        for (int row = 0; row < 7; ++row) {
            const int half = half_widths[row];
            fill(246 - half, 44 + row, 2 * half, 1, arrow);
            fill(246 - half, 155 - row, 2 * half, 1, arrow);
        }
        fill(242, 52, 8, 80, thumb);
        fill(242, 132, 8, 16, track);
    }
    std::vector<uint32_t> draw(Layout& hits) const {
        std::vector<uint32_t> canvas(static_cast<size_t>(width) * height);
        draw_quests(nullptr, pixels.data(), canvas, hits, {});
        return canvas;
    }
    std::vector<uint32_t> draw() const {
        Layout hits;
        return draw(hits);
    }
};
struct ColorExtent { int left, top, right, bottom, count; };
static ColorExtent extent_of(const std::vector<uint32_t>& canvas, uint32_t color, Rect in = {0, 0, width, height}) {
    ColorExtent found{width, height, -1, -1, 0};
    for (int y = in.y; y < in.y + in.h; ++y) {
        for (int x = in.x; x < in.x + in.w; ++x) {
            if (canvas[y * width + x] != color) continue;
            found = {std::min(found.left, x), std::min(found.top, y), std::max(found.right, x), std::max(found.bottom, y),
                     found.count + 1};
        }
    }
    return found;
}

// Everything in a row has its place, clear of its neighbour, also beside the longest title and under the longest heading.
static void check_places_in_the_quest_list() {
    using S = QuestScreen;
    const auto canvas = S(-1).draw();
    constexpr Rect row{16, 96, 197, 16}, heads{100, 52, 113, 13}; // the third row, and the headings over the numbers
    const ColorExtent title = extent_of(canvas, S::outline, row), digits = extent_of(canvas, S::digit, row);
    CHECK(title.left == 23 && title.right == 143 && title.count > 0);
    CHECK(digits.left == 145 && digits.right == 181 && digits.count == (13 + 15) * 8);
    CHECK(canvas[104 * width + 157] == S::digit && canvas[104 * width + 158] != S::digit);
    CHECK(canvas[104 * width + 166] != S::digit && canvas[104 * width + 167] == S::digit);
    const ColorExtent words = extent_of(canvas, S::heading, heads);
    CHECK(words.left == 139 && words.right == 187 && words.count == (19 + 24) * 6);
    CHECK(canvas[55 * width + 157] == S::heading && canvas[55 * width + 158] != S::heading);
}

// The tick and the bird are whole, in the row they belong to, and nothing else of their colours is taken for one.
static void check_signs_of_the_quest_list() {
    using S = QuestScreen;
    for (const int cursor : {-1, 0, 3}) {
        S screen(cursor);
        screen.add_tick(0);
        screen.add_tick(3);
        screen.add_bird(3, S::dark_bird);
        screen.add_bird(4, S::dark_bird);
        screen.add_bird(6, S::golden_bird);
        screen.fill(60, 100, 3, 3, S::tick_gold); // a spot of their colours elsewhere
        screen.fill(140, 100, 3, 3, S::dark_bird);
        const auto canvas = screen.draw();
        const ColorExtent gold = extent_of(canvas, S::tick_gold), edge = extent_of(canvas, S::tick_edge);
        CHECK(gold.count == 2 * 2 * 11 && gold.left == 18 && gold.right == 19 && gold.top == 63 && gold.bottom == 121);
        CHECK(edge.count == 2 * (2 + 4 + 3) && edge.left == 16 && edge.right == 27 && edge.top == 62);
        const ColorExtent dark = extent_of(canvas, S::dark_bird), golden = extent_of(canvas, S::golden_bird);
        CHECK(dark.count == 2 * 160 && dark.left == 187 && dark.right == 196 && dark.top == 111 && dark.bottom == 142);
        CHECK(golden.count == 160 && golden.left == 187 && golden.top == 159 && golden.bottom == 174);
        const ColorExtent bird = extent_of(canvas, S::bird_edge);
        CHECK(bird.count == 6 && bird.left == 185 && bird.right == 198);
        if (cursor >= 0) { // the cursor's row reaches past the bird
            const int y = 64 + 16 * cursor + 7;
            CHECK(canvas[y * width + 199] == 0xcf653c && canvas[y * width + 197] == S::cursor);
            CHECK(canvas[y * width + 200] == 0x985234);
        }
    }
}

// Seven quests have no bar, eight have the game's own with both arrows. Nothing else changes with it.
static void check_bar_of_the_quest_list() {
    using S = QuestScreen;
    S short_list(2), long_list(2);
    long_list.add_bar();
    Layout short_hits, long_hits;
    const auto seven = short_list.draw(short_hits), eight = long_list.draw(long_hits);
    CHECK(extent_of(seven, S::arrow).count == 0 && extent_of(seven, S::thumb).count == 0);
    for (const uint32_t color : {S::arrow, S::thumb, S::track}) {
        CHECK(extent_of(eight, color).count == std::count(long_list.pixels.begin(), long_list.pixels.end(), color));
    }
    const ColorExtent arrows = extent_of(eight, S::arrow);
    CHECK(arrows.left == 200 && arrows.right == 211 && arrows.top == 64 && arrows.bottom == 175);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool is_bar = x >= 200 && x <= 211 && y >= 64 && y <= 175;
            CHECK(is_bar || seven[y * width + x] == eight[y * width + x]);
        }
    }
    const auto lower_arrow = touch(long_hits, width, height, 205, 172);
    CHECK(lower_arrow.x == 245 && lower_arrow.y == 192 + 152);
    CHECK(touch(short_hits, width, height, 205, 172).x < 0);
    const auto on_bird = touch(long_hits, width, height, 190, 120);
    CHECK(on_bird.x == 216 && on_bird.y == 192 + 100);
}

// The cursor changes only the two rows that it leaves and reaches, and there only the ground behind the words and signs.
static void check_cursor_moves_nothing_in_the_quest_list() {
    using S = QuestScreen;
    const auto draw = [](int cursor) {
        S screen(cursor);
        for (int row = 0; row < 7; ++row) {
            screen.add_tick(row);
            screen.add_bird(row, S::dark_bird);
        }
        screen.add_bar();
        return screen.draw();
    };
    const auto is_ground = [](uint32_t pixel) { return pixel == 0x985234 || pixel == 0xcf653c || pixel == S::cursor; };
    const auto before = draw(2), after = draw(3);
    for (size_t i = 0; i < before.size(); ++i) {
        CHECK(before[i] == after[i] || (is_ground(before[i]) && is_ground(after[i])));
    }
}

// A rumor has no icon before its title: its first letters stand where a notice has the icon, and belong to the title.
static void check_rumor_title_is_whole() {
    using namespace dev_quest_numbers;
    std::vector<uint32_t> lower(256 * 192, 0x965234);
    const auto pixel = [&](int x, int y, uint32_t colour) { lower[static_cast<size_t>(y) * 256 + x] = colour; };
    for (int x = 12; x < 142; ++x) pixel(x, 51, 0xff7d4d);
    pixel(17, 48, 0xdfd7cf);
    pixel(19, 48, 0x123456); // a soft edge of the letter, not an icon
    pixel(40, 48, 0xdfd7cf);

    viewer_law::Assets assets;
    assets.font = small_font();
    QuestCatalog catalog;
    const std::string letter(1, 3);
    const uint64_t key = quest_title_key(lower.data(), 44, 4, 224);
    catalog.entries = {{true, key, letter, letter, QuestCatalog::End::complete, {Kind::rumor, 14}}};
    DrawData data{&assets, &catalog};
    data.list.kind = Kind::rumor;
    data.list.numbers[0] = 14;

    std::vector<uint32_t> canvas(static_cast<size_t>(width) * height);
    Layout hits;
    const auto at = [&](int x, int y) { return canvas[static_cast<size_t>(y) * width + x]; };
    draw_quests(nullptr, lower.data(), canvas, hits, data);
    CHECK(at(219, 72 + ink_row) == 0x573b2e);
    CHECK(at(27, 68) == 0xdfd7cf && at(29, 68) != 0x123456);
    data.catalog = nullptr; // the title alone, from its first letter
    draw_quests(nullptr, lower.data(), canvas, hits, data);
    CHECK(at(220, 54) == 0xdfd7cf && at(243, 54) == 0xdfd7cf);
}

// A title that is longer than the list ends with three dots, behind a whole letter. One that just fits has none.
static void check_long_title_ends_with_dots() {
    constexpr uint32_t ink = 0xdfd7cf, outline = 0x3c1c1c, ground = 0x985234;
    constexpr int inside = 206, row = 64; // the last column of the list, and its first row
    std::vector<uint32_t> lower, canvas;
    const auto draw = [&](int letters, int space_at) { // letters of four columns with a gap, from column 33
        lower.assign(256 * 192, 0x965234);
        for (int i = 0; i < letters; ++i) {
            for (int x = 0; x < 6 && i != space_at; ++x) {
                for (int y = 48; y < 58; ++y) {
                    lower[static_cast<size_t>(y) * 256 + 32 + 5 * i + x] = x == 0 || x == 5 ? outline : ink;
                }
            }
        }
        canvas.assign(static_cast<size_t>(width) * height, 0);
        Layout hits;
        draw_quests(nullptr, lower.data(), canvas, hits, {});
    };
    const auto at = [&](int x, int y) { return canvas[static_cast<size_t>(y) * width + x]; };
    const auto dots_begin = [&](int x) {
        return at(x + 1, row + 10) == ink && at(x + 2, row + 10) == outline && at(x + 3, row + 11) == ink &&
               at(x + 5, row + 11) == ink && at(x + 6, row + 11) == outline && at(x + 1, row + 9) == outline;
    };

    draw(32, -1); // ends in column 192 of the DS screen
    CHECK(at(201, row + 5) == ink && at(202, row + 5) == outline && at(203, row + 5) == ground);
    draw(38, -1);
    CHECK(at(196, row + 5) == ink && dots_begin(197) && at(204, row + 5) == ground);
    draw(38, 30); // a space before the place of the dots
    CHECK(at(191, row + 5) == ink && dots_begin(192) && at(199, row + 5) == ground);
    for (int y = row; y < row + 16; ++y) CHECK(at(inside + 1, y) != ink && at(inside + 1, y) != outline);
}

// A title nearly as long as its row leaves little of the lit band to see. The row is the one at the cursor all the same.
static void check_row_of_the_longest_title() {
    std::vector<uint32_t> lower(256 * 192, 0x965234);
    const auto line = [&](int row) { return lower.begin() + (51 + 16 * row) * 256; };
    CHECK(quest_row(lower.data()) == -1);
    std::fill(line(4) + 6, line(4) + 238, 0xff7d4d);
    std::fill(line(4) + 12, line(4) + 200, 0xdfd7cf); // 34 lit columns are left
    CHECK(quest_row(lower.data()) == 4);
}

// The article beside the Quest List, with the small font.
static void check_article_wraps_and_ends() {
    constexpr uint32_t ink = 0x573b2e;
    constexpr int right = 12; // three times "a"
    const viewer_law::Font font = small_font();
    const std::string word(3, 3), letter(1, 3), space(1, 1), paragraph(1, 0);
    const std::string kept(1, static_cast<char>(kept_space));

    std::vector<uint32_t> canvas;
    const auto draw = [&](const std::string& text, int bottom) {
        canvas.assign(static_cast<size_t>(width) * height, 0);
        quest_excerpt(canvas, font, text, 0, 0, right, bottom, ink);
    };
    const auto begins_with_a = [&](int line_y) { return canvas[static_cast<size_t>(line_y + ink_row) * width] == ink; };

    // The space before a closing mark does not end the line: the letter before it goes down as well.
    draw(letter + space + letter + space + letter, 60);
    CHECK(begins_with_a(0) && canvas[ink_row * width + 5] == ink && begins_with_a(13));
    draw(letter + space + letter + letter + kept + letter, 60);
    CHECK(begins_with_a(0) && canvas[ink_row * width + 5] != ink && begins_with_a(13));
    CHECK(canvas[(13 + ink_row) * width + 8] == ink); // two letters and a space further on

    // A shortened text ends with three dots, never with four. The dot gets the ink pixel of the "a" for this.
    viewer_law::Font dotted = font;
    dotted.image[6] = dotted.image[10];
    const auto ink_pixels = [&](const std::string& text) {
        canvas.assign(static_cast<size_t>(width) * height, 0);
        quest_excerpt(canvas, dotted, text, 0, 0, right, 16, ink);
        return std::count(canvas.begin() + ink_row * width, canvas.begin() + (ink_row + 1) * width, ink);
    };
    const std::string stop(1, 2);
    CHECK(ink_pixels(letter + stop) == 2);
    CHECK(ink_pixels(letter + paragraph + letter) == 4);
    CHECK(ink_pixels(letter + stop + paragraph + letter) == 4);

    // A signature stands four rows further down where there is room for that, and without the gap where there is not.
    draw(word + paragraph + word, 60);
    CHECK(begins_with_a(0) && begins_with_a(17));
    draw(word + paragraph + word, 30);
    CHECK(begins_with_a(0) && begins_with_a(14));
}

// The point at the clan symbol's lower left stays whole in the Clan Menu in every colour it runs through. The fifteen
// colours and the point's rows are measured on the DS (run bh4, 13500 to 14300).
static void test_clan_symbol_is_whole_in_every_colour() {
    constexpr uint32_t sheet = 0xc3d392, sheet_edge = 0x189279;
    struct Row {
        int y, left, right;
    };
    constexpr Row point[] = {{39, 8, 12}, {40, 8, 11}, {41, 8, 10}, {42, 7, 9}, {43, 7, 8}, {44, 6, 7}, {46, 5, 6}};
    for (const uint32_t colour : {0xf37100u, 0xf38200u, 0xf39a00u, 0xf3aa00u, 0xebba00u, 0xebd300u, 0xebe300u, 0xe3f300u,
                                  0xc3eb10u, 0x9ae328u, 0x71db41u, 0x49cb59u, 0x30c379u, 0x18b292u, 0x08aab2u}) {
        std::vector<uint32_t> upper(256 * 192, sheet), canvas(static_cast<size_t>(width) * height, 0x654321);
        for (const Row& row : point) {
            for (int x = row.left; x <= row.right; ++x) {
                upper[row.y * 256 + x] = colour;
            }
            upper[row.y * 256 + row.right + 1] = sheet_edge;
        }
        Layout hits;
        home_ledger(upper.data(), nullptr, canvas, {}, hits);
        for (const Row& row : point) {
            for (int x = row.left; x <= row.right; ++x) {
                CHECK(canvas[(15 + row.y) * width + 104 + x] == colour);
            }
            CHECK(canvas[(15 + row.y) * width + 104 + row.right + 1] != sheet_edge);
        }
    }
}

// French and Spanish use rows of the clan sheet that English leaves empty: the outline under a tail or a bracket, and
// the outline over an accent. The rows are measured on the DS.
static void test_tails_and_accents_of_the_clan_sheet_are_whole() {
    constexpr uint32_t outline = 0x381818, heading_outline = 0x551c1c, list_paper = 0xbb7755, ds_frame = 0xf0d0a0;
    constexpr int left = 17, right = 367, bottom = 202, width_of_ink = 10;
    std::vector<uint32_t> upper(256 * 192, 0x71ba82), canvas(static_cast<size_t>(width) * height, 0x654321);
    for (int x = 0; x < width_of_ink; ++x) {
        for (int y = 164; y <= 175; ++y) {
            upper[y * 256 + 40 + x] = outline; // the date
        }
        for (int y = 177; y <= 187; ++y) {
            upper[y * 256 + 100 + x] = outline; // the auction countdown
        }
    }
    CHECK(!clan_dates(upper.data(), canvas, {}, left, right, bottom));
    CHECK(canvas[(bottom - 16 + 175 - 163) * width + left] == outline);
    CHECK(canvas[(bottom - 15 + 187 - 177) * width + right - 1] == outline);

    std::vector<uint32_t> lower(256 * 192, list_paper);
    lower[42 * 256 + 23] = heading_outline;
    lower[42 * 256 + 60] = ds_frame;
    Layout hits;
    home_ledger(upper.data(), lower.data(), canvas, {}, hits);
    CHECK(canvas[46 * width + 12 + 23] == heading_outline);
    CHECK(canvas[46 * width + 12 + 60] != ds_frame);
}

// A window opened on a Territory state has never seen the Clan Home background.
static void check_legacy_territory_sheet() {
    using territory_resume::skip_old_sheet;
    constexpr uint32_t old_tag = 0x31505254;
    std::vector<uint32_t> scene(1 + 256 * 192, 0x123456);
    scene.front() = old_tag;
    const auto size = scene.size() * sizeof(uint32_t);
    std::vector<unsigned char> storage(size + 2);
    auto* start = storage.data() + 1; // old records need not be aligned
    std::memcpy(start, scene.data(), size);
    CHECK(skip_old_sheet(start, size, 0) == 0);
    CHECK(skip_old_sheet(start, size - 1, 0) == size - 1);
    CHECK(skip_old_sheet(start, size + 1, 0) == size + 1);
    CHECK(skip_old_sheet(storage.data(), size + 1, 1) == 1);
    start[0] ^= 1;
    CHECK(skip_old_sheet(start, size, 0) == size);
}

int main(){
    check_legacy_territory_sheet();
    check_drawing_stays_inside();
    check_loot_scroll_bar_is_whole();
    test_clan_symbol_is_whole_in_every_colour();
    test_tails_and_accents_of_the_clan_sheet_are_whole();
    check_ds_columns();
    check_article_wraps_and_ends();
    check_article_by_number();
    check_row_of_the_longest_title();
    check_long_title_ends_with_dots();
    check_rumor_title_is_whole();
    check_places_in_the_quest_list();
    check_signs_of_the_quest_list();
    check_bar_of_the_quest_list();
    check_cursor_moves_nothing_in_the_quest_list();
    check_words_of_two_lines_share_a_baseline();
    std::vector<uint32_t> upper(256*192),lower(upper.size()),canvas;
    Layout hits;
    for(size_t i=0;i<lower.size();++i)lower[i]=0x600000+static_cast<unsigned>(i);
    compose(upper.data(),lower.data(),canvas,nullptr,{},&hits);
    CHECK(hits.pieces.empty()); // an unknown page is never put on our paper (dev_clan_unknown_page_test.cpp)
    CHECK(touch(hits,0,0,0,0).x<0);
    CHECK(touch(hits,width,height,63,20).x<0);
    hits.map({50,25,16,12},90,50);
    CHECK(touch(hits,width*3,height*3,90*3,50*3).x==50);
    CHECK(touch(hits,width*3,height*3,90*3,50*3).y==217);

    // Identification follows the fixed frame even when all board tiles change.
    auto pixel=[&](int x,int y,uint32_t c){lower[y*256+x]=c;};
    pixel(3,145,0xb67949);pixel(252,148,0x693828);pixel(4,158,0x9a512c);
    pixel(6,145,0x862c1c);pixel(255,183,0xe7a634);
    for(int x=16;x<=240;x+=16){pixel(x,139,0x862c1c);pixel(x,152,0x9e3c2c);}
    for(int round=0;round<2;++round){
        for(int x=229;x<256;++x)pixel(x,173,x>=231-round?0x652c0c:0);
        for(int y:{180,184,186}){
            pixel(228,y,0xe7a634);pixel(229,y,round?0:0xe7a634);pixel(230,y,round?0x444444:0);
        }
        CHECK(page(upper.data(),lower.data())==Page::quest_report);
        compose(upper.data(),lower.data(),canvas,nullptr,{},&hits);
        for(int y=0;y<137;++y)for(int x=0;x<256;++x){
            CHECK(canvas[(46+y)*width+11+x]==lower[y*256+x]);
            const auto pos=touch(hits,width,height,11+x,46+y);
            CHECK(pos.x==x && pos.y==192+y);
        }
        CHECK(touch(hits,width,height,344,193).x==237-round);
        CHECK(touch(hits,width,height,369,193).x==255);
        CHECK(touch(hits,width,height,369,182).x<0);
        pixel(252,148,0);pixel(251,148,0x693828);
        std::fill_n(lower.begin(),137*256,0x845731);
    }
    // A scroll limit exposes the native map surround and a clipped number.
    // Cursor and badge ink over the surround, and complete numbers, survive.
    std::fill(lower.begin(),lower.end(),0xc79655);
    for(int y=0;y<137;++y)for(int x=0;x<256;++x){
        if(y<6 || x<6)pixel(x,y,0x1c342c);
        else if(y==6 || x==6)pixel(x,y,0x3c4d24);
    }
    pixel(64,2,0xffff55); // The cursor obscures one edge measurement.
    pixel(2,129,0xd7552c);
    for(int y=55;y<63;++y)pixel(12,y,0x9e3c2c);
    pixel(11,134,0x9e6d3c);pixel(12,135,0x9e3c2c);pixel(12,136,0x753824);
    Layout board_hits;
    const auto shown=[&](int x,int y){return canvas[(46+y)*width+11+x];};
    report_board(lower.data(),canvas,board_hits);
    CHECK(shown(150,5)==0xe8cc90 && shown(6,64)==0xe8cc90);
    CHECK(shown(64,2)==0xffff55 && shown(2,129)==0xd7552c);
    CHECK(shown(12,62)==0x9e3c2c);
    CHECK(shown(11,134)==0xc79655 && shown(12,135)==0xc79655 && shown(12,136)==0xc79655);
    CHECK(touch(board_hits,width,height,11+12,46+135).y==192+135);
    for(int y=128;y<136;++y)pixel(12,y,0x9e3c2c);
    report_board(lower.data(),canvas,board_hits);
    CHECK(shown(12,128)==0x9e3c2c && shown(12,135)==0x9e3c2c);
    // Far from that limit the same RGB values can be ordinary game art.
    std::fill(lower.begin(),lower.end(),0x868e4d);pixel(2,2,0x1c342c);
    report_board(lower.data(),canvas,board_hits);
    CHECK(shown(2,2)==0x1c342c);
    std::fill(lower.begin(),lower.end(),0);
    for(int row=0;row<7;++row){
        const int ys[]={62,78,94,110,126,156,172};
        pixel(9,ys[row],0xffffa6);CHECK(home_row(lower.data())==row);
        pixel(9,ys[row],0);
    }
    shell(canvas);
    CHECK(canvas[31*width+16]==canvas[32*width+16]);
    CHECK(canvas[31*width+365]==canvas[32*width+365]);
    // A descender on the last Home row stays inside the card and still
    // points to its original game row after the menu groups move closer.
    std::fill(lower.begin(),lower.end(),0xbb7755);
    pixel(23,176,0x381818);
    Layout home_hits;
    home_ledger(upper.data(),lower.data(),canvas,{},home_hits);
    CHECK(canvas[176*width+35]==0x381818);
    CHECK(canvas[179*width+35]==0xa85b3d);
    CHECK(touch(home_hits,width,height,35,176).y==192+176);
    // Keep the live selected tab's lettering but leave the original DS bar behind.
    pixel(30,12,0xdfd7cf);
    Layout tab_hits;
    quest_tabs(lower.data(),canvas,tab_hits);
    CHECK(canvas[30*width+208]==0xdfd7cf);
    CHECK(canvas[30*width+209]==0x955035);
    CHECK(touch(tab_hits,width,height,208,30).x==30);
    // A strip of unrelated source pixels above Y must not appear on the paper.
    for(int x=0;x<59;++x)pixel(x,175,0x652c0c);
    pixel(0,176,0xffcf55);
    pixel(11,174,0x000001);
    const auto above_sort=canvas[184*width+33];
    Layout sort_hits;
    clan_sort_pill(lower.data(),canvas,sort_hits);
    CHECK(canvas[184*width+33]==above_sort);
    CHECK(touch(sort_hits,width,height,33,185).x==11);
    // A moving window on the sheet is not a finished page. In particular the
    // upper stats can remain bright after the lower screen has faded to black.
    viewer_clan_transition::State transition;
    std::fill(upper.begin(),upper.end(),0);
    std::fill(lower.begin(),lower.end(),0);
    upper[42*256+123]=0xc3d392;upper[21*256+226]=0xd3c379;
    upper[21*256+62]=0x189279;upper[164]=0x283830;
    pixel(124,0,0xe7ae5d);pixel(208,0,0x9e6d34);pixel(145,20,0xd7964d);
    pixel(187,21,0xc7863c);pixel(254,36,0x6d3c14);
    pixel(6,45,0x551c1c);pixel(2,54,0xaa5134);pixel(9,62,0xffffa6);
    for(int y:{54,172}){pixel(83,y,0xd38e45);pixel(84,y,0x382814);}
    transition.update(upper.data(),lower.data(),nullptr,256,true,nullptr,{});
    CHECK(transition.visible && !transition.hits.pieces.empty());
    const auto home=transition.canvas;
    // Clear one side of the sliding command box, keeping most of the sheet lit.
    std::fill(lower.begin()+40*256,lower.end(),0xb9874f);
    pixel(254,36,0x6d3c14);
    transition.update(upper.data(),lower.data(),nullptr,256,true,nullptr,{});
    CHECK(transition.visible && transition.canvas==home && transition.hits.pieces.empty());
    std::fill(lower.begin(),lower.end(),0);
    transition.update(upper.data(),lower.data(),nullptr,256,false,nullptr,{});
    CHECK(transition.visible && transition.hits.pieces.empty());
    CHECK(std::all_of(transition.canvas.begin(),transition.canvas.end(),[](uint32_t c){return c==0;}));
    // The new parent is free to fade in on its very first non-black frame.
    std::fill(lower.begin(),lower.end(),0x040408);
    transition.update(upper.data(),lower.data(),nullptr,256,false,nullptr,{});
    CHECK(!transition.visible);
    transition.reset();
    CHECK(!transition.visible && transition.hits.pieces.empty());
    // Both the map and Clan show the same upper stats. At very low light
    // the map's uniform top edge used to admit a card two frames before the
    // map went black. The distinct top weave returns only on the Clan side.
    auto edges=[&](uint32_t corner,uint32_t bright,uint32_t weave,uint32_t center,uint32_t rim){
        pixel(2,0,corner);pixel(124,0,bright);pixel(208,0,weave);
        pixel(145,20,center);pixel(187,21,center);pixel(254,36,rim);
    };
    auto observe=[&](){transition.update(upper.data(),lower.data(),nullptr,256,false,nullptr,{});};
    edges(0x181408,0x181408,0x181408,0x0c0804,0x0c0804);observe();CHECK(!transition.visible);
    edges(0x0c0804,0x0c0804,0x0c0804,0x040404,0x040404);observe();CHECK(!transition.visible);
    // Similar colours alone are insufficient before an actual blackout.
    edges(0x080400,0x100c04,0x080804,0x0c0804,0x080400);observe();CHECK(!transition.visible);
    std::fill(lower.begin(),lower.end(),0);observe();CHECK(!transition.visible);
    edges(0x080400,0x100c04,0x080804,0x0c0804,0x080400);observe();
    CHECK(transition.visible && transition.hits.pieces.empty());
    CHECK(transition.canvas[30*width+360]!=0);
    // A direct restore on the quest board has an unambiguous native frame.
    transition.reset();std::fill(lower.begin(),lower.end(),0);
    for(int x=16;x<=240;x+=16){pixel(x,139,0x862c1c);pixel(x,152,0x9e3c2c);}
    observe();CHECK(transition.visible && !transition.hits.pieces.empty());
    // Territory follows a full scene change (the game fades to black from the Clan Menu).
    // v0.4.3: it has its own 16:9 layout, so the page and the Clan upper screen alone
    // show it (before, d7d464c left this standalone map in the original window).
    transition.reset();std::fill(lower.begin(),lower.end(),0x753c2c);
    pixel(4,129,0xa6553c);pixel(3,160,0xa6553c);pixel(253,190,0xa6553c);
    CHECK(territory_page(lower.data()));
    observe();CHECK(transition.visible);
    transition.reset();
    // Loot's body arrives before its independently moving category strip.
    // A full list with a header rim inside the ink crop is still in transit.
    std::fill(lower.begin(),lower.end(),0x863824);
    pixel(3,26,0x1c1004);pixel(7,122,0xc7823c);pixel(248,122,0xc7823c);pixel(4,4,0);
    for(int x=0;x<256;++x)pixel(x,17,0);
    CHECK(!loot_ledger(lower.data()));
    for(int x=0;x<256;++x){pixel(x,17,0x863824);pixel(x,20,0);}
    for(int x=70;x<118;++x)pixel(x,20,0xffcf6d); // live material icon colours
    CHECK(loot_ledger(lower.data()));

    // Spanish and French have longer commands: the list is wider, and the statistics stand four columns further right.
    {
        std::fill(lower.begin(),lower.end(),0xbb7755);
        for(int y=44;y<180;++y){pixel(109,y,0xd38e45);pixel(110,y,0x382814);}
        CHECK(home_edge(lower.data())==109);
        pixel(103,70,0x381818);                       // the last letter of the longest command
        upper[108*256+100]=0x3c1c1c;                  // a letter of the statistics
        std::vector<uint32_t> list(width*height,0xe8cc90);
        Layout h;home_ledger(upper.data(),lower.data(),list,{},h);
        CHECK(list[74*width+108]==0x381818 && list[74*width+109]==0xa85b3d);
        CHECK(list[124*width+208]==0x3c1c1c);
        CHECK(touch(h,width,height,108,74).x==103);
        // The wood around the page never shows the list.
        std::vector<uint32_t> wood;
        system_paper(lower.data(), wood, dev_game_language::Language::french);
        CHECK(std::count(wood.begin()+28*width,wood.end(),0xd38e45u)==0);
        for(int y=44;y<180;++y){pixel(109,y,0xbb7755);pixel(110,y,0xbb7755);pixel(83,y,0xd38e45);pixel(84,y,0x382814);}
        CHECK(home_edge(lower.data())==83);
        // The list grows with the commands the player has reached. A sliding list has its rim on one of the rows only.
        for(int y=44;y<180;++y){pixel(83,y,0xbb7755);pixel(84,y,0xbb7755);pixel(110,y,0xd38e45);pixel(111,y,0x382814);}
        CHECK(home_edge(lower.data())==110);
        pixel(110,172,0xbb7755);CHECK(home_edge(lower.data())<0);
    }
    // The Quest List's band of headings has rows of its own in every language. While the window slides, the band passes
    // over the other languages' rows and must not be taken for a landed page.
    {
        using dev_game_language::Language;
        const auto band=[&](int top,int rows){
            std::fill(lower.begin(),lower.end(),0xbe613c);pixel(1,38,0x1c1004);pixel(2,54,0xc7823c);
            for(int y=top;y<top+rows;++y)pixel(148,y,0x4d1c1c);
        };
        for(int off=0;off<30;++off){
            band(31+off,10);
            CHECK(quests_page(lower.data(),Language::english)==(off<=2)); // two rows were always allowed in English
            if(off)CHECK(!quests_page(lower.data(),Language::french) && !quests_page(lower.data(),Language::spanish));
            for(const int at:{off,-off}){
                band(33+at,6);CHECK(quests_page(lower.data(),Language::french)==(at==0));
                band(34+at,6);CHECK(quests_page(lower.data(),Language::spanish)==(at==0));
            }
        }
        std::fill(lower.begin(),lower.end(),0xbe613c);
        pixel(1,38,0x1c1004);pixel(2,54,0xc7823c);
        for(const auto l:{Language::english,Language::french,Language::spanish})CHECK(!quests_page(lower.data(),l));
    }
    // An accent on the sort order's last letter stands in the button's top outline and is not its end.
    {
        std::fill(lower.begin(),lower.end(),0xe7a634);
        for(int x=0;x<60;++x)pixel(x,177,0x652c0c);
        pixel(50,177,0x3c1c1c);pixel(51,177,0xdfd7cf);pixel(62,180,0x123456);
        pixel(0,178,0xffcf55);
        std::vector<uint32_t> c(width*height);Layout h;clan_sort_pill(lower.data(),c,h);
        CHECK(c[188*width+22+62]==0x123456);
    }

    // v0.4.3 (audit #28): Clan Territory in its 16:9 layout. Map frame 1:1 on the left with
    // its missing top edge mirrored from its bottom edge, the Back button's corner completed
    // from the mirror image, the CHAMP column on the right, the Back pill at the card's corner.
    {
        std::fill(lower.begin(),lower.end(),0x753c2c);                    // surround
        for(int y=0;y<120;++y)for(int x=12;x<244;++x)pixel(x,y,0xa6653c); // map ground
        for(int y=125;y<192;++y)for(int x=1;x<256;++x)pixel(x,y,0xa6553c); // CHAMP panel
        for(int y=116;y<120;++y)for(int x=7;x<249;++x)pixel(x,y,0xcfa65d+static_cast<unsigned>(y-116)); // bottom edge rows
        pixel(2,65,0x3c1c1c);pixel(100,40,0x123456);                      // a place name at the far left, a map mark
        pixel(30,114,0x654321);                                           // frame detail mirrored under the pill
        for(int y=112;y<132;++y)for(int x=224;x<256;++x)pixel(x,y,0xe7a634);
        for(int x=231;x<256;++x)pixel(x,112,0x652c0c);                    // the pill's top outline (first = 231)
        for(int x=9;x<50;x+=3)pixel(x,123,0xf78e14);                      // CHAMP lettering
        pixel(10,124,0xf78e14);pixel(18,124,0xf78e14);pixel(9,124,0x4d241c);pixel(2,125,0x4d241c); // its fixed live pixels
        for(int y=135;y<146;++y)for(int x=14;x<137;++x)pixel(x,y,0x9e3c34);  // name bar
        for(int x=20;x<60;++x){pixel(x,138,x%7?0xdfd7cf:0x3c1c1c);}         // name ink
        for(int w=0;w<12;++w)for(int x=8+w*20;x<8+w*20+16;++x)pixel(x,152,0xdfd7cf); // 12 description words
        pixel(3,31,0x753c2c);pixel(4,110,0x753c2c);pixel(4,129,0xa6553c);pixel(3,160,0xa6553c);pixel(253,190,0xa6553c);
        CHECK(territory_page(lower.data()));
        CHECK(page(upper.data(),lower.data())==Page::other);
        compose(upper.data(),lower.data(),canvas,nullptr,{},&hits);
        constexpr int mx=territory::map_x,my=territory::map_y,cx=territory::column_x;
        auto at=[&](int x,int y){return canvas[y*width+x]&0xffffffu;};
        CHECK(at(mx+0,my+4+65)==0x3c1c1c && at(mx+98,my+4+40)==0x123456); // 1:1, x 2 at the frame's left
        CHECK(at(mx+20,my)==0xcfa65d+3 && at(mx+20,my+3)==0xcfa65d);       // top edge = rows 119..116
        CHECK(at(mx+(255-30)-2,my+4+114)==0x654321);                       // under the pill: its mirror image
        CHECK(at(mx+(240-2),my+4+113)!=0xe7a634);                          // no part of the pill on the map
        CHECK(at(cx,my+2+3)==0xf78e14);                                    // CHAMP lettering in the column
        bool name=false,words=false;
        for(int y=my+15;y<my+15+12;++y)for(int x=cx;x<territory::column_end;++x)name=name || at(x,y)==0x315a50;
        int lines=0; // the authored words are one row tall: one inked row per wrapped line
        for(int y=my+15;y<181;++y){bool ink=false;for(int x=cx;x<territory::column_end;++x)ink=ink || at(x,y)==0xdfd7cf;lines+=ink;}
        words=lines>0;
        CHECK(name && words && lines==3);                                  // 12 x 16-px words wrap in the ~100-px column
        for(int y=0;y<height;++y)for(int x=territory::column_end;x<width;++x)CHECK(at(x,y)!=0xdfd7cf); // nothing past the column
        // Touch: the map reaches the game at its DS place; the Back pill maps to the game's pill.
        auto pos=touch(hits,width,height,mx+98,my+4+40);
        CHECK(pos.x==100 && pos.y==192+40);
        pos=touch(hits,width,height,344,192);
        CHECK(pos.x>=224 && pos.y>=192+112 && pos.y<192+132);
        CHECK(touch(hits,width,height,cx+20,my+60).x<0);                   // the CHAMP column is display only
        // Without a name bar (an area nobody holds), the column starts with the description.
        for(int y=135;y<146;++y)for(int x=14;x<137;++x)pixel(x,y,0xa6553c);
        compose(upper.data(),lower.data(),canvas,nullptr,{},&hits);
        bool green=false;for(int y=0;y<height;++y)for(int x=cx;x<territory::column_end;++x)green=green || at(x,y)==0x315a50;
        CHECK(!green);
        // The live order (Wood Village, 0951960 window frames 5004..5090 and 5502..5517): the
        // Clan Menu fades to black, Territory fades in over 16 frames in 1/16 steps; later it
        // fades out to black and the Clan Menu's parchment fades in. Every one of those frames
        // shows the 16:9 layout or the parchment, never the game's original window.
        CHECK(viewer_hud::clan_upper(upper.data()));
        const std::vector<uint32_t> bright=lower;
        auto dim=[](std::vector<uint32_t> v,int light){
            for(uint32_t& p:v){uint32_t rgb=0;
                for(int shift=0;shift<=16;shift+=8)rgb|=((((p>>shift)&255)*light+128)/256)<<shift;
                p=rgb;}
            return v;
        };
        CHECK(territory_light(bright.data())==256 && std::abs(territory_light(dim(bright,16).data())-16)<=1 &&
              std::abs(territory_light(dim(bright,144).data())-144)<=1);
        std::vector<uint32_t> full;Layout full_hits;
        compose(upper.data(),bright.data(),full,nullptr,{},&full_hits);
        // Loaded directly into Territory, the page uses the System menu's plain paper without the new section.
        {
            auto stats = upper;
            stats[39 * 256 + 108] = 0x315a50; // green must never leak through from the upper screen
            viewer_clan_transition::State loaded;
            loaded.update(stats.data(), bright.data(), nullptr, 256, false, nullptr, {});
            CHECK(loaded.visible && is_drawn(loaded.canvas));
            std::vector<uint32_t> fallback;
            system_paper(nullptr, fallback);
            CHECK(std::equal(fallback.begin(), fallback.begin() + width, loaded.canvas.begin()));
            CHECK(std::equal(fallback.end() - width, fallback.end(), loaded.canvas.end() - width));
            for (int y = 0; y < height; ++y) {
                const int left = y * width;
                const int right = left + width - 1;
                CHECK(loaded.canvas[left] == fallback[left] && loaded.canvas[right] == fallback[right]);
            }
            // The authored map mark at (100, 40) and its touch target must stay together.
            constexpr int mark_x = mx + 100 - territory::map_src.x;
            constexpr int mark_y = my + territory::border_rows + 40;
            CHECK(loaded.canvas[mark_y * width + mark_x] == 0x123456);
            const auto mapped = touch(loaded.hits, width, height, mark_x, mark_y);
            CHECK(mapped.x == 100 && mapped.y == 192 + 40);
        }
        {   // The first Clan page of a session fades in with no stored sheet: the wood is there at every
            // level, as bright as the DS shows it, and nothing pops when the fade ends.
            std::vector<uint32_t> wood(256*192);
            for(int y=0;y<192;++y)for(int x=0;x<256;++x)wood[y*256+x]=0xa06030u+uint32_t((x*7+y*13)%32)*0x010101u;
            for(auto [x,y,c]:{std::tuple{124,0,0xe7ae5du},{208,0,0x9e6d34u},{145,20,0xd7964du},{187,21,0xc7863cu},{254,36,0x6d3c14u}})
                wood[y*256+x]=c;
            viewer_clan_transition::State first;std::vector<uint32_t> none(256*192,0),ref;
            first.update(upper.data(),none.data(),nullptr,256,false,nullptr,{});
            system_paper(wood.data(), ref);
            for(int light:{48,96,144,192,240,256}){
                first.update(upper.data(), dim(wood, light).data(), nullptr, 256, false, wood.data(), {});
                CHECK(first.visible);
                int worst=0;const auto want=dim(ref,light);
                for(int y=3;y<14;++y)for(int x=20;x<width-20;++x)for(int shift=0;shift<=16;shift+=8) // above the page
                    worst=std::max(worst,std::abs(int((first.canvas[y*width+x]>>shift)&255)-int((want[y*width+x]>>shift)&255)));
                CHECK(worst<=4);
            }
        }
        viewer_clan_transition::State fade;
        auto show=[&](const std::vector<uint32_t>& l,bool open){fade.update(upper.data(),l.data(),nullptr,256,open,nullptr,{});};
        const std::vector<uint32_t> black(256*192,0);
        std::vector<uint32_t> sheet(256*192,0xb9874f);                     // the Clan Menu's parchment
        for(auto [x,y,c]:{std::tuple{124,0,0xe7ae5du},{208,0,0x9e6d34u},{145,20,0xd7964du},{187,21,0xc7863cu},{254,36,0x6d3c14u}})
            sheet[y*256+x]=c;
        auto worst_vs=[&](const std::vector<uint32_t>& want){
            int worst=0;
            for(size_t i=0;i<want.size();++i)for(int shift=0;shift<=16;shift+=8)
                worst=std::max(worst,std::abs(int((fade.canvas[i]>>shift)&255)-int((want[i]>>shift)&255)));
            return worst;
        };
        // A fresh state has no Clan page to leave: a faded Territory alone is not taken.
        show(dim(bright,64),false);CHECK(!fade.visible);
        // Loading during the fade has no preceding Clan visit. The map scene and the Clan upper screen agree.
        {
            using namespace viewer_page_memory;
            std::vector<uint8_t> memory(ram_size);
            std::memcpy(memory.data() + scene_addr - ram_base, &map_scene, sizeof(map_scene));
            viewer_clan_transition::State loaded;
            std::vector<uint32_t> backing;
            system_paper(sheet.data(), backing);
            for (int level : {16, 64, 144, 240}) {
                const auto current = dim(bright, level);
                loaded.update(upper.data(), current.data(), nullptr, 256, false, sheet.data(), {}, {memory.data()});
                CHECK(loaded.visible && loaded.hits.pieces.empty());
                const int light = territory_light(current.data());
                CHECK(light > 0 && (loaded.canvas[0] & 255) == ((backing[0] & 255) * unsigned(light) >> 8));
            }
            loaded.reset();
            const std::vector<uint32_t> other_upper(256 * 192, 0x102030);
            loaded.update(other_upper.data(), dim(bright, 64).data(), nullptr, 256, false, sheet.data(), {},
                          {memory.data()});
            CHECK(!loaded.visible);
        }
        // Live order: a Clan sheet is up; a Territory-like frame before the blackout is not taken
        // (the dim parchment once fitted the page browns); then black, then Territory fades in.
        show(black,false);show(dim(sheet,200),false);CHECK(fade.visible);
        show(dim(bright,40),false);CHECK(!fade.visible || worst_vs(dim(full,40))>2);
        fade.reset();show(black,false);show(dim(sheet,200),false);CHECK(fade.visible);
        show(black,false);CHECK(fade.visible);
        for(int light:{16,64,144,240}){
            show(dim(bright,light),false);
            CHECK(fade.visible && fade.hits.pieces.empty());
            CHECK(worst_vs(dim(full,light))<=2);                          // the layout, dimmed
        }
        show(bright,false);
        CHECK(fade.visible && fade.canvas==full && !fade.hits.pieces.empty());
        show(dim(bright,128),false);                                       // fading out: the finished layout dimmed
        bool exact=true;
        const uint32_t half=static_cast<uint32_t>(territory_light(dim(bright,128).data()));   // the fitted brightness (127..129)
        CHECK(half>=127 && half<=129);
        for(size_t i=0;i<full.size();++i){
            const uint32_t rgb=full[i];
            exact=exact && fade.canvas[i]==((((rgb&0xff00ff)*half>>8)&0xff00ff)|(((rgb&0x00ff00)*half>>8)&0x00ff00));
        }
        CHECK(exact && fade.hits.pieces.empty());
        show(black,false);
        CHECK(fade.visible && std::all_of(fade.canvas.begin(),fade.canvas.end(),[](uint32_t c){return c==0;}));
        show(dim(sheet,96),false);                                         // the Clan Menu's parchment returns
        CHECK(fade.visible && fade.canvas[30*width+360]!=0);
        CHECK(fade.canvas[(my+4+40)*width+mx+98]!=dim(full,96)[(my+4+40)*width+mx+98]); // no Territory left
        // Fresh start, after a fade, and after loading: one source for every language, never a previous screen.
        {
            using dev_game_language::Language;
            std::vector<uint32_t> wood(256 * 192);
            for (size_t i = 0; i < wood.size(); ++i) {
                wood[i] = 0x800000u + static_cast<uint32_t>(i % 97);
            }
            viewer_law::Assets assets;
            for (auto language : {Language::english, Language::french, Language::spanish}) {
                assets.words.language = language;
                const DrawData data{&assets};
                std::vector<uint32_t> expected;
                system_paper(wood.data(), expected, language);
                viewer_clan_transition::State fresh;
                fresh.update(upper.data(), bright.data(), nullptr, 256, false, wood.data(), data);
                CHECK(fresh.visible && fresh.canvas != full);
                CHECK(std::equal(expected.begin(), expected.begin() + width, fresh.canvas.begin()));
                // The header is the same in every language. The bottom weave begins at a different column.
                const int first_column = language == Language::english ? 88 : 115;
                CHECK(fresh.canvas[(height - 1) * width + 12] == wood[191 * 256 + first_column]);
                const auto first = fresh.canvas;
                fresh.forget_readings_after_load();
                fresh.reset();
                using namespace viewer_page_memory;
                std::vector<uint8_t> memory(ram_size);
                std::memcpy(memory.data() + scene_addr - ram_base, &map_scene, sizeof(map_scene));
                fresh.update(upper.data(), black.data(), nullptr, 256, false, wood.data(), data, {memory.data()});
                const auto halfway = dim(bright, 128);
                fresh.update(upper.data(), halfway.data(), nullptr, 256, false, wood.data(), data, {memory.data()});
                const auto light = territory_light(halfway.data());
                const auto weave = (height - 1) * width + 12;
                CHECK(fresh.visible && light > 0);
                CHECK((fresh.canvas[weave] & 255) == ((expected[weave] & 255) * unsigned(light) >> 8));
                fresh.update(upper.data(), bright.data(), nullptr, 256, false, wood.data(), data, {memory.data()});
                CHECK(fresh.visible && fresh.canvas == first);
                fresh.reset();
                fresh.update(upper.data(), bright.data(), nullptr, 256, false, nullptr, data);
                std::vector<uint32_t> without_wood;
                compose(upper.data(), bright.data(), without_wood, nullptr, data);
                CHECK(fresh.canvas == without_wood);
            }
        }
        // The same page under another upper screen is not Territory.
        viewer_clan_transition::State other;
        const std::vector<uint32_t> plain(256*192,0x102030);
        other.update(plain.data(),bright.data(),nullptr,256,false,nullptr,{});
        other.update(plain.data(),dim(bright,64).data(),nullptr,256,false,nullptr,{});
        CHECK(!other.visible);
        // The full quest detail keeps the game's own page in the middle.
        pixel(3,31,0);CHECK(!territory_page(lower.data()));
    }
    std::puts("Clan cards, native map and input passed");
}
