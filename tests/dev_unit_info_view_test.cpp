// v0.4.3 B + rework: the Unit Info presenter (runtime/dev_unit_info_view.hpp). Authored pixels only.
#include "dev_unit_info_view.hpp"
#include "dev_selected_unit_state.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"unit info view check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace ui=viewer_unit_info;
struct Box {int x,y,w,h;};
constexpr int stride=342;
constexpr uint32_t floor_a=0x8a9669,floor_b=0xa2ae79,unit=0xc04020,panel_a=0x103850,panel_b=0x07576b;

// A 16:9 frame: the roster's floor and one unit at (ux,100).
static std::vector<uint32_t> frame(int ux){
    std::vector<uint32_t> f(static_cast<size_t>(stride)*192);
    for(int y=0;y<192;++y)for(int x=0;x<stride;++x)f[static_cast<size_t>(y)*stride+x]=((x/16+y/8)%2)?floor_a:floor_b;
    for(int y=100;y<110;++y)for(int x=ux;x<ux+8;++x)f[static_cast<size_t>(y)*stride+x]=unit;
    return f;
}
// A card: the roster scene with one panel.
static ui::Canvas card(const std::vector<uint32_t>& f,Box r,uint32_t colour){
    ui::Canvas c;
    viewer_jobs::roster_scene(c,f.data(),stride);
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)c[static_cast<size_t>(y)*ui::width+x]=colour;
    return c;
}
static uint32_t at(const ui::Canvas& c,int x,int y){return c[static_cast<size_t>(y)*ui::width+x];}

static int brightness(uint32_t colour) {
    return static_cast<int>((colour >> 16) + ((colour >> 8) & 255u) + (colour & 255u));
}
static void paint(ui::Canvas& picture, Box box, uint32_t colour) {
    for (int y = box.y; y < box.y + box.h; ++y) {
        for (int x = box.x; x < box.x + box.w; ++x) picture[static_cast<size_t>(y) * ui::width + x] = colour;
    }
}

constexpr uint32_t frame_colour = 0x61b0ff, letter = 0xffffff, outline = 0x101010;

static void draw_letter(ui::Canvas& picture, int x, int y, int height) {
    paint(picture, {x, y, 4, height}, outline);
    paint(picture, {x + 1, y + 1, 2, height - 2}, letter);
}
static void draw_word(ui::Canvas& picture, Box box) {
    for (int x = box.x; x + 4 <= box.x + box.w; x += 4) draw_letter(picture, x, box.y, box.h);
}

// A panel with a frame. Its words start four pixels from the frame. The outlines of their letters touch each other,
// within a word and from line to line.
static void draw_panel(ui::Canvas& picture, Box box, uint32_t colour, bool has_words) {
    paint(picture, box, frame_colour);
    paint(picture, {box.x + 1, box.y + 1, box.w - 2, box.h - 2}, colour);
    if (!has_words) return;
    for (int line = 0; line < 3; ++line) {
        const int y = box.y + 8 + 9 * line;
        const int right = box.x + box.w - (line == 0 ? 5 : 30);
        int letters = 0;
        for (int x = box.x + 5; x + 4 <= right; x += ++letters % 7 == 0 ? 8 : 4) {
            draw_letter(picture, x, y, 9);
        }
    }
}

// A button. Its sign and a letter's tail reach into the light line of its frame.
static void draw_button(ui::Canvas& picture, Box box, bool has_words) {
    paint(picture, box, 0x5d2c0c);
    paint(picture, {box.x + 1, box.y + 1, box.w - 2, box.h - 2}, 0xffcb51);
    paint(picture, {box.x + 2, box.y + 2, box.w - 4, box.h - 4}, 0xe7a634);
    if (!has_words) return;
    draw_word(picture, {box.x + 8, box.y + 1, 12, box.h - 2}); // the sign
    draw_word(picture, {box.x + 26, box.y + 3, 40, 10});
    draw_letter(picture, box.x + 42, box.y + 3, box.h - 4);
}
// The emblem of a unit's race: one dark shape with thin parts.
static void draw_emblem(ui::Canvas& picture, int x, int y) {
    paint(picture, {x, y, 5, 14}, 0x0f2b59);
    paint(picture, {x + 5, y + 2, 7, 2}, 0x0f2b59);
    paint(picture, {x + 11, y + 4, 1, 9}, 0x0f2b59);
}
// What a panel can have beside its words: a coloured corner, and a marked row with a round place for the icon.
static void draw_corner(ui::Canvas& picture, Box box) { paint(picture, {box.x + 1, box.y + 1, 12, 7}, 0x00e7db); }
static void draw_marked_row(ui::Canvas& picture, Box box, bool has_words) {
    const int y = box.y + 50;
    paint(picture, {box.x + 1, y, box.w - 2, 16}, 0x34aee3);
    paint(picture, {box.x + 10, y + 1, 14, 14}, 0x1c38ae);
    if (!has_words) return;
    draw_word(picture, {box.x + 2, y + 3, 8, 9});
    draw_word(picture, {box.x + 13, y + 4, 8, 8}); // the icon
    draw_word(picture, {box.x + 24, y + 3, 16, 10});
}

