#include "dev_fitting_cards.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool value,int line) {
    if(!value){std::fprintf(stderr,"Fitting cards check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

static void check_ability_arrows(){
    using namespace viewer_shop;
    std::vector<uint8_t> bytes(ram_size);
    constexpr auto charset=ram_base+64, group=ram_base+512;
    constexpr char symbols[]="\xe2\x86\x91\xe2\x86\x93";
    std::memcpy(bytes.data()+64,charset_head,charset_head_len);
    std::memcpy(bytes.data()+64+charset_head_len,symbols,sizeof(symbols));
    // One name with two characters and a terminator in an authored message group.
    const uint8_t message[]={1,0,3,0,0,0,12,0,0,0,0,0,charset_head_len+1,charset_head_len+2,0};
    std::memcpy(bytes.data()+512,message,sizeof(message));
    char name[8]{};
    decode(Ram{bytes.data()},charset,group,0,name,sizeof(name));
    CHECK(name[0]==viewer_law::ch_up && name[1]==viewer_law::ch_down && !name[2]);
    viewer_law::Assets assets;
    assets.font.chars={0x2191,0x2193};
    assets.font.width={5,7};
    // Two one-row glyphs: one ink pixel at x=0 for up and at x=1 for down.
    assets.font.image={2,0,10,0,0,0,18,0,0,0,8,0,0,0,3,0,0,0,8,0,0,0,12,0,0,0};
    viewer_clan::DrawData draw{&assets};
    viewer_fitting_cards::Canvas pixels(viewer_clan::width*viewer_clan::height);
    CHECK(viewer_shop_cards::advance(draw,name)==12);
    const int end=viewer_clan::label(pixels,draw,2,0,name,1,2,3);
    CHECK(end==14 && pixels[2]==3 && pixels[8]==3);
}

// Two allocated guard rows let a short screen expose an accidental read without leaving the vector.
static void check_back_button_at_bottom() {
    using namespace viewer_fitting_cards;
    Buttons buttons;
    for (int top : {176, 177, 178}) {
        Canvas lower(256 * (192 + 2), 0xe7a634);
        lower[top * 256 + 250] = lower[top * 256 + 251] = 0x652c0c;
        lower[(top + 1) * 256 + 250] = button_rim;
        lower[(top + 9) * 256 + 230] = 0;
        for (int row : {5, 6}) {
            std::fill_n(lower.begin() + (top + row) * 256 + 231, 10, key_face);
        }
        lower[191 * 256 + 250] = 0x7d2c14;
        lower[192 * 256 + 250] = lower[193 * 256 + 250] = 0xc75d24;
        buttons.clear();
        buttons.remember_pictures(lower.data());
        Canvas card(width * height);
        buttons.draw_back(card, {});
        // Top 176 fits exactly. The last two positions must keep that complete picture.
        CHECK(card[(buttons_y + 13) * width + 354] == 0x7d2c14);
        CHECK(buttons.key_at(340, 190) == DEV_BUTTON_B);
    }
    fitting_resume::Back saved;
    buttons.remember_back_for_save(saved, 50);
    Canvas data{1};
    saved.append(data, 51);
    CHECK(data.size() == 1);
    saved.append(data, 50);
    constexpr size_t edges = sizeof(uint32_t);
    const size_t bytes = data.size() * edges;
    CHECK(bytes == edges + 1304);
    for (uint64_t first : {50u, 51u, 52u}) {
        fitting_resume::Back loaded;
        CHECK(loaded.read(data.data(), bytes, edges, 50) == edges);
        Buttons fresh;
        fresh.restore_back(loaded, first);
        CHECK(loaded.loaded == 0);
        Canvas card(width * height);
        fresh.draw_back(card, {});
        CHECK((card[(buttons_y + 13) * width + 354] == 0x7d2c14) == (first <= 51));
        CHECK(fresh.key_at(340, 190) == DEV_BUTTON_B);
    }
    fitting_resume::Back rejected;
    CHECK(rejected.read(data.data(), bytes - 1, edges, 50) == bytes - 1 && !rejected.loaded);
    data[1] ^= 1;
    CHECK(rejected.read(data.data(), bytes, edges, 50) == bytes && !rejected.loaded);
}

// The X and Y buttons in French and Spanish: from the round key to the word's last letter; English keeps its fixed place.
static void test_button_picture(){
    using namespace viewer_fitting_cards;
    std::vector<uint32_t> l(256*192,0xe7a634);
    const auto set=[&](int x,int y,uint32_t v){l[static_cast<size_t>(y*256+x)]=v;};
    const viewer_layout::Rect fixed{157,129,96,13};
    CHECK(find_button(l.data(),fixed,true).x==157);
    for(int x:{167,178})set(x,134,0);
    set(172,129,0);
    for(int x:{169,176})set(x,134,0xffffef);
    set(173,130,0xffffef);
    for(int x=181;x<=234;x+=4)set(x,135,0xcfe7df);
    const auto r=find_button(l.data(),fixed,true);
    CHECK(r.x==167 && r.y==129 && r.h==13 && r.x+r.w==234);
    CHECK(find_button(l.data(),fixed,false).w==96);
}
// The list of the unit's items: the French one stands two rows lower. The rows and the cursor follow
// the small squares before the items, with the cursor on any row.
static void test_slot_rows(){
    using namespace viewer_fitting_cards;
    for(const int drop:{0,2})for(int at=0;at<6;++at){
        Canvas lower(256*192,0x3c6dd7);
        auto fill=[&](int x,int y,int w,int h,uint32_t v){for(int j=0;j<h;++j)for(int i=0;i<w;++i)lower[(y+j)*256+x+i]=v;};
        for(int i=0;i<6;++i)if(i!=at)fill(135,(i<5?25+16*i:108)+drop,6,6,0x0c0c24);
        fill(133,24+16*at+drop,10,8,0x0c0c24);fill(136,26+16*at+drop,4,4,0xffcf55);
        CHECK(find_slots_drop(lower.data())==drop && find_slot_cursor(lower.data())==at);
    }
}
// An element's icon inside a text stands as a picture, with the same width when the text is measured and drawn.
static void test_text_icon(){
    using namespace viewer_shop_cards;
    viewer_law::Assets assets;
    assets.font.chars={'a'};assets.font.width={5};assets.font.image.resize(16);
    const DrawData draw{&assets};
    const std::string plain="aa",iced=std::string("a")+static_cast<char>(0x15)+"a";
    CHECK(advance(draw,iced)==advance(draw,plain)+icon_advance);
    Canvas c(viewer_clan::width*viewer_clan::height,0xe8cc90);
    text(c,draw,20,40,iced,true);
    const auto& ice=viewer_shop::element_icon[5];
    CHECK(c[45*viewer_clan::width+25+icon_left+3]==ice.a && c[48*viewer_clan::width+25+icon_left+3]==ice.c);
    text(c,draw,viewer_clan::width-3,0,iced,true);   // over the edge: nothing written outside
}
// The buttons over the unit's items on their way in: the places recorded on Dec 22, and a list without buttons.
static void test_slot_buttons(){
    using namespace viewer_fitting_cards;
    for(const bool english:{true,false})for(const int away:{0,5,18,38,65}){
        std::vector<uint32_t> l(256*192,0xe7a634);
        CHECK(!are_slot_buttons_moving(l.data(),english));
        const int x=(english?157:167)+away;
        for(const int face:{0xffffef,0x7d7d75}){   // usable, and greyed out
            l[134*256+x]=l[134*256+x+11]=l[129*256+x+5]=0;
            l[134*256+x+2]=l[134*256+x+9]=l[130*256+x+6]=static_cast<uint32_t>(face);
            CHECK(find_button_key(l.data(),150,239,129)==x && are_slot_buttons_moving(l.data(),english)==(away>0));
        }
    }
}
// Our description beside the slots has little room over three abilities. It ends with a sentence or is not there at all.
static void test_description_ends_with_a_sentence() {
    using viewer_fitting_cards::whole_sentences;
    viewer_law::Assets assets;
    for (uint32_t letter = ' '; letter <= '~'; ++letter) {
        assets.font.chars.push_back(letter);
        assets.font.width.push_back(1);
    }
    const viewer_fitting_cards::DrawData draw{&assets};
    constexpr int width = 10;
    CHECK(whole_sentences(draw, "One two.", width, 1) == "One two.");
    CHECK(whole_sentences(draw, "One two. Three four five.", width, 3) == "One two. Three four five.");
    CHECK(whole_sentences(draw, "One two. Three four five.", width, 2) == "One two.");
    CHECK(whole_sentences(draw, "\"One two!\" Three four five.", width, 2) == "\"One two!\"");
    CHECK(whole_sentences(draw, "One two three four, \"five.\"", width, 2).empty());
    CHECK(whole_sentences(draw, "One 2.5 two three four", width, 2).empty());
    CHECK(whole_sentences(draw, "One two.", width, 0).empty());
}
// An item just put on is written in yellow. It is there with its name and its Remove button, and it stays yellow. No
// colour of a name may make a slot look empty.
// Every letter of this font fills the rows that an accent above and a tail below need, with the outline.
static viewer_law::Font tallest_letters() {
    constexpr uint32_t first_character = 32;
    constexpr uint32_t characters = 96;
    constexpr size_t rows = 15;
    constexpr size_t bytes_of_glyph = 4 + 4 * rows;
    constexpr size_t glyph = 2 + 4 * characters; // all share one picture
    viewer_law::Font font;
    font.image.assign(glyph + bytes_of_glyph, 0xff);
    for (uint32_t i = 0; i < characters; ++i) {
        const uint32_t place = static_cast<uint32_t>(glyph);
        std::memcpy(font.image.data() + 2 + 4 * i, &place, sizeof(place));
        font.chars.push_back(first_character + i);
        font.width.push_back(5);
    }
    font.image[glyph] = static_cast<uint8_t>(bytes_of_glyph);
    font.image[glyph + 1] = 0; // begins on the first row of its cell
    return font;
}
// French "Gant de combat (1M) / * Élément ténèbres" is the longest kind of an item: its last letter ends in DS column 201.
static void check_longest_kind_is_whole() {
    using namespace viewer_fitting_cards;
    constexpr int list_total_row = 107, kind_row = list_total_row + 15, last_column = 201;
    constexpr uint32_t letter = 0xcfe7df;
    viewer_law::Assets assets;
    assets.font = tallest_letters();
    const Canvas upper(256 * 192);
    const auto page_of = [&](const Canvas& lower) {
        Canvas page(width * height);
        Layout touch_places;
        draw_list_page(page, touch_places, DrawData{&assets},
                       {Tracker{}, false, 0, upper.data(), lower.data(), list_total_row});
        return page;
    };
    Canvas lower(256 * 192);
    const Canvas without_kind = page_of(lower);
    std::fill(lower.begin() + kind_row * 256 + 6, lower.begin() + kind_row * 256 + last_column + 1, letter);
    const Canvas with_kind = page_of(lower);
    int letters = 0;
    for (size_t i = 0; i < with_kind.size(); ++i) {
        letters += with_kind[i] != without_kind[i] ? 1 : 0;
    }
    CHECK(letters == last_column - 6 + 1);
}
// The kind of an item has the sign of its element: all of its colours, and nothing of the red ground around it.
static void check_kind_keeps_the_whole_sign() {
    using namespace viewer_fitting_cards;
    constexpr int list_total_row = 107, kind_row = list_total_row + 15;
    constexpr uint32_t dark_red_of_fire = 0x9e2424, brown_of_earth = 0xa64500, blue_of_water = 0x0075ff;
    constexpr uint32_t ground = 0x65345d;
    viewer_law::Assets assets;
    assets.font = tallest_letters();
    const Canvas upper(256 * 192);
    const auto count_on_page = [&](uint32_t colour) {
        Canvas lower(256 * 192);
        std::fill_n(lower.begin() + kind_row * 256 + 100, 8, colour);
        Canvas page(width * height);
        Layout touch_places;
        draw_list_page(page, touch_places, DrawData{&assets},
                       {Tracker{}, false, 0, upper.data(), lower.data(), list_total_row});
        return std::count_if(page.begin(), page.end(), [&](uint32_t pixel) { return (pixel & 0xffffff) == colour; });
    };
    CHECK(count_on_page(dark_red_of_fire) == 8);
    CHECK(count_on_page(brown_of_earth) == 8);
    CHECK(count_on_page(blue_of_water) == 8);
    CHECK(count_on_page(ground) == 0);
}
static void check_item_worn_stays_in_the_panel() {
    using namespace viewer_fitting_cards;
    viewer_law::Assets assets;
    assets.font = tallest_letters();
    const DrawData draw{&assets};
    const Canvas upper(256 * 192);
    const Canvas lower(256 * 192);
    constexpr int list_total_row = 107;
    const auto page_with = [&](const char* item_name) {
        Tracker unit;
        unit.unit.equipment[0] = 1;
        unit.equipment[0].id = 1;
        unit.equipment[0].ok = true;
        std::snprintf(unit.equipment[0].name, sizeof(unit.equipment[0].name), "%s", item_name);
        Canvas page(width * height);
        Layout touch_places;
        draw_list_page(page, touch_places, draw, {unit, true, 0, upper.data(), lower.data(), list_total_row});
        return page;
    };
    const Canvas without_words = page_with("");
    const Canvas with_words = page_with("Corsage of Corruption");
    const auto is_row_untouched = [&](int y) {
        const auto row = without_words.begin() + y * width;
        return std::equal(row, row + width, with_words.begin() + y * width);
    };
    constexpr int border_rows = 2;
    for (int y = 0; y < list_panel.y + border_rows; ++y) {
        CHECK(is_row_untouched(y));
    }
    CHECK(!is_row_untouched(item_worn_y));
    // "EQUIPMENT" is nine letters long. "Original Equipment" would be wrong for an item that is only tried on.
    constexpr int end_of_nine_letters = 18 + 9 * 5;
    const size_t behind_the_word = static_cast<size_t>((item_worn_y + 5) * width + end_of_nine_letters + 12);
    CHECK(with_words[behind_the_word - 13] != without_words[behind_the_word - 13]);
    CHECK(with_words[behind_the_word] == without_words[behind_the_word]);
    for (int y = viewer_fitting_purchase::heading_top; y < height; ++y) {
        CHECK(is_row_untouched(y));
    }
}
static void check_tried_on_name(viewer_fitting_cards::Canvas lower, const viewer_fitting_cards::Tracker& unit,
                                const viewer_law::Assets& assets) {
    using namespace viewer_fitting_cards;
    constexpr int ds_letter_x = 165;
    constexpr int ds_letter_y = 26;
    constexpr int our_letter_x = 53;
    constexpr int our_letter_y = 75;
    constexpr uint32_t light = 0xcfe7df;
    constexpr uint32_t yellow = 0xcfe700;
    constexpr uint32_t never_seen = 0x123456;
    const Canvas upper(256 * 192);
    for (const uint32_t letter : {light, yellow, never_seen}) {
        lower[ds_letter_y * 256 + ds_letter_x] = letter;
        State state;
        state.update(upper.data(), lower.data(), nullptr, 0, unit, assets, viewer_shop::IconMemory{}, true, nullptr);
        CHECK(state.page == Page::slots);
        CHECK(state.key_at(170, 190) == DEV_BUTTON_X);
        CHECK((state.canvas[our_letter_y * width + our_letter_x] & 0xffffff) == letter);
    }
}
// The cursor goes from the first slot to the second: memory first, then the screen.
static void check_cursor_step(viewer_fitting_cards::Canvas lower, viewer_fitting_cards::Tracker unit,
                              const viewer_law::Assets& assets) {
    using namespace viewer_fitting_cards;
    constexpr int first_item = 289;
    constexpr int second_item = 313;
    constexpr uint32_t cursor_light = 0xffcf55;
    const Canvas upper(256 * 192);
    State state;
    const auto next_picture = [&] {
        state.update(upper.data(), lower.data(), nullptr, 0, unit, assets, viewer_shop::IconMemory{}, true, nullptr);
        return !state.hits.pieces.empty(); // drawn anew
    };
    unit.unit.equipment[0] = first_item;
    unit.unit.equipment[1] = second_item;
    unit.shown.id = first_item;
    CHECK(next_picture());
    unit.shown.id = second_item;
    CHECK(!next_picture());
    lower[24 * 256 + 137] = 0;
    lower[40 * 256 + 137] = cursor_light;
    CHECK(find_slot_cursor(lower.data()) == 1 && next_picture());
    // Not for ever, should the two never agree.
    unit.shown.id = first_item;
    CHECK(!next_picture() && !next_picture() && !next_picture() && next_picture());
}
// The first slot is empty in memory, and for one picture the screen still has its name. Its lowest row must not be taken
// for a part of the name in the second slot.
static void check_rest_of_a_name(viewer_fitting_cards::Canvas lower, viewer_fitting_cards::Tracker unit,
                                 const viewer_law::Assets& assets) {
    using namespace viewer_fitting_cards;
    constexpr int ds_letter_x = 165;
    constexpr int last_row_of_first_name = 34;
    constexpr int our_letter_x = 53;
    constexpr int our_row = 83;
    unit.unit.equipment[0] = 0;
    unit.unit.equipment[1] = 1;
    const Canvas upper(256 * 192);
    const auto pixel_with = [&](uint32_t letter) {
        lower[last_row_of_first_name * 256 + ds_letter_x] = letter;
        State state;
        state.update(upper.data(), lower.data(), nullptr, 0, unit, assets, viewer_shop::IconMemory{}, true, nullptr);
        CHECK(state.page == Page::slots);
        return state.canvas[our_row * width + our_letter_x];
    };
    constexpr uint32_t panel_blue = 0x3c6dd7;
    constexpr uint32_t yellow = 0xcfe700;
    CHECK(pixel_with(yellow) == pixel_with(panel_blue));
}
// "* MASTER" under an ability has ten rows, the AP gauge eight. All of it stands on the page, above the next name.
static void check_marks_of_a_master(const viewer_fitting_cards::Canvas& lower, viewer_fitting_cards::Tracker unit,
                                    const viewer_law::Assets& assets) {
    using namespace viewer_fitting_cards;
    constexpr uint32_t teal = 0x08b2b2, gold = 0xfbaa28, gauge = 0x101010, paper = 0xe8cc90;
    constexpr int ds_mark_x = 160, our_mark_x = chosen_item_x + 28, mark_width = 50, mark_rows = 10;
    constexpr int buttons_y = 184;
    unit.unit.equipment[0] = 1;
    unit.shown.ok = true;
    unit.shown.ability_count = 3;
    const auto rows_with = [&](const Canvas& canvas, uint32_t colour) {
        std::vector<int> rows;
        for (int y = 0; y < height; ++y) {
            if (canvas[static_cast<size_t>(y * width + our_mark_x)] == colour) {
                rows.push_back(y);
            }
        }
        return rows;
    };
    for (int marks = 1; marks < 8; ++marks) { // one bit for each ability
        Canvas upper(256 * 192, teal);
        upper[46 * 256 + 220] = 0x000830;
        upper[137 * 256 + 132] = 0x69bafb;
        upper[137 * 256 + 135] = 0x41389a;
        size_t mark_count = 0;
        for (int i = 0; i < 3; ++i) {
            const bool is_mastered = (marks >> i) % 2 == 1;
            mark_count += is_mastered ? 1 : 0;
            for (int row = 0; row < (is_mastered ? mark_rows : 3); ++row) {
                const auto first = upper.begin() + (AbilityRows::ds_name_y(i) + 14 + row) * 256 + ds_mark_x;
                std::fill_n(first, mark_width, is_mastered ? gold : gauge);
            }
        }
        AbilityRows rows(upper.data(), 3);
        constexpr int usual_heading_y = 79; // below one line of values
        rows.fit_below(usual_heading_y);
        CHECK(rows.last_heading_y() >= usual_heading_y);
        for (int i = 0; i < 3; ++i) {
            const bool is_mastered = (marks >> i) % 2 == 1;
            CHECK(rows.below_name(i) == (is_mastered ? AbilityRows::Below::mark : AbilityRows::Below::gauge));
            CHECK(rows.step(i) == (is_mastered ? 24 : 20));
        }
        Canvas canvas(width * height, paper);
        Layout hits;
        draw_slots_page(canvas, hits, DrawData{&assets}, unit, lower.data(), upper.data(), "", {});
        const auto marked_rows = rows_with(canvas, gold);
        CHECK(marked_rows.size() == mark_count * mark_rows && marked_rows.back() < buttons_y);
    }
}
// The DS's gauge under the first ability, filled by `fill` of its 62 columns: the last row of the fill is shorter by one
// column on each side. The plate of the job lies over the gauge's lower right part.
constexpr uint32_t gauge_rim = 0x102030;
static void draw_ds_gauge(viewer_fitting_cards::Canvas& upper, int fill, bool has_plate) {
    constexpr uint32_t ground = 0x184159, green = 0x28b292;
    constexpr uint32_t plate_rim = 0x082051, plate_face = 0x2030d3;
    constexpr int top = 102, inner_x = 166, inner_width = 62, inner_rows = 6;
    const auto band = [&](int x, int y, int columns, uint32_t colour) {
        std::fill_n(upper.begin() + y * 256 + x, columns, colour);
    };
    band(inner_x, top, inner_width, gauge_rim);
    for (int row = 1; row <= inner_rows; ++row) {
        band(inner_x - 1, top + row, inner_width + 2, gauge_rim);
        band(inner_x, top + row, inner_width, ground);
        band(inner_x, top + row, fill, green);
    }
    band(inner_x, top + inner_rows, 1, ground);
    band(inner_x + std::max(fill - 1, 0), top + inner_rows, 1, ground);
    band(inner_x, top + inner_rows + 1, inner_width, gauge_rim);
    if (has_plate) {
        band(187, top + 5, 59, plate_rim);
        for (int row = 6; row < 16; ++row) {
            band(186, top + row, 61, plate_face);
        }
    }
}
// The gauge on the page is whole and filled to the same column in all its rows, though the plate covers a part on the DS.
static void check_gauge_without_plate(const viewer_law::Assets& assets) {
    using namespace viewer_fitting_cards;
    constexpr uint32_t teal = 0x08b2b2, paper = 0xe8cc90;
    const auto drawn = [&](int fill, bool has_plate) {
        Canvas upper(256 * 192, teal);
        upper[46 * 256 + 220] = 0x000830;
        upper[137 * 256 + 132] = 0x69bafb;
        upper[137 * 256 + 135] = 0x41389a;
        draw_ds_gauge(upper, fill, has_plate);
        const AbilityRows rows(upper.data(), 1);
        CHECK(rows.below_name(0) == AbilityRows::Below::gauge);
        Canvas canvas(width * height, paper);
        draw_ability(canvas, DrawData{&assets}, viewer_shop::Item{}, 0, rows.below_name(0), upper.data(), 100);
        return canvas;
    };
    for (const int fill : {0, 1, 2, 20, 21, 22, 45, 61, 62}) {
        const Canvas page = drawn(fill, true);
        CHECK(page == drawn(fill, false));
        CHECK(std::count(page.begin(), page.end(), gauge_rim) == 2 * 62 + 2 * 6);
    }
}
// Two marks below two lines of values and an effect: the ability without a gauge gives up its empty rows.
static void check_marks_below_many_lines() {
    using namespace viewer_fitting_cards;
    constexpr int heading_y = 105, heading_rows = 14, mark_end = 23, buttons_y = 184;
    for (const int without_mark : {0, 1, 2}) {
        Canvas upper(256 * 192, 0x08b2b2);
        upper[46 * 256 + 220] = 0x000830;
        upper[137 * 256 + 132] = 0x69bafb;
        upper[137 * 256 + 135] = 0x41389a;
        for (int i = 0; i < 3; ++i) {
            if (i != without_mark) {
                std::fill_n(upper.begin() + (AbilityRows::ds_name_y(i) + 16) * 256 + 154, 60, 0xfbaa28);
            }
        }
        AbilityRows rows(upper.data(), 3);
        rows.fit_below(heading_y);
        const int last_y = heading_y + heading_rows + rows.step(0) + rows.step(1);
        CHECK(rows.step(without_mark) == AbilityRows::name_rows);
        CHECK(last_y + (without_mark == 2 ? AbilityRows::name_rows : mark_end) < buttons_y);
    }
}
static void check_original_row_is_dark() {
    using namespace viewer_fitting_slots;
    constexpr uint32_t light_letter = 0xcfe7df;
    viewer_fitting_cards::Canvas lower(256 * 192, 0x3c6dd7);
    lower[110 * 256 + 150] = light_letter;
    CHECK(!is_original_row_dark(lower.data(), 0));
    lower[110 * 256 + 150] = dark_letter;
    CHECK(is_original_row_dark(lower.data(), 0) && is_original_row_dark(lower.data(), 2));
}
// A colour of our page as it is behind a message.
static uint32_t behind_message(uint32_t colour) {
    return ((colour & 0xfefefe) >> 1) + ((colour & 0xfcfcfc) >> 2);
}
// A name does not move when the help opens or closes: the page behind it writes the name on the row where the open page
// copies it from the DS screen.
static void check_names_stay_when_help_closes() {
    using namespace viewer_fitting_cards;
    using dev_game_language::Language;
    struct List {
        Language language;
        int name_row;   // the DS row on which the first name begins
        int square_row; // and the one of the small square before it, which tells the French list
    };
    constexpr int ds_name_x = 160, square_x = 138, letter_rows = 15;
    constexpr uint32_t panel_blue = 0x3c6dd7, letter = 0xcfe7df;
    viewer_law::Assets assets;
    assets.font = tallest_letters();
    Tracker unit;
    unit.unit.equipment[0] = unit.equipment[0].id = 289;
    unit.equipment[0].name[0] = 'A';
    const std::vector<uint8_t> ram(viewer_shop::ram_size);
    for (const List& list : {List{Language::english, 20, 25}, List{Language::french, 22, 27},
                             List{Language::spanish, 19, 25}}) {
        assets.words.language = list.language;
        Canvas lower(256 * 192, panel_blue);
        lower[static_cast<size_t>(list.square_row * 256 + square_x)] = 0;
        for (int row = 0; row < letter_rows; ++row) {
            std::fill_n(lower.begin() + (list.name_row + row) * 256 + ds_name_x, 5, letter);
        }
        Canvas open_page(width * height), behind_help(width * height);
        Layout touch_places;
        draw_slots(open_page, touch_places, DrawData{&assets}, unit, lower.data(), -1);
        draw_covered_slots(behind_help, DrawData{&assets}, unit, viewer_shop::Ram{ram.data()}, OriginalItems{},
                           ChosenSlotMark{}, -1);
        const auto top_of_name = [](const Canvas& page) { // the first thing that is drawn on the empty page
            const auto place = std::find_if(page.begin(), page.end(), [](uint32_t pixel) { return pixel != 0; });
            return place == page.end() ? -1 : static_cast<int>(place - page.begin()) / width;
        };
        CHECK(top_of_name(open_page) > 0 && top_of_name(open_page) == top_of_name(behind_help));
    }
}
// The help was left on when the player went from the list to the unit's items: these stand behind it, and not the page
// before. Its rows are covered on the screen, so the chosen one comes from the memory.
static void check_items_behind_help() {
    using namespace viewer_fitting_cards;
    constexpr uint32_t part = 0x02040000, list = 0x02041000, unit_record = viewer_fitting_room::roster_addr;
    constexpr int item = 289;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    const auto put = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, 4);
    };
    put(viewer_fitting_room::fitting_room_flag_addr, 1);
    put(viewer_fitting_room::fitting_room_step_addr, 2);
    put(viewer_fitting_room::unit_ptr_addr, unit_record);
    put(viewer_shop::selected_item_addr, item);
    put(viewer_parts::list_count, 1);
    put(viewer_parts::list, part);
    put(part, 0x021367e4);
    put(part + 0x08, list);
    put(list, 0x020b31e8);
    put(list + 0xa0, 6);
    Tracker unit;
    unit.unit.ok = true;
    unit.unit.record = unit_record;
    unit.unit.equipment = {item, item, 0, 0, 0};
    unit.shown.ok = true;
    unit.shown.id = item;
    viewer_law::Assets assets;
    assets.font.chars = {0x2603};
    assets.font.width = {1};
    assets.font.image.resize(16);
    const Canvas upper(256 * 192);
    Canvas lower(256 * 192, 0xb8be83);
    State state;
    const auto show = [&] {
        for (int picture = 0; picture <= viewer_pages::Dissolve::pictures; ++picture) {
            state.update(upper.data(), lower.data(), nullptr, 0, unit, assets, viewer_shop::IconMemory{}, true,
                         ram.data());
        }
        return state.canvas;
    };
    const Canvas page_before = show();
    CHECK(state.page == Page::opening);

    lower[81 * 256 + 131] = 0x0c0c24;
    lower[81 * 256 + 132] = 0x34beff;
    for (int y = 7; y < 65; ++y) {
        std::fill_n(lower.begin() + y * 256 + 8, 241, 0x247d86);
    }
    for (int x = 20; x <= 45; x += 2) {
        lower[15 * 256 + x] = 0xcfe7df;
    }
    const auto left_end_of_row = [](const Canvas& canvas, int row) {
        return canvas[static_cast<size_t>((75 + 16 * row) * width + 22)];
    };
    for (const int chosen : {0, 1}) {
        put(list + 0xa4, static_cast<uint32_t>(chosen));
        CHECK(viewer_fitting_slots::read_slot_cursor(viewer_shop::Ram{ram.data()}) == chosen);
        const Canvas canvas = show();
        CHECK(state.page == Page::help && !state.key_at(170, 190) && !state.key_at(340, 190));
        const uint32_t bar = left_end_of_row(canvas, chosen), panel = left_end_of_row(canvas, 1 - chosen);
        CHECK(bar != panel && panel == left_end_of_row(canvas, 2) && panel != left_end_of_row(page_before, 2));
    }
    // The help is closed and opened again over the slots. The bar still follows the cursor.
    const Canvas under_help = lower;
    std::fill_n(lower.begin(), 256 * 80, 0xb8be83);
    lower[28 * 256 + 133] = lower[10 * 256 + 235] = lower[97 * 256 + 252] = 0x3c6dd7;
    lower[24 * 256 + 137] = 0xffcf55; // the cursor on the first slot
    put(list + 0xa4, 0);
    show();
    CHECK(state.page == Page::slots);
    lower = under_help;
    // X takes the item off without moving the cursor.
    const auto item_of_first_slot = unit.unit.equipment[0];
    const Canvas with_item = show();
    unit.unit.equipment[0] = 0;
    const Canvas without_item = show();
    const auto is_slot_empty = [](const Canvas& canvas) {
        return canvas[static_cast<size_t>(74 * width + 35)] == behind_message(0x794b35);
    };
    CHECK(!is_slot_empty(with_item) && is_slot_empty(without_item));
    unit.unit.equipment[0] = item_of_first_slot;
    for (const int chosen : {0, 1, 0}) {
        put(list + 0xa4, static_cast<uint32_t>(chosen));
        const Canvas canvas = show();
        CHECK(state.page == Page::help);
        CHECK(left_end_of_row(canvas, chosen) != left_end_of_row(canvas, 2));
        CHECK(left_end_of_row(canvas, 1 - chosen) == left_end_of_row(canvas, 2));
        // The orange mark goes with the bar.
        const auto has_mark = [&](int row) {
            return canvas[static_cast<size_t>((74 + 16 * row) * width + 20)] == behind_message(0xffcf55);
        };
        CHECK(has_mark(chosen) && !has_mark(1 - chosen));
    }
    // A state is saved here and loaded after a new start: the page is the same, and the mark still goes with the cursor.
    constexpr uint64_t saved_frame = 900;
    const auto update = [&](State& page, uint64_t frame) {
        page.update(upper.data(), lower.data(), nullptr, 0, unit, assets, viewer_shop::IconMemory{}, true, ram.data(),
                    nullptr, frame);
        return page.canvas;
    };
    const Canvas saved_page = update(state, saved_frame);
    page_resume::Words saved;
    page_resume::record.append(saved, saved_frame);
    CHECK(page_resume::record.read(saved.data(), saved.size() * sizeof(uint32_t), saved_frame) == 0);
    State loaded;
    CHECK(update(loaded, saved_frame + 1) == saved_page);
    put(list + 0xa4, 1);
    Canvas next_slot;
    for (uint64_t picture = 2; picture <= viewer_pages::Dissolve::pictures + 2; ++picture) {
        next_slot = update(loaded, saved_frame + picture);
    }
    CHECK(next_slot[static_cast<size_t>((74 + 16) * width + 20)] == behind_message(0xffcf55));
    put(list + 0xa4, 0);
    // Every item has its icon in the game's colours, although none of the two was ever seen on a screen. One is tried on
    // under the cursor, then R brings another unit.
    constexpr uint32_t rows = 0x02042000, row_bytes = 0x94;
    constexpr int sword = 25;
    constexpr std::array<uint16_t, viewer_shop::icon_palettes> icon_colours{0x001f, 0x03e0, 0x7c00}; // red, green, blue
    constexpr std::array<uint32_t, viewer_shop::icon_palettes> colours_on_card{0xff0000, 0x00ff00, 0x0000ff};
    std::vector<uint8_t> palettes(viewer_shop::icon_palettes * 32);
    for (size_t palette = 0; palette < icon_colours.size(); ++palette) {
        std::memcpy(palettes.data() + palette * 32 + 2, &icon_colours[palette], 2);
    }
    const std::vector<uint8_t> icons(viewer_shop::icon_count * viewer_shop::icon_bytes, 0x11);
    CHECK(assets.icons.set(icons.data(), icons.size(), palettes.data(), palettes.size()));
    put(part + 0x218, rows);
    const auto wear = [&](uint32_t slot, int worn_item, uint32_t palette) {
        unit.unit.equipment[slot] = worn_item;
        unit.equipment[slot].id = worn_item;
        put(rows + slot * row_bytes + 0x80, palette);
        put(rows + slot * row_bytes + 0x8c, static_cast<uint32_t>(worn_item));
    };
    const auto has_icon = [&](const Canvas& canvas, int row, size_t palette) {
        return canvas[static_cast<size_t>((74 + 16 * row) * width + 34)] ==
               behind_message(colours_on_card[palette]);
    };
    wear(0, item, 1);
    wear(1, sword, 2);
    put(list + 0xa4, 1);
    unit.shown.id = sword;
    put(viewer_shop::selected_item_addr, sword);
    const Canvas tried_on = show();
    CHECK(has_icon(tried_on, 0, 1) && has_icon(tried_on, 1, 2));
    constexpr uint32_t next_unit = unit_record + viewer_fitting_room::unit_record_size;
    put(viewer_fitting_room::unit_ptr_addr, next_unit);
    unit.unit.record = next_unit;
    wear(0, sword, 0);
    wear(1, item, 1);
    unit.shown.id = item;
    put(viewer_shop::selected_item_addr, item);
    const Canvas next = show();
    CHECK(has_icon(next, 0, 0) && has_icon(next, 1, 1));
    put(list + 0xa4, 6); // there is no such row
    CHECK(viewer_fitting_slots::read_slot_cursor(viewer_shop::Ram{ram.data()}) == -1);
}
// The game begins its panel with the slots farther to the left when an item's name is longer than 88 columns, and tells
// the place in its memory. Our page is the same wherever the panel stands. It waits while the screen does not have the
// panel there yet.
static void check_slots_with_long_name() {
    using namespace viewer_fitting_cards;
    constexpr uint32_t part = 0x02040000, list = 0x02041000, unit_record = viewer_fitting_room::roster_addr;
    constexpr int item = 400, chosen = 1;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    const auto put = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, 4);
    };
    put(viewer_fitting_room::fitting_room_flag_addr, 1);
    put(viewer_fitting_room::fitting_room_step_addr, 2);
    put(viewer_fitting_room::unit_ptr_addr, unit_record);
    put(viewer_shop::selected_item_addr, item);
    put(viewer_parts::list_count, 1);
    put(viewer_parts::list, part);
    put(part, 0x021367e4);
    put(part + 0x08, list);
    put(list, 0x020b31e8);
    put(list + 0xa0, 6);
    put(list + 0xa4, chosen);
    Tracker unit;
    unit.unit.ok = true;
    unit.unit.record = unit_record;
    unit.unit.equipment = {item, item, item, 0, 0};
    unit.shown.ok = true;
    unit.shown.id = item;
    viewer_law::Assets assets;
    assets.font.chars = {0x2603};
    assets.font.width = {1};
    assets.font.image.resize(16);
    // The DS screen with the panel this many columns farther to the left than usual.
    const auto screen_with_panel = [](int columns_left) {
        constexpr uint32_t blue = 0x3c6dd7, letter = 0xcfe7df;
        Canvas lower(256 * 192, 0xb8be83);
        const auto fill = [&](viewer_layout::Rect r, uint32_t colour) {
            for (int y = r.y; y < r.y + r.h; ++y) {
                std::fill_n(lower.begin() + y * 256 + r.x - columns_left, r.w, colour);
            }
        };
        fill({131, 6, 1, 116}, 0x0c0c24);
        fill({132, 6, 1, 116}, 0x34beff);
        fill({133, 6, 123 + columns_left, 116}, blue);
        for (int row = 0; row < 5; ++row) {
            fill({138, 25 + 16 * row, 4, 6}, 0x0c0c24);
            fill({160, 21 + 16 * row, 80 + row, 11}, letter);
        }
        fill({134, 34, 121 + columns_left, 15}, 0x3caee7);
        fill({136, 36, 6, 9}, 0xffcf55); // the cursor
        fill({160, 37, 81, 11}, letter);
        fill({145, 107, 70, 11}, viewer_fitting_slots::dark_letter);
        return lower;
    };
    const Canvas upper(256 * 192);
    State state;
    const auto show = [&](const Canvas& lower) {
        for (int picture = 0; picture <= viewer_pages::Dissolve::pictures; ++picture) {
            state.update(upper.data(), lower.data(), nullptr, 0, unit, assets, viewer_shop::IconMemory{}, true,
                         ram.data());
        }
        return state.canvas;
    };
    constexpr uint32_t left_offset = 0x1c;
    put(part + left_offset, 128);
    const Canvas usual_page = show(screen_with_panel(0));
    CHECK(state.page == Page::slots);
    for (const int columns : {1, 4, 6, 9}) { // names of 89, 92, 94 and 97 columns
        const Canvas lower = screen_with_panel(columns);
        state.reset();
        put(part + left_offset, 128);
        show(lower);
        CHECK(state.page != Page::slots);
        put(part + left_offset, static_cast<uint32_t>(128 - columns));
        CHECK(show(lower) == usual_page && state.page == Page::slots);
        CHECK(find_slot_cursor({lower.data(), ram.data()}) == chosen);
        // A touch on our first row arrives in the game's first row.
        const auto touched = viewer_clan::touch(state.hits, width, height, 20, 72);
        CHECK(touched.x == 137 - columns && touched.y == 192 + 21);
    }
}
// On the page of the units a long name of a reaction or a passive ability moves to the left instead of leaving the page.
static void check_long_ability_names() {
    using namespace viewer_fitting_cards;
    viewer_law::Assets assets;
    assets.font.chars = {'a'};
    assets.font.width = {5};
    const auto column_with = [&](int set_letters, int reaction_letters, int passive_letters) {
        Tracker tracker;
        const auto write = [&](size_t line, int letters) {
            const std::string name(static_cast<size_t>(letters), 'a');
            std::snprintf(tracker.ability_name[line].data(), tracker.ability_name[line].size(), "%s", name.c_str());
        };
        write(0, set_letters);
        write(2, reaction_letters);
        write(3, passive_letters);
        return right_column_of_abilities(DrawData{&assets}, tracker);
    };
    CHECK(column_with(12, 0, 0) == 280);
    CHECK(column_with(12, 15, 14) == 280); // 75 columns still end on the page
    CHECK(column_with(12, 18, 14) == 374 - 17 - 90);
    CHECK(column_with(12, 14, 19) == 374 - 17 - 95);
    CHECK(column_with(15, 14, 19) == 175 + 17 + 75 + 2); // never over the name beside it
}
// An item in another place than at the beginning was tried on. The beginning is as long as "Original Equipment" is dark.
static void check_original_items() {
    using namespace viewer_fitting_cards;
    Canvas lower(256 * 192, 0x3c6dd7);
    Tracker unit;
    unit.unit.record = 1;
    unit.unit.equipment = {25, 289, 0, 0, 0};
    OriginalItems original;
    original.remember(unit, lower.data());
    CHECK(!original.is_tried_on(unit, 0)); // not known: as an ordinary name
    lower[110 * 256 + 150] = viewer_fitting_slots::dark_letter;
    original.remember(unit, lower.data());
    lower[110 * 256 + 150] = 0xcfe7df;
    unit.unit.equipment[0] = 43;
    original.remember(unit, lower.data());
    CHECK(original.is_tried_on(unit, 0) && !original.is_tried_on(unit, 1));
    unit.unit.record = 2;
    CHECK(!original.is_tried_on(unit, 0));
}
int main(){
    test_description_ends_with_a_sentence();
    test_button_picture();
    check_back_button_at_bottom();
    test_text_icon();
    test_slot_buttons();
    test_slot_rows();
    check_ability_arrows();
    check_item_worn_stays_in_the_panel();
    check_longest_kind_is_whole();
    check_kind_keeps_the_whole_sign();
    check_original_row_is_dark();
    check_marks_below_many_lines();
    check_names_stay_when_help_closes();
    check_items_behind_help();
    check_slots_with_long_name();
    check_long_ability_names();
    check_original_items();
    using namespace viewer_fitting_cards;
    Canvas up(256*192),lo(256*192,0xb8be83);
    Tracker unit;
    viewer_law::Assets assets;
    assets.font.chars={0x2603};assets.font.width={1};assets.font.image.resize(16);
    viewer_shop::IconMemory icons;
    State state;
    auto set=[&](int x,int y,uint32_t v){lo[y*256+x]=v;};
    auto top=[&](int x,int y,uint32_t v){up[y*256+x]=v;};
    auto step=[&](bool owned=true){state.update(up.data(),lo.data(),nullptr,0,unit,assets,icons,owned,nullptr);};
    step(false);CHECK(!state.visible);
    step();CHECK(state.visible && state.canvas.size()==width*height && !state.key_at(340,190));
    // The unit's record says that the slot holds something, even if the hovered item ID
    // still refers to a just-removed item in the same frame.
    set(131,81,0x0c0c24);set(132,81,0x34beff);set(133,28,0x3c6dd7);set(252,97,0x3c6dd7);set(235,10,0x3c6dd7);
    set(137,24,0xffcf55);set(165,26,0xcfe7df);
    unit.active=true;unit.step=Step::choose_slot;unit.shown.ok=true;unit.shown.id=289;unit.unit.equipment[0]=289;
    step();CHECK(state.page==Page::slots && state.key_at(170,190)==DEV_BUTTON_X);
    CHECK(state.key_at(280,190)==DEV_BUTTON_Y && state.key_at(340,190)==DEV_BUTTON_B);
    // Both buttons stand far enough to the right for the widest money line beside them.
    CHECK(!state.key_at(167,190) && state.key_at(168,190)==DEV_BUTTON_X && !state.key_at(275,190));
    // The cursor on the last slot: its bar lies over one of the points that tell the page.
    for (const uint32_t bar : {0x3caee7u, 0x347defu}) {
        set(252, 97, bar);
        CHECK(is_slots_page(lo.data()));
    }
    set(252, 97, 0xe7a655);
    CHECK(!is_slots_page(lo.data()));
    set(252, 97, 0x3c6dd7);
    // Its abilities' icons come with the upper sheet: the page waits for it, but not for ever, and only once.
    {
        State late;Tracker taught=unit;taught.shown.ability_count=1;Canvas sheet=up;
        const auto next=[&]{late.update(sheet.data(),lo.data(),nullptr,0,taught,assets,icons,true,nullptr);return late.page==Page::slots;};
        for(unsigned i=0;i<State::max_button_wait;++i)CHECK(!next());
        CHECK(next() && next());
        late.reset();CHECK(!next());
        sheet[46*256+220]=0x000830;sheet[137*256+132]=0x69bafb;sheet[137*256+135]=0x41389a;
        CHECK(next());
    }
    check_cursor_step(lo, unit, assets);
    check_tried_on_name(lo, unit, assets);
    check_rest_of_a_name(lo, unit, assets);
    check_gauge_without_plate(assets);
    check_marks_of_a_master(lo, unit, assets);
    unit.unit.equipment[0]=0;step();
    CHECK(state.page==Page::slots && state.key_at(170,190)==0);
    // The original centered multi-line tooltip owns focus throughout its life.
    for(int y=7;y<65;++y)for(int x=8;x<249;++x)set(x,y,0x247d86);
    for(int x=20;x<=45;x+=2)set(x,15,0xcfe7df);
    set(38,34,0xcfe7df);
    step();CHECK(state.page==Page::help && !state.key_at(280,190));
    CHECK(std::count(state.canvas.begin(),state.canvas.end(),0x563323u)>=2);
    std::fill(lo.begin(),lo.end(),0x424d54);
    // Jobs replace the upper unit page. The list and its complete amount mark
    // the comparison screen independently from the fading upper page.
    set(60,30,0x4d1c1c);set(128,30,0x4d1c1c);
    set(240,107,0xc75d24);set(251,109,0x551400);set(251,114,0x551400);
    // v0.4.3 (owner playtest #6): while the list (band 3 rows low) and its description panel still slide in,
    // the last page stays; rows are copied only once both have landed.
    const auto before=state.page;
    for(int y=28;y<38;++y){set(60,y,0x4d1c1c);set(201,y,0x4d1c1c);}
    unit.active=false;step();CHECK(state.page==before && state.page!=Page::compare && !is_list_in_place(lo.data(),107));
    auto land=[&](int t){
        for(int y=24;y<38;++y){set(60,y,y>=25 && y<35?0x4d1c1c:0x424d54);set(201,y,y>=25 && y<35?0x4d1c1c:0x424d54);}
        set(4,t+6,0x24241c);set(4,t+8,0);set(4,t+9,0x965134);
    };
    for(int y=25;y<35;++y){set(60,y,0x4d1c1c);set(201,y,0x4d1c1c);}
    step();CHECK(state.page==before && !is_list_in_place(lo.data(),107)); // band home, description panel not yet
    land(107);CHECK(is_list_in_place(lo.data(),107));
    // The slot page dissolves into the list. No button answers before the list is complete.
    const Canvas slot_page_before = state.canvas;
    const auto changed_from = [&](const Canvas& other) {
        int count = 0;
        for (size_t i = 0; i < other.size(); ++i) {
            count += state.canvas[i] != other[i];
        }
        return count;
    };
    std::vector<Canvas> way;
    for (int picture = 0; picture < viewer_pages::Dissolve::pictures; ++picture) {
        CHECK(!state.key_at(170, 190));
        step();
        CHECK(state.page == Page::compare);
        if (picture + 1 < viewer_pages::Dissolve::pictures) { // nor does a place that has a target on either page
            CHECK(!state.key_at(280, 190) && !state.key_at(340, 190) && state.hits.pieces.empty());
        }
        way.push_back(state.canvas);
    }
    step();
    const Canvas list_page = state.canvas;
    CHECK(state.key_at(170, 190) == DEV_BUTTON_L && changed_from(slot_page_before) > 0);
    CHECK(way.front() != slot_page_before && way.front() != list_page && way[3] != way[4]);
    for(int j=174;j<190;++j)for(int i=0;i<256;++i)top(i,j,0x001841);
    for(int j=177;j<=185;++j)for(int i=24;i<=224;++i)if(i%3==0)top(i,j,0xfbdb79);
    top(60,4,0x001841);
    for(int j:{80,120})for(int i:{63,127,191})top(i,j,0x184159);
    top(2,7,0xd35138);top(3,7,0xfbdb79);
    step();
    CHECK(state.page==Page::jobs && state.key_at(190,190)==DEV_BUTTON_L && state.key_at(229,190)==DEV_BUTTON_R);
    const Canvas grid=up;
    set(240,107,0);set(240,141,0xc75d24);set(251,143,0x551400);set(251,148,0x551400);land(141);
    set(240,37,0xf7961c);set(240,138,0xf7961c);set(244,37+viewer_scroll_bar::arrow_rows-1,viewer_scroll_bar::arrow_colour);
    for(int i=0;i<6;++i){
        const int y=37+17*i+4;
        for(int x=29;x<124;++x)if(x<74 || x>79)set(x,y,0xcfe7df);
        set(123,y,0x65716d);
        for(int x=140;x<170;++x)set(x,y+1,0xffffe7);
    }
    auto touch=[&](int x,int y){return viewer_clan::touch(state.hits,width,height,x,y);};
    // The card shrinks and grows for a while when the jobs table (L) goes and comes.
    const auto show_until_still=[&](const Canvas& upper){
        up=upper;
        for(int picture=0;picture<40;++picture)step();
    };
    Canvas unit_page(256*192,0);
    unit_page[60]=0x0082a2;unit_page[4*256+200]=0x00598a;unit_page[20*256+128]=0x002830;
    for(int selected:{4,5}){
        const int sy=37+17*selected;
        set(110,sy+7,0xff7d4d);
        show_until_still(unit_page);CHECK(state.page==Page::compare);
        CHECK(StockWindow(lo.data(),141).first==selected-3);
        CHECK(touch(24,74+3*16+4).y==192+sy+4);
        CHECK(touch(214,74+4*16-1).y==192+138);
        CHECK(state.canvas[(74+3*16+4)*width+133]==0x65716d);
        CHECK(state.canvas[(74+3*16+5)*width+167]==0xffffe7);
        show_until_still(grid);CHECK(state.page==Page::jobs);
        const auto& places=viewer_list_with_jobs::open;
        const int last_y=places.row_y+3*places.row_step;
        CHECK(touch(40,last_y+4).y==192+sy+4);
        CHECK(touch(40,last_y+20).y==192+sy+4);
        const int bar_x=places.scroll_bar.x+1,bar_end_y=places.scroll_bar.y+places.scroll_bar.h-1;
        const int bar_top=touch(bar_x,places.scroll_bar.y).y,bar_bottom=touch(bar_x,bar_end_y).y;
        CHECK(bar_top>=192+37 && bar_top<192+50 && bar_bottom>192+125 && bar_bottom<=192+138); // it has no arrows here
        CHECK(std::count(state.canvas.begin()+(last_y+4)*width+places.name_x,
                         state.canvas.begin()+(last_y+4)*width+places.name_x+100,0x65716du)==1);
        set(110,sy+7,0x424d54);
    }
    {   // Under the jobs a long kind goes on in a second line with the sign of the element, but without the red ground.
        constexpr int kind_y = 141 + 11, sign_x = 90;
        constexpr uint32_t letter = 0xcfe7df, sign_colour = 0xef2c24, red_ground = 0x924520; // fire
        const Canvas list_without_kind = lo;
        for (int y = kind_y + 1; y < kind_y + 13; ++y) {
            for (int x = 6; x < 180; ++x) {
                const bool is_word = x < 80 || x >= sign_x + 15;
                const bool is_sign = x >= sign_x && x < sign_x + 10;
                set(x, y, is_word && y < kind_y + 11 ? letter : is_sign ? sign_colour : red_ground);
            }
        }
        show_until_still(grid);
        CHECK(state.page == Page::jobs);
        CHECK(std::count(state.canvas.begin(), state.canvas.end(), sign_colour) == 10 * 12);
        CHECK(std::count(state.canvas.begin(), state.canvas.end(), red_ground) == 0);
        lo = list_without_kind;
    }
    {   // The purchase window over the list is shown as the Shop's card, with its total, and never copied as list rows.
        constexpr uint32_t window_colour = 0xe7a655, total_colour = 0xffefae, letter_colour = 0x65716d, name_colour = 0xcfe7df;
        const auto list_without_money = lo;
        const auto write_sum = [&](int y, uint32_t ground, int digit_count) {
            constexpr uint32_t digit_colour = 0xffe7a6;
            for (int row = y; row < y + viewer_money::text_rows; ++row) {
                std::fill_n(lo.begin() + row * 256 + 170, 86, ground);
            }
            for (int digit = 0; digit < digit_count; ++digit) {
                for (int row = y + 1; row < y + 9; ++row) {
                    std::fill_n(lo.begin() + row * 256 + 236 - 6 - 8 * digit, 6, digit_colour);
                }
            }
            set(251, y + 2, 0x551400);
            set(251, y + 7, 0x551400);
        };
        write_sum(181, viewer_money::strip_red, 8); // the party's money, seen before the list came
        std::fill_n(lo.begin() + 180 * 256 + 170, 86, viewer_money::strip_edge);
        step();
        lo = list_without_money;
        write_sum(141, viewer_money::total_orange, 7);
        const auto list_without_window = lo;
        const auto money_line = [&] {
            std::vector<uint32_t> line;
            for (int y = 184; y < 200; ++y) {
                const auto row = state.canvas.begin() + y * width;
                line.insert(line.end(), row + 11, row + 158);
            }
            return line;
        };
        const int chosen_row = 1, chosen_top = 37 + 17 * chosen_row;
        set(110, chosen_top + 7, 0xff7d4d);
        set(120, chosen_top + 4, name_colour);
        show_until_still(unit_page);
        CHECK(state.page == Page::compare && state.key_at(170, 190) == DEV_BUTTON_L);
        const Canvas page_before = state.canvas;
        const auto money_before = money_line();
        constexpr int digits_of_both = 7 + 8, pixels_of_digit = 6 * 8;
        CHECK(std::count(money_before.begin(), money_before.end(), 0x492923u) >= digits_of_both * pixels_of_digit);
        // The cursor goes to the next item: the page waits until the screen has written its text.
        const int item_before = unit.shown.id;
        unit.shown.id = item_before + 1;
        step();
        CHECK(state.canvas == page_before && !state.key_at(170, 190));
        set(60, 141 + 20, viewer_item_text::fitting_room_letter);
        step();
        CHECK(state.canvas != page_before && state.key_at(170, 190) == DEV_BUTTON_L);
        set(60, 141 + 20, list_without_window[(141 + 20) * 256 + 60]);
        unit.shown.id = item_before;
        step();
        CHECK(state.canvas == page_before);
        // On its way in, only a part of the window is on the screen: the page stays as it was, for as long as it takes.
        for (int y = 90; y < 106; ++y) {
            for (int x = 0; x < 256; ++x) set(x, y, window_colour);
        }
        for (unsigned picture = 0; picture < 2 * State::max_list_wait; ++picture) {
            step();
            CHECK(state.canvas == page_before);
        }
        for (int y = 64; y < 106; ++y) {
            for (int x = 0; x < 256; ++x) set(x, y, window_colour);
        }
        set(250, 101, 0xae652c);
        for (int y = 80; y < 91; ++y) set(235, y, total_colour);
        for (int x = 22; x < 90; ++x) set(x, 84, name_colour); // the item's name inside the window
        step();
        CHECK(state.page == Page::compare && !state.key_at(170, 190) && state.key_at(260, 190) == DEV_BUTTON_A);
        CHECK(money_line() == money_before);
        const auto places = viewer_fitting_purchase::places(0);
        const int total_x = viewer_shop_cards::quantity_total_right + viewer_fitting_purchase::card_shift;
        CHECK(places.rows == 2 && state.canvas[(places.card_top + 17 + 5) * width + total_x] == total_colour);
        // The name is the one of the list: in the window a price of five digits would lie over its end.
        const int name_x = 13 + viewer_fitting_purchase::card_shift + 29 - viewer_shop::list_icon_x;
        CHECK(state.canvas[(places.card_top + 28 + 4) * width + name_x + 91] == name_colour);
        CHECK(state.canvas[(places.card_top + 28 + 7) * width + name_x + 5] != name_colour);
        // The window covers the chosen row on the DS. Here it stands whole above the card.
        CHECK(state.canvas[(74 + 16 * chosen_row + 4) * width + 133] == letter_colour);
        // Its arrows answer, the list behind it does not.
        const auto up_arrow = touch(131 + 8, places.card_top + 6 + 4);
        CHECK(up_arrow.x == 157 + 8 && up_arrow.y == 192 + 68 + 4);
        CHECK(touch(24, 74 + 4).x == viewer_layout::Point{}.x);
        lo = list_without_money;
        up = grid; // the checks below begin on the page with the jobs
        step();
    }
    // A description of up to four lines stays whole while the purchase window is open.
    for (int lines = 0; lines <= 4; ++lines) {
        const auto places = viewer_fitting_purchase::places(lines);
        CHECK(viewer_fitting_purchase::description_bottom(places.rule_top, lines) <= viewer_fitting_purchase::description_end);
        CHECK(places.rule_top > places.card_top + viewer_fitting_purchase::card_height - 1);
    }
    // Dark transitions hold the panel with no stale mouse targets.
    std::fill(lo.begin(),lo.end(),0);
    std::fill(up.begin(),up.end(),0);step();
    CHECK(state.visible && state.hits.pieces.empty() && !state.key_at(340,190));
    CHECK(std::all_of(state.canvas.begin(),state.canvas.end(),[](uint32_t v){return v==0;}));
    CHECK(screen_black(up.data()));
    up.back()=0x000001;CHECK(!screen_black(up.data()));
    // The common unit bar survives compare-to-slot transitions. A roster
    // requires both of its original panel edges and its fully landed Back.
    unit.active=true;unit.step=Step::choose_unit;
    top(60,0,0x0082a2);top(200,4,0x00598a);top(128,20,0x002830);
    step();CHECK(state.page==Page::jobs && state.hits.pieces.empty());
    top(220,6,0x000830);top(135,46,0x69bafb);top(220,94,0x000830);top(220,95,0x38f3fb);
    set(250,0,0x652c0c);set(250,1,0xffcf55);set(230,8,0);
    const Canvas full_top=up,full_lower=lo;
    for(int bright=1;bright<=16;++bright){
        int other=17-bright;
        std::transform(full_top.begin(),full_top.end(),up.begin(),[&](uint32_t p){return native_fade(p,bright);});
        std::transform(full_lower.begin(),full_lower.end(),lo.begin(),[&](uint32_t p){return native_fade(p,other);});
        const auto level=read_roster_light(up.data(),lo.data());
        CHECK(level.upper==bright && level.lower==other);
        if(other<16){
            set(250,0,0);set(250,1,0);set(230,8,0x202020);
            set(4,4,native_fade(0xaeb67d,other));set(20,4,native_fade(0x929a69,other));
            set(4,34,native_fade(0x869265,other));set(20,84,native_fade(0x718661,other));
            CHECK(read_roster_light(up.data(),lo.data()).lower==other);
            set(4,34,0xffffff);CHECK(read_roster_light(up.data(),lo.data()).lower==0);
        }
    }
    up=full_top;lo=full_lower;
    for(int x=107;x<145;++x)set(x,22,0x75dfd7);
    CHECK(is_roster_at_rest(up.data(),lo.data()) && has_rest_of_message(lo.data()));
    step();CHECK(state.page==Page::jobs && state.hits.pieces.empty());
    for(int x=107;x<145;++x)set(x,22,0xab9572);
    step();
    CHECK(state.page == Page::roster && !state.key_at(340, 201)); // the page before is still in it
    show_until_still(full_top);
    CHECK(state.page==Page::roster && state.key_at(340,201)==DEV_BUTTON_B);
    CHECK(state.key_at(340,190)==0);
    // Verify both the outline and the adjacent game pixel in every corner.
    // A fade redraw uses the same mask even when it has no active touch map.
    Canvas faded(width*height,0x112233);
    draw_roster_picture(faded,lo.data());
    for(int j:{0,1,2,roster_scene.h-3,roster_scene.h-2,roster_scene.h-1}){
        const int distance=std::min(j,roster_scene.h-1-j);
        const int inset=distance==0?4:(distance==1?2:1);
        for(int i:{inset-1,inset,roster_scene.w-1-inset,roster_scene.w-inset}){
            const int x=roster_scene_x+i,y=roster_scene_y+j;
            const bool clipped=i<inset || i>=roster_scene.w-inset;
            const int sx=roster_scene.x+i;
            const auto game=px(lo.data(),sx>=223 && j<20?sx-192:sx,j);
            CHECK(faded[y*width+x]==(clipped?0x112233u:game));
            if(clipped)CHECK(state.canvas[y*width+x]!=game);
            else CHECK(state.canvas[y*width+x]==game);
            const auto mapped=touch(x,y);
            if(clipped || (sx>=223 && j<20))CHECK(mapped.x<0);
            else CHECK(mapped.x==sx && mapped.y==192+j);
        }
    }
    CHECK(touch(roster_scene_x+230-roster_scene.x,roster_scene_y+8).x<0);
    const Canvas empty_slots=state.canvas;
    std::snprintf(unit.ability_name[2].data(),unit.ability_name[2].size(),"Reaction");
    std::snprintf(unit.ability_name[3].data(),unit.ability_name[3].size(),"Passive");
    step();
    CHECK(std::equal(state.canvas.begin(),state.canvas.begin()+159*width,empty_slots.begin()));
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto put=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    put(viewer_fitting_room::fitting_room_flag_addr,1);put(viewer_fitting_room::fitting_room_step_addr,1);
    CHECK(guest_owner(ram.data(),true) && !guest_owner(ram.data(),false));
    put(viewer_fitting_room::fitting_room_step_addr,0);CHECK(!guest_owner(ram.data(),true));
    put(viewer_fitting_room::fitting_room_flag_addr,0);put(viewer_fitting_room::fitting_room_step_addr,1);
    CHECK(!guest_owner(ram.data(),true));
    // Current unit/slot data remains authoritative even if the old stat panel
    // has stopped drawing because it could not read a separate stat yet.
    std::fill(lo.begin(),lo.end(),0x424d54);
    set(131,81,0x0c0c24);set(132,81,0x34beff);set(133,28,0x3c6dd7);set(252,97,0x3c6dd7);set(235,10,0x3c6dd7);
    unit.active=false;unit.unit.ok=true;unit.unit.record=viewer_fitting_room::roster_addr;
    unit.shown.id=25;put(viewer_fitting_room::unit_ptr_addr,unit.unit.record);
    put(viewer_shop::selected_item_addr,25);put(viewer_fitting_room::fitting_room_step_addr,2);
    for (int picture = 0; picture <= viewer_pages::Dissolve::pictures; ++picture) {
        state.update(up.data(), lo.data(), nullptr, 0, unit, assets, icons, true, ram.data());
        CHECK(state.page == Page::slots);
    }
    CHECK(state.key_at(340, 190) == DEV_BUTTON_B);
    // The fifth and sixth rows still follow selection in a shorter viewport.
    // A wide native line keeps its last word on a line of its own.
    std::fill(lo.begin(),lo.end(),0);
    for(int x=5;x<189;++x)set(x,136,0xcfe7df);
    for(int x=205;x<235;++x)set(x,136,0xcfe7df);
    const auto pieces=description_pieces(lo.data(), 107, 200, false);
    CHECK(pieces.size()==2 && pieces.back().line==1 && pieces.back().source.x==205 && pieces.back().source.w==30);
    // The next DS line is the same sentence: it goes on behind the word that had no room.
    const auto screen_before = lo;
    for (int x = 13; x < 23; ++x) {
        set(x, 149, 0xcfe7df);
    }
    const auto sentence = description_pieces(lo.data(), 107, 200, false);
    CHECK(sentence.size() == 3 && sentence.back().line == 1 && sentence.back().x > sentence[1].x);
    const auto text_after_effect = description_pieces(lo.data(), 107, 200, true);
    CHECK(text_after_effect.back().line == 2);
    lo = screen_before;
    // A visit to Item Info may clear the legacy replacement ID. The game
    // continues trying equipment in the previously selected physical slot.
    unit.was_id=0;
    unit.unit.equipment={12,37,0,0,0};
    viewer_shop::Item worn,trial;
    worn.ok=true;worn.id=12;worn.stat[viewer_shop::attack]=22;
    trial.ok=true;trial.id=37;trial.stat[viewer_shop::attack]=20;trial.stat[viewer_shop::evasion]=2;
    worn.is_weapon=trial.is_weapon=true;
    unit.equipment={worn,trial,{},{},{}};
    CHECK(item_worn_in(unit,-1)==nullptr && item_worn_in(unit,5)==nullptr);
    {
        constexpr int bare_hands = 18;
        viewer_shop::Item shield;
        shield.ok = true;
        shield.id = 299;
        shield.stat[viewer_shop::evasion] = 15;
        const auto kept_shown = unit.shown;
        const auto kept_equipment = unit.equipment;
        const int kept_bare_hands = unit.unit.bare_hands;
        unit.unit.bare_hands = bare_hands;
        const auto change = [&](const viewer_shop::Item& tried, int slot, viewer_shop::Stat stat) {
            unit.shown = tried;
            return change_of_value(unit, slot, stat);
        };
        CHECK(change(worn, 0, viewer_shop::attack) == 0);
        CHECK(change(trial, 0, viewer_shop::attack) == -2);
        CHECK(change(trial, 0, viewer_shop::evasion) == 2);
        CHECK(change(trial, 1, viewer_shop::evasion) == 0);
        CHECK(change(worn, 2, viewer_shop::attack) == 22); // a second or third weapon counts in full
        CHECK(change({}, 0, viewer_shop::attack) == -22);  // the other weapon is still there
        unit.equipment = {worn, {}, {}, {}, {}};
        CHECK(change({}, 0, viewer_shop::attack) == bare_hands - 22); // the last weapon goes
        CHECK(change(shield, 0, viewer_shop::attack) == bare_hands - 22);
        CHECK(change(shield, 0, viewer_shop::evasion) == 15);
        unit.equipment = {};
        CHECK(change(worn, 0, viewer_shop::attack) == 22 - bare_hands); // the DS shows +4 here, not +22
        CHECK(change(trial, 0, viewer_shop::attack) == 20 - bare_hands);
        CHECK(change(shield, 0, viewer_shop::attack) == 0);
        unit.equipment = {shield, {}, {}, {}, {}};
        CHECK(change(worn, 1, viewer_shop::attack) == 22 - bare_hands);
        // In a category with nothing in it the change is that of an empty slot, and not read from the game's page.
        unit.equipment = {worn, {}, {}, {}, {}};
        unit.shown = {};
        constexpr int attack_row = 4;
        CHECK(viewer_fitting_room::page_stats[attack_row] == viewer_shop::attack);
        CHECK(find_change(unit, attack_row, up.data(), 0) == bare_hands - 22);
        CHECK(find_change(unit, attack_row, nullptr, -1) == 0); // the slot is not known, and there is no page to read
        unit.shown = kept_shown;
        unit.equipment = kept_equipment;
        unit.unit.bare_hands = kept_bare_hands;
    }
    unit.equipment[0]={};CHECK(item_worn_in(unit,0)==nullptr);
    // With no known slot, only a signed value present in the source may draw.
    Canvas fallback(width*height,0x2b3541);
    std::fill(up.begin(),up.end(),0x081828);
    copy_change(fallback,up.data(),4,366,120);
    CHECK(std::all_of(fallback.begin(),fallback.end(),[](uint32_t v){return v==0x2b3541;}));
    top(115,137,0xeb8271);copy_change(fallback,up.data(),4,366,120);
    CHECK(fallback[124*width+360]==0xffb188);
    step(false);CHECK(!state.visible && state.canvas.empty());

    // A sliding amount strip with a truncated currency suffix must never
    // overwrite a previous complete balance. Use invented digits and colours.
    Money wallet;
    std::fill(lo.begin(),lo.end(),0);
    int strip_y=181;set(253,strip_y-1,0xcf6d55);set(199,strip_y,0x9e3424);set(199,strip_y+9,0x9e3424);
    set(251,strip_y+2,0x551400);set(251,strip_y+7,0x551400);set(218,strip_y+5,0xffe7a6);
    wallet.observe(lo.data());CHECK(wallet.has_party());
    auto saved=wallet.party;
    set(251,strip_y+2,0);set(218,strip_y+5,0);set(230,strip_y+4,0xffe7a6);
    wallet.observe(lo.data());CHECK(wallet.party==saved);
    // A complete sliding Help badge is hit-testable at its native position.
    Layout help_hits;
    Canvas help_card(width*height);
    CHECK(!copy_help_button(lo.data(),help_card,help_hits));
    constexpr int help_x=208;
    set(help_x+5,178,0xaeae96);set(help_x+6,178,0xffffef);set(help_x+7,178,0xffffef);
    set(help_x+8,178,0xaeae96);set(help_x+4,177,0);set(help_x+2,182,0xffffef);set(help_x+10,181,0xffffef);
    CHECK(copy_help_button(lo.data(),help_card,help_hits));
    const auto help_target=viewer_clan::touch(help_hits,width,height,306,185);
    CHECK(help_target.x==help_x+2 && help_target.y==192+178);
    {   // A list that never shows the landed pattern is still drawn after max_list_wait (nothing sticks).
        State s2;Canvas l2(256*192,0x424d54),u2(256*192);Tracker t2;
        auto paint=[&](int x,int y,uint32_t v){l2[y*256+x]=v;};
        paint(60,30,0x4d1c1c);
        paint(128,30,0x4d1c1c);
        paint(240,107,0xc75d24);
        paint(251,109,0x551400);
        paint(251,114,0x551400);
        unsigned held=0;
        for(unsigned i=0;i<State::max_list_wait+2;++i){s2.update(u2.data(),l2.data(),nullptr,0,t2,assets,icons,true,nullptr);held+=s2.page!=Page::compare;}
        CHECK(s2.page==Page::compare && held==State::max_list_wait);
    }
    {   // AP gauge: copied only under an ability the game is teaching this job (no stray badge edge).
        Canvas u3(256*192,0x08b2b2);
        CHECK(!has_gauge(u3.data(),89));
        for(int y=89+18;y<89+21;++y)for(int x=186;x<229;++x)u3[y*256+x]=0x082051; // the job badge's top edge
        CHECK(!has_gauge(u3.data(),89));
        for(int y=89+13;y<89+21;++y)for(int x=150;x<229;++x)u3[y*256+x]=0x71cb71; // a gauge
        CHECK(has_gauge(u3.data(),89));
    }
    {   // "Select a unit to enter the fitting room." (spare RAM, route p-fit): window 36,16 184x24, opening
        // 4165-4170, words 4172; A at 4320, closing 4324-4328, gone 4329. The settled card in the window
        // capture spans canvas x 93-289, y 90-125. It used to appear complete at 4172 and vanish at 4330.
        std::vector<uint8_t> mem(viewer_shop::ram_size);
        auto word=[&](uint32_t a,uint32_t v){std::memcpy(mem.data()+a-viewer_shop::ram_base,&v,4);};
        constexpr uint32_t manager=0x0203a000,node=0x021de0a0;
        word(0x021299ec,manager);word(manager,node);word(node+0x274,node);word(node+0x270,0x6);
        word(node+0x10,0x00100024);word(node+0x14,0x001800b8);
        Canvas l4(256*192,0x424d54),u4(256*192);Tracker t4;State s4;
        auto step4=[&](int size){word(node+0x1a8,size);s4.update(u4.data(),l4.data(),nullptr,0,t4,assets,icons,true,mem.data());};
        auto extent=[&]{ // of the card's rim on its middle row and column
            constexpr uint32_t rim=0x91623e;Rect r{0,0,0,0};
            int l=-1,rr=-1,t=-1,b=-1;
            for(int x=60;x<330;++x)if(s4.canvas[108*width+x]==rim){if(l<0)l=x;rr=x;}
            for(int y=70;y<150;++y)if(s4.canvas[y*width+191]==rim){if(t<0)t=y;b=y;}
            if(l>=0 && t>=0)r={l,t,rr-l+1,b-t+1};
            return r;
        };
        step4(0);const Canvas page=s4.canvas;CHECK(!extent().w);
        int last_width=0;Canvas empty;
        for(int size:{768,1536,2304,3072,3840,4096}){
            // (the lowest card is all rounded corner, so its middle row is a few pixels short)
            step4(size);const Rect r=extent();
            CHECK(r.w>last_width && std::abs(r.w-198*size/4096)<=(size<1536?6:1) && std::abs(r.h-36*size/4096)<=1);
            CHECK(std::abs(2*r.x+r.w-width)<=2 && std::abs(2*r.y+r.h-216)<=2);
            const int was=page[0]&255,now=s4.canvas[0]&255; // the dimming follows the same size
            CHECK(std::abs(now-(was-(was+3)/4*size/4096))<=2);
            CHECK(!s4.key_at(190,108) && s4.messages.has(node));last_width=r.w;empty=s4.canvas;
        }
        CHECK(extent().x==93 && extent().y==90 && extent().w==198 && extent().h==36);
        for(int y=18;y<38;++y)std::fill_n(l4.data()+y*256+38,180,0x247d86);
        step4(4096);CHECK(s4.canvas==empty);
        for(int x=60;x<=90;x+=2)l4[27*256+x]=0xcfe7df;
        step4(4096);const Canvas settled=s4.canvas;CHECK(s4.messages.has(node));
        {   // The settled picture is what the old path drew, pixel for pixel.
            Canvas old=page;viewer_clan::Layout unused;
            viewer_item_cards::Painter{old,unused,&assets}.draw_message(l4.data(),{38,18,180,20},viewer_item_cards::Page::help);
            CHECK(settled==old);
        }
        for(int size:{3328,2560,1792,1024,256}){step4(size);const Rect r=extent();CHECK(r.w<last_width || !last_width);last_width=r.w;}
        for(int i=0;i<256*192;++i)CHECK(std::abs(int(s4.canvas[i]&255)-int(page[i]&255))<=6);
        std::fill(l4.begin(),l4.end(),0x424d54);
        word(manager,0);step4(0);CHECK(s4.canvas==page);
        // A closed window that keeps its size, or one of another kind, is no prompt.
        word(manager,node);
        for(uint32_t mode:{0u,0x100u,0x170u,0x12u}){word(node+0x270,mode);step4(4096);CHECK(s4.canvas==page);}
        // A full window that never gets words: a few pictures of the box, then the page, for good.
        word(node+0x270,0x6);
        int blank=0;for(int i=0;i<200;++i){step4(4096);blank+=s4.canvas!=page;}
        CHECK(blank==viewer_prompt::Waiting::limit && s4.canvas==page && !s4.messages.has(node)); // the layer's now
        // The next prompt opens as before.
        step4(0);step4(768);CHECK(extent().w>0);step4(4096);CHECK(s4.canvas==empty);
    }
}
