// Widescreen battle HUD grouping (runtime/dev_ui_shift.hpp). Card boxes are
// polygon boxes measured with IVALICE_DEV_POLY_DUMP on 961-27 battle-start
// (middle-256 DS px, inclusive), frames 10790 (aiming) and 10815 (aiming, Back).
// Every box here is where the DS draws it: dumps made before Dec 21, 2026 have each
// edge right of the screen centre one pixel too far left, and were corrected.
#include "dev_ui_glide.hpp"
#include "dev_area_map_frame.hpp"
#include "dev_area_map_panel.hpp"
#include "dev_map_dial.hpp"
#include "dev_ui_bar_ends.hpp"
#include "dev_ui_haze.hpp"
#include "dev_ui_layer_beyond.hpp"
#include "dev_ui_roster_pieces.hpp"
#include "dev_ui_shift.hpp"
#include "dev_world_map_scene.hpp"
#include "dev_ui_windows.hpp"
#include "dev_story_edge.hpp"
#include <array>
#include <chrono>
#include <tuple>
#include <utility>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "dev_ui_system.hpp"
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using dev_ui::Card;

static const std::vector<Card> height_card={{-8,2,8,9},{-2,0,25,11},{26,0,45,11},{10,0,19,11},{18,0,27,11},{31,0,40,11},{27,7,30,11}};
static const std::vector<Card> header_bar={{0,12,5,17},{6,12,249,17},{250,12,255,17},{0,18,5,29},{6,18,249,29},{250,18,255,29},
                                           {0,30,5,35},{6,30,249,35},{250,30,255,35}};
static const std::vector<Card> header_text={{114,16,129,31},{119,16,134,31},{123,16,138,31},{127,16,142,31},{132,16,147,31},{136,16,151,31}};
static const std::vector<Card> back_button={{239,2,254,17},{228,2,243,17},{224,0,243,19},{244,0,275,19}};
static const std::vector<Card> nameplate={{-2,92,125,189}};

static void run(const std::vector<std::vector<Card>>& parts,std::vector<Card>& all,dev_ui::Result& r){
    all.clear();for(const auto& p:parts)all.insert(all.end(),p.begin(),p.end());
    dev_ui::plan(all.data(),static_cast<int>(all.size()),43,r);
}

// A window that closes shrinks to nothing, and its last pieces have no height: their last row lies above their first.
// The row below such a piece is its own first row, so the search for a picture's next tile must not find the piece itself.
static void a_piece_without_height_has_no_tile_below_it(){
    std::vector<Card> pieces=header_bar;
    Card shrunk_away{100,20,116,19};
    shrunk_away.texture=0x1cc;
    pieces.push_back(shrunk_away);
    Card twin=shrunk_away; // two of them must not find each other either
    pieces.push_back(twin);
    static dev_ui::Result result;
    dev_ui::plan(pieces.data(),static_cast<int>(pieces.size()),43,result);
    CHECK(result.bar[header_bar.size()]);
    std::puts("dev_ui_shift: a piece without height has no tile below it PASS");
}

// A picture can be drawn twice in the same place. The search for its next tile followed both of every pair, so each row
// doubled the work: these 60 rows would never have ended.
static void a_picture_drawn_twice_is_searched_once(){
    constexpr int rows=60;
    Card behind{0,100,255,170}; // a bar that the picture ends inside of
    behind.texture=0x2e7;
    std::vector<Card> pieces{behind};
    for(int row=0;row<rows;++row){
        Card tile{100,100+row,131,100+row};
        tile.texture=0x1cc;
        pieces.push_back(tile);
        pieces.push_back(tile);
    }
    const auto last_row_below=dev_ui::last_rows_below(pieces.data(),static_cast<int>(pieces.size()));
    CHECK(last_row_below[1]==100+rows-1);
    CHECK(last_row_below[pieces.size()-1]==dev_ui::no_row);
    static dev_ui::Result result;
    dev_ui::plan(pieces.data(),static_cast<int>(pieces.size()),43,result);
    CHECK(result.bar[1]);
    std::puts("dev_ui_shift: a picture drawn twice is searched once PASS");
}

// As many tiles as there is room for, each asked about by several bars. One picture of this took three seconds.
static void a_full_list_of_small_tiles_takes_no_time() {
    constexpr int bar_count = 8, rows = 126;
    std::vector<Card> pieces;
    for (int bar = 0; bar < bar_count; ++bar) {
        Card behind{-20, 5 * bar, 275, 50 + 15 * bar};
        behind.texture = 0x2e7;
        pieces.push_back(behind);
    }
    while (static_cast<int>(pieces.size()) < dev_ui::max_cards) {
        const int row = static_cast<int>(pieces.size()) % rows;
        Card tile{100, row, 131, row};
        tile.texture = 0x1cc;
        pieces.push_back(tile);
    }
    static dev_ui::Result result;
    const auto start = std::chrono::steady_clock::now();
    dev_ui::plan(pieces.data(), static_cast<int>(pieces.size()), 43, result);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(1));
    std::puts("dev_ui_shift: a full list of small tiles takes no time PASS");
}

// The shop's item description stands above the footer "Item Info". A letter that has a letter of the footer exactly below it
// stays in its word; it was once taken for the upper part of that letter and went to the left edge without its neighbours.
static void description_letters_stay_in_their_words(){
    constexpr uint32_t letters=0x300;
    constexpr uint32_t panel=0x1c4;
    constexpr int description_depth=308736;
    constexpr int footer_depth=116224;
    constexpr int panel_depth=321024;
    const auto letter=[](int x,int y,int depth){
        Card card{x,y,x+15,y+15};
        card.texture=letters;
        card.depth=depth;
        return card;
    };
    Card middle{5,117,250,179};
    middle.texture=panel;
    middle.depth=panel_depth;
    std::vector<Card> page={middle};
    for(int x:{30,34,39,43,47})page.push_back(letter(x,159,description_depth));
    const size_t first_footer_letter=page.size();
    for(int x:{2,18,34,38,42,47})page.push_back(letter(x,175,footer_depth));

    dev_ui::Result result;
    dev_ui::plan(page.data(),static_cast<int>(page.size()),43,result);
    for(size_t i=0;i<first_footer_letter;++i)CHECK(result.dx[i]==0);
    for(size_t i=first_footer_letter;i<page.size();++i)CHECK(result.dx[i]==-43);
    std::puts("dev_ui_shift: a description's letters stay in their words PASS");
}

// The description of a place on the big world map: its panel is no card, and the last letter's tile passes the DS edge.
static void a_line_of_text_as_wide_as_the_screen_stays() {
    const auto line_ending_at = [](int last_letter, int first_letter) {
        std::vector<Card> line;
        for (int x = first_letter; x <= last_letter; x += 5) {
            Card card{x, 171, x + 15, 186};
            card.texture = 0x430b;
            line.push_back(card);
        }
        return line;
    };
    dev_ui::Result result;

    std::vector<Card> line = line_ending_at(243, 8);
    dev_ui::plan(line.data(), static_cast<int>(line.size()), 43, result);
    for (size_t i = 0; i < line.size(); ++i) {
        CHECK(result.dx[i] == 0);
    }

    std::vector<Card> label = line_ending_at(243, 213); // a short one at the edge still goes there
    dev_ui::plan(label.data(), static_cast<int>(label.size()), 43, result);
    CHECK(result.dx[0] == 43);

    std::vector<Card> stripe = {{0, 95, 197, 95}}; // one row high: a small area, but no letters
    stripe[0].texture = 0x1c8;
    dev_ui::plan(stripe.data(), 1, 43, result);
    CHECK(result.dx[0] == -43);
    std::puts("dev_ui_shift: a line of text as wide as the screen stays PASS");
}

// Before a battle a box opens under the law's banner while the banner is still on its way. The box's new top edge
// covers the banner's last row, but it belongs to the box.
static void a_box_that_opens_stays_in_one_piece() {
    constexpr uint32_t banner_picture = 0x2247;
    constexpr uint32_t box_picture = 0x4329;
    constexpr int banner_shift = 27;
    const auto card = [](int left, int top, int right, int bottom, uint32_t picture, int depth) {
        Card made{left, top, right, bottom};
        made.texture = picture;
        made.depth = depth;
        return made;
    };
    // The game draws a box in nine pieces: its corners, its edges and the middle.
    const auto page_with_box = [&](int left, int top, int right, int bottom, int corner) {
        std::vector<Card> page = {card(28, 64, 165, 127, banner_picture, 65024)};
        const int columns[] = {left, left + corner, right + 1 - corner, right + 1};
        const int rows[] = {top, top + corner, bottom + 1 - corner, bottom + 1};
        for (int y = 0; y < 3; ++y) {
            for (int x = 0; x < 3; ++x) {
                page.push_back(card(columns[x], rows[y], columns[x + 1] - 1, rows[y + 1] - 1, box_picture, 5632));
            }
        }
        return page;
    };

    dev_ui::LastPicture memory;
    memory.cards[0] = {28, 64, 165, 127, banner_picture, banner_shift, 0, 0};
    memory.count = 1;
    for (const Card& piece : page_with_box(107, 132, 146, 141, 1)) {
        if (piece.texture == box_picture) {
            memory.cards[static_cast<size_t>(memory.count++)] = {piece.x0, piece.y0, piece.x1, piece.y1, piece.texture, 0, 0, 0};
        }
    }

    const std::vector<Card> page = page_with_box(87, 127, 166, 146, 2);
    dev_ui::Result result{}; // one group, and all of it goes to its DS place
    dev_ui::glide(page.data(), static_cast<int>(page.size()), result, memory);
    CHECK(result.dx[0] == banner_shift - dev_ui::ease_step);
    for (size_t i = 1; i < page.size(); ++i) {
        CHECK(result.dx[i] == 0);
    }
    std::puts("dev_ui_shift: a box that opens stays in one piece PASS");
}

// A window that has waited long enough leaves its old place as a whole. Letter by letter, each one that let go was called back
// by a neighbour that still waited, and some letters of a page never left (they came one after the other).
static void a_waiting_window_leaves_as_a_whole(){
    constexpr uint32_t panel=0x1c4;
    constexpr uint32_t letters=0x300;
    constexpr int old_place=43;
    const auto piece=[](int x0,int y0,int x1,int y1,uint32_t picture){
        Card card{x0,y0,x1,y1};
        card.texture=picture;
        return card;
    };
    const auto show=[](const std::vector<Card>& page,int planned,dev_ui::LastPicture& memory,dev_ui::Result& result){
        for(size_t i=0;i<page.size();++i){
            result.group[i]=0;
            result.bar[i]=false;
            result.dx[i]=planned;
        }
        dev_ui::glide(page.data(),static_cast<int>(page.size()),result,memory);
    };
    dev_ui::LastPicture memory;
    dev_ui::Result result{};
    std::vector<Card> page={piece(60,40,200,130,panel)};
    show(page,old_place,memory,result);
    // The text is written while the window already waits, so every letter has waited for another time.
    for(int frame=0;frame<dev_ui::patient_pictures+6;++frame){
        if(frame<6)page.push_back(piece(70+6*frame,50,85+6*frame,65,letters));
        show(page,0,memory,result);
        for(size_t i=1;i<page.size();++i)CHECK(result.dx[i]==result.dx[0]);
    }
    CHECK(result.dx[0]==0);
    std::puts("dev_ui_shift: a waiting window leaves as a whole PASS");
}

// The map's Main Menu opening and closing (story file 1, polygon and RAM dumps of frames 1827-1840 and
// 1904-1906): the list entry holds the final box, 172,4 80x65, while nine tiles grow from its centre.
static void main_menu(){
    std::vector<uint8_t> ram(0x400000);
    auto put=[&](uint32_t a,uint32_t v){for(int i=0;i<4;++i)ram[a-0x02000000u+static_cast<uint32_t>(i)]=static_cast<uint8_t>(v>>(8*i));};
    const uint32_t manager=0x021d6920,a=0x021e94e8,b=0x021e9888,m=0x021d9580;
    dev_ui::Window w[dev_ui::max_windows];
    CHECK(dev_ui::read_windows(nullptr,w)==0 && dev_ui::read_windows(ram.data(),w)==0);
    put(dev_ui::window_list,manager);put(manager,a);put(a+4,b);put(b,a);put(b+4,m);put(m,b);
    put(a+0x10,44|8<<16);put(b+0x10,40|161<<16);put(m+0x10,172|4<<16);put(m+0x14,80|65<<16);put(m+0x270,6);
    CHECK(dev_ui::read_windows(ram.data(),w)==1 && w[0].x==172 && w[0].y==4 && w[0].w==80 && w[0].h==65);
    struct Step {int x0,y0,x1,y1,corner;};
    for(const Step& s:{Step{197,24,225,46,2},Step{182,12,240,58,4},Step{172,4,251,68,6},Step{194,22,226,48,2},Step{209,34,212,36,1}}){
        std::vector<Card> c;
        const int xs[4]={s.x0,s.x0+s.corner,s.x1+1-s.corner,s.x1+1},ys[4]={s.y0,s.y0+s.corner,s.y1+1-s.corner,s.y1+1};
        for(int j=0;j<3;++j)for(int i=0;i<3;++i)c.push_back({xs[i],ys[j],xs[i+1]-1,ys[j+1]-1,false,0x51});
        c.push_back({110,115,120,125,false,0x77}); // another card
        dev_ui::Result r;dev_ui::plan(c.data(),10,43,r);
        for(int k=0;k<9;++k)CHECK(r.dx[static_cast<size_t>(k)]==0); // the edge rule alone: one side width too far in
        dev_ui::place_windows(c.data(),10,43,r,w,1);
        for(int k=0;k<9;++k)CHECK(r.dx[static_cast<size_t>(k)]==43);
        CHECK(r.dx[9]==0);
    }
    // The System menu (180,4 72x56; French 174,4 78x56) stays in the centre: our own card stands there and reads
    // it on its DS columns. Its window names it by its three commands, in every language.
    for(int width:{72,78}){
        put(m+0x10,static_cast<uint32_t>(252-width)|4<<16);put(m+0x14,static_cast<uint32_t>(width)|56<<16);
        put(m+0x68c,0x0303);put(m+0x69c,0x23462345);put(m+0x6a0,0x2348);
        const int listed=dev_ui::read_windows(ram.data(),w);
        const Card box[]={{252-width,4,251,59,false,0x51}};
        dev_ui::Result r;dev_ui::plan(box,1,43,r);
        CHECK(r.dx[0]==0);
        dev_ui::place_windows(box,1,43,r,w,listed);
        CHECK(r.dx[0]==0);
        // Open, with the letter cells of its longest word: one reaches the DS edge (French "Sauvegarder").
        const Card open[]={{252-width,4,251,59,false,0x51},{238,11,253,26,false,0x99}};
        dev_ui::plan(open,2,43,r);CHECK(r.dx[0]==43 && r.dx[1]==43); // the edge rule alone
        dev_ui::place_windows(open,2,43,r,w,listed);CHECK(r.dx[0]==0 && r.dx[1]==0);
        // Growing, and another card at the edge below it: only the window stays.
        const Card grow[]={{252-width+20,19,251-20,44,false,0x51},{240,150,255,165,false,0x77}};
        dev_ui::plan(grow,2,43,r);dev_ui::place_windows(grow,2,43,r,w,listed);CHECK(r.dx[0]==0 && r.dx[1]==43);
        put(m+0x69c,0x10000);put(m+0x6a0,2);
        CHECK(dev_ui::read_windows(ram.data(),w)==1); // any other list is an ordinary window
    }
    put(m+0x10,172|4<<16);put(m+0x14,80|65<<16);put(m+0x68c,0);put(m+0x69c,0);put(m+0x6a0,0);
    // A question in the middle stays; a card beside or larger than the window is not the window.
    const dev_ui::Window ask[]={{51,64,153,56}};
    CHECK(dev_ui::window_side({100,80,151,100},ask,1)==0 && dev_ui::window_side({172,20,191,40},w,1)==0 &&
          dev_ui::window_side({161,0,255,80},w,1)==0);
    const dev_ui::Window left[]={{5,4,80,65}},full[]={{4,150,248,38}};
    CHECK(dev_ui::window_side({30,24,58,46},left,1)==-1 && dev_ui::window_side({100,160,155,178},full,1)==0);
    // A window whose open box ends at the DS edge has the same shift at every size on the way there and back.
    const dev_ui::Window bubble[]={{134,18,122,64}};
    for(int grow=0;grow<=60;++grow){
        const Card box{194-grow,49-std::min(grow,31),195+grow,50+std::min(grow,31)};
        dev_ui::Result r;dev_ui::plan(&box,1,43,r);dev_ui::place_windows(&box,1,43,r,bubble,1);
        CHECK(r.dx[0]==43);
    }
    {   // Open, with a picture past the DS edge: the same place.
        const Card open[]={{134,18,255,81},{231,20,256,60}};
        dev_ui::Result r;dev_ui::plan(open,2,43,r);dev_ui::place_windows(open,2,43,r,bubble,1);CHECK(r.dx[0]==43 && r.dx[1]==43);
    }
    put(b,m);CHECK(dev_ui::read_windows(ram.data(),w)==0); // a broken list is not used
    std::puts("dev_ui_shift: an opening window grows at its own edge PASS");
}