static void check_empty_panels() {
    const auto floor = frame(150);
    ui::Canvas scene;
    viewer_jobs::roster_scene(scene, floor.data(), stride);
    // The last two stand side by side without a gap.
    constexpr Box boxes[]{{20, 20, 90, 40}, {130, 20, 60, 90}, {190, 20, 70, 90}};
    constexpr uint32_t colours[]{panel_a, panel_b, 0x3173db};
    auto page = scene, expected = scene;
    for (int i = 0; i < 3; ++i) {
        draw_panel(page, boxes[i], colours[i], true);
        draw_panel(expected, boxes[i], colours[i], false);
    }
    constexpr Box button{20, 70, 90, 16};
    for (ui::Canvas* const picture : {&page, &expected}) {
        draw_button(*picture, button, picture == &page);
        draw_corner(*picture, boxes[0]);
        draw_emblem(*picture, boxes[2].x + 40, boxes[2].y + 70);
        draw_marked_row(*picture, boxes[2], picture == &page);
    }
    draw_word(page, {boxes[0].x + 13, boxes[0].y + 2, 40, 6}); // a heading right beside the corner
    // A row with a long bright bar. Its colour must not spread to the letters at the end of the row.
    for (ui::Canvas* const picture : {&page, &expected}) paint(*picture, {boxes[1].x + 12, boxes[1].y + 60, 30, 3}, 0xffa634);
    draw_word(page, {boxes[1].x + 2, boxes[1].y + 57, 8, 9});
    draw_word(page, {boxes[1].x + 46, boxes[1].y + 57, 8, 9});
    CHECK(page != expected);
    ui::EmptyPanels empty;
    CHECK(empty.draw(page, scene) == expected);
    CHECK(empty.draw(scene, scene) == scene);
}

// The old page's words go, the new page's empty panels come, and then the new words. The uncovered unit walks throughout.
static void check_panel_fade(uint64_t previous, uint64_t next) {
    constexpr Box left{30, 10, 100, 40}, right{80, 10, 100, 40};
    constexpr int start_x = 150, unit_y = 100 + viewer_jobs::roster_y;
    constexpr int half = ui::Presenter::fade_frames / 2;
    const auto draw_page = [](const std::vector<uint32_t>& floor, Box box, uint32_t colour) {
        auto page = card(floor, {0, 0, 0, 0}, 0);
        draw_panel(page, box, colour, true);
        return page;
    };
    // Jobs and the Unit Menu have the same header and stats in the same place.
    const bool jobs = previous == viewer_card_number::change_jobs || next == viewer_card_number::change_jobs;
    constexpr int header = 10 * ui::width + 200, stat = 26 * ui::width + 72;
    constexpr uint32_t cyan = 0x61fbfb;
    const auto add_shared_words = [&](ui::Canvas& page) {
        if (jobs) page[header] = page[stat] = cyan;
    };
    ui::Presenter view;
    auto floor = frame(start_x);
    auto old_page = draw_page(floor, left, panel_a);
    add_shared_words(old_page);
    view.update(1, &old_page, previous, 1, floor.data(), stride);
    int new_letter_x = left.x + left.w + 1; // beside the old page's panel
    while (at(draw_page(floor, right, panel_b), new_letter_x, right.y + 10) != letter) ++new_letter_x;
    int last_difference = 1000;
    for (int step = 1; step <= ui::Presenter::fade_frames; ++step) {
        const int x = start_x + step;
        floor = frame(x);
        auto new_page = draw_page(floor, right, panel_b);
        add_shared_words(new_page);
        view.update(1, &new_page, next, 1, floor.data(), stride);
        CHECK(view.use && view.live_card == (step > half));
        if (jobs) CHECK(view.out[header] == cyan && view.out[stat] == cyan);
        CHECK(at(view.out, x - 1, unit_y) != unit && at(view.out, x, unit_y) == unit);
        // No dark moment: below the words, where both pages have a plain panel, it goes from one colour to the other.
        const int plain = brightness(at(view.out, 100, 47));
        CHECK(plain >= std::min(brightness(panel_a), brightness(panel_b)) - 3);
        // The first letter of each page. They are never there together.
        const uint32_t old_letter = at(view.out, left.x + 6, left.y + 10);
        const uint32_t new_letter = at(view.out, new_letter_x, right.y + 10);
        const uint32_t beside_new = at(view.out, right.x + right.w - 3, right.y + 10);
        if (step <= half) {
            CHECK(old_letter != at(view.scene, left.x + 6, left.y + 10));
            CHECK(std::abs(brightness(new_letter) - brightness(beside_new)) < 120); // still an empty panel
        } else {
            CHECK(old_letter == at(view.scene, left.x + 6, left.y + 10));
            CHECK(beside_new == panel_b);
        }
        // The whole new panel comes at once, not first the part that covers the old one.
        const int difference = std::abs(brightness(beside_new) - brightness(panel_b));
        CHECK(difference < last_difference || difference == 0);
        last_difference = difference;
    }
    auto settled = draw_page(floor, right, panel_b);
    add_shared_words(settled);
    view.update(1, &settled, next, 1, floor.data(), stride);
    CHECK(view.live_card && view.out == settled && view.fade_left == 0);
}

