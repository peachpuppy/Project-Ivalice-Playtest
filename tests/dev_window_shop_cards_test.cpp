#include "dev_shop_card_state.hpp"
#include "open_parts_fixture.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool value,int line){
    if(!value){std::fprintf(stderr,"Shop card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

// French and Spanish: other words, so the DS page has them in other places and lengths.
static void test_other_languages(){
    using namespace viewer_shop_cards;
    std::vector<uint32_t> l(256*192);
    const auto set=[&](int x,int y,uint32_t v){l[static_cast<size_t>(y*256+x)]=v;};
    const auto coin=[&](int x,int y){for(int k:{0,7})set(x+k,y,0x652c0c);for(int k:{2,3})set(x+k,y,0xffcf55);};
    CHECK(coin_left(l.data(),110)==-1);
    for(const int x:{164,162,156}){std::fill(l.begin(),l.end(),0u);coin(x,110);CHECK(coin_left(l.data(),110)==x);}
    CHECK(!currency_at(l.data(),107,112));
    for(const int x:{251,254}){set(x,107,0x551400);CHECK(!currency_at(l.data(),107,112));set(x,112,0x551400);CHECK(currency_at(l.data(),107,112));set(x,107,0);}
    // A word ends at its last letter; the free columns inside "two words" do not end it, a wide gap does.
    for(int x:{34,40,45,52,80})set(x,180,0xdfd7cf);
    CHECK(word_width(l.data(),34,178,12,lettering)==19 && word_width(l.data(),90,178,12,lettering)==0);
    Canvas c(width*height,0xabcdef);Layout hits;
    shoulders(l.data(),c,hits,10,195,false);
    CHECK(c[199*width+47]==0xdfd7cf && c[199*width+65]==0xdfd7cf && c[200*width+10+19+45]==0xabcdef);
    CHECK(hits.pieces.size()==1 && hits.pieces[0].source.w==19+41);
    // The heading's four words end over their columns and never touch, however long they are.
    for(const auto& ends:{std::array<int,8>{16,46,145,170,181,204,212,237},std::array<int,8>{16,34,149,167,178,202,211,235}}){
        std::fill(l.begin(),l.end(),0u);
        for(int k=0;k<8;k+=2)for(int x=ends[static_cast<size_t>(k)];x<=ends[static_cast<size_t>(k+1)];x+=3)set(x,28,0xc78665);
        for(int k=1;k<8;k+=2)set(ends[static_cast<size_t>(k)],28,0xc78665);
        CHECK(StockWords(l.data()).ok());
        std::fill(c.begin(),c.end(),0u);stock_words(l.data(),c,26,28,144,167,197);
        int words=0,last=-9;
        for(int x=0;x<width;++x)if(c[31*width+x]){words+=x-last>3;CHECK(x-last<=3 || x-last>=5);last=x;}
        CHECK(words==4 && last==196 && c[31*width+26] && !c[31*width+25]);
    }
    set(120,28,0xc78665);CHECK(!StockWords(l.data()).ok()); // a fifth: not the heading, nothing is drawn
    std::fill(c.begin(),c.end(),0u);stock_words(l.data(),c,26,28,144,167,197);
    CHECK(std::count(c.begin(),c.end(),0u)==width*height);
}
// The purchase card has the whole row of the chosen item, for there is often no room for the row itself.
static void test_purchase_card_has_the_whole_row() {
    using namespace viewer_shop_cards;
    constexpr uint32_t ground = 0x112233, name_colour = 0xdfd7cf, number_colour = 0xffffe7, label = 0xc78665;
    constexpr uint32_t price_colour = 0xf7b665, sign_yellow = 0xffbe3c;
    constexpr int card_y = 60, chosen_y = 37 + 17 * 2, name_end = 29 + 94; // the longest name of all items
    Canvas list(256 * 192, ground);
    const auto set = [](Canvas& screen, int x, int y, uint32_t colour) {
        screen[static_cast<size_t>(y * 256 + x)] = colour;
    };
    for (const int row_y : {37, chosen_y}) {
        set(list, 200, row_y + 6, number_colour); // EQUIPPED
        set(list, row_y == chosen_y ? 230 : 222, row_y + 6, number_colour); // HELD
    }
    for (int x = 29; x < name_end; ++x) {
        set(list, x, chosen_y + 8, name_colour);
    }
    set(list, 110, chosen_y + 4, 0xff7d4d); // the cursor's bar
    set(list, 10, chosen_y + 4, sign_yellow);
    set(list, 180, 28, label);
    set(list, 220, 28, label);
    Canvas window = list;
    for (int y = 66; y < 102; ++y) {
        std::fill_n(window.begin() + y * 256, 256, ground);
    }
    for (int x = 113; x < 151; ++x) {
        set(window, x, 84, price_colour); // a price of five digits, over the end of the name
    }
    viewer_law::Assets assets;
    const DrawData draw{&assets};
    for (const int shift : {0, 4}) {
        Canvas canvas(width * height, 0x404060);
        Layout hits;
        PurchaseCard{window.data(), list.data(), draw, shift}.draw_at(canvas, hits, card_y);
        const auto count = [&](int y, uint32_t colour) {
            return std::count(canvas.begin() + y * width, canvas.begin() + (y + 1) * width, colour);
        };
        const auto at = [&](int x, int y) { return canvas[static_cast<size_t>(y * width + x + shift)]; };
        const int name_y = card_y + 28;
        CHECK(count(name_y + 8, name_colour) == name_end - 29 && count(name_y + 8, price_colour) == 0);
        CHECK(count(card_y + 17 + 5, price_colour) == 151 - 113);
        CHECK(at(153 + 20, card_y + 36 + 6) == number_colour && at(181 + 18, card_y + 36 + 6) == number_colour);
        CHECK(count(card_y + 36 + 6, number_colour) == 2);
        CHECK(count(card_y + 30 + 3, label) == 2);
        CHECK(count(name_y - 13 + 4, sign_yellow) == 1);
        const int end_y = card_y + PurchaseCard::height;
        CHECK(at(100, end_y - 1) == 0xf2d394 && at(100, end_y) == 0x404060);
        CHECK(hits.pieces.size() == 1);
    }
}
// A picture of the lower screen while the Buy list comes up: four rows with a price, and the red money strip over them.
static viewer_shop_cards::Canvas arriving_list_picture(int distance, bool has_strip) {
    constexpr uint32_t list_ground = 0xa24938, letters = 0xdfd7cf, numbers = 0xffffe7;
    viewer_shop_cards::Canvas lower(256 * 192, list_ground);
    const auto fill = [&](int x, int y, int columns, int rows, uint32_t colour) {
        for (int row = y; row < std::min(192, y + rows); ++row) {
            std::fill_n(lower.begin() + row * 256 + x, columns, colour);
        }
    };
    fill(0, 24 + distance, 256, 1, 0xb66141);
    fill(0, 25 + distance, 256, 10, 0x4d1c1c);
    for (int row = 0; row < 4; ++row) {
        fill(29, 41 + 17 * row + distance, 40, 8, letters);
        fill(150, 41 + 17 * row + distance, 20, 8, numbers);
    }
    if (has_strip) {
        fill(159, 106, 97, 1, 0xcf6d55);
        fill(160, 107, 96, 11, 0x9e3424);
    }
    return lower;
}

// The strip never leaves a hole in a number: what it covers was seen in an earlier picture.
static void test_money_strip_leaves_numbers_whole() {
    using namespace viewer_shop_cards;
    constexpr int number_pixels = 20 * 8, rows = 4;
    const Canvas upper(256 * 192), room(342 * 192, 0x234567);
    viewer_shop::Tracker merchant;
    merchant.visit = {1, viewer_shop::Mode::buy};
    viewer_law::Assets assets;
    assets.font.chars = {0x2603};
    assets.font.width = {1};
    assets.font.image.assign(16, 0);
    viewer_shop_list_page::State state;
    state.update(upper.data(), Canvas(256 * 192, 0x234567).data(), room.data(), 342, merchant, assets);
    for (int distance = 82; distance >= 16; distance -= 6) {
        const Canvas lower = arriving_list_picture(distance, distance < 80);
        state.update(upper.data(), lower.data(), room.data(), 342, merchant, assets);
        const int arrived = std::min(rows, (192 - 37 - distance) / 17);
        const auto on_card = std::count(state.canvas.begin(), state.canvas.end(), 0xffffe7u);
        constexpr const auto& open = viewer_list_with_jobs::open;
        const auto last_row_y = open.row_y + open.row_step * arrived + distance * 223 / 168; // as the card goes
        CHECK(last_row_y > height || on_card == arrived * number_pixels);
    }
}

// The state words recorded in the Shop: the list moves out for Item Info, and when the player leaves.
static void test_closing_part() {
    std::vector<uint8_t> memory(viewer_shop::ram_size, 0);
    const viewer_shop::Ram ram{memory.data()};
    const uint32_t object = viewer_shop::ram_base + 0x2000;
    const auto read_with_state = [&](uint32_t state) {
        std::memcpy(memory.data() + object + 0x78 - viewer_shop::ram_base, &state, sizeof(state));
        return viewer_parts::part(ram, object);
    };
    CHECK(!read_with_state(0x007).closing);
    CHECK(!read_with_state(0x107).closing);
    const viewer_parts::Part leaving = read_with_state(0x127);
    CHECK(leaving.closing && leaving.up && !leaving.rest);
}
static viewer_law::Assets assets_with_small_font() {
    viewer_law::Assets assets;
    assets.font.chars = {0x2603};
    assets.font.width = {1};
    assets.font.image.assign(16, 0);
    return assets;
}
// The DS lower screen while the game's list slides. From row 192 on the list is below the screen.
static viewer_shop_cards::Canvas screen_with_list_at(int y) {
    viewer_shop_cards::Canvas lower(256 * 192, 0xa24938);
    if (y < 192) {
        for (const int x : {12, 240, 245}) {
            lower[y * 256 + x] = 0xb66141;
        }
        for (const int x : {24, 60, 128}) {
            lower[(y + 6) * 256 + x] = 0x4d1c1c;
        }
    }
    return lower;
}
// B: the list slides away, and the card with it. The game keeps the visit for a while longer. In that time the canvas
// shows only the room, which is no page.
static void test_only_the_room_is_left() {
    using namespace viewer_shop_cards;
    const Canvas upper(256 * 192);
    const Canvas room(342 * 192, 0x234567);
    const viewer_law::Assets assets = assets_with_small_font();
    viewer_shop::Tracker merchant;
    merchant.visit = {1, viewer_shop::Mode::buy};
    viewer_shop_list_page::State state;
    const auto show_list_at = [&](int y) {
        state.update(upper.data(), screen_with_list_at(y).data(), room.data(), 342, merchant, assets);
    };
    show_list_at(120);
    CHECK(state.visible && !state.is_room_only);
    show_list_at(192);
    CHECK(state.visible && state.is_room_only);
    merchant.visit = {};
    show_list_at(192);
    CHECK(!state.visible && !state.is_room_only);
}
// After a loaded state the page begins in the middle of a visit, and the game's list stands in the 16:9 picture. The page
// must not keep that picture as the shop's room: it asks for the scene without the game's windows and takes that.
static void test_loaded_state_gets_the_room_without_the_games_list() {
    using namespace viewer_shop_cards;
    constexpr uint32_t games_list = 0xa24938;
    constexpr uint32_t room_colour = 0x234567;
    constexpr int columns = 342;
    const Canvas upper(256 * 192);
    const Canvas picture_with_list(columns * 192, games_list);
    const Canvas bare_scene(columns * 192, room_colour);
    const viewer_law::Assets assets = assets_with_small_font();
    viewer_shop::Tracker merchant;
    viewer_shop_list_page::State state;
    const auto show = [&](int list_y, const Canvas& wide, bool is_bare_scene) {
        state.update(upper.data(), screen_with_list_at(list_y).data(), wide.data(), columns, merchant, assets, nullptr,
                     is_bare_scene);
    };
    const auto shows_room_everywhere = [&] {
        return std::all_of(state.canvas.begin(), state.canvas.end(),
                           [](uint32_t pixel) { return pixel == room_colour; });
    };
    const auto shows_games_list = [&] {
        return std::find(state.canvas.begin(), state.canvas.end(), games_list) != state.canvas.end();
    };

    merchant.visit = {1, viewer_shop::Mode::buy};
    show(120, picture_with_list, false);
    CHECK(state.visible && state.needs_bare_scene() && !shows_games_list());
    show(130, bare_scene, true);
    CHECK(!state.needs_bare_scene());
    show(192, picture_with_list, false);
    CHECK(state.is_room_only && shows_room_everywhere());

    // The player goes to the counter and opens the list again: the first picture of the visit has the room.
    merchant.visit = {};
    show(192, bare_scene, false);
    CHECK(!state.visible && !state.needs_bare_scene());
    merchant.visit = {2, viewer_shop::Mode::sell};
    show(192, bare_scene, false);
    CHECK(!state.needs_bare_scene() && shows_room_everywhere());
}
// The scene without the game's windows is wanted from the load on, not only after the first picture with the page.
static void test_loaded_visit_asks_at_once() {
    std::vector<uint8_t> memory(viewer_shop::ram_size, 0);
    const auto write = [&](uint32_t address, uint32_t value) {
        std::memcpy(memory.data() + address - viewer_shop::ram_base, &value, sizeof(value));
    };
    const viewer_law::Assets assets = assets_with_small_font();
    const viewer_shop_cards::Canvas screen(256 * 192);
    viewer_shop_list_page::State state;
    state.prepare_for_loaded_state(nullptr);
    CHECK(!state.needs_bare_scene());
    state.prepare_for_loaded_state(memory.data());
    CHECK(!state.needs_bare_scene());

    const uint32_t list = viewer_shop::ram_base + 0x2000;
    const uint32_t widget = viewer_shop::ram_base + 0x3000;
    write(viewer_shop::list_ptr_addr, list);
    write(viewer_shop::list_widget_ptr_addr, widget);
    write(widget, viewer_shop::list_widget_class);
    state.prepare_for_loaded_state(memory.data());
    CHECK(state.needs_bare_scene());
    state.update(screen.data(), screen.data(), nullptr, 0, viewer_shop::Tracker{}, assets, memory.data());
    CHECK(!state.needs_bare_scene());
}

static void test_sliding_icon_matches_the_room() {
    namespace shop = viewer_shop_list_page;
    using viewer_shop_cards::Canvas;
    constexpr int columns = 342, distance = 28, rows_down = 37;
    constexpr int dot = 7; // an interior pixel of the selected item
    constexpr int icon_x = shop::values::icon_x + dot, icon_y = shop::values::name_y + dot;
    constexpr uint32_t blade = 0x1c3c3c, floor_colour = 0x342c14, temporary_blue = 0x162334;
    constexpr uint32_t rim = 0x91623e;
    Canvas upper(256 * 192);
    upper[4 * 256 + 60] = 0x0082a2;
    upper[4 * 256 + 200] = 0x00598a;
    upper[68 * 256 + 20] = 0x00ebdb;
    upper[70 * 256 + 44] = 0x3028aa;
    Canvas list = arriving_list_picture(0, true);
    list[41 * 256 + 110] = 0xff7d4d; // selected first row
    const Canvas sliding = screen_with_list_at(24 + distance);
    viewer_shop::Tracker merchant;
    merchant.visit = {1, viewer_shop::Mode::buy};
    merchant.detail_ready = true;
    auto assets = assets_with_small_font();

    // At rest the room behind the corner and icon samples rows 81 and 112. After the slide
    // both have the floor behind them instead. The room's spare byte must make no difference.
    for (uint32_t spare : {0u, 0xff000000u}) {
        Canvas room(columns * 192, floor_colour | spare);
        for (int row : {81, 112}) {
            std::fill_n(room.begin() + row * columns, columns, blade | spare);
        }
        for (bool late_room : {false, true}) {
            const uint32_t ink = late_room ? temporary_blue : blade;
            assets.icons.rgb[1] = ink;
            list[(viewer_shop::list_icon_y + dot) * 256 + viewer_shop::list_icon_x + dot] = ink;
            shop::State state;
            const auto at = [&](int x, int y) {
                return state.canvas[static_cast<size_t>(y * viewer_clan::width + x)];
            };
            state.update(upper.data(), list.data(), room.data(), columns, merchant, assets, nullptr, !late_room);
            CHECK(state.visible && !state.is_room_only && at(icon_x, icon_y) == ink);
            state.update(upper.data(), sliding.data(), room.data(), columns, merchant, assets, nullptr, true);
            CHECK(!state.is_room_only && state.hits.pieces.empty());
            CHECK(at(icon_x, icon_y + rows_down) == ink);
            const int top = shop::card.y + rows_down;
            CHECK(at(shop::card.x + 5, top) == (floor_colour | spare));
            CHECK(at(shop::card.x + 6, top) == rim);
        }
    }
}
int main(){
    test_sliding_icon_matches_the_room();
    test_loaded_visit_asks_at_once();
    test_loaded_state_gets_the_room_without_the_games_list();
    test_closing_part();
    test_only_the_room_is_left();
    test_purchase_card_has_the_whole_row();
    test_other_languages();
    test_money_strip_leaves_numbers_whole();
    using namespace viewer_shop_cards;
    Canvas upper(256*192),lower(256*192,0xa24938),wide(342*192,0x234567);
    std::fill(wide.begin()+80*342,wide.begin()+81*342,0x765432);
    viewer_shop::Tracker merchant;
    viewer_law::Assets assets;
    // No text is derived from a real game. An unused glyph enables the font path.
    assets.font.chars={0x2603};assets.font.width={1};assets.font.image.assign(16,0);
    viewer_shop_list_page::State state;
    auto set=[&](int x,int y,uint32_t v){lower[y*256+x]=v;};
    auto step=[&]{state.update(upper.data(),lower.data(),wide.data(),342,merchant,assets);};
    auto has_source=[&](int x,int y){
        for(const auto& h:state.hits.pieces)
            if(h.source.x==x && h.source.y==y)return true;
        return false;
    };
    // Two columns of stats: ten pixels between a number and the next word, halves unless a word needs more.
    {const auto even=stat_columns(154,72,70),left=stat_columns(154,84,40),right=stat_columns(154,40,90),full=stat_columns(154,80,70);
     CHECK(even.first==72 && even.second==82 && left.first==84 && left.second==94);
     CHECK(right.first==54 && right.second==64 && right.second+90==154);
     CHECK(full.first==80 && full.second==84);} // no room for ten: never touching
    step();CHECK(!state.visible);
    merchant.visit={1,viewer_shop::Mode::buy};step();
    CHECK(state.visible && state.canvas.size()==width*height && state.hits.pieces.empty());
    CHECK(!state.confirm_at(270,200) && state.canvas[width-1]==0x234567);
    CHECK(state.is_room_only); // the list is still below the screen
    CHECK(state.canvas[190*width+270]==0x234567);
    for(int x:{12,245})set(x,120,0xb66141);
    for(int x:{24,60,128})set(x,126,0x4d1c1c);
    step();
    CHECK(moving_list_top(lower.data())==120 && state.canvas[80*width+40]==0x234567);
    CHECK(!state.is_room_only);
    CHECK(state.canvas[190*width+40]!=0x234567 && state.hits.pieces.empty());

    // The list can arrive before the upper ITEM page. Six rows are possible
    // when the description is lower. The last, dimmed Sell-style item counts.
    set(12,24,0xb66141);set(240,24,0xb66141);
    for(int x:{24,60,128})set(x,30,0x4d1c1c);
    // DS columns of the corrected 16:9 picture (Gil strip right of the centre: 200 -> 201 etc.).
    set(201,140,0xcf6d55);set(255,140,0xcf6d55);set(254,141,0x9e3424);
    set(167,145,0xffcf55);set(251,145,0x551400);
    for(int n=0;n<6;++n)set(32,41+n*17,n==5?0x6d6965:0xdfd7cf);
    set(110,41+5*17,0xff7d4d);
    step();
    CHECK(!has_source(13,37) && has_source(13,71) && has_source(13,122) && !state.confirm_at(270,200));
    CHECK(state.canvas[170]==0x765432); // the shop counter remains visible above the card
    merchant.detail_ready=true;step();
    auto stable_border=[&]{CHECK(state.canvas[viewer_shop_list_page::card.y*width+40]==0x91623e);};
    const auto settle=[&]{for(int picture=0;picture<=viewer_pages::Dissolve::pictures;++picture)step();}; // R and B dissolve
    stable_border();
    merchant.item.ability_count=3;merchant.item.stat[viewer_shop::attack]=25;
    merchant.item.effect=1;merchant.item.element=1;
    step();stable_border();
    // The cursor goes on: the memory has the next item already, the screen still the text of this one. The page stays.
    {
        const auto item_before = merchant.item;
        merchant.item.id = 25;
        step();
        const Canvas page_before = state.canvas;
        merchant.item.id = 289;
        merchant.item.stat[viewer_shop::attack] = 99;
        step();
        CHECK(state.canvas == page_before && state.hits.pieces.empty());
        const auto old_pixel = lower[160 * 256 + 60];
        set(60, 160, 0xdfd7cf);
        step();
        CHECK(!state.hits.pieces.empty()); // the page of the next item
        set(60, 160, old_pixel);
        merchant.item = item_before;
        step();
    }
    merchant.item={};step();
    CHECK(state.confirm_at(270,200) && !state.confirm_at(270,194));
    bool verified_touch=false;
    for(const auto& piece:state.hits.pieces)if(piece.source.x==13 && piece.source.y==122){
        const auto p=viewer_clan::touch(state.hits,width,height,piece.x+10,piece.y+8);
        CHECK(p.x==23 && p.y==322);verified_touch=true;
    }
    CHECK(verified_touch);

    // A dimmed panel can lose one anchor without ceasing to own the shop. A
    // held layout cannot initiate an old transaction or use an old slot hit.
    for(int x:{12,245})set(x,120,0);
    Canvas steady=state.canvas;set(12,24,0x472112);step();
    CHECK(state.visible && state.canvas==steady && state.hits.pieces.empty() && !state.confirm_at(270,200));
    set(12,24,0xb66141);step();
    set(0,66,0xe7a655);set(250,66,0xe7a655);set(0,100,0xe7a655);set(250,101,0xae652c);
    set(175,84,0x4d140c);set(167,84,0xffefae);
    step();
    stable_border();
    CHECK(state.confirm_at(270,200) && has_source(157,68) && !has_source(13,122));
    for(const auto& piece:state.hits.pieces)if(piece.source.x==157){
        const auto at=viewer_clan::touch(state.hits,width,height,piece.x+8,piece.y+23);
        CHECK(at.x==165 && at.y==283);
        CHECK(state.canvas[(piece.y+16)*width+piece.x+10]==0xffefae);
    }

    // The source guide lines and button shadows must stay off the card.
    Canvas c(width*height,0xabcdef);Layout hits;
    // Keep real numeral ink and a paper-colour shadow, without the blue outline.
    upper[108*256+29]=0xfbfbeb;upper[108*256+30]=0x002849;
    paper_ap(upper.data(),c,{&assets},96,347,70);
    CHECK(c[70*width+350]==0x492923 && c[71*width+351]==0xb38c5f);
    CHECK(c[70*width+351]==0xabcdef);
    viewer_shop::PageArt digits;
    digits.tiles.resize(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes);
    // Invent two tiny glyphs in the player's small-number slots.
    digits.tiles[(177+3)*32+4]=0x0d;
    digits.tiles[2*32+4]=0xd0;
    Canvas source_numbers(256*192);
    source_numbers[111*256+36]=0xfbfbeb;
    source_numbers[111*256+44]=0xfbfbeb;
    CHECK(ap_value(source_numbers.data(),96,digits)==39);
    source_numbers[112*256+44]=0xfbfbeb;
    CHECK(ap_value(source_numbers.data(),96,digits)==-1);
    // The first/later settled frames share one crop. A closed drawer returns
    // the room to exactly the original overview without modifying the source.
    Canvas scene(width*height);for(int y=0;y<height;++y)std::fill_n(scene.begin()+y*width,width,y+1);
    Canvas framed=scene;frame_room(framed,scene,0);
    CHECK(framed[0]==1+(height-stock_top)/2);
    const Canvas settled=framed;frame_room(framed,scene,6);CHECK(framed==settled);
    framed=scene;frame_room(framed,scene,height-stock_top);CHECK(framed==scene);
    for(int x=0;x<256;++x){set(x,4,0);set(x,category_border,0);for(int y=category_top;y<category_top+category_rows;++y)set(x,y,0x752c24);} // the game's strip: rule, ground, border
    set(136,3,0xf7961c);category(lower.data(),c,hits,20,4);
    CHECK(c[(4+category_shift+4)*width+50]==0xabcdef && c[(4+category_shift+3)*width+156]==0xf7961c); // rule row 4 not copied; sprite row 3
    for(int x=0;x<34;++x)set(x,190,0);
    set(10,181,0xffffef);shoulders(lower.data(),c,hits,8,48);
    CHECK(c[53*width+20]==0xffffef && c[62*width+20]!=0);
    // Two text runs 13 pixels apart must retain the last line and its descender.
    set(8,155,0xdfd7cf);set(8,156,0xdfd7cf);set(8,168,0xdfd7cf);set(8,169,0xdfd7cf);
    auto desc=find_description(lower.data(),140);
    CHECK(desc.count==2 && desc.lines[1].y==167);
    set(13,153,0x9655ff);paper_line(lower.data(),c,desc.lines[0],30,80,true);
    CHECK(c[79*width+39]==0x9655ff);
    // Measured on the DS (22 December): the letters stand on rows 129, 144, 157 and 170 of the lower screen, but the
    // lines begin at 119 (an accent), 134 (a bracket), 149 and 163. On the card they stand 13 rows apart.
    {
        std::vector<uint32_t> page(256*192,0);
        const int from[4]={119,134,149,163},foot[4]={129,144,157,170};
        for(int n=0;n<4;++n){
            for(int y=from[n];y<foot[n];++y)page[size_t(y*256+12)]=0xdfd7cf;
            for(int x=12;x<40;++x)page[size_t(foot[n]*256+x)]=0xdfd7cf;
            for(int y=foot[n]+1;y<foot[n]+3;++y)page[size_t(y*256+20)]=0xdfd7cf; // a g
        }
        const auto d=find_description(page.data(),106);
        CHECK(d.count==4 && d.lift[0]==2 && d.lift[1]==2 && d.lift[2]==0 && d.lift[3]==-1);
        Canvas card(width*height,0xe8cc90);
        for(int n=0;n<4;++n)paper_line(page.data(),card,d.lines[size_t(n)],15,100+13*n,false,false,d.lift[size_t(n)]);
        for(int n=0;n<4;++n)CHECK(card[size_t((109+13*n)*width+15+30)]==0x492923 && card[size_t((108+13*n)*width+15+30)]==0xe8cc90);
        // The last line half below the edge: placed by the line above it, not by the part that shows.
        for(int y=168;y<192;++y)for(int x=0;x<256;++x)page[size_t(y*256+x)]=0;
        const auto cut=find_description(page.data(),106,168,true);
        CHECK(cut.count==4 && cut.lift[3]==-1);
    }

    // Info and Help are substates of the same visit. Help cannot leave the
    // underlying ability list touchable. Stale UI must disappear on exit.
    upper[4*256+60]=0x0082a2;upper[4*256+200]=0x00598a;
    upper[68*256+20]=0x00ebdb;upper[70*256+44]=0x3028aa;
    set(113,82,0x2496a6);set(117,82,0x2496a6);set(113,148,0x2496a6);
    set(209,178,0xffffef);set(210,178,0xffffef);
    settle();stable_border();CHECK(state.visible && has_source(201,176) && !state.confirm_at(270,200));
    set(8,8,0x963c2c);set(245,45,0x963c2c);
    step();CHECK(state.hits.pieces.size()==1 && has_source(6,6));
    set(0,66,0);set(250,66,0);set(0,100,0);set(250,101,0); // the box that asks how many is closed
    // Keep the actual stock face through both empty halves of a shoulder
    // page change. The rising stock must never reuse the Item Info sheet.
    set(8,8,0);set(245,45,0);set(113,82,0);set(113,148,0);
    settle();const Canvas stock_page=state.canvas;
    merchant.stock_info_open=true;
    set(12,24,0);set(240,24,0);set(24,30,0);set(60,30,0);set(128,30,0);
    step();CHECK(state.canvas==stock_page && state.hits.pieces.empty() && !state.confirm_at(270,200));
    set(207,82,0x2496a6);set(211,82,0x2496a6);set(207,148,0x2496a6);
    step();CHECK(state.hits.pieces.empty() && !state.confirm_at(270,200));
    CHECK(state.canvas==stock_page); // the list stays until Item Info can be read
    set(113,82,0x2496a6);set(117,82,0x2496a6);set(113,148,0x2496a6);
    settle();CHECK(has_source(201,176) && state.canvas!=stock_page);
    set(113,82,0);set(113,148,0);step();CHECK(state.hits.pieces.empty());
    set(207,82,0);set(207,148,0);settle();CHECK(state.canvas==stock_page && state.hits.pieces.empty());
    for(int x:{12,245})set(x,76,0xb66141);
    for(int x:{24,60,128})set(x,82,0x4d1c1c);
    step();CHECK(state.canvas==stock_page && !state.confirm_at(270,200));
    merchant.stock_info_open=false;
    step();CHECK(state.canvas!=stock_page && state.hits.pieces.empty()); // actual shop exit still slides
    merchant.visit={};step();CHECK(!state.visible && state.hits.pieces.empty());
    merchant.visit={2,viewer_shop::Mode::sell};merchant.unit_list=true;step();
    CHECK(!state.visible);
    Canvas fading(256*192,0);
    fading[4*256+60]=0x004051;fading[4*256+200]=0x002c45;
    fading[68*256+20]=0x00756d;fading[70*256+44]=0x181455;
    CHECK(viewer_shop::item_top_light(fading.data())>=124 && viewer_shop::item_top_light(fading.data())<=132);
    fading[68*256+20]=0x808080;CHECK(viewer_shop::item_top_light(fading.data())==0);
    std::vector<uint8_t> memory(viewer_shop::ram_size,0);
    const viewer_shop::Ram source{memory.data()};
    auto put=[&](uint32_t address,uint32_t value){
        std::memcpy(memory.data()+address-viewer_shop::ram_base,&value,sizeof(value));
    };
    const uint32_t list=viewer_shop::ram_base+0x2000,widget=list+0x100;
    put(viewer_shop::list_ptr_addr,list);set_open_part_count(put,4);put(0x02130fc8+12,widget);
    put(widget,viewer_shop::list_widget_class);put(list+4,0);
    CHECK(viewer_shop::merchant_visit(source,0,true).list==list);
    // The merchant's list is found wherever it stands in the game's list of open parts.
    move_open_part(put, widget, 3, 9);
    CHECK(viewer_shop::merchant_visit(source, 0, true).list == list);
    set_open_part_count(put,3);CHECK(!viewer_shop::merchant_visit(source,0,true).list);
    set_open_part_count(put,4);put(0x02130fc8+12,widget);put(list+4,2);CHECK(!viewer_shop::merchant_visit(source,0,true).list);
    put(widget,viewer_shop::stock_info_control);CHECK(viewer_parts::has_part(source,viewer_shop::stock_info_control));
    put(0x021310a8,29);CHECK(!viewer_parts::has_part(source,viewer_shop::stock_info_control));
    set_open_part_count(put,4);put(0x02130fc8+12,widget+1);CHECK(!viewer_parts::has_part(source,viewer_shop::stock_info_control));
    {   // Buy quantity: the game's right-aligned TOTAL ends 4 pixels inside the card's inner border (x 206).
        Canvas q(256*192,0x112233),qc(width*height,0x404060);
        for(int y=80;y<91;++y)for(int x=226;x<=235;++x)q[y*256+x]=x%2?0x4d140c:0xffefae;
        viewer_clan::Layout qh;const DrawData d{&assets};
        PurchaseCard{q.data(),q.data(),d}.draw_at(qc,qh,60);
        auto ink_at=[&](int x){for(int y=77;y<91;++y){const uint32_t v=qc[y*width+x];
            if(v==0x4d140c || v==0xffefae)return true;}return false;};
        CHECK(ink_at(quantity_total_right) && ink_at(quantity_total_right-9));
        for(int x=quantity_total_right+1;x<width;++x)CHECK(!ink_at(x));
        // The "=" keeps its distance of 18 columns from the number's left edge, however long the total is.
        for (int x = 0; x < 4; ++x) {
            q[83 * 256 + quantity_equals_x + x] = 0x4d140c;
        }
        for (const int total_ends : {225, 238}) {
            for (int x = 200; x < 240; ++x) {
                q[84 * 256 + x] = x <= total_ends ? 0x4d140c : 0x112233;
            }
            std::fill(qc.begin(), qc.end(), 0x404060);
            PurchaseCard{q.data(), q.data(), d}.draw_at(qc, qh, 60);
            const int equals_row = 60 + 17 + 4;
            for (int x = 127 + 17; x < 160; ++x) {
                const bool is_equals = x >= 145 && x < 149;
                CHECK((qc[equals_row * width + x] == 0x4d140c) == is_equals);
            }
        }
        {   // Category strip: the icons' last game row (19) reaches the card, row 20 (the strip's border) does not.
            auto rules=[](Canvas& f,int border){for(int x=0;x<256;++x){if(border-16>=0)f[(border-16)*256+x]=0;f[border*256+x]=0;}};
            Canvas t(256*192,0x8a4a30),tc(width*height,0x404060);rules(t,20);
            t[19*256+150]=0x1a0800;t[20*256+150]=0x1a0800;t[6*256+150]=0x1a0800;
            t[5*256+12]=0x1a0800;t[4*256+12]=0x1a0800; // the D-pad's top outline (row 5) yes, the black rule (row 4) no
            viewer_clan::Layout th;category(t.data(),tc,th,44,42);
            CHECK(tc[(42-3+19)*width+44+150]==0x1a0800 && tc[(42-3+6)*width+44+150]==0x1a0800);
            CHECK(tc[(42-3+20)*width+44+150]==0x404060);
            CHECK(tc[(42-3+5)*width+44+12]==0x1a0800 && tc[(42-3+4)*width+44+12]==0x404060);
            // Warm scene pixels far apart above the strip are not a selected sprite: nothing of rows 0..4 is copied.
            Canvas w(256*192,0x8a4a30),wc(width*height,0x404060);rules(w,20);w[3*256+130]=0xf78e1c;w[3*256+200]=0xf78e1c;w[3*256+160]=0xffffff;
            viewer_clan::Layout wh;category(w.data(),wc,wh,44,42);
            for(int x=0;x<width;++x)for(int y=0;y<42-3+5;++y)CHECK(wc[y*width+x]==0x404060);
            // The game slides the strip in from above (its border on row 15 here, 20 at rest): its rows are copied where
            // the game has them, clipped to the header bar; the border and the scene below it never are.
            Canvas sl(256*192,0x8a4a30),slc(width*height,0x404060);rules(sl,15);
            for(int y=16;y<192;++y)for(int x=0;x<256;++x)sl[y*256+x]=0x10142c;   // the scene below the sliding strip
            sl[14*256+150]=0x1a0800;sl[1*256+150]=0x1a0800;sl[0*256+150]=0x1a0800;
            viewer_clan::Layout slh;category(sl.data(),slc,slh,44,42);
            CHECK(slc[(42-3+14)*width+44+150]==0x1a0800 && slc[(42-3+1)*width+44+150]==0x1a0800);
            CHECK(slc[(42-3+0)*width+44+150]==0x404060);                                // above the bar: clipped
            for(int y=42-3+15;y<42-3+21;++y)for(int x=44;x<44+256;++x)CHECK(slc[y*width+x]==0x404060); // border, scene
            // A frame without the strip's ground (another screen): nothing of it is copied.
            Canvas g(256*192,0x30a040),gc(width*height,0x404060);viewer_clan::Layout gh;category(g.data(),gc,gh,44,42);
            CHECK(std::all_of(gc.begin(),gc.end(),[](uint32_t v){return v==0x404060;}));
        }
        // A total with no ink leaves the card's TOTAL column empty.
        Canvas e(256*192,0x112233),c2(width*height,0x404060);viewer_clan::Layout h2;
        PurchaseCard{e.data(),e.data(),d}.draw_at(c2,h2,60);
        for(int x=140;x<width;++x)for(int y=77;y<91;++y)CHECK(c2[y*width+x]!=0x4d140c);
    }
    return 0;
}