// The description's panel of the Shop comes up behind "Back" and reaches below the screen. The button belongs to the
// right edge from its first picture on, and the panel's end does not follow it.
static void back_stands_at_the_edge_before_the_panel_is_up() {
    constexpr uint32_t panel_picture = 0x21c5;
    constexpr uint32_t button_picture = 0x61bb;
    constexpr uint32_t arrow_picture = 0x61bf;
    constexpr int side_width = 43;
    const auto card = [](int left, int top, int right, int bottom, uint32_t picture, int depth) {
        Card made{left, top, right, bottom};
        made.texture = picture;
        made.depth = depth;
        return made;
    };
    struct Moment {
        int panel_top;
        int button_left;
    };
    static dev_ui::Result result;
    for (const Moment moment : {Moment{182, 242}, Moment{174, 229}, Moment{165, 224}, Moment{152, 224}}) {
        const int left = moment.button_left;
        std::vector<Card> page = {
            card(5, moment.panel_top, 250, 191, panel_picture, 306688),
            card(251, moment.panel_top, 252, 191, panel_picture, 308736),
        };
        page[0].see_through = page[1].see_through = true;
        const size_t first_of_button = page.size();
        page.push_back(card(left, 173, left + 19, 191, button_picture, 280064));
        page.push_back(card(left + 20, 173, left + 51, 191, button_picture, 275968));
        page.push_back(card(left + 15, 175, left + 30, 190, arrow_picture, 273920));
        page.push_back(card(left, 173, left - 1, 191, button_picture, 280064)); // without any width: no endless search
        dev_ui::plan(page.data(), static_cast<int>(page.size()), side_width, result);
        CHECK(result.bar[0] && result.dx[0] == 0 && result.follow[0] == 0);
        for (size_t k = first_of_button; k < page.size(); ++k) {
            CHECK(!result.bar[k] && result.dx[k] == side_width);
        }
    }
    std::puts("dev_ui_shift: Back stands at the edge before the panel is up PASS");
}

// Sell Loot: the strip with the Gil under the list is 12 columns longer than the DS screen, which cuts it. The page
// ends at column 252 and stays, so the strip ends where the DS screen ends.
static void strip_on_a_page_ends_with_the_ds_screen() {
    const dev_ui::Card panel{4, 28, 252, 131, false, 0x10};
    const dev_ui::Card gil{164, 119, 267, 130, false, 0x20};
    dev_ui::Result result;
    const auto columns = [&](const dev_ui::Card& page, const dev_ui::Card& strip, bool at_right) {
        const std::array<dev_ui::Card, 2> cards{page, strip};
        dev_ui::plan(cards.data(), 2, 43, result);
        const auto strips = dev_ui::find_strips_past_page(cards.data(), 2, result);
        return dev_ui::columns_past_page(cards.data(), 2, result, strips, 1, at_right);
    };
    CHECK(columns(panel, gil, true) == 12 && columns(panel, gil, false) == 0);
    CHECK(columns(panel, {-12, 119, 91, 130, false, 0x20}, false) == 12);
    CHECK(columns(panel, {164, 119, 255, 130, false, 0x20}, true) == 0); // ends with the screen
    CHECK(columns(panel, {238, 28, 256, 41, false, 0x20}, true) == 0);   // the rim of a drawn piece
    CHECK(columns({4, 28, 282, 131, false, 0x10}, gil, true) == 0);      // the page runs past the edge itself
    // It slides in from the right. The word on it is cut with it. One still outside is beyond the wide picture,
    // or not drawn while it glides.
    const std::array<dev_ui::Card, 4> sliding{panel, dev_ui::Card{200, 119, 303, 130, false, 0x20},
                                              dev_ui::Card{248, 121, 257, 128, false, 0x30},
                                              dev_ui::Card{275, 120, 298, 130, false, 0x40}};
    dev_ui::plan(sliding.data(), 4, 43, result);
    const auto strips = dev_ui::find_strips_past_page(sliding.data(), 4, result);
    const auto cut = [&](int index) {
        return dev_ui::columns_past_page(sliding.data(), 4, result, strips, index, true);
    };
    CHECK(cut(0) == 0 && cut(1) == 48 && cut(2) == 2);
    CHECK(result.dx[3] == 43 && cut(3) == 0);
    result.dx = {0, -8, -8, -8}; // on the way
    result.bar[1] = false;
    CHECK(cut(1) == 40 && cut(2) == 0 && cut(3) == 24);
    // On Back the lower panel has already left. The sliding strip still belongs to the list's bottom rim.
    const auto exiting = [](int left, int right, int rim_top, bool same_group) {
        const std::array<Card, 2> pieces{Card{13, rim_top, 242, rim_top + 9}, Card{left, 119, right, 130}};
        dev_ui::Result plan;
        plan.group[1] = same_group ? 0 : 1;
        const auto strips = dev_ui::find_strips_past_page(pieces.data(), 2, plan);
        return dev_ui::columns_past_page(pieces.data(), 2, plan, strips, 1, true);
    };
    CHECK(exiting(174, 277, 119, true) == 22);
    CHECK(exiting(202, 298, 124, true) == 43);
    CHECK(exiting(244, 298, 131, true) == 43);
    CHECK(exiting(202, 298, 124, false) == 0);
    CHECK(exiting(202, 298, 160, true) == 0);
    // The Gil in the corner of the Pub is on no page. It moves to the edge and stays whole.
    const std::array<dev_ui::Card, 1> corner{dev_ui::Card{164, 179, 267, 190, false, 0x20}};
    dev_ui::plan(corner.data(), 1, 43, result);
    CHECK(result.dx[0] == 43 && !dev_ui::find_strips_past_page(corner.data(), 1, result).past_right[0]);
}

// The banner of an objective is drawn in three pieces and runs past the right edge of the DS screen. The round icon at
// its left end pulses, and so does the tall one of "Forbidden". Both grow past the left edge and have to stay whole.
static void icon_at_the_end_of_a_banner_stays_whole() {
    const auto cut = [](int x0, int y0, int x1, int y1, bool is_mirrored) {
        std::array<dev_ui::Card, 4> cards{
            dev_ui::Card{44, 64, 283, 127, false, 0xfe2247, true}, dev_ui::Card{-4, 64, 27, 127, false, 0xfe2247, true},
            dev_ui::Card{28, 64, 43, 127, false, 0xfe2247, true}, dev_ui::Card{x0, y0, x1, y1, false, 0xee2247, true}};
        for (dev_ui::Card& card : cards) {
            if (is_mirrored) {
                card.x0 = 255 - std::exchange(card.x1, 255 - card.x0);
            }
        }
        dev_ui::Result result;
        dev_ui::plan(cards.data(), 4, 43, result);
        CHECK(result.bar[3] && result.dx[3] == 0);
        const auto strips = dev_ui::find_strips_past_page(cards.data(), 4, result);
        return dev_ui::columns_past_page(cards.data(), 4, result, strips, 3, is_mirrored);
    };
    for (const bool is_mirrored : {false, true}) {
        CHECK(cut(-3, 62, 44, 109, is_mirrored) == 0);
        CHECK(cut(-9, 56, 49, 114, is_mirrored) == 0);
        CHECK(cut(-6, 33, 46, 137, is_mirrored) == 0);
        CHECK(cut(-11, 23, 51, 147, is_mirrored) == 0);
    }
}