int main(){
    check_empty_panels();
    for (const auto parent : {viewer_card_number::unit_menu, viewer_card_number::roster_card}) {
        for (const auto child : {viewer_card_number::gear_slots, viewer_card_number::change_jobs}) {
            check_panel_fade(parent, child);
            check_panel_fade(child, parent);
        }
        for (const auto ability : {viewer_card_number::ability_sets, viewer_card_number::ability_info,
                                   viewer_card_number::ability_choices, viewer_card_number::ability_lists}) {
            CHECK(ui::Presenter::panel_fade(parent, ability) == ui::Presenter::Fade::text);
            CHECK(ui::Presenter::panel_fade(ability, parent) == ui::Presenter::Fade::text);
        }
    }
    ui::Presenter p;
    constexpr Box a{3,3,100,40},b{270,3,100,40};
    const int uy=100+viewer_jobs::roster_y; // the unit's canvas row
    // Entry: the rows still show the game's windows (rendered for no card): the game's own picture.
    auto f=frame(150);
    auto ca=card(f,a,panel_a);
    p.update(1,&ca,10,0,f.data(),stride);
    CHECK(!p.use && p.game);
    // Rows without windows: the card itself.
    p.update(1,&ca,10,1,f.data(),stride);
    CHECK(p.use && p.live_card && p.out==ca);
    // Another layout: its panels dissolve in, the old ones out; the roster under neither is live (the unit moved).
    f=frame(160);
    auto cb=card(f,b,panel_b);
    p.update(1,&cb,120,1,f.data(),stride);
    CHECK(p.use && p.live_card);
    CHECK(at(p.out,10,10)!=panel_a && at(p.out,10,10)!=at(cb,10,10));  // A's panel fading out
    CHECK(at(p.out,300,10)!=panel_b);                                  // B's panel fading in
    CHECK(at(p.out,160,uy)==unit && at(p.out,152,uy)!=unit);           // the unit where it is now, no trail
    for(int i=0;i<ui::Presenter::fade_frames;++i)p.update(1,&cb,120,1,f.data(),stride);
    CHECK(p.out==cb && p.fade_left==0);
    // The card holds its parent page: its panels over the live roster, no touch targets.
    f=frame(170);
    p.update(1,nullptr,0,1,f.data(),stride);
    CHECK(p.use && !p.live_card && at(p.out,300,10)==panel_b && at(p.out,170,uy)==unit && at(p.out,160,uy)!=unit);
    // While the Unit Menu opens that picture is drawn: the units glide the whole wait (2161-2167: about 4 px each).
    CHECK(!ui::still_picture(true,true,p) && ui::still_picture(true,false,p) && !ui::still_picture(false,false,p));
    for(int x=166;x>=150;x-=4){
        f=frame(x);p.update(1,nullptr,0,1,f.data(),stride);
        CHECK(!ui::still_picture(true,true,p) && at(p.out,x,uy)==unit && at(p.out,x+8,uy)!=unit && at(p.out,300,10)==panel_b);
    }
    {ui::Presenter none;CHECK(ui::still_picture(true,true,none));} // no such picture: the last one stays
    // Exit to the game's own picture: the rows lack the windows for up to max_lag frames; the card's panels stay
    // over the live roster, then the game's picture.
    for(int i=0;i<ui::Presenter::max_lag;++i){
        p.update(0,nullptr,0,1,f.data(),stride);
        CHECK(p.use && !p.live_card && at(p.out,300,10)==panel_b);
    }
    p.update(0,nullptr,0,1,f.data(),stride);
    CHECK(!p.use && !p.game);
    p.update(0,nullptr,0,0,f.data(),stride);
    CHECK(!p.use && !p.game && p.last.empty());
    // The plain roster: the scene itself; to a card from it, the card's panels fade in over the live roster.
    p.update(2,nullptr,0,2,f.data(),stride);
    ui::Canvas scene;viewer_jobs::roster_scene(scene,f.data(),stride);
    CHECK(p.use && p.out==scene);
    p.update(1,&ca,10,2,f.data(),stride);   // the rows still keep the windows: the plain roster stays
    CHECK(p.use && p.out==scene && !p.live_card);
    ca=card(f,a,panel_a);
    p.update(1,&ca,10,1,f.data(),stride);
    CHECK(p.use && p.live_card && at(p.out,10,10)!=panel_a && at(p.out,10,10)!=at(scene,10,10));
    // No 16:9 rows: nothing to show.
    p.update(1,&ca,10,1,nullptr,0);
    CHECK(!p.use && p.last.empty());
    // Return from Item List (story file 1): nothing held, rows asked for early without the windows. The roster stands at
    // the cards' place from the first picture, and the card dissolves in over it (before: the game's own picture, 21 px
    // higher and 384/342 larger, for 32 pictures, then a jump).
    p.reset();
    for(int i=0;i<5;++i){
        p.update(2,nullptr,0,1,f.data(),stride);
        CHECK(p.use && !p.live_card && p.out==scene && !p.fade_left);
    }
    p.update(2,nullptr,0,2,f.data(),stride);CHECK(p.use && p.out==scene);
    p.update(1,&ca,10,1,f.data(),stride);
    CHECK(p.use && p.live_card && at(p.out,10,10)!=panel_a && at(p.out,10,10)!=at(scene,10,10));
    // From a card to the plain roster the held panels still wait for rows with the windows.
    p.reset();p.update(1,&ca,10,1,f.data(),stride);p.update(2,nullptr,0,1,f.data(),stride);
    CHECK(p.use && at(p.out,10,10)==panel_a);
    CHECK(ui::rows_wanted(true,false,false,false)==1 && ui::rows_wanted(false,true,false,false)==1);
    CHECK(ui::rows_wanted(false,false,true,true)==1 && ui::rows_wanted(false,false,true,false)==2);
    CHECK(ui::rows_wanted(false,false,false,true)==0);
    {   // The party roster's top-left corner, frame 2716 of that file (16:9 window capture at DS size): the shading
        // steps at rows 8, 10 and 15 and the pattern starts 6 px further left than in the Moorabella frames.
        static constexpr uint32_t light[16]={0,0xaeb67d,0xaeb67d,0xaeb67d,0xaeb67d,0xaeb67d,0xaeb67d,0xaeb67d,0xaab67d,0xaab67d,
                                             0xaab27d,0xaab27d,0xaab27d,0xaab27d,0xaab27d,0xaab279};
        static constexpr uint32_t dark[16]={0x929a69,0x929a69,0x929a69,0x929a69,0x929a69,0x929a69,0x929a69,0x929a69,0x8e9a69,0x8e9a69,
                                            0x8e9669,0x8e9669,0x8e9669,0x8e9669,0x8e9669,0x8e9669};
        static constexpr int widths[16]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
        auto g=f;
        for(int y=0;y<16;++y)for(int x=0;x<32;++x)
            g[static_cast<size_t>(y)*stride+x]=((x-11+widths[y]/2)%32+32)%32<widths[y]?light[y]:dark[y];
        CHECK(viewer_jobs::roster_floor(g.data(),stride));
        auto h=g;h[9*stride+4]=0x0c1c86;CHECK(!viewer_jobs::roster_floor(h.data(),stride));       // a window over it
        h=g;for(int x=0;x<32;++x)h[12*stride+x]=0x0c0c24;CHECK(!viewer_jobs::roster_floor(h.data(),stride));
        std::fill(h.begin(),h.end(),0u);CHECK(!viewer_jobs::roster_floor(h.data(),stride));
    }
    // The command window can retain focus offscreen. A different modal
    // must block the hold even if it happens to be the same size.
    std::vector<uint8_t> ram(4*1024*1024);
    auto put=[&](unsigned addr,unsigned value){
        for(unsigned i=0;i<4;++i)ram[addr-0x02000000+i]=static_cast<uint8_t>(value>>(8*i));
    };
    viewer_shop::Ram r{ram.data()};
    CHECK(viewer_selected_unit::command_or_idle(r));
    constexpr unsigned node=0x02030000;
    put(0x021299f0,node);put(node+0x14,0x00640064);
    CHECK(!viewer_selected_unit::command_or_idle(r));
    put(node+0x69c,0x00050003);put(node+0x6a0,0x00070006);
    CHECK(viewer_selected_unit::command_or_idle(r));
    put(0x021299f0,0xffffffffu);
    CHECK(!viewer_selected_unit::command_or_idle(r));
    // Equipment opening (plain roster) and Back (briefly no widget).
    const int widths[]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    for(int y=0;y<16;++y)for(int x=0;x<32;++x)f[y*stride+x]=x<widths[y]?floor_b:floor_a;
    ca=card(f,a,panel_a);
    for(int start : {11,17}){
        p.reset();p.update(1,&ca,start,1,f.data(),stride);
        for(int i=0;i<16;++i){
            p.update(start==11?2:0,nullptr,0,1,f.data(),stride,true);
            CHECK(p.use && !p.live_card && p.bridge==i+1 && at(p.out,10,10)==panel_a);
        }
        p.update(1,&ca,start==11?17:11,1,f.data(),stride);
        CHECK(p.live_card && !p.bridge);
        p.update(0,nullptr,0,1,f.data(),stride,false);
        CHECK(!p.bridge);
        p.update(0,nullptr,0,0,f.data(),stride);
        CHECK(!p.use);
    }
    // Commands and Set Abilities occupy the same area. An old red label
    // and a new blue one must never both contribute to a presented pixel.
    for(int start : {3,11}){
        p.reset();
        const int other=start==3?11:3;
        auto old_page=card(f,a,0xff0000),new_page=card(f,a,0x0000ff);
        p.update(1,&old_page,start,1,f.data(),stride);
        for(int i=0;i<ui::Presenter::fade_frames;++i){
            p.update(1,&new_page,other,1,f.data(),stride);
            const bool outgoing=i<ui::Presenter::fade_frames/2;
            CHECK(p.use && p.live_card==!outgoing);
            auto pixel=at(p.out,10,10),floor=at(p.scene,10,10);
            CHECK(floor==viewer_jobs::outside_frame);
            CHECK((pixel&0xff00u)!=0);  // blue backing, never the black margin
            CHECK(outgoing ? (pixel&255u)<=81u : (pixel>>16)==0);
            CHECK(outgoing ? (pixel>>16)>0 : (pixel&255u)>81u);
        }
        // Moving the new panel must not expose a hole in the outgoing panel.
        // Simulate a native layer that already appeared on the next roster.
        auto shifted=frame(190);
        auto other_page=card(shifted,b,0x0000ff);
        p.reset();
        p.update(1,&old_page,start,1,f.data(),stride);
        p.update(1,&other_page,other,1,shifted.data(),stride);
        CHECK(at(p.out,300,10)==at(old_page,300,10));
        CHECK(at(p.out,190,uy)==at(old_page,190,uy));
        CHECK((at(p.out,10,10)&0xff00u)!=0);
        for(int i=1;i<=ui::Presenter::fade_frames;++i)
            p.update(1,&other_page,other,1,shifted.data(),stride);
        CHECK(p.out==other_page && p.live_card);
    }
    {   // Where the old page lay over the units and the new one does not (stock list to slots, 2591 of Dec 22): what comes
        // out from under it brightens with the new panels, and is not there in full light under them.
        p.reset();
        const Box wide{140,40,100,130};
        const auto old_page=card(f,wide,0xff0000),new_page=card(f,b,0x0000ff);
        p.update(1,&old_page,16,1,f.data(),stride);
        const uint32_t blue=0x003051,free=at(p.scene,150,120),bare=at(p.scene,60,120);
        const auto far=[](uint32_t x,uint32_t y){int n=0;for(int s:{0,8,16})n+=std::abs(int(x>>s&255)-int(y>>s&255));return n;};
        int before=-1;
        for(int i=0;i<ui::Presenter::fade_frames;++i){
            p.update(1,&new_page,17,1,f.data(),stride);
            CHECK(at(p.out,60,120)==bare); // the floor that was free all the time does not flicker
            if(i<ui::Presenter::fade_frames/2)continue;
            const int now=far(at(p.out,150,120),blue);
            CHECK(now>before && now<far(free,blue));before=now;
        }
        p.update(1,&new_page,17,1,f.data(),stride);CHECK(p.out==new_page);
    }
    {   // Item List and back (story file 1, B at 2950): the list leaves, the upper screen fades in.
        ca=card(f,a,panel_a);
        const ui::Canvas list(static_cast<size_t>(ui::width)*ui::height,0xe7cb8e);
        const auto down=[&]{
            p.reset();p.update(1,&ca,ui::Presenter::roster_id,1,f.data(),stride);
            for(int i=0;i<40;++i){p.set_aside(7);CHECK(!p.use);}
            CHECK(!p.slide_out(list,0,1,f.data(),stride) && !p.slide_out(list,20,0,f.data(),stride));
            int before=0;
            const auto top=[&]{int row=0;while(row<ui::height && at(p.out,300,row)!=0xe7cb8eu)++row;return row;};
            const auto moved=[&]{
                const int y=top();
                CHECK(y>before && y-before<=ui::Presenter::slide_step);
                for(int row=0;row<ui::height;++row)CHECK(at(p.out,300,row)==(row<y?at(p.scene,300,row):0xe7cb8eu));
                before=y;
            };
            // The list's own rows on the DS, 2953-2964. The roster without windows arrives two pictures later.
            int n=0;
            for(int y : {2,5,10,17,26,37,50,64,80,97,114,133}){
                p.set_aside(7);
                const bool rows=++n>3;
                CHECK(p.slide_out(list,y,rows?1:0,f.data(),stride)==rows && p.use==rows && !p.live_card);
                if(rows)moved();
            }
            CHECK(before>=150);
            // The game has closed its list. The page finishes the way over the plain roster.
            while(before+ui::Presenter::slide_step<ui::height){p.returning(7,0);p.update(2,nullptr,0,1,f.data(),stride);CHECK(p.use);moved();}
            p.returning(7,0);p.update(2,nullptr,0,1,f.data(),stride);CHECK(p.out==p.scene && top()==ui::height);
        };
        down();
        const auto bare=p.scene;
        // The upper screen is black: the roster alone. Then the panels come with its light.
        for(int i=0;i<10;++i){p.returning(7,0);p.update(2,nullptr,0,2,f.data(),stride);CHECK(p.use && p.out==bare);}
        const auto step=[&]{return static_cast<int>(at(p.out,10,10)&255u);};
        const int from=static_cast<int>(at(bare,10,10)&255u),to=static_cast<int>(panel_a&255u);
        int last_blue=from;
        for(int level=16;level<=256;level+=30){
            p.returning(7,level);p.update(2,nullptr,0,2,f.data(),stride);
            CHECK(p.use && !p.live_card && at(p.out,150,uy)==at(bare,150,uy));
            CHECK((step()-last_blue)*(to-from)>=0 && std::abs(step()-last_blue)<=std::abs(to-from)/6+1);
            last_blue=step();
        }
        // The card itself follows without a step.
        for(int i=0;i<5;++i){p.returning(7,256);p.update(2,nullptr,0,2,f.data(),stride);}
        for(int i=0;i<10;++i){p.returning(7,256);p.update(1,&ca,10,1,f.data(),stride);CHECK(at(p.out,10,10)==panel_a || i<8);}
        CHECK(p.out==ca && p.live_card && p.kept.empty());
        // Another unit on the page: its card is not this one.
        down();
        p.returning(8,200);p.update(2,nullptr,0,2,f.data(),stride);CHECK(p.out==bare && p.kept.empty());
        // The card never comes: the old panels leave, and not in one picture.
        down();
        for(int i=0;i<=ui::Presenter::kept_limit+20;++i){p.returning(7,256);p.update(2,nullptr,0,2,f.data(),stride);
            if(i==12)CHECK(at(p.out,10,10)==panel_a);
            if(i==ui::Presenter::kept_limit+1)CHECK(at(p.out,10,10)!=panel_a && at(p.out,10,10)!=at(bare,10,10));}
        CHECK(p.out==bare && p.kept.empty());
        const auto other_floor=frame(190);
        // The way in, with the DS's own rows (2310-2318): the page comes up over the card it was opened from. That card's
        // panels stay; where it showed the roster, the live roster goes on.
        p.reset();p.update(1,&ca,ui::Presenter::roster_id,1,f.data(),stride);
        int above=ui::height;
        for(int y : {163,133,105,80,57,37,22,10,3}){
            p.set_aside(7);
            const bool rows=y<140; // the roster without windows comes two pictures later: until then the last picture itself
            CHECK(p.slide_in(list,y,rows?1:0,rows?other_floor.data():nullptr,stride) && p.use && !p.live_card);
            const int now=y*ui::height/169;
            CHECK(now<above && at(p.out,300,now)==0xe7cb8e && at(p.out,300,ui::height-1)==0xe7cb8e);
            for(int row=0;row<now;++row)CHECK(at(p.out,10,row)==at(ca,10,row) && at(p.out,300,row)!=0xe7cb8e);
            if(now>uy)CHECK(at(p.out,150,uy)==(rows?at(p.scene,150,uy):at(ca,150,uy)));
            above=now;
        }
        p.set_aside(7);
        CHECK(!p.slide_in(list,0,1,other_floor.data(),stride) && !p.use && p.parent.empty());
        CHECK(!p.slide_in(list,20,1,other_floor.data(),stride)); // nothing under it: the page alone, as before
        // Any other way out of the list keeps nothing.
        down();p.reset();CHECK(p.kept.empty());

        // Over a battle the page goes the same way, on a layer over the live field.
        const auto top_of_layer = [](const ui::Presenter& view) {
            const auto is_field = [](uint32_t pixel) { return pixel == ui::Presenter::clear_pixel; };
            const auto first = std::find_if_not(view.layer.begin(), view.layer.end(), is_field);
            CHECK(std::none_of(first, view.layer.end(), is_field)); // no hole in the page
            CHECK((first - view.layer.begin()) % ui::width == 0);
            return static_cast<int>(first - view.layer.begin()) / ui::width;
        };
        ui::Presenter over_roster, over_field;
        CHECK(!over_field.slide_over_field(list, 0, 0, true) && !over_field.is_over_field); // it stands
        for (const bool has_no_windows : {false, true}) {
            for (const int rows : {2, 5, 10}) {
                CHECK(!has_no_windows == !over_field.slide_over_field(list, 0, rows, has_no_windows));
                CHECK(over_field.is_over_field == has_no_windows);
            }
        }
        over_field.reset();
        for (const int rows : {2, 5, 10, 17, 26, 37, 50, 64, 80, 97, 114, 133, 153, 169, 169}) {
            const bool has_no_windows = rows >= 17; // asked for with the first of them, there three pictures later
            CHECK(over_field.slide_over_field(list, 0, rows, has_no_windows) == has_no_windows);
            CHECK(over_roster.slide_out(list, rows, has_no_windows ? 1 : 0, f.data(), stride) == has_no_windows);
            if (has_no_windows) {
                CHECK(top_of_layer(over_field) == over_roster.down);
            }
        }
        CHECK(top_of_layer(over_field) == ui::height); // nothing of it is left
        // B before the page stands: it turns round where it is.
        over_field.reset();
        int last_top = ui::height;
        for (const int rows : {163, 133, 105}) {
            CHECK(over_field.slide_over_field(list, rows, 0, false) && top_of_layer(over_field) < last_top);
            last_top = top_of_layer(over_field);
        }
        for (const int rows : {110, 120, 133, 153, 169}) {
            CHECK(over_field.slide_over_field(list, 0, rows, false));
            const int step = top_of_layer(over_field) - last_top;
            CHECK(step > 0 && step <= ui::Presenter::slide_step);
            last_top = top_of_layer(over_field);
        }
        over_field.reset();
        CHECK(!over_field.is_over_field);
    }
    std::puts("dev_unit_info_view: PASS");
    return 0;
}