// Current Quests comes in (polygon dumps of 9117 to 9125): the page's panel, 132 rows high, rises behind Sort on the left
// and Back on the right, which slide in from the sides at the same time. It never takes a footer into its group.
static void page_panel_and_footers(){
    const auto page=[](int top,int sort,int back,int rows=132){
        const uint32_t frame=0xc1e1,strip=0xd1ed,pill=0xd1bb;std::vector<Card> v;
        const auto add=[&](int x0,int y0,int x1,int y1,uint32_t tex,int z){
            if(y0>191)return;Card c{x0,y0,x1,std::min(y1,191)};c.texture=tex|uint32_t(z>>8)<<16;c.depth=z;v.push_back(c);};
        const int in=top+10,low=top+rows-10,end=top+rows-1; // the panel: nine pieces
        add(1,top,10,in-1,frame,507392);add(244,top,253,in-1,frame,503296);add(11,top,243,in-1,frame,495104);
        add(1,low,10,end,frame,501248);add(244,low,253,end,frame,497152);add(11,low,243,end,frame,491008);
        add(1,in,10,low-1,frame,488960);add(244,in,253,low-1,frame,484864);add(11,in,243,low-1,frame,480768);
        for(const auto& s:{std::array<int,3>{4,top+3,250},{6,top+17,236}}){ // its heading and the chosen line
            add(s[0],s[1],s[0]+3,s[1]+15,strip,433664);add(s[0]+4,s[1],s[2]-5,s[1]+15,strip,429568);add(s[2]-4,s[1],s[2],s[1]+15,strip,427520);}
        add(209,top+15,224,top+30,strip,394752);
        const size_t first=v.size();
        add(sort+91,177,sort+98,190,pill,382464);add(sort-37,177,sort+90,190,pill,378368);add(sort+8,176,sort+23,191,0xd301,374272); // Sort
        const size_t second=v.size();
        add(back,173,back+19,191,pill,364032);add(back+20,173,back+51,191,pill,359936);add(back+4,175,back+19,190,0xb18b,349696); // Back
        return std::tuple(v,first,second);};
    static dev_ui::Result r;
    const auto check=[&](const auto& p,bool apart){
        const auto& [v,first,second]=p;dev_ui::plan(v.data(),int(v.size()),43,r);
        for(size_t k=0;k<v.size();++k)CHECK(r.bar[k] || r.dx[k]==(!apart || k<first?0:k<second?-43:43));};
    for(const auto& p:{std::array<int,3>{188,-6,265},{157,-6,265},{127,-6,250},{100,0,245},{75,0,241},{55,0,228},{41,5,223},{32,5,223},{28,5,223},
                       {60,5,223},{90,3,226},{140,-3,240},{180,-6,250}})check(page(p[0],p[1],p[2]),true);
    check(page(30,5,223,160),false); // as high as this it is a page of its own that fills the screen: one group, as before
    // Rumors (dump 9300): header and text panel cut from one picture, the header nearer than Back. Back goes to the edge alone.
    {
        const uint32_t frame=0xc1e1,pill=0xd1bb;std::vector<Card> v;
        const auto add=[&](int x0,int y0,int x1,int y1,uint32_t tex,int z){Card c{x0,y0,x1,y1};c.texture=tex|uint32_t(z>>8)<<16;c.depth=z;v.push_back(c);};
        add(7,7,248,12,0x01e1,443904);add(10,3,89,18,0xd1fd,437760); // the header's band and tab
        int z=531968;for(const auto& y:{std::pair(31,40),{165,174},{41,164}}){add(4,y.first,13,y.second,frame,z);add(242,y.first,251,y.second,frame,z-2048);add(14,y.first,241,y.second,frame,z-6144);z-=12288-(z==531968?6144:0);}
        z=472576;for(int row=2;row<32;row+=10){add(4,row,13,row+9,frame,z);add(14,row,241,row+9,frame,z-4096);add(242,row,251,row+9,frame,z-6144);z-=10240;}
        const size_t back=v.size();
        add(224,173,243,191,pill,466432);add(244,173,275,191,pill,462336);add(239,175,254,190,0xd1bf,460288);add(228,175,243,190,0xd18b,452096);
        dev_ui::plan(v.data(),int(v.size()),43,r);
        for(size_t k=0;k<v.size();++k)CHECK(r.dx[k]==(k<back?0:43));
    }
    std::puts("dev_ui_shift: a page's panel passes behind its footers PASS");
}
int main(){
    strip_on_a_page_ends_with_the_ds_screen();
    icon_at_the_end_of_a_banner_stays_whole();
    description_letters_stay_in_their_words();
    a_piece_without_height_has_no_tile_below_it();
    a_picture_drawn_twice_is_searched_once();
    a_full_list_of_small_tiles_takes_no_time();
    a_line_of_text_as_wide_as_the_screen_stays();
    a_box_that_opens_stays_in_one_piece();
    a_waiting_window_leaves_as_a_whole();
    page_panel_and_footers();
    back_stands_at_the_edge_before_the_panel_is_up();
    main_menu();
    // An isolated speech box enters over black before the 3D shift is ready.
    // Exercise both tracks, both sides, and the final one-column tip.
    for(int dir:{-1,1})for(unsigned y:{22u,132u}){
        std::vector<uint32_t> native(256*192),wide(342*192);
        CHECK(story_edge::side(native.data(),256)==0);
        for(unsigned span:{1u,24u,25u,35u,36u,96u,144u}){
            for(unsigned x=0;x<span;++x){
                const unsigned rim=span-x<24?(24-(span-x))/2:0;
                for(unsigned row=y+rim;row<y+56-rim;++row)
                    native[row*256+(dir<0?x:255-x)]=0x4793cc;
            }
            CHECK(story_edge::side(native.data(),256)==dir);
            story_edge::place(wide.data(),342,native.data(),dir);
            CHECK(story_edge::side(wide.data(),342)==dir);
            CHECK(wide[(y+28)*342+(dir<0?span-1:342-span)]==0x4793cc);
            CHECK(wide[(y+28)*342+(dir<0?span:341-span)]==0);
        }
        // The moved group lands the side width further out, a blank outer column included.
        const unsigned edge=dir<0?0:255,outer=dir<0?0:341,next=dir<0?1:340;
        for(unsigned row=0;row<192;++row)native[row*256+edge]=0xff000000;
        CHECK(story_edge::side(native.data(),256)==dir);
        story_edge::place(wide.data(),342,native.data(),dir);
        CHECK((wide[(y+28)*342+outer]&0xffffffu)==0 && wide[(y+28)*342+next]==0x4793cc);
        native[(y-3)*256+edge]=0x004433;
        story_edge::place(wide.data(),342,native.data(),dir);
        CHECK(wide[(y-3)*342+outer]==0x004433);
        CHECK((wide[(y+28)*342+outer]&0xffffffu)==0);
        native[81*256+125]=0x464646; // unrelated visible content
        CHECK(story_edge::side(native.data(),256)==0);
    }
    std::vector<Card> shown_cards;dev_ui::Result planned;
    // Commands (no header): the height card moves left as before.
    run({height_card,nameplate},shown_cards,planned);
    for(size_t k=0;k<shown_cards.size();++k)CHECK(planned.dx[k]==-43 && !planned.bar[k]);
    // Aiming with the Attack header (frame 10790): height still moves left with
    // the turn queue; the bar and its text stay where the game draws them.
    run({height_card,header_bar,header_text,nameplate},shown_cards,planned);
    size_t next_card=0;
    for(size_t i=0;i<height_card.size();++i,++next_card)CHECK(planned.dx[next_card]==-43 && !planned.bar[next_card]);
    for(size_t i=0;i<header_bar.size();++i,++next_card)CHECK(planned.dx[next_card]==0 && planned.bar[next_card]);
    for(size_t i=0;i<header_text.size();++i,++next_card)CHECK(planned.dx[next_card]==0 && planned.bar[next_card]);
    CHECK(planned.dx[next_card]==-43);
    // Frame 10815: Back appears at the upper right over the bar's end: it moves
    // right (to the widened edge, clear of the helm); the bar still stays.
    run({height_card,header_bar,header_text,back_button},shown_cards,planned);
    next_card=0;
    for(size_t i=0;i<height_card.size();++i,++next_card)CHECK(planned.dx[next_card]==-43);
    for(size_t i=0;i<header_bar.size()+header_text.size();++i,++next_card)CHECK(planned.dx[next_card]==0);
    for(size_t i=0;i<back_button.size();++i,++next_card)CHECK(planned.dx[next_card]==43 && !planned.bar[next_card]);
    const int card_count=static_cast<int>(shown_cards.size());
    const Card g=dev_ui::group_box(shown_cards.data(),card_count,planned,planned.group[next_card-1]);
    CHECK(g.x0==224 && g.y0==0 && g.x1==275 && g.y1==19);
    // A full-screen fade still keeps everything in place.
    run({{{0,0,255,191}},height_card,back_button},shown_cards,planned);
    for(size_t i=0;i<shown_cards.size();++i)CHECK(planned.dx[i]==0);
    // Pearls Move, 961-72 dump frame 10719: the tile pointer (12x23) overlaps the
    // height readout; it must stay over its tile while the readout moves left.
    // Frame 10767: pointer clear of the readout, also stays.
    {
        Card pointer{31,1,42,23};pointer.pointer=true;
        run({height_card,{pointer}},shown_cards,planned);
        for(size_t i=0;i<height_card.size();++i)CHECK(planned.dx[i]==-43);
        CHECK(planned.dx[height_card.size()]==0 && !planned.bar[height_card.size()]);
        Card lower{42,15,53,37};lower.pointer=true;
        run({height_card,{lower}},shown_cards,planned);
        CHECK(planned.dx[height_card.size()]==0);
        // Unmarked, the same box is glued to the readout (the 961-60 defect).
        run({height_card,{{31,1,42,23}}},shown_cards,planned);
        CHECK(planned.dx[height_card.size()]==-43);
        // A pointer at the left edge alone still stays (it belongs to its tile).
        Card edge{0,100,11,122};edge.pointer=true;
        run({{edge}},shown_cards,planned);
        CHECK(planned.dx[0]==0);
    }
    // Bar ends (ws6): Larva Den objective banner middle slice x 44..282 (8787).
    CHECK(dev_ui::bar_end_right(283,43)==298);   // overshoot 27 -> at the 16:9 edge
    CHECK(dev_ui::bar_end_right(254,43)==254);   // Attack header ends inside: unchanged
    CHECK(dev_ui::bar_end_right(255,43)==255);
    CHECK(dev_ui::bar_end_right(256,43)==257);   // continuous while a banner slides
    CHECK(dev_ui::bar_end_right(270,43)==285);
    CHECK(dev_ui::bar_end_right(298,43)==298);   // already at/past the widened edge (Commence)
    CHECK(dev_ui::bar_end_right(320,43)==320);
    CHECK(dev_ui::bar_end_left(0,43)==0 && dev_ui::bar_end_left(-10,43)==-20 && dev_ui::bar_end_left(-43,43)==-43);
    for(int x=256;x<298;++x)CHECK(dev_ui::bar_end_right(x+1,43)>=dev_ui::bar_end_right(x,43)); // never jumps back
    {   // The COMPLETE! band: flat stripes from the left DS edge, letters, a slanted end in the last columns.
        std::array<uint8_t,256*32> px{};
        const auto draw=[&]{for(int y=0;y<32;++y)for(int x=0;x<256;++x){
            uint8_t v=static_cast<uint8_t>(0xe1+y/11);                     // three stripes, opaque
            if(x>=60 && x<190 && y>6 && y<26 && (x*7+y*3)%11<6)v=0xe9;      // letters
            if(y>10 && x>=256-(y-10))v=0;                                  // the slant: see-through
            px[static_cast<size_t>(y*256+x)]=v;}};
        draw();
        const int split=dev_ui::find_flat_column(px.data(),256,256,32,5);
        CHECK(split>200 && split<225);
        const auto p=dev_ui::band_pieces(split,256,43);
        CHECK(p[0].x0==0 && p[0].x1==split && p[0].texture_right==split*16);           // the letters stay
        CHECK(p[1].x0==-43 && p[1].x1==0 && p[2].x0==split && p[2].x1==split+43 && p[3].x0==split+43 && p[3].x1==299); // no gap
        CHECK(p[3].texture_right-p[3].texture_left==(p[3].x1-p[3].x0)*16 && p[2].texture_left==p[2].texture_right && p[1].texture_left==p[1].texture_right); // the slant at its own size
        for(int y=0;y<32;++y)px[static_cast<size_t>(y*256+3)]=0;CHECK(!dev_ui::find_flat_column(px.data(),256,256,32,5)); // begins inside the screen
        draw();for(int y=0;y<32;++y)for(int x=128;x<256;++x)px[static_cast<size_t>(y*256+x)]=static_cast<uint8_t>(0xe0+(x&7));
        CHECK(!dev_ui::find_flat_column(px.data(),256,256,32,5));                  // no flat part to draw out
        px.fill(0);CHECK(!dev_ui::find_flat_column(px.data(),256,256,32,5));       // nothing drawn
    }
    {   // The GAME OVER band, a few px past both edges: from edge to edge in 16:9.
        const auto same=[](const dev_ui::Card& c,int l,int r){return dev_ui::bar_left(c,43)==l && dev_ui::bar_right(c,43)==r;};
        CHECK(same({-8,78,262,109},-43,298) && same({-8,78,263,109},-43,298));
        CHECK(same({-60,92,320,94},-60,320));                     // its first thin line, already past the 16:9 edges
        CHECK(same({6,8,249,20},6,249) && same({0,8,255,20},0,255)); // bars that end inside, or on, the DS edges
        CHECK(same({44,60,283,100},44,298));                      // the objective banner: past one edge only, as before
        CHECK(same({-8,0,262,191},-16,269));                      // a tall sheet is no such band
        CHECK(same({-1,6,258,7},-2,261) && same({-1,8,258,20},-2,261) && same({-2,3,257,4},-4,259)); // the Pub's tab bar, 260 long
        int l=0,r=255;                                            // growing sideways: outwards in every step
        for(int k=1;k<=60;++k){const dev_ui::Card c{-k,78,255+k,109};const int a=dev_ui::bar_left(c,43),b=dev_ui::bar_right(c,43);
            CHECK(a<=l && b>=r && l-a<=15 && b-r<=15);l=a;r=b;}
        CHECK(l==-60 && r==315);
        r=-1000;                                                  // sliding in from the left, 271 px long (dump 13010-13060)
        for(int x0=-120;x0<=-8;++x0){const dev_ui::Card c{std::max(x0,-43),94,x0+270,96};
            const int a=dev_ui::bar_left(c,43),b=dev_ui::bar_right(c,43);
            CHECK(a==-43 && b>=r && (r==-1000 || b-r<=9));r=b;}   // the left end stays at the edge, the right one never steps back
        CHECK(r==298 && same({-21,94,249,96},-43,249));
        l=0;                                                      // growing to the right only: the left end follows without a jump
        for(int x1=190;x1<=262;++x1){const int a=dev_ui::bar_left({-8,94,x1,96},43);CHECK(a<=-16 && (x1==190 || (a<=l && l-a<=8)));l=a;}
        CHECK(l==-43);
    }
    // Wood Village tavern dialogue (961-81 dump, frame 2299): a 219 px box touching
    // only the right edge plus portrait pieces above and inside its rows: the whole
    // dialogue moves right together (no piece left behind).
    {
        const std::vector<Card> dialogue={{36,18,255,81},{224,0,255,19},{216,0,223,19},{224,20,255,51},{208,20,223,51},
                                          {192,36,207,51},{224,52,255,67},{192,52,223,67},{176,60,191,75},{192,68,223,75},{224,68,255,75}};
        run({dialogue},shown_cards,planned);
        // It ends at 255: flush with the widened edge.
        for(size_t i=0;i<shown_cards.size();++i)CHECK(planned.dx[i]==43 && !planned.bar[i]);
        CHECK(!dev_ui::is_bar_middle({36,18,255,81}) && dev_ui::is_bar_middle({6,12,249,17}) && dev_ui::is_bar_middle({44,64,283,127}) && dev_ui::is_bar_middle({-43,88,298,95}));
    }
    // Story speech bubble at the right edge (route 35 dump, frames 25020 and 25021): the box
    // 134..255 rests in place, then its text appears. The last letter's 16 px cell runs to
    // 258, past the box. The bubble must not step sideways when the letters come and go.
    {
        const std::vector<Card> empty={{134,18,255,81}};
        const std::vector<Card> text={{134,18,255,81},{232,41,247,56},{238,41,253,56},{243,41,258,56},{226,25,241,40}};
        run({empty},shown_cards,planned);
        CHECK(planned.dx[0]==43);
        run({text},shown_cards,planned);
        for(size_t i=0;i<shown_cards.size();++i)CHECK(planned.dx[i]==43 && !planned.bar[i]);
        // Still sliding in.
        const std::vector<Card> sliding={{139,18,260,81}};
        run({sliding},shown_cards,planned);
        CHECK(planned.dx[0]==43);
        // A picture running past the box changes nothing.
        const std::vector<Card> picture={{134,18,255,81},{225,20,256,51}};
        run({picture},shown_cards,planned);
        for(size_t i=0;i<shown_cards.size();++i)CHECK(planned.dx[i]==43);
    }
    // Pub quest notice (966-73 dump, frame 16900): the "Available" tab at the top-left
    // edge with the full-width header bar running through it, the quest title below.
    // The tab stays with the bar, so the title (not at an edge) stays too: one page.
    {
        const std::vector<Card> notice={{7,7,248,12},{0,0,87,14},{137,3,176,18},{18,15,33,30},{23,15,38,30},{57,15,72,30},
                                        {12,35,27,50},{87,74,168,117}};
        run({notice},shown_cards,planned);
        for(size_t i=0;i<shown_cards.size();++i)CHECK(planned.dx[i]==0);
        CHECK(planned.bar[1]);
    }
    // Intro law banner at rest (966-79 dump, frame 20440): bar core 44..282 with its left
    // slices 28..43 and -4..27 (same texture), the Judge medallion -6..46 over its end,
    // the FORBIDDEN header, and the description box below (26..228, sides 20..25 and
    // 229..234, bottom 26..228 x 160..165) with its text. Nothing moves: the banner and its
    // box stay one composition (before: medallion, box sides, bottom and text went 43 px
    // left while the box's top and middle stayed).
    {
        auto t=[](Card c,uint32_t tex){c.texture=tex;return c;};
        const std::vector<Card> law={t({44,64,283,127},7),t({28,64,43,127},7),t({-4,64,27,127},7),t({-6,33,46,137},9),
                                     t({38,62,165,77},11),t({20,110,25,115},5),t({26,110,229,115},5),t({230,110,235,115},5),
                                     t({20,116,25,159},5),t({26,116,229,159},5),t({230,116,235,159},5),t({26,160,229,165},5),
                                     t({28,114,43,129},13),t({46,114,61,129},13)};
        run({law},shown_cards,planned);
        for(size_t i=0;i<shown_cards.size();++i)CHECK(planned.dx[i]==0);
        CHECK(planned.bar[1] && planned.bar[2] && planned.bar[3]);
        // v0.4: the medallion pulses; at its smallest (Pearls in the Deep, 966-59 dumps 9060/9090:
        // 1..39 x 46..124) it still belongs to the bar, so nothing jumps.
        for(const Card m:{Card{1,46,39,124},Card{0,45,40,125},Card{-10,24,50,146}}){
            std::vector<Card> pulse=law;pulse[3]=t(m,9);
            run({pulse},shown_cards,planned);
            for(size_t i=0;i<shown_cards.size();++i)CHECK(planned.dx[i]==0);
            CHECK(planned.bar[3]);
        }
        // Without texture identity (older callers) the slices are not joined: as before.
        std::vector<Card> plain=law;for(auto& c:plain)c.texture=0;
        run({plain},shown_cards,planned);
        CHECK(planned.dx[3]==-43);
    }
    // Area map frame (961-82 dump, frame 6299; middle coordinates).
    {
        using dev_ui::FramePiece;using dev_ui::find_frame_piece;
        CHECK(find_frame_piece({44,0,249,5})==FramePiece::bar);      // top bar 87..293 wide
        CHECK(find_frame_piece({6,186,249,191})==FramePiece::bar);   // bottom bar
        CHECK(find_frame_piece({0,0,43,46})==FramePiece::left);      // top-left corner block
        CHECK(find_frame_piece({0,47,5,185})==FramePiece::left);     // left border
        CHECK(find_frame_piece({250,6,255,185})==FramePiece::right); // right border
        CHECK(find_frame_piece({250,0,255,5})==FramePiece::right);   // top-right corner
        CHECK(find_frame_piece({52,18,202,117})==FramePiece::none);  // map parchment
        // Parchment fill (Nazan Mines 966-71 frame 4400, extra 43): poly 0..308 x 0..192, 2 texels wide.
        CHECK(dev_ui::is_parchment_fill({-43,0,265,191},2,43));
        CHECK(dev_ui::is_parchment_fill({-20,0,298,191},2,43));          // mirrored: short on the left
        CHECK(!dev_ui::is_parchment_fill({-43,0,298,191},2,43));         // already reaches both edges
        CHECK(!dev_ui::is_parchment_fill({-43,0,225,191},134,43));       // the map drawing (134 texels over 268 px)
        CHECK(!dev_ui::is_parchment_fill({-43,0,265,111},2,43));         // not full height
        CHECK(!dev_ui::is_parchment_fill({10,0,265,191},2,43));          // does not cover the old left edge
        CHECK(dev_ui::is_frame_border({0,47,5,185},false) && dev_ui::is_frame_border({250,6,255,185},true));
        CHECK(!dev_ui::is_frame_border({0,0,43,46},false));
        // Shared corner vertex x=87 (wide): the corner block's right edge and the bar's left end agree.
        CHECK(dev_ui::frame_vertex_x(FramePiece::left,87,0,0,43)==44 && dev_ui::frame_vertex_x(FramePiece::bar,87,87,292,43)==44);
        CHECK(dev_ui::frame_vertex_x(FramePiece::bar,293,87,293,43)==336 && dev_ui::frame_vertex_x(FramePiece::right,293,0,0,43)==336);
    }
    // Area map info panel (961-84): preview picture and its plate at the left edge move
    // left; the wide text strip (a bar, past the right edge) stays and its left end follows.
    {
        run({{{3,139,34,186},{9,137,36,191},{37,137,258,191}}},shown_cards,planned);
        CHECK(planned.dx[0]==-43 && planned.dx[1]==-43 && planned.bar[2] && planned.dx[2]==0 && planned.follow[2]==1);
        // "Back" slides past the lower corner of a panel that is drawn in three strips: the panel's end stays.
        run({{{5,129,250,130},{5,131,250,184},{5,185,250,186},{249,173,280,191}}},shown_cards,planned);
        CHECK(planned.dx[3]==43);
        for(size_t strip=0;strip<3;++strip)CHECK(planned.follow[strip]==0);
        run({header_bar,height_card},shown_cards,planned); // the Attack header does not follow the height card (not touching its end)
        for(size_t i=0;i<header_bar.size();++i)CHECK(planned.follow[i]==0);
    }
    // v0.4 area map badge: badge pieces (depth 4.0-4.1M, top left) move with the frame corner;
    // map drawings (4.12M+) and markers (3.2-3.8M) do not.
    {
        CHECK(dev_ui::is_region_badge({-27,0,36,39},4048384) && dev_ui::is_region_badge({55,0,70,14},4009472) && dev_ui::is_region_badge({-2,0,39,43},4068864));
        CHECK(!dev_ui::is_region_badge({60,6,298,191},4120064) && !dev_ui::is_region_badge({92,45,107,75},3585536) && !dev_ui::is_region_badge({0,0,43,46},8297984));
        CHECK(!dev_ui::is_region_badge({8,50,20,70},4040000)); // below the badge
        // Dec 22: Targ Wood's rain (dump of the map, frames 1833, 1904 and 1906). The lowest streak ends at row 48 while
        // it fades: it belongs to the dial like the others, on the area map and in the picture that leaves it.
        for(const dev_ui::Card& rain:{dev_ui::Card{8,16,30,39},dev_ui::Card{0,28,26,47},dev_ui::Card{4,29,30,48},dev_ui::Card{4,30,30,48}})
            CHECK(dev_ui::is_region_badge(rain,4058624) && dev_ui::is_world_dial(rain,4058624));
        CHECK(dev_ui::is_region_badge({5,39,18,50},4013568)); // snow, the Rupie Mountains
        // The ring and the discs alone place the name; no flake does, at any limit of the rule.
        dev_ui::BadgePlace still;
        for(const dev_ui::Card& c:{dev_ui::Card{-20,0,23,27},dev_ui::Card{-27,0,36,39},dev_ui::Card{-2,0,39,43}})still.add(c);
        CHECK(still.name_left(43)==3 && still.box.x0==-27 && still.box.x1==39 && still.box.y1==43);
        for(const dev_ui::Card& flake:{dev_ui::Card{-9,20,4,31},dev_ui::Card{-3,43,10,55},dev_ui::Card{34,36,47,47},
                                       dev_ui::Card{36,43,47,79},dev_ui::Card{60,20,80,40},dev_ui::Card{8,1,20,12}}){
            CHECK(dev_ui::is_region_badge(flake,4013568));
            dev_ui::BadgePlace with=still;with.add(flake);
            CHECK(with.name_left(43)==still.name_left(43));
            CHECK(with.box.x0==-27 && with.box.y0==0 && with.box.x1==39 && with.box.y1==43);
        }
        CHECK(dev_ui::BadgePlace{}.name_left(43)==-43+dev_ui::badge_name_gap); // no dial at all
        CHECK(!dev_ui::is_region_badge({4,30,30,48},3585536) && !dev_ui::is_region_badge({4,30,30,48},4120064)); // other depths
        CHECK(!dev_ui::is_region_badge({72,34,298,191},4058624) && !dev_ui::is_region_badge({0,0,43,191},4058624)); // the map, a side border
        // Dec 12: Targ Wood's back ring layer and dark face disc sit just past the depth window; inside the badge's
        // box they belong to it. The map drawing (x 60+) and the markers never fit inside.
        const dev_ui::Card box{-27,0,39,43};
        CHECK(!dev_ui::is_region_badge({-2,0,39,43},4105728) && dev_ui::is_inside_badge({-2,0,39,43},4105728,box));
        CHECK(!dev_ui::is_region_badge({7,15,32,40},4109824) && dev_ui::is_inside_badge({7,15,32,40},4109824,box));
        CHECK(!dev_ui::is_inside_badge({60,6,298,191},4120064,box) && !dev_ui::is_inside_badge({8,16,20,30},3585536,box));
        const dev_ui::Card wide_box{-27,0,80,47}; // a wider badge box still never takes the map drawing or the far frame art
        CHECK(!dev_ui::is_inside_badge({62,10,78,40},4120064,wide_box) && !dev_ui::is_inside_badge({0,0,43,46},8297984,wide_box));
        CHECK(dev_ui::is_region_name_letter({90,0,105,15},4009472) && dev_ui::is_region_name_letter({6,0,21,14},4011520)); // a long name's tail too
        CHECK(!dev_ui::is_region_name_letter({92,45,107,75},3585536) && !dev_ui::is_region_name_letter({8,16,19,39},4042240));
    }
    // v0.4.3 world map dial (owner Dec 12, "the top left thing is cut off"; main PC build 50 dump, world map frame
    // 4700): the ring and the dark face sit just past the area map's badge window; both are the dial and move with
    // the 16:9 edge by the whole extra width (the window edge cuts the ring where the DS screen edge does).
    {
        CHECK(dev_ui::is_world_dial({-2,0,39,43},4111872) && dev_ui::is_world_dial({7,15,32,40},4115968));       // ring, face
        CHECK(!dev_ui::is_region_badge({-2,0,39,43},4111872) && !dev_ui::is_region_badge({7,15,32,40},4115968)); // the old gap
        CHECK(dev_ui::is_world_dial({-27,0,36,39},4052480) && dev_ui::is_world_dial({-2,0,39,43},4077056));      // area-map layers too
        // The game draws the dial farther back the more there is on the map (Clan Trials 4175; an early save).
        for (const int32_t ring_depth : {4122112, 4142592}) {
            CHECK(dev_ui::is_world_dial({-2, 0, 39, 43}, ring_depth) && dev_ui::is_world_dial({7, 15, 32, 40}, ring_depth + 4096));
            CHECK(dev_ui::is_region_name_letter({6, 0, 21, 14}, ring_depth - 36864)); // the name keeps its distance to it
        }
        // Not the dial: the world map itself (8.38M), the map's region highlights (8.34M), the player (7.7M), the
        // region-name label and markers (edge cards, < 3M), and an area map drawing (4.128M).
        CHECK(!dev_ui::is_world_dial({-40,0,298,191},8384000) && !dev_ui::is_world_dial({20,23,78,77},8336896));
        CHECK(!dev_ui::is_world_dial({39,32,61,63},7714304) && !dev_ui::is_world_dial({8,145,23,160},2000) && !dev_ui::is_world_dial({98,57,112,84},2848256));
        CHECK(!dev_ui::is_world_dial({66,8,298,191},4128256) && !dev_ui::is_world_dial({8,50,20,70},4111872)); // below the dial
        CHECK(dev_ui::dial_shift(43)==-43 && dev_ui::dial_shift(0)==0);
        // Build 80 first try, frame 4433 (area map frame gone, its name still drawn): the whole name moves, its letters
        // past the dial's corner too ("The Rupie Mountains": cells x 6..105 at 4,019,712 and 4,021,760); a letter is
        // never dial art, and dial art is never taken as a letter.
        CHECK(dev_ui::is_world_dial_piece({6,0,21,14},4019712,true) && dev_ui::is_world_dial_piece({90,0,105,14},4019712,true));
        CHECK(dev_ui::is_world_dial_piece({91,0,106,15},4021760,true) && !dev_ui::is_world_dial_piece({8,145,23,160},4019712,true));
        CHECK(!dev_ui::is_world_dial_piece({7,15,22,30},4111872,true) && dev_ui::is_world_dial_piece({-2,0,39,43},4111872,false));
        CHECK(!dev_ui::is_world_dial_piece({90,0,105,14},4019712,false)); // as art it is outside the corner
        // The ring's cut column (DS x -2) lands 2 px past the 16:9 edge, exactly as far past as on the DS. The area map's
        // dial goes by the same rule, so its branches end in no visible cut.
        CHECK(-2+dev_ui::dial_shift(43)==-43-2);
    }
    // v0.4 location panel: real cell origins (966-93 dumps; spaces from the DS text).
    {
        using G=dev_ui::PanelGlyph;
        const std::vector<G> nazan={{38,138,false},{44,138,false},{49,138,false},{51,138,false},{55,138,true},{59,138,false},{63,138,false},{67,138,false},{72,138,false},{74,138,false},{76,138,true},{80,138,false},{82,138,false},{87,138,false},{92,138,false},{97,138,false},{101,138,true},{105,138,false},{111,138,false},{116,138,false},{120,138,false},{124,138,true},{128,138,false},{131,138,false},{136,138,true},{140,138,false},{146,138,false},{150,138,false},{155,138,false},{161,138,false},{166,138,false},{168,138,false},{173,138,false},{178,138,true},{182,138,false},{187,138,false},{192,138,false},{197,138,false},{201,138,false},{38,151,false},{43,151,false},{49,151,false},{54,151,false},{59,151,false},{64,151,false},{66,151,false},{71,151,false},{75,151,false},{79,151,true},{83,151,false},{88,151,false},{93,151,false},{97,151,false},{102,151,true},{106,151,false},{111,151,false},{115,151,false},{120,151,false},{125,151,true},{128,151,false},{130,151,false},{134,151,true},{138,151,false},{142,151,false},{147,151,true},{151,151,false},{155,151,false},{159,151,false},{164,151,false},{168,151,false},{172,151,false},{174,151,false},{178,151,true},{182,151,false},{188,151,false},{193,151,false},{198,151,false},{200,151,false},{204,151,false},{206,151,false},{210,151,false},{215,151,true},{219,151,false},{223,151,false},{227,151,false},{232,151,false},{38,164,false},{42,164,false},{47,164,false},{52,164,true},{56,164,false},{62,164,false},{64,164,false},{69,164,false},{74,164,false},{78,164,false}};
        const std::vector<G> nazan_name={{98,124,false},{104,124,false},{108,124,false},{113,124,false},{119,124,false},{124,124,false},{126,124,false},{130,124,false},{135,124,false},{139,124,false},{145,124,false},{149,124,false},{154,124,false},{156,124,false}};
        const std::vector<G> larva={{38,138,false},{43,138,false},{48,138,false},{53,138,false},{57,138,false},{59,138,false},{63,138,true},{67,138,false},{69,138,false},{74,138,true},{78,138,false},{82,138,false},{87,138,false},{92,138,true},{96,138,false},{101,138,false},{106,138,false},{111,138,false},{38,151,false},{43,151,false},{48,151,true},{52,151,false},{57,151,false},{59,151,false},{64,151,false},{69,151,false},{74,151,true},{78,151,false},{83,151,false},{88,151,false},{93,151,false},{97,151,false},{99,151,true},{103,151,false},{108,151,false},{113,151,false},{118,151,false},{122,151,false},{124,151,false},{128,151,false},{133,151,true},{137,151,false},{139,151,false},{144,151,true},{148,151,false},{152,151,false},{157,151,false},{162,151,true},{166,151,false},{170,151,false},{175,151,false},{181,151,false},{186,151,false},{190,151,false},{195,151,false},{200,151,false},{205,151,false},{38,164,false},{43,164,false},{48,164,false},{53,164,false},{57,164,false},{62,164,false},{66,164,false},{68,164,false},{70,164,false},{72,164,false},{77,164,false},{82,164,false},{87,164,true},{91,164,false},{97,164,false},{102,164,false},{106,164,false},{110,164,false},{115,164,true},{119,164,false},{124,164,false},{128,164,false},{132,164,true},{136,164,false},{140,164,false},{145,164,false},{149,164,true},{153,164,false},{159,164,false},{164,164,false},{169,164,false},{173,164,false},{177,164,false},{182,164,false},{186,164,false},{190,164,false}};
        const std::vector<G> larva_name={{106,124,false},{111,124,false},{116,124,false},{120,124,false},{126,124,false},{130,124,false},{134,124,false},{139,124,false},{144,124,false}};
        std::array<std::array<int,2>,128> no{},do_{};
        // Tramdine Trail: name + 2 rewrapped lines = the DS's 3 rows; no growth.
        const dev_ui::PanelFlow a=dev_ui::flow_panel(nazan_name.data(),14,nazan.data(),static_cast<int>(nazan.size()),-5,283,137,no,do_);
        CHECK(a.rows==3 && a.extra_rows==0);
        CHECK(no[0][0]==-5 && no[0][1]==138 && no[13][0]==-5+58 && no[13][1]==138);   // name at the text origin, first row
        CHECK(do_[0][0]==-5 && do_[0][1]==151);                                     // "This" starts row 1
        for(size_t i=0;i<nazan.size();++i)CHECK(do_[i][1]==151 || do_[i][1]==164);    // two rows
        for(size_t i=0;i<nazan.size();++i)if(!nazan[i].space)CHECK(do_[i][0]+5<=283+5 && do_[i][0]>=-5);
        // Letters inside a word keep their DS spacing; "Smugglers" ends line 1 (it fits now).
        CHECK(do_[40][0]-do_[39][0]==43-38 && do_[39][1]==151);
        // A line-ending "." measured from its ink (advance 2): one normal space after it, not a wide gap.
        {
            std::vector<G> m=nazan;m[38].advance=2;
            dev_ui::flow_panel(nazan_name.data(),14,m.data(),static_cast<int>(m.size()),-5,283,137,no,do_);
            CHECK(do_[39][0]-do_[38][0]==2+4 && do_[39][1]==do_[38][1]);
        }
        // Larva Den: the quest title "Pearls in the Deep" (the game's own first line) joins the
        // location on row 0 after a separator; the rest rewraps to two rows: the DS height.
        const dev_ui::PanelFlow b=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),-5,283,137,no,do_);
        CHECK(b.rows==3 && b.extra_rows==0 && b.has_separator);
        CHECK(no[0][0]==-5 && no[0][1]==138);
        const int name_end=-5+(144-106)+5;                 // last name cell + its advance
        CHECK(b.separator_x==name_end+4 && b.separator_y==138);
        CHECK(do_[0][0]==name_end+4+dev_ui::panel_separator_size+4 && do_[0][1]==138 && do_[17][1]==138);
        CHECK(do_[18][0]==-5 && do_[18][1]==151);          // "Go" starts row 1 (the game's own break)
        CHECK(do_[larva.size()-1][1]==164);                // "monsters!" ends row 2
        // A first line ending in a sentence mark ("...ground.") is not a quest title: no separator.
        {
            std::vector<G> m=larva;m[17].mark=true;
            const dev_ui::PanelFlow q=dev_ui::flow_panel(larva_name.data(),9,m.data(),static_cast<int>(m.size()),-5,283,137,no,do_);
            CHECK(!q.has_separator && q.extra_rows==1 && do_[0][0]==-5 && do_[0][1]==q.separator_y+13); // title on its own row; the panel grows one row
        }
        // Tramdine Trail has no title (its first line runs on): no separator.
        CHECK(!a.has_separator);
        // A title too long for the name row goes on its own row (no separator).
        const dev_ui::PanelFlow t=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),-5,120,137,no,do_);
        CHECK(!t.has_separator && do_[0][1]==t.separator_y+13);
        // Same text in a narrower area (4:3-like width) wraps more and grows more; the name always row 0.
        const dev_ui::PanelFlow c=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),38,240,137,no,do_);
        CHECK(c.rows>=3 && no[0][0]==38);
        // Spanish, Pueblo del bosque (dump of frame 2660): the DS's fourth text row, 177..191, is cut by the screen's end.
        // Its words follow the row before on the wider panel, with one space between.
        CHECK(dev_ui::is_panel_text_cell({38,164,53,179}) && dev_ui::is_panel_text_cell({38,177,53,191}));
        CHECK(!dev_ui::is_panel_text_cell({38,170,53,184}) && !dev_ui::is_panel_text_cell({38,177,52,191}) && !dev_ui::is_panel_text_cell({38,186,53,191}));
        {
            std::vector<dev_ui::PanelGlyph> es;
            for(int x=38;x<=200;x+=5)es.push_back({x,164,x==198});
            for(int x=205;x<=235;x+=5)es.push_back({x,164,false}); // "bosque,"
            const size_t last=es.size();
            for(int x:{38,43,48,52,57})es.push_back({x,177,x==48}); // "es fa"
            const dev_ui::PanelFlow s=dev_ui::flow_panel(larva_name.data(),9,es.data(),static_cast<int>(es.size()),-5,283,137,no,do_);
            CHECK(s.rows==2 && do_[last][1]==do_[last-1][1] && do_[last][0]==do_[last-1][0]+5+4);
        }
        // No text: nothing grows.
        const dev_ui::PanelFlow e=dev_ui::flow_panel<128>(nullptr,0,nullptr,0,-5,283,137,no,do_);
        CHECK(e.rows==0 && e.extra_rows==0);
        // v0.4 next: a very narrow area (long text for its width) grows past 2 rows, up to the cap,
        // and every row stays inside the grown panel (none below the screen's bottom).
        const dev_ui::PanelFlow tall=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),38,110,137,no,do_);
        CHECK(tall.extra_rows>2 && tall.extra_rows<=dev_ui::panel_max_extra_rows);
        for(size_t i=0;i<larva.size();++i)if(!larva[i].space)CHECK(do_[i][1]+16<=192 || tall.rows>dev_ui::panel_ds_rows+dev_ui::panel_max_extra_rows);
    }
    // v0.4 next: the grown panel's copies (dev_ui::fill_grown_panel). The DS panel is 55 rows (137..191).
    {
        constexpr int height=55;
        for(int rows=1;rows<=dev_ui::panel_max_extra_rows;++rows){
            const int grow=rows*dev_ui::panel_line_pitch;
            std::array<dev_ui::PanelCopy,dev_ui::max_panel_copies> c{};
            const int n=dev_ui::fill_grown_panel(height,grow,c.data());
            CHECK(n>=1);
            // They tile the rows below the original's split exactly, down to the grown bottom.
            int y=dev_ui::panel_split_row;
            for(int j=0;j<n;++j){CHECK(c[static_cast<size_t>(j)].y==y && c[static_cast<size_t>(j)].rows>0);y+=c[static_cast<size_t>(j)].rows;}
            CHECK(y==height+grow);
            // Only plain middle rows are repeated; the last copy ends with the panel's own bottom rows.
            for(int j=0;j+1<n;++j)CHECK(c[static_cast<size_t>(j)].texture_row==dev_ui::panel_plain_row &&
                                        c[static_cast<size_t>(j)].texture_row+c[static_cast<size_t>(j)].rows<=dev_ui::panel_split_row);
            CHECK(c[static_cast<size_t>(n-1)].texture_row>=dev_ui::panel_plain_row && c[static_cast<size_t>(n-1)].texture_row+c[static_cast<size_t>(n-1)].rows==height);
            // Up to 2 rows: the single copy of v0.4.0 (texture from split-grow, at the split).
            if(rows<=2)CHECK(n==1 && c[0].texture_row==dev_ui::panel_split_row-grow && c[0].y==dev_ui::panel_split_row);
        }
        std::array<dev_ui::PanelCopy,dev_ui::max_panel_copies> c{};
        CHECK(dev_ui::fill_grown_panel(height,0,c.data())==0);
    }
    // The rules' limits moved with the picture. Every box x0..x1 that decided something on the old picture (each edge
    // right of the centre one pixel left, the 16:9 edge itself exact) decides the same at its true place.
    {
        auto drawn=[](int edge){return edge<=128 || edge==299?edge:edge-1;}; // a vertex on the old picture
        for(int x0=-43;x0<=297;++x0)for(int end=x0+2;end<=299;++end){
            const Card now{x0,0,end-1,191},was{drawn(x0),0,drawn(end)-1,191};
            const int now_w=end-x0,was_w=was.x1-was.x0+1;
            const bool bar=was_w>=192 && ((was.x0<=8 && was.x1>=247) || was.x0<0 || was.x1>255);
            if(!(end==299 && now_w==192))CHECK(dev_ui::is_bar_middle(now)==bar); // cut by the 16:9 edge, exactly 192 left of it: now a card
            for(int texels:{2,12})CHECK(dev_ui::is_parchment_fill(now,texels,43)==(was.x0<=0 && was.x1>=255 && (was.x0>-43 || was.x1<298) && texels*16<=now_w));
            const Card piece{now.x0,0,now.x1,5},old_piece{was.x0,0,was.x1,5};
            const int h_w=old_piece.x1-old_piece.x0+1;
            const auto want=h_w>8 && was.x0<=48 && was.x1>=247?dev_ui::FramePiece::bar:was.x0==0 && h_w<=48?dev_ui::FramePiece::left:
                            was.x1==254 && h_w<=8?dev_ui::FramePiece::right:dev_ui::FramePiece::none;
            CHECK(dev_ui::find_frame_piece(piece)==want);
            CHECK(dev_ui::is_frame_border(now,true)==(was_w==6 && was.x1==254) && dev_ui::is_frame_border(now,false)==(was_w==6 && was.x0==0));
            const Card hud{now.x0,150,now.x1,170};
            CHECK(dev_ui::is_presented_hud(hud,0x26308480u,dev_ui::HudPlate{-140,132})==(was.x0>=-140 && was.x1<=131));
            CHECK(dev_ui::is_presented_hud(hud,0x32a08000u,{})==(was.x0<131));
            dev_ui_system::Box page{now.x0,128,now.x1,167},top{now.x0,5,now.x1,24};
            CHECK(dev_ui_system::help_box(page)==(was.x0>=0 && was.x0<=4 && was.x1>=250 && was.x1<=254));
            CHECK(dev_ui_system::header_bar(top)==(was.x0>=2 && was.x0<=6 && was.x1>=249 && was.x1<=253));
            // One card alone: the edge it moves to.
            const Card one{now.x0,150,now.x1,170};dev_ui::Result a;dev_ui::plan(&one,1,43,a);
            const bool l=was.x0<=3,rr=was.x1>=252;
            if(!dev_ui::is_bar_middle(now))CHECK(a.dx[0]==(l==rr?0:l?-43:43));
        }
    }
    // Map load and ferry: only a full pair from the same scene qualifies.
    {
        constexpr dev_ui::Card full{-43,0,298,191};
        dev_ui::WorldMapLayers load,travel,reject;
        CHECK(!load.observe(full,8384000,830,8093,8188,43));
        CHECK(load.observe({-43,0,296,191},8367616,830,1087,6528,43));
        CHECK(load.paired()); // 339 px, 5441 subtexels: 17 beyond the nominal span
        load.observe(full,8300000,0,0,100,43);
        CHECK(load.paired()); // unrelated geometry must not reset the dial
        CHECK(!travel.observe({-21,0,298,191},8357376,830,0,5121,43));
        CHECK(travel.observe(full,8373760,830,8068,8163,43));
        CHECK(!reject.observe(full,8367616,830,0,5473,43));
        CHECK(!reject.observe(full,8373760,830,8068,8163,43)); // different scene depth
        CHECK(!reject.observe(full,8384000,831,8068,8163,43)); // different palette
        CHECK(!reject.observe({-42,0,298,191},8384000,830,8068,8163,43));
        CHECK(!reject.observe(full,8384000,830,5000,8163,43)); // artwork, not backing
        CHECK(!reject.observe(full,8384000,830,8068,8163,0)); // standard layout
    }
    // World map fading in after Clan Info (5014-5029): the backing stops 3 px short of the left edge until the 16:9
    // layout widens it. The width gate must know the map either way, or it answers 4:3 and 16:9 in turn.
    {
        constexpr uint32_t texture=0x2ee00000;
        constexpr dev_ui::Card art{0,0,298,191},drawn{-40,0,298,191},widened{-43,0,298,191};
        for(const dev_ui::Card& backing:{drawn,widened}){
            dev_ui::WorldMapLayers map;
            CHECK(!map.observe(dev_ui::world_map_layer(backing,8384000,texture,8064,8157,43),8384000,0x33e,8064,8157,43));
            CHECK(map.observe(dev_ui::world_map_layer(art,8367616,texture,0,4784,43),8367616,0x33e,0,4784,43));
        }
        dev_ui::WorldMapLayers south; // camera in the south (4470): the map ends at line 160, the ribbon follows
        CHECK(!south.observe(dev_ui::world_map_layer({0,0,298,159},8367616,texture,0,4784,43),8367616,0x34e,0,4784,43));
        CHECK(south.observe(dev_ui::world_map_layer(drawn,8384000,texture,8064,8157,43),8384000,0x34e,8064,8157,43));
        dev_ui::WorldMapLayers other; // the art alone, or a backing of another texture, is not the map
        CHECK(!other.observe(dev_ui::world_map_layer(art,8367616,texture,0,4784,43),8367616,0x33e,0,4784,43));
        CHECK(!other.observe(dev_ui::world_map_layer(drawn,8384000,0x2e400000,8064,8157,43),8384000,0x33e,8064,8157,43));
    }
    // The camera in the far east: the art ends with the DS picture, the backing 20 columns behind it. The skyferry's map
    // lies nearer than the walking map. Judged as no map, it was shown in 4:3 until the camera had moved west (7014-7270).
    {
        constexpr uint32_t texture=0x2ee00000;
        constexpr dev_ui::Card art{-43,0,255,191},backing{-43,0,275,191};
        for(const auto& [art_depth,backing_depth]:{std::pair{8367616,8384000},std::pair{8357376,8373760}}){
            dev_ui::WorldMapLayers map;
            CHECK(!map.observe(dev_ui::world_map_layer(backing,backing_depth,texture,8092,8192,43),backing_depth,0x33e,8092,8192,43));
            CHECK(map.observe(dev_ui::world_map_layer(art,art_depth,texture,1744,6528,43),art_depth,0x33e,1744,6528,43));
        }
        dev_ui::WorldMapLayers short_art; // a picture that ends inside the DS picture is another page
        CHECK(!short_art.observe({-43,0,275,191},8384000,0x33e,8064,8157,43));
        CHECK(!short_art.observe({-43,0,254,191},8367616,0x33e,1744,6528,43));
    }
    // First unframed map picture and first 1:1 picture: widen only the flat backing.
    {
        constexpr uint32_t texture=0x2ee00000;
        CHECK(dev_ui::is_world_map_fill({-31,0,298,191},8384000,texture,8064,8152,43));
        CHECK(dev_ui::is_world_map_fill({-29,0,298,191},8384000,texture,8064,8154,43));
        CHECK(dev_ui::is_world_map_fill({-43,0,275,191},8384000,texture,8104,8192,43)); // the camera in the east
        CHECK(dev_ui::is_world_map_fill({-43,0,261,191},8384000,texture,8150,8192,43)); // behind the easternmost area map
        CHECK(!dev_ui::is_world_map_fill({11,0,298,161},8367616,texture,0,4469,43)); // map art
        CHECK(!dev_ui::is_world_map_fill({-31,0,298,191},8384000,texture,0,8152,43));
        CHECK(!dev_ui::is_world_map_fill({-31,0,298,191},8384000,0x2e400000,8064,8152,43));
        CHECK(!dev_ui::is_world_map_fill({-31,0,298,191},8310272,texture,8064,8152,43));
        CHECK(!dev_ui::is_world_map_fill({-43,0,298,191},8384000,texture,8064,8152,43)); // already full
    }
    // v0.4 region overworld camera limit (966-61 dumps): art edge at middle -3 (frame 5700), 0 (6560),
    // -61 (6600, the camera scrolled east): the scene moves 40, 43, 0 px left; continuous in between.
    {
        constexpr int view=43,art=dev_ui::world_map_columns;
        const auto shift=[&](int art_left){return dev_ui::overworld_shift(art_left,art_left+art,view);};
        CHECK(art==408);
        CHECK(shift(-3)==-40 && shift(0)==-43 && shift(-61)==0);
        CHECK(shift(-43)==0 && shift(-42)==-1 && shift(20)==-43);
        // The camera in the east (2026-12-23): Aisenfield -111, the far end -152, where the art ends with the DS picture.
        CHECK(shift(-108)==0 && shift(-109)==0 && shift(-110)==1 && shift(-111)==2 && shift(-152)==43 && shift(-170)==43);
        for(int a=-180;a<40;++a)CHECK(std::abs(shift(a+1)-shift(a))<=1); // nothing jumps
        for(int a=-152;a<=0;++a)CHECK(a+shift(a)<=-view && a+shift(a)+art>=256+view); // the art covers the view
    }
    // The Main Menu over that map (recorded picture 4502, and 4486, 4490, 4564 while it grows and shrinks): no piece goes
    // with the map, and the open menu reaches the 16:9 edge as one group. Names, markers and the pointer go with the map.
    {
        struct Piece {int x0,y0,x1,y1,z;};
        std::vector<Piece> open;
        const int xs[4]={172,178,246,252},ys[4]={4,10,63,69};
        for(int j=0;j<3;++j)for(int i=0;i<3;++i)open.push_back({xs[i],ys[j],xs[i+1]-1,ys[j+1]-1,11776});
        open.push_back({178,6,241,17,7680});
        for(int y:{21,37,53})open.push_back({178,y,185,y+7,7680});
        for(int x:{188,194,199,201,205,209,213,218,222})open.push_back({x,17,x+15,32,7680});
        for(int x:{188,193,195,200,205,209,213,218,222})open.push_back({x,33,x+15,48,7680});
        for(int x:{188,193,199,203,207,212,218,222,229,234,239})open.push_back({x,49,x+15,64,7680});
        std::vector<Card> menu;
        for(const Piece& q:open){
            const Card c{q.x0,q.y0,q.x1,q.y1,false,0x51,false,false,q.z};
            CHECK(!dev_ui::is_overworld_card(c,q.z,192));menu.push_back(c);}
        dev_ui::Result r;dev_ui::plan(menu.data(),static_cast<int>(menu.size()),43,r);
        for(size_t k=0;k<menu.size();++k)CHECK(r.dx[k]==43);
        for(const Piece& q:{Piece{204,30,204,30,11776},Piece{205,31,216,39,11776},Piece{179,11,241,59,11776},Piece{179,60,241,64,11776},Piece{194,22,195,23,11776},Piece{196,47,224,48,11776}})
            CHECK(!dev_ui::is_overworld_card({q.x0,q.y0,q.x1,q.y1},q.z,192));
        CHECK(dev_ui::is_overworld_card({33,100,48,115},0,142) && dev_ui::is_overworld_card({104,100,119,115},0,142)); // "The Galerria Deep"
        CHECK(dev_ui::is_overworld_card({117,86,147,124},2848256,192) && dev_ui::is_overworld_card({63,72,77,99},2848256,142)); // "!" and the pointer
        // The "!" of the south behind the description box (6139-6149), and a marker under the button strip: with the map.
        CHECK(dev_ui::is_overworld_card({117,134,147,172},2848256,142) && dev_ui::is_overworld_card({150,2,164,29},2848256,142));
        CHECK(!dev_ui::is_overworld_card({38,145,53,160},0,142) && !dev_ui::is_overworld_card({0,30,255,191},1310208,192)); // words in the box, haze
        CHECK(!dev_ui::is_overworld_card({199,0,214,13},540160,142) && !dev_ui::is_overworld_card({38,145,53,160},562688,142)); // button, description
        CHECK(!dev_ui::is_overworld_card({7,15,32,40},4115968,192)); // the dial's weather goes with the dial
    }
    // v0.4.3 dialogue slide (owner: boxes overshoot, then settle). Bazaar tutorial, Wood Village
    // shop, v043-fixes-02 polygon dump (frames 6416, 6420, 6424): the shopkeeper's box slides in
    // from the right while it widens; the portrait follows. Texture identities as the runtime
    // builds them (palette | format | depth): box 0x4e61ab, portrait 0x4681c5.
    {
        constexpr uint32_t box=0x4e61ab,face=0x4681c5;
        auto card=[](int x0,int y0,int x1,int y1,uint32_t tex){Card c{x0,y0,x1,y1};c.texture=tex;return c;};
        const std::vector<Card> f6416={card(188,18,298,81,box),card(160,18,187,81,box)};
        const std::vector<Card> f6420={card(242,0,289,75,face),card(226,52,241,75,face),card(218,68,225,75,face),
                                       card(92,18,289,81,box),card(64,18,91,81,box)};
        const std::vector<Card> f6424={card(208,0,255,75,face),card(192,52,207,75,face),card(184,68,191,75,face),
                                       card(58,18,255,81,box),card(30,18,57,81,box)};
        dev_ui::LastPicture memory;int& moved_n=memory.count;
        auto frame=[&](const std::vector<Card>& f,dev_ui::Result& res,bool remember){
            dev_ui::plan(f.data(),static_cast<int>(f.size()),43,res,remember?memory.cards.data():nullptr,remember?moved_n:0);
            if(remember)dev_ui::glide(f.data(),static_cast<int>(f.size()),res,memory);
        };
        // Before (no memory, the v0.4.2 rule): 6420 is taken for a banner and stays at its DS place.
        dev_ui::Result a,b,c;
        frame(f6416,a,false);frame(f6420,b,false);frame(f6424,c,false);
        CHECK(a.dx[0]==43 && b.dx[3]==0 && b.bar[3] && c.dx[3]==43);
        // The drawn left edge: 160+43=203, then 64 (past the resting 30+43=73), then 73: the overshoot.
        CHECK(64+b.dx[4]<30+c.dx[4]);
        // After: the box continues the card moved at 6416, so it moves with its portrait every frame.
        frame(f6416,a,true);CHECK(moved_n==2);
        frame(f6420,b,true);
        for(size_t k=0;k<f6420.size();++k)CHECK(!b.bar[k] && b.dx[k]==43);
        frame(f6424,c,true);
        for(size_t k=0;k<f6424.size();++k)CHECK(!c.bar[k] && c.dx[k]==43);
        // Monotonic: the left edge goes 203 -> 107 -> 73 and never passes its resting place.
        CHECK(160+a.dx[1]>64+b.dx[4] && 64+b.dx[4]>30+c.dx[4]);
        // Slide-out (the same frames in reverse): the box leaving past the edge stays a card too.
        moved_n=0;frame(f6424,c,true);frame(f6420,b,true);
        for(size_t k=0;k<f6420.size();++k)CHECK(!b.bar[k] && b.dx[k]==43);
        // Banners never moved as cards stay bars; a moved card of another texture does not change that.
        const Card banner=card(44,40,283,63,0x1234u);
        const std::vector<Card> objective={banner};
        moved_n=0;frame(f6424,c,true);frame(objective,a,true);CHECK(a.bar[0] && a.dx[0]==0);
        // Same texture but elsewhere on the screen (no overlap): still a bar.
        dev_ui::RememberedCard far{0,150,40,170,0x1234u};
        dev_ui::plan(objective.data(),1,43,a,&far,1);CHECK(a.bar[0]);
        // The Attack header (frame 10790) after a frame that moved the height card: the header stays a bar.
        std::vector<Card> hc=height_card,hb=header_bar;
        for(Card& x:hc)x.texture=0x77u;
        for(Card& x:hb)x.texture=0x99u;
        std::vector<Card> both=hc;both.insert(both.end(),hb.begin(),hb.end());
        moved_n=0;frame(hc,a,true);CHECK(moved_n==static_cast<int>(hc.size()));
        frame(both,b,true);
        for(size_t k=0;k<hc.size();++k)CHECK(b.dx[k]==-43 && !b.bar[k]);
        for(size_t k=hc.size();k<both.size();++k)CHECK(b.dx[k]==0 && b.bar[k]);
    }
    // v0.4.3 Klesta intro law banner (v043-fixes-02 dump, frames 24030, 24031, 24039): it slides in
    // from the right as a card group (core < 192 px) moved +43; at 24031 the core is 193 px wide and
    // past the old edge. Before: a bar at its DS place, a 43 px jump mid-slide. After: still the
    // moved card; at its rest (-4..282, both old edges) the shift eases to 0 by ease_step per frame,
    // then the bar rule takes over (and the kept core reached the widened edge all along).
    {
        constexpr uint32_t bar=0xfe2247,medal=0xee2247,text=0xde2247;
        auto card=[](int x0,int y0,int x1,int y1,uint32_t tex){Card c{x0,y0,x1,y1};c.texture=tex;return c;};
        const std::vector<Card> f24030={card(99,64,114,127,bar),card(115,64,298,127,bar),card(67,64,98,127,bar),
                                        card(76,54,107,117,medal),card(71,44,111,126,medal),card(109,62,236,77,text)};
        const std::vector<Card> f24031={card(90,64,105,127,bar),card(106,64,298,127,bar),card(58,64,89,127,bar),
                                        card(67,54,98,117,medal),card(62,44,102,126,medal),card(100,62,227,77,text)};
        const std::vector<Card> rest={card(44,64,283,127,bar),card(28,64,43,127,bar),card(-4,64,27,127,bar),
                                      card(3,51,37,119,medal),card(38,62,165,77,text)};
        dev_ui::LastPicture memory;
        auto frame=[&](const std::vector<Card>& f,dev_ui::Result& res){
            dev_ui::plan(f.data(),static_cast<int>(f.size()),43,res,memory.cards.data(),memory.count);
            dev_ui::glide(f.data(),static_cast<int>(f.size()),res,memory);
        };
        dev_ui::Result a,b;
        dev_ui::plan(f24031.data(),static_cast<int>(f24031.size()),43,b);CHECK(b.bar[1] && b.dx[1]==0); // the v0.4.2 jump
        frame(f24030,a);for(size_t k=0;k<f24030.size();++k)CHECK(!a.bar[k] && a.dx[k]==43);
        frame(f24031,b);for(size_t k=0;k<f24031.size();++k)CHECK(!b.bar[k] && b.dx[k]==43);
        int left=58+43,shift=43;
        for(int step=0;step<12;++step){
            dev_ui::Result c;frame(rest,c);
            const int d=c.bar[0]?0:c.dx[0];
            for(size_t k=0;k<rest.size();++k)CHECK((c.bar[k]?0:c.dx[k])==d); // the composition moves as one
            CHECK(d<=shift && shift-d<=dev_ui::ease_step && d>=0);            // never jumps, never overshoots
            CHECK(-4+d<=left);left=-4+d;shift=d;
            // The kept core's last column reaches the widened edge (298) at every step.
            if(!c.bar[0])CHECK(283+d+dev_ui::card_end_right(rest[0],d,43)>=298);
        }
        CHECK(shift==0);
        dev_ui::Result z;frame(rest,z);CHECK(z.bar[0] && z.dx[0]==0); // at rest: the ws6 bar again
    }
    // Every card is remembered, also one at its DS place (dev_ui::glide). The places come from the caller here, as plan() and
    // the pages' rules would give them, so that each rule is seen on its own.
    {
        auto card=[](int x0,int y0,int x1,int y1,uint32_t tex){Card c{x0,y0,x1,y1};c.texture=tex;return c;};
        dev_ui::LastPicture memory;dev_ui::Result res;
        auto frame=[&](const std::vector<Card>& f,std::vector<int> want,std::vector<int> root){
            res=dev_ui::Result{};for(size_t k=0;k<f.size();++k){res.dx[k]=want[k];res.group[k]=root[k];}
            dev_ui::glide(f.data(),static_cast<int>(f.size()),res,memory);};
        constexpr uint32_t window=0x10203u,letter=0x20405u;
        // A page sliding in the middle gets a place at the edge: 43 columns in one frame before, now six frames of at most 8.
        frame({card(60,50,150,90,window)},{0},{0});CHECK(res.dx[0]==0);
        int last=0,frames=0;
        for(int k=1;k<12;++k){frame({card(60,50+k,150,90+k,window)},{-43},{0});CHECK(res.dx[0]<=last && last-res.dx[0]<=dev_ui::ease_step);if(res.dx[0]!=last)++frames;last=res.dx[0];}
        CHECK(last==-43 && frames==6);
        // It stands still on the DS from here on: something that only passes does not take it along.
        for(int k=0;k<20;++k){frame({card(60,61,150,101,window)},{k%10<7?0:-43},{0});CHECK(res.dx[0]==-43);}
        // It moves again: now it counts.
        frame({card(60,62,150,102,window)},{0},{0});CHECK(res.dx[0]==-35);
        // It stops on the DS halfway: the way that has begun is finished, and it does not stay between two places.
        for(int k=0;k<6;++k)frame({card(60,62,150,102,window)},{0},{0});
        CHECK(res.dx[0]==0);
        // A place that plan() goes on wanting is taken in the end, as a glide, though nothing moves on the DS.
        last=0;int waited=0;
        for(int k=0;k<20;++k){frame({card(60,62,150,102,window)},{43},{0});CHECK(res.dx[0]-last<=dev_ui::ease_step);waited+=res.dx[0]==0;last=res.dx[0];}
        CHECK(last==43 && waited==dev_ui::patient_pictures);
        for(int k=0;k<20;++k)frame({card(60,62,150,102,window)},{0},{0});
        CHECK(res.dx[0]==0);
        // A new window beside a still one of the same group: the still one stays, the new one is at its own place at once.
        frame({card(60,62,150,102,window),card(152,62,200,102,0x777u)},{43,43},{0,0});CHECK(res.dx[0]==0 && res.dx[1]==43);
        // Another piece of the still window itself (the same picture, beside it) is not torn from it.
        frame({card(60,62,150,102,window),card(151,62,166,102,window)},{43,43},{0,0});CHECK(res.dx[0]==0 && res.dx[1]==0);
        // A window opens elsewhere and every depth changes: the card is still known.
        memory.count=0;frame({card(60,62,150,102,window)},{0},{0});frame({card(60,62,150,102,window^0x50000u)},{43},{0});CHECK(res.dx[0]==0);
        // A page slides in under its header, which stands still already: they are one page and keep one place.
        memory.count=0;frame({card(4,2,251,31,letter),card(12,80,235,191,window)},{0,0},{0,0});
        for(int k=1;k<8;++k)frame({card(4,2,251,31,letter),card(12,80-k,235,191,window)},{43,43},{0,0});
        CHECK(res.dx[0]==43 && res.dx[1]==43);
        // New letters on a still window go with it, whatever place their group would get.
        memory.count=0;frame({card(0,100,90,140,window)},{-43},{0});
        frame({card(0,100,90,140,window),card(10,110,17,121,letter)},{0,0},{0,0});CHECK(res.dx[0]==-43 && res.dx[1]==-43);
        // A law's text slides in on its window; one letter comes to lie exactly where the same letter was. It is no still card.
        memory.count=0;frame({card(20,60,250,120,window),card(78,80,85,91,letter),card(94,80,101,91,letter)},{43,43,43},{0,0,0});
        for(int k=1;k<8;++k){frame({card(20-16*(k<2?k:2),60,250-16*(k<2?k:2),120,window),card(78,80,85,91,letter),card(62,80,69,91,letter)},{0,0,0},{0,0,0});
            CHECK(res.dx[0]==res.dx[1] && res.dx[1]==res.dx[2]);}
        CHECK(res.dx[0]==0);
        // As many cards as a page has: all of them are remembered (it was 64).
        memory.count=0;std::vector<Card> page;std::vector<int> middle,edge,own;
        for(int k=0;k<340;++k){page.push_back(card(20+k%20*8,40+k/20*8,27+k%20*8,47+k/20*8,letter));middle.push_back(0);edge.push_back(-43);own.push_back(0);}
        frame(page,middle,own);for(Card& c:page){++c.y0;++c.y1;}
        frame(page,edge,own);for(size_t k=0;k<page.size();++k)CHECK(res.dx[k]==-8);
    }
    std::puts("dev_ui_shift: Klesta law banner glides in, no 43 px jump PASS");
    std::puts("dev_ui_shift: sliding dialogue box never taken for a banner (no overshoot) PASS");
    std::puts("dev_ui_shift: area map badge and location panel PASS");
    std::puts("dev_ui_shift: area map frame pieces PASS");
    {
        // v0.4.3 roster-only frames (dev_ui::is_hidden_piece): real pieces of the Change Jobs screen, main PC build 67
        // polygon dump at frame 21306 (boxes in middle-256 px; TexParam as dumped).
        const Card portrait_tile{0,156,31,187},nameplate_back{-2,144,100,189},hp_glyph{42,166,59,174};
        const Card menu_entry{284,86,298,101},menu_bullet{262,90,269,97};
        const uint32_t portrait_tex=0x32a08000u,nameplate_tex=0x26308480u,glyph_tex=0x2eb08828u,entry_tex=0x2b9093f8u,bullet_tex=0x2c80b64cu;
        CHECK(dev_ui::is_portrait_art(portrait_tex) && !dev_ui::is_portrait_art(nameplate_tex) && !dev_ui::is_portrait_art(glyph_tex) &&
              !dev_ui::is_portrait_art(entry_tex) && !dev_ui::is_portrait_art(bullet_tex));
        // QA: every UI piece but the portrait.
        CHECK(!dev_ui::is_hidden_piece(portrait_tile,portrait_tex));
        CHECK(dev_ui::is_hidden_piece(nameplate_back,nameplate_tex) && dev_ui::is_hidden_piece(hp_glyph,glyph_tex));
        CHECK(dev_ui::is_hidden_piece(menu_entry,entry_tex) && dev_ui::is_hidden_piece(menu_bullet,bullet_tex));
        // The presentation while a Unit Info card is up keeps the game's HP card and the portrait, drops the windows.
        dev_ui::HudPlate plate;plate.add(nameplate_back);plate.add(Card{101,144,125,189});plate.add(hp_glyph);
        CHECK(plate.x0==-2 && plate.x1==125);
        CHECK(!dev_ui::is_left_out(portrait_tile,portrait_tex,plate) && !dev_ui::is_left_out(nameplate_back,nameplate_tex,plate) &&
              !dev_ui::is_left_out(hp_glyph,glyph_tex,plate));
        CHECK(dev_ui::is_left_out(menu_entry,entry_tex,plate) && dev_ui::is_left_out(menu_bullet,bullet_tex,plate));
        const Card jobs_window_tile{3,96,34,113},dialog_piece{119,49,132,51};
        const Card crystal{162,16,173,38};const uint32_t crystal_tex=0x2d10b774u; // build 67 dump, party roster 3740
        CHECK(dev_ui::is_pointer_piece(crystal,crystal_tex) && !dev_ui::is_left_out(crystal,crystal_tex,plate));
        CHECK(!dev_ui::is_pointer_piece(Card{162,16,173,38},entry_tex));
        // The HUD that moves to the left edge in the presentation: the portrait tiles and the HP card, nothing else.
        CHECK(dev_ui::is_presented_hud(portrait_tile,portrait_tex,plate) && dev_ui::is_presented_hud(nameplate_back,nameplate_tex,plate) &&
              dev_ui::is_presented_hud(hp_glyph,glyph_tex,plate));
        // The same card sliding in from the left at a unit change: its body with it, at every step.
        for(int back=12;back<=126;back+=6){
            const Card body{nameplate_back.x0-back,nameplate_back.y0,nameplate_back.x1-back,nameplate_back.y1};
            dev_ui::HudPlate moving_plate;moving_plate.add(body);
            CHECK(dev_ui::is_presented_hud(body,nameplate_tex,moving_plate) && !dev_ui::is_left_out(body,nameplate_tex,moving_plate));
        }
        // All the tiles above the face must follow it to the left edge, including
        // the adjacent column. Keep artwork on the far side of the screen put.
        for(int y=28;y<=156;y+=32)for(int x : {0,32})
            CHECK(dev_ui::is_presented_hud(Card{x,y,x+31,y+31},portrait_tex,plate));
        CHECK(!dev_ui::is_presented_hud(Card{161,60,192,91},portrait_tex,plate));
        CHECK(!dev_ui::is_presented_hud(menu_entry,entry_tex,plate) && !dev_ui::is_presented_hud(jobs_window_tile,glyph_tex,plate) &&
              !dev_ui::is_presented_hud(crystal,crystal_tex,plate));
        CHECK(dev_ui::is_left_out(jobs_window_tile,glyph_tex,plate) && dev_ui::is_left_out(dialog_piece,entry_tex,plate));
        {   // Choosing a set of abilities (dump 3130): the HP card is away, so the game's R button and the lower left
            // corner of its list are left out; with the card there (3276) the button still is not the card's.
            const std::pair<Card,uint32_t> pieces[]={{{-41,177,86,190},0x2e20b8dcu},{{87,177,94,190},0x2e20b8dcu},{{2,175,17,190},0x6ea0b400u},
                {{18,175,33,190},0x2b9096a0u},{{19,176,34,191},0x2b9096a0u},{{38,168,45,175},0x25b08e30u}};
            dev_ui::HudPlate none;for(const auto& q:pieces)none.add(q.first);
            for(const auto& q:pieces)CHECK(!dev_ui::is_presented_hud(q.first,q.second,none) && dev_ui::is_left_out(q.first,q.second,none));
            for(size_t k=0;k<5;++k)CHECK(dev_ui::is_left_out(pieces[k].first,pieces[k].second,plate));
            CHECK(dev_ui::is_presented_hud(portrait_tile,portrait_tex,none)); // the portrait needs no card
        }
        std::puts("dev_ui_shift: roster-only frames hide UI pieces, never the portrait PASS");
    }
    {   // Save/Load: a star at the edge on a slot card in the middle leaves both slot cards where they are.
        const std::vector<Card> page={{3,99,18,112},{20,107,238,160},{21,103,239,110},{4,34,131,51},{20,38,238,91},{13,90,239,97},{226,173,255,191}};
        const int n=static_cast<int>(page.size());
        dev_ui::Result r;dev_ui::plan(page.data(),n,43,r);
        CHECK(r.dx[0]==-43 && r.dx[1]==-43 && r.dx[4]==-43 && r.dx[6]==43);
        dev_ui::keep_centred_cards(page.data(),n,r);
        for(int k=0;k<6;++k)CHECK(r.dx[static_cast<size_t>(k)]==0);
        CHECK(r.dx[6]==43); // the B button still goes to the edge
        const std::vector<Card> side={{0,20,60,90},{58,40,219,90}}; // a wide box beside a portrait is no such page
        dev_ui::plan(side.data(),2,43,r);dev_ui::keep_centred_cards(side.data(),2,r);
        CHECK(r.dx[0]==-43 && r.dx[1]==-43);
        std::puts("dev_ui_shift: slot cards with a star at the edge stay PASS");
    }
    {   // A page full of letters, each a card, with the B button's halves last: both still go to the edge.
        std::vector<Card> page;
        for(int k=0;k<330;++k){const int x=30+(k%30)*6,y=40+(k/30)*9;page.push_back({x,y,x+4,y+7});}
        const size_t letters=page.size();page.push_back({224,173,243,191});page.push_back({244,173,275,191});
        static dev_ui::Result r;dev_ui::plan(page.data(),static_cast<int>(page.size()),43,r);
        for(size_t k=0;k<page.size();++k)CHECK(r.dx[k]==(k<letters?0:43));
        std::puts("dev_ui_shift: a page of 332 cards moves its last ones too PASS");
    }
    {   // Haze over the whole widened scene (final battle's map) is no display: the displays still go to their edges.
        const uint32_t cloud=0x13fd1001u,plate=0x0801e001u;
        const std::vector<Card> hud{{-9,5,67,24,false,plate},{168,161,295,190,false,plate}}; // counter; a wide box off the right
        const std::vector<Card> pieces{{-26,0,280,0,false,cloud,true},{-26,1,16,26,false,cloud,true},{237,1,280,26,false,cloud,true},
                                       {-26,27,280,78,false,cloud,true},{-26,79,280,191,false,cloud,true}}; // cut around a message
        std::array<bool,dev_ui::max_cards> haze;static dev_ui::Result r;
        auto whole=hud;whole.push_back({-43,0,298,191,false,cloud,true});
        dev_ui::plan(whole.data(),3,43,r);CHECK(r.dx[0]==0 && r.dx[1]==0);       // the fault: held by the haze
        CHECK(dev_ui::find_haze(whole.data(),3,haze) && !haze[0] && !haze[1] && haze[2]);
        auto all=hud;all.insert(all.end(),pieces.begin(),pieces.end());
        CHECK(dev_ui::find_haze(all.data(),static_cast<int>(all.size()),haze));
        for(size_t k=0;k<all.size();++k)CHECK(haze[k]==(k>=hud.size()));
        dev_ui::plan(hud.data(),2,43,r);CHECK(r.dx[0]==-43 && r.dx[1]==43);
        // Not haze: opaque pieces, a layer inside the DS picture, a low band, two pictures side by side.
        auto none=[&](std::vector<Card> v){return !dev_ui::find_haze(v.data(),static_cast<int>(v.size()),haze);};
        CHECK(none({{-43,0,298,191,false,cloud,false}}) && none({{0,0,255,191,false,cloud,true}}));
        CHECK(none({{-43,40,298,100,false,cloud,true}}) && none({{-43,0,120,191,false,cloud,true},{121,0,298,191,false,plate,true}}));
        std::puts("dev_ui_shift: haze over the scene holds no display back PASS");
    }
    {   // The arena (map 46): its see-through layer ends at the old edges. A speech box from the left (dump 10600): its main
        // piece was a "bar" and stayed, its left end and the words moved.
        using dev_ui::Card;
        const auto tex=[](uint32_t pal,uint32_t format,uint32_t z){return pal|(format<<13)|((z>>8)<<16)|1u;};
        const uint32_t far=tex(0xc6,6,2659840),box=tex(0x1aa,3,19968),words=tex(0x308,2,13824),face=tex(0x246,4,17920);
        std::vector<Card> v{{207,98,246,105,false,face},{24,135,39,150,false,words},{66,151,81,166,false,words},{199,106,254,185,false,face},
                            {32,128,254,191,false,box},{4,128,31,191,false,box}};
        const int hud=static_cast<int>(v.size());
        const std::vector<Card> layer{{0,134,15,185},{243,134,254,185},{0,0,254,133},{0,186,254,191}};
        for(int twice=0;twice<2;++twice)for(Card c:layer){c.texture=far;c.see_through=c.behind_displays=true;v.push_back(c);}
        std::array<bool,dev_ui::max_cards> haze;static dev_ui::Result r;
        CHECK(dev_ui::find_haze(v.data(),static_cast<int>(v.size()),haze));
        for(int k=0;k<static_cast<int>(v.size());++k)CHECK(haze[static_cast<size_t>(k)]==(k>=hud));
        dev_ui::plan(v.data(),hud,43,r);for(int k=1;k<hud;++k)CHECK(r.dx[static_cast<size_t>(k)]==r.dx[0]); // one display, one shift
        for(Card& c:v)if(c.behind_displays && c.x1==254)c.x1=255; // since the one-column shift right of the centre is gone
        CHECK(dev_ui::find_haze(v.data(),static_cast<int>(v.size()),haze));
        for(Card& c:v)c.behind_displays=false;
        CHECK(!dev_ui::find_haze(v.data(),static_cast<int>(v.size()),haze)); // a see-through page of the displays' own depth is none
        std::puts("dev_ui_shift: the arena's speech box stays whole PASS");
    }
    {   // The attack preview (dump 11600): a viera at the right edge, its ear's tip in the rows of the ability's name bar.
        using dev_ui::Card;static dev_ui::Result r;
        const auto tex=[](uint32_t pal,uint32_t format,uint32_t z){return pal|(format<<13)|((z>>8)<<16)|1u;};
        const auto ear=[&](uint32_t z){return tex(0x266,4,z);};const uint32_t name=tex(0x19e,1,5632),card=tex(0x1c8,1,404992);
        const std::vector<Card> p{{0,12,5,17,false,name},{6,12,248,17,false,name},{249,12,254,17,false,name},{0,18,5,29,false,name},{6,18,248,29,false,name},
            {249,18,254,29,false,name},{0,30,5,35,false,name},{6,30,248,35,false,name},{249,30,254,35,false,name},
            {223,28,254,43,false,ear(378368)},{215,28,222,43,false,ear(376320)},{215,44,222,51,false,ear(372224)},{207,52,222,59,false,ear(370176)},
            {223,44,254,75,false,ear(382464)},{207,60,222,75,false,ear(366080)},{223,76,254,107,false,ear(386560)},{223,108,254,187,false,ear(388608)},
            {154,144,256,189,false,card}};
        dev_ui::plan(p.data(),static_cast<int>(p.size()),43,r);
        for(size_t k=0;k<p.size();++k)CHECK(r.dx[k]==(k<9?0:43) && r.bar[k]==(k<9));
        // The hooded viera on both sides (dump 12440): the tip is a 16-wide tile inside the bar's rows, the ear below it two of 8.
        const auto hood=[&](uint32_t z){return tex(0x246,4,z);};
        const std::vector<Card> q{{0,12,5,17,false,name},{6,12,249,17,false,name},{250,12,255,17,false,name},{0,18,5,29,false,name},{6,18,249,29,false,name},
            {250,18,255,29,false,name},{0,30,5,35,false,name},{6,30,249,35,false,name},{250,30,255,35,false,name},{116,16,131,31,false,tex(0x300,2,1536)},
            {8,28,23,35,false,hood(503296)},{16,36,23,43,false,hood(511488)},{8,36,15,51,false,hood(525824)},{16,44,23,51,false,hood(513536)},{8,52,15,67,false,hood(529920)},
            {232,28,247,35,false,hood(273920)},{232,36,239,43,false,hood(280064)},{240,36,247,51,false,hood(296448)},{232,44,239,51,false,hood(284160)},{240,52,255,67,false,hood(298496)},
            {0,52,7,83,false,hood(531968)}};
        dev_ui::plan(q.data(),static_cast<int>(q.size()),43,r);
        for(size_t k=0;k<q.size();++k)CHECK(r.bar[k]==(k<10) && r.dx[k]==(k<10?0:k>=15 && k<20?43:-43));
        std::puts("dev_ui_shift: a viera's ears stay on her portrait PASS");
    }
    {   // The Unit Info benches and floor (dump 2461, 43 columns beside the DS view): two shadows begin on the DS edge.
        struct Vertex {int FinalPosition[2];};
        struct Piece {unsigned Attr,TexParam,TexPalette,NumVertices;bool Degenerate;Vertex* Vertices[4];};
        struct Box {unsigned attr,tex,pal;int x0,y0,x1,y1;};
        constexpr unsigned shade=0x59d00000u,floor=0x7a40a800u;
        const std::vector<Box> boxes{{0x001f00c0u,0x20000000u,0,43,0,299,20},{0x170500c0u,floor,0x3e0,43,0,171,96},{0x170500c0u,floor,0x3e0,43,96,171,192},
            {0x170500c0u,floor,0x3e0,171,0,299,96},{0x170500c0u,floor,0x3e0,171,96,299,192},{0x011f00c0u,0x71d00000u,0x2e1,19,168,51,176},
            {0x011f00c0u,shade,0x2e0,43,176,59,184},{0x011f00c0u,shade,0x2e0,43,168,51,176},{0x011f00c0u,shade,0x2e0,35,184,43,192},
            {0x011f00c0u,shade,0x2e0,27,184,35,192},{0x011f00c0u,shade,0x2e0,19,184,27,192},{0x011f00c0u,shade,0x2e0,11,184,19,192}};
        std::vector<std::array<Vertex,4>> v;std::vector<Piece> p;std::vector<Piece*> list;
        for(const Box& b:boxes)v.push_back({{{{b.x0,b.y0}},{{b.x0,b.y1}},{{b.x1,b.y1}},{{b.x1,b.y0}}}});
        for(size_t i=0;i<boxes.size();++i)p.push_back({boxes[i].attr,boxes[i].tex,boxes[i].pal,4,false,{&v[i][0],&v[i][1],&v[i][2],&v[i][3]}});
        for(Piece& q:p)list.push_back(&q);
        const unsigned n=static_cast<unsigned>(list.size());
        for(unsigned i:{1u,2u})CHECK(!dev_ui::layer_goes_on_beyond(list,n,i,true));  // the floor is stretched to the left
        for(unsigned i:{3u,4u})CHECK(!dev_ui::layer_goes_on_beyond(list,n,i,false)); // and to the right
        for(unsigned i:{6u,7u})CHECK(dev_ui::layer_goes_on_beyond(list,n,i,true));   // the shadows stay as the game made them
        for(size_t i=8;i<p.size();++i)p[i].Degenerate=true;
        CHECK(!dev_ui::layer_goes_on_beyond(list,n,6,true));                         // a piece that is not drawn does not count
        std::puts("dev_ui_shift: a bench's shadow is no background PASS");
    }
    {   // The attack preview with wide portraits: both cards stand at the edges, HIT and its numbers stay in the middle, on the
        // way in, at rest and on the way out. (One group over the whole width before: it stayed in the middle at rest.)
        struct P {int x0,y0,x1,y1;uint32_t pal,format;int clear,z,want;};
        const auto run=[](const std::vector<P>& in){
            std::vector<dev_ui::Card> v;for(const P& p:in){dev_ui::Card c{p.x0,p.y0,p.x1,p.y1};c.depth=p.z;c.see_through=p.clear!=0;
                c.texture=p.pal|(p.format<<13)|((static_cast<uint32_t>(p.z)>>8)<<16)|1u;v.push_back(c);}
            static dev_ui::Result r;dev_ui::plan(v.data(),static_cast<int>(v.size()),43,r);
            for(size_t k=0;k<v.size();++k)if(r.dx[k]!=in[k].want || r.bar[k])return false;
            return true;
        };
        // At rest, two moogles whose pom-poms lie over the arrow (arena, dump 13140).
        CHECK(run({{-2,144,100,189,0x1d4,1,1,558592,-43},{101,144,125,189,0x1d4,1,1,554496,-43},{154,104,182,135,0x1d8,1,1,423424,0},{66,110,121,127,0x1d8,1,1,421376,0},
            {122,110,153,127,0x1d8,1,1,417280,0},{116,106,179,126,0x1dc,1,1,415232,0},{155,144,257,189,0x1d4,1,1,370176,43},{130,144,154,189,0x1d4,1,1,366080,43},
            {88,127,97,138,0x21a,3,0,409088,0},{114,131,120,138,0x210,3,0,386560,0},{153,130,172,140,0x210,3,0,382464,0},{48,92,79,123,0x246,4,0,536064,-43},
            {40,108,47,123,0x246,4,0,517632,-43},{176,92,207,123,0x246,4,0,347648,43},{208,108,215,123,0x246,4,0,327168,43},{0,92,31,187,0x246,4,0,552448,-43},
            {224,92,255,187,0x246,4,0,364032,43},{32,92,39,123,0x246,4,0,531968,-43},{216,92,223,123,0x246,4,0,343552,43}}));
        // On the way in (Asp, dump 11865): the arrow comes up between the cards. The hour badge lies in the arrow's depths.
        CHECK(run({{-40,144,62,189,0x1c8,1,1,558592,-43},{63,144,87,189,0x1c8,1,1,554496,-43},{154,130,182,161,0x1d8,1,1,421376,0},{66,136,121,153,0x1d8,1,1,417280,0},
            {122,136,153,153,0x1d8,1,1,415232,0},{116,132,178,152,0x1dc,1,1,411136,0},{193,144,295,189,0x1d4,1,1,366080,43},{168,144,192,189,0x1d4,1,1,364032,43},
            {96,153,105,164,0x21a,3,0,404992,0},{153,156,172,166,0x210,3,0,386560,0},{-8,0,19,11,0x1bc,3,0,418000,-43},{155,140,217,148,0x200,3,0,251392,43},
            {-38,100,-7,187,0x246,4,0,552448,-43},{278,124,293,155,0x266,4,0,357888,43}}));
        // On the way out (Asp, dump 11913).
        CHECK(run({{-43,144,35,189,0x1c8,1,1,558592,-43},{36,144,60,189,0x1c8,1,1,554496,-43},{154,149,182,180,0x1d8,1,1,450048,0},{66,155,121,172,0x1d8,1,1,445952,0},
            {122,155,153,172,0x1d8,1,1,443904,0},{116,151,178,171,0x1dc,1,1,439808,0},{220,144,298,189,0x1d4,1,1,394752,43},{195,144,219,189,0x1d4,1,1,392704,43},
            {96,172,105,183,0x21a,3,0,433664,0},{153,175,172,185,0x210,3,0,415232,0},{182,140,244,148,0x200,3,0,280064,43},{273,124,298,155,0x266,4,0,378368,43}}));
        // French and Spanish: a longer word on the arrow, which begins 8 or 6 columns further right (dump 9530; both cards and
        // portraits stayed at their DS places before).
        for(const int d:{8,6})CHECK(run({{-2,144,100,189,0x1d4,1,1,558592,-43},{101,144,125,189,0x1d4,1,1,554496,-43},{154+d,105,182+d,136,0x1d8,1,1,423424,0},
            {66+d,111,121+d,128,0x1d8,1,1,421376,0},{122+d,111,153+d,128,0x1d8,1,1,417280,0},{116+d,107,178+d,127,0x1dc,1,1,415232,0},{155,144,257,189,0x1c8,1,1,370176,43},
            {130,144,154,189,0x1c8,1,1,366080,43},{0,100,55,187,0x246,4,0,552448,-43},{56,92,79,123,0x246,4,0,536064,-43},{184,124,207,155,0x266,4,0,347648,43},
            {240,124,255,155,0x266,4,0,364032,43}}));
        // Without the arrow the same cards are grouped as before.
        CHECK(run({{0,144,100,189,0x1d4,1,1,558592,0},{101,144,154,189,0x1d8,1,1,423424,0},{155,144,255,189,0x1d4,1,1,370176,0}}));
        // The hour badge and Back slide past the name bar's closed ends (Asp, dump 11864 and two pictures on): the bar stays.
        {
            const std::vector<dev_ui::Card> v{{0,12,5,17},{6,12,249,17},{250,12,255,17},{0,18,5,29},{6,18,249,29},{250,18,255,29},{-12,0,7,11},{249,0,268,19}};
            static dev_ui::Result r;dev_ui::plan(v.data(),static_cast<int>(v.size()),43,r);
            CHECK(r.follow[1]==0 && r.follow[4]==0 && r.dx[6]==-43 && r.dx[7]==43);
        }
        // The badge with the tile's height above the band, in English, French and Spanish: ground and words go to the edge together.
        // (13 rows tall in French and Spanish: its last row lies on the band's first, and the ground stayed behind.)
        for(const std::vector<dev_ui::Card>& badge:{std::vector<dev_ui::Card>{{0,0,27,11},{28,0,47,11},{12,0,21,11},{20,0,29,11},{33,0,42,11}},
                                                   std::vector<dev_ui::Card>{{0,0,59,12},{59,0,78,12},{3,3,40,9},{43,0,52,11},{51,0,60,11},{60,7,63,11},{64,0,73,11}},
                                                   std::vector<dev_ui::Card>{{0,0,42,12},{43,0,50,12},{1,2,17,9},{19,0,28,11},{27,0,36,11},{36,7,39,11},{40,0,49,11}}}){
            std::vector<dev_ui::Card> v=badge;
            for(const auto& [y0,y1]:{std::pair{12,17},std::pair{18,29},std::pair{30,35}})
                for(const auto& [x0,x1]:{std::pair{0,5},std::pair{6,249},std::pair{250,255}})v.push_back({x0,y0,x1,y1,false,0x19f,true});
            static dev_ui::Result r;dev_ui::plan(v.data(),static_cast<int>(v.size()),43,r);
            for(size_t k=0;k<v.size();++k)CHECK(k<badge.size()?!r.bar[k] && r.dx[k]==-43:r.bar[k] && r.dx[k]==0);
        }
        // "VIOLATION!" as it swings away: tilted, its box from 1 to 247. Upright cards, large and small, and small tilted ones count.
        {
            const auto is=[](std::initializer_list<std::pair<int,int>> q){
                const auto* a=q.begin();dev_ui::Card c{a->first,a->second,a->first-1,a->second-1};
                for(const auto& p:q)c={std::min(c.x0,p.first),std::min(c.y0,p.second),std::max(c.x1,p.first-1),std::max(c.y1,p.second-1)};
                return dev_ui::is_tilted_picture(c,static_cast<int>(q.size()),[&](int v){return a[v].first;},[&](int v){return a[v].second;});};
            CHECK(is({{14,65},{1,113},{235,142},{248,94}}));
            CHECK(is({{100,20},{60,40},{120,190},{160,170}}));
            CHECK(!is({{0,64},{0,128},{256,128},{256,64}}));
            CHECK(!is({{-16,92},{-16,190},{61,190},{61,92}}));
            CHECK(!is({{40,40},{34,52},{46,58},{52,46}}));
        }
        // What really belongs to a bar stays with it, also when it shares only one row: a border as wide as the bar, one cut from
        // the bar's picture, and a plate lower down that stands on a bar (arena, 11582).
        for(const auto& [piece,bar]:{std::pair{dev_ui::Card{0,0,200,12,false,0x111},dev_ui::Card{6,12,249,17,false,0x19f}},
                                     std::pair{dev_ui::Card{0,0,59,12,false,0x19f},dev_ui::Card{6,12,249,17,false,0x19f}},
                                     std::pair{dev_ui::Card{-2,144,100,189,false,0x111},dev_ui::Card{0,189,254,191,false,0x19f}}}){
            const dev_ui::Card v[]={piece,bar};
            static dev_ui::Result r;dev_ui::plan(v,2,43,r);
            CHECK(r.bar[0] && r.dx[0]==0 && r.bar[1]);
        }
        // The ability's name band reaches both edges of the wide picture: ends out by 43, middle as wide as needed (Asp, dump 11900).
        {
            std::vector<dev_ui::Card> v;
            for(const auto& [y0,y1]:{std::pair{12,17},std::pair{18,29},std::pair{30,35}})
                for(const auto& [x0,x1]:{std::pair{0,5},std::pair{6,249},std::pair{250,255}})v.push_back({x0,y0,x1,y1,false,0x19f,true});
            v.push_back({107,18,149,29,false,0x210});                                              // the name
            v.push_back({-12,0,7,11,false,0x1bc});v.push_back({249,0,268,19,false,0x1be});       // the hour badge and Back slide past
            const int n=static_cast<int>(v.size());
            static dev_ui::Result r;dev_ui::plan(v.data(),n,43,r);CHECK(dev_ui::widen_name_band(v.data(),n,43,r));
            for(size_t k=0;k<9;k+=3)CHECK(r.dx[k]==-43 && r.follow[k+1]==3 && r.dx[k+1]==0 && r.dx[k+2]==43);
            CHECK(r.dx[9]==0 && r.dx[10]==-43 && r.dx[11]==43);
            // Not without both ends, not for a solid bar, not for a bar of another build (Pub quest notice, 7..247).
            auto other=v;other[2].x1=252;dev_ui::plan(other.data(),n,43,r);dev_ui::widen_name_band(other.data(),n,43,r);CHECK(r.follow[1]==0 && r.dx[0]==0 && r.follow[4]==3);
            other=v;for(auto& c:other)c.see_through=false;dev_ui::plan(other.data(),n,43,r);CHECK(!dev_ui::widen_name_band(other.data(),n,43,r) && r.dx[0]==0);
            other=v;for(size_t k:{1u,4u,7u}){other[k].x0=7;other[k].x1=247;}dev_ui::plan(other.data(),n,43,r);CHECK(!dev_ui::widen_name_band(other.data(),n,43,r));
        }
        std::puts("dev_ui_shift: both cards of an attack preview reach the edges PASS");
    }
    std::puts("dev_ui_shift: bar ends reach the widened edge PASS");
    std::puts("dev_ui_shift: tile pointer stays over its tile PASS");
    std::puts("dev_ui_shift: bars stay, height/queue left, Back right PASS");
    return 0;
}
