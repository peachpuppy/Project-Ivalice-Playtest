// Widescreen Pub quest list and notice cards (dev_pub_cards.hpp). Authored pixels only: every
// frame below is drawn by this test from the colour constants; nothing comes from a game.
#include "dev_pub_cards.hpp"
#include "dev_pub_trials.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void check(bool value,int line){
    if(!value){std::fprintf(stderr,"Pub card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

using namespace viewer_pub_cards;
using Screen=std::vector<uint32_t>;
constexpr uint32_t tab_bar_colour=0x752c24;
static void fill(Screen& s,int x,int y,int w,int h,uint32_t v){
    for(int j=0;j<h;++j)for(int i=0;i<w;++i)s[(y+j)*256+x+i]=v;
}
static uint32_t at(const Canvas& c,int x,int y){return c[static_cast<size_t>(y)*width+x];}

// The header and the text of an open quest in game memory. Each still has so many rows to go; as many as its whole way: away.
// Each has two pieces. For Dispatch the game draws none of the text's any more, and its part stays where it is.
static void put_notice(std::vector<uint8_t>& ram,int header_rows,int text_rows,bool text_is_drawn=true){
    const auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    const auto part=[&](uint32_t place,uint32_t object,uint32_t kind,int rows,int travel,bool drawn){
        const bool rest=rows==0,away=rows>=travel;
        const uint32_t table=object+0x200,hidden_piece=object+0x240,piece=object+0x280;
        word(object+0x28,table);word(object+0x2c,2);word(table,hidden_piece);word(table+4,piece);
        word(hidden_piece+8,0x00101f1f);word(piece+8,drawn?0x00501f1f:0x00101f1f);
        word(place,object);word(object,kind);
        word(object+0x78,rest?7:away?3:0x107);
        word(object+0x60,uint32_t(viewer_parts::in_place-rows*viewer_parts::in_place/travel));
    };
    word(viewer_parts::list_count,3);
    part(viewer_parts::list+8,0x02204000,notice_header_part,header_rows,notice_header_travel,true);
    part(viewer_parts::list+12,0x02205000,notice_text_part,text_rows,notice_text_travel,text_is_drawn);
}
// Game memory with the Pub's room widget and one of its pages open, or none.
// For the list `rows` is what its panel still has to go, and `kind` which of the Pub's lists it is.
static std::vector<uint8_t> pub_ram(QuestPage page,int rows=0,uint32_t kind=1){
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    const auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    word(0x021310a8,1);word(0x02130fc8,0x02200000);word(0x02200000,0x020f8434);
    if(page==QuestPage::list){
        word(0x022000d0,0x02201000);word(0x02201000,0x021383fc);word(0x02201084,kind);
        word(0x021310a8,2);word(0x02130fcc,0);word(0x02130fd0,0x02204000); // behind an empty place, and behind the count
        word(0x02204000,0x02136af8);word(0x02204078,rows?0x107:7);word(0x02204060,0x00020000u|uint32_t(4096-rows*4096/160));
    }
    if(page==QuestPage::notice){word(0x022000d4,0x02202000);word(0x02202000,0x0213cc28);word(0x02202084,0x00170001);put_notice(ram,0,0);}
    return ram;
}
// An open quest whose header still has to come down and whose text still has to come up by these rows.
static std::vector<uint8_t> quest_ram(int header_rows,int text_rows,bool text_is_drawn=true){
    auto ram=pub_ram(QuestPage::notice);
    put_notice(ram,header_rows,text_rows,text_is_drawn);
    return ram;
}

// The screen and the game memory of the same moment (in the game, memory is one picture ahead: test_board).
static void at_once(State& s,const Screen& lower,const std::vector<uint8_t>& ram,const BoardData& data={}){
    s.board.started=s.notice.started=false;s.over_page.next.read(ram.data());s.update(lower.data(),ram.data(),data);
}

// A settled quest list: tab bar, list panel with QUEST and FEE headings, one title, one number,
// the selection pill on `row`, a scroll thumb over the first half of the track.
static Screen list_frame(int row,bool fee=true){
    Screen s(256*192,0x18142c);
    fill(s,0,6,256,1,0);fill(s,0,7,256,1,0x863c28);fill(s,0,8,256,13,tab_bar_colour);fill(s,0,21,256,1,0x863c2c);fill(s,0,22,256,1,0);
    fill(s,3,12,10,4,0xffffef);                 // a "D-pad" glyph
    fill(s,26,10,8,8,0xdfd7cf);                 // the selected tab's lettering
    fill(s,1,28,254,1,0x040408);fill(s,2,29,252,1,outer_rim_colour);fill(s,2,30,252,1,inner_rim_colour);
    fill(s,4,31,248,10,heading_band_colour);         // the band spans DS columns 4..251
    fill(s,15,33,26,6,heading_colour);             // QUEST
    fill(s,151,33,22,6,heading_colour);            // RANK, its full DS extent
    fill(s,179,33,22,6,heading_colour);            // DAYS
    if(fee)fill(s,219,33,14,6,heading_colour);     // FEE
    fill(s,3,41,250,118,0xa65138);              // the see-through body
    fill(s,12,row_top+row*row_step+2,224,12,pill_colour);
    fill(s,20,row_top+5,30,6,0xdfd7cf);         // row 0 title
    fill(s,215,row_top+5,10,6,0xffffe7);        // row 0 fee
    constexpr int half_widths[viewer_scroll_bar::arrow_rows] = {1, 2, 3, 3, 4, 5, 6};
    for (int i = 0; i < viewer_scroll_bar::arrow_rows; ++i) { // the scroll bar's arrows
        const int half = half_widths[i];
        fill(s, 246 - half, 44 + i, 2 * half, 1, viewer_scroll_bar::arrow_colour);
        fill(s, 246 - half, 155 - i, 2 * half, 1, viewer_scroll_bar::arrow_colour);
    }
    fill(s, 242, 52, 8, 48, viewer_scroll_bar::brown.thumb);
    fill(s, 242, 100, 8, 48, viewer_scroll_bar::brown.track);
    return s;
}
static Screen notice_frame(bool modal){
    Screen s(256*192,0x181028);
    fill(s,4,2,249,1,0x040408);fill(s,4,3,249,28,0xa24938);
    fill(s,90,7,159,6,heading_band_colour);           // ends at DS column 248
    fill(s,151,8,20,4,heading_colour);fill(s,191,8,20,4,heading_colour);fill(s,221,8,20,4,heading_colour); // RANK FEE DAYS
    fill(s,0,1,82,13,0x1c0c00);fill(s,1,2,80,11,0xcfae5d);            // the tab
    fill(s,20,18,30,6,0xdfd7cf);                                     // title
    fill(s,215,18,10,6,0xffffe7);                                    // fee value
    fill(s,4,31,249,1,0);
    fill(s,4,32,249,140,0xa65138);
    fill(s,4,33,1,139,0x040408);fill(s,5,33,1,139,outer_rim_colour);fill(s,6,33,1,139,inner_rim_colour); // its left edge
    fill(s,12,40,60,6,0xdfd7cf);                                     // body text
    if(modal){
        fill(s,82,69,92,56,0x963c2c);fill(s,82,69,1,56,0);fill(s,83,69,1,53,0xef6545);
        fill(s,82,69,90,1,0);fill(s,172,69,2,56,0);fill(s,82,122,92,2,0);
        fill(s,100,80,20,6,0xdfd7cf);
    }
    return s;
}

static Screen clan_sheet(){
    Screen upper(256*192);
    upper[120*256+24]=upper[137*256+99]=0xc3d392;
    upper[156*256+105]=0x71ba82;upper[156*256+182]=0xd3c379;
    fill(upper,24,125,30,2,0x206949);fill(upper,235,157,12,2,0x188259);
    upper[130*256+115]=0x002849; // A changing occupied-slot digit.
    upper[158*256+215]=0x491810; // A changing Gil digit.
    return upper;
}
static void window_in(std::vector<uint8_t>& ram,int size,uint32_t options=0xffffffffu,uint32_t mode=0x26){
    const auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    const uint32_t manager=0x021d6920,node=0x021ddc60;
    word(0x021299ec,manager);word(manager,size?node:0);
    word(node+0x10,10|68<<16);word(node+0x14,236|56<<16);word(node+0x1a8,static_cast<uint32_t>(size));
    word(node+0x270,mode);word(node+0x274,node);word(node+0x320,options);
}
// The quest's page while the Accept question is open or on its way: 4096 is all of it.
static std::vector<uint8_t> question_ram(int size=4096){
    auto ram=pub_ram(QuestPage::notice);window_in(ram,size,0x000bffffu,0x16);
    return ram;
}
static void test_pub_ledger(){
    const Screen upper=clan_sheet(),elsewhere(256*192);
    CHECK(is_clan_sheet(upper.data()) && !is_clan_sheet(elsewhere.data()) && !is_clan_sheet(nullptr));
    const auto open=pub_ram(QuestPage::list),quest=pub_ram(QuestPage::notice),asked=question_ram();
    State s;auto roster=list_frame(1),question=notice_frame(true),notice=notice_frame(false);
    auto show=[&](const Screen& scene,const Screen& sheet){
        at_once(s,scene,&scene==&roster?open:&scene==&notice?quest:asked,{sheet.data(),nullptr,nullptr});
    };
    show(roster,upper);
    CHECK(s.roster_ledger.valid && at(s.canvas,222,206)==0xffe6a5 && at(s.canvas,302,201)==0xffe6a5);
    {   // As wide as it gets: "Misiones aceptadas", 15/15, eight digits and "guiles". All of it is there, apart from each other,
        // from the longest Sort button (up to column 125) and from Back (from 352).
        Screen wide=upper;fill(wide,25,125,79,9,0x206949);fill(wide,115,125,28,9,0x002849);
        fill(wide,168,157,55,8,0x491810);fill(wide,228,155,27,10,0x188259);
        State t;at_once(t,roster,open,{wide.data(),nullptr,nullptr});
        std::vector<std::array<int,2>> runs;
        for(int x=126;x<352;++x)if(at(t.canvas,x,205)==0xffe6a5){
            if(runs.empty() || runs.back()[1]<x-1)runs.push_back({x,x});
            runs.back()[1]=x;
        }
        CHECK((runs==std::vector<std::array<int,2>>{{138,216},{222,249},{255,309},{315,341}}));
        for(int x=126;x<133;++x)CHECK(at(t.canvas,x,205)==clear);
        CHECK(at(t.canvas,344,205)==0x321e19 && at(t.canvas,345,205)==clear);
        for(int i=0;i<question_steps;++i)at_once(t,question,asked,{wide.data(),nullptr,nullptr});
        CHECK(at(t.canvas,273,111)==0xffe6a5 && at(t.canvas,359,111)==0xffe6a5 && at(t.canvas,362,111)==0x321e19);
    }
    for(int i=0;i<question_steps;++i)show(question,elsewhere);
    CHECK(s.is_question_open && at(s.canvas,332,97)==0xffe6a5 && at(s.canvas,320,111)==0xffe6a5);
    CHECK(at(s.canvas,105,82+notice_shift)==0xdfd7cf); // The native choices stay exposed.
    for(int i=0;i<question_steps;++i)show(notice,elsewhere);
    CHECK(!s.roster_ledger.valid);
    for(int i=0;i<question_steps;++i)show(question,elsewhere);
    CHECK(at(s.canvas,332,97)!=0xffe6a5); // No reuse after acceptance or cancellation.
    s.reset();show(roster,elsewhere);CHECK(!s.roster_ledger.valid);
    // The question opens from its middle, empty, in six pictures (sizes as measured on the DS): it is drawn from the first
    // one on, and the box beside it keeps step, both ways.
    s.reset();show(roster,upper);show(notice,upper);
    const auto grown=[&](int w,int h,bool bright,bool black){
        Screen g=notice;const int x=127-w/2,y=95-h/2;
        fill(g,x,y,w,h,black?0:0x963c2c);
        if(bright)fill(g,x+(black?1:0),y+(black?1:0),w-(black?2:1),h-(black?2:1),0xef6545);
        fill(g,x+2,y+2,w-3,h-3,0x963c2c);
        return g;
    };
    const auto extent=[&](int x0,int x1,int y,auto ink){int n=0;for(int x=x0;x<x1;++x)n+=ink(at(s.canvas,x,y));return n;};
    const std::array<Screen,6> steps{grown(16,12,false,false),grown(33,25,false,false),grown(51,38,true,false),grown(68,52,false,true),grown(85,65,true,true),grown(93,71,true,true)};
    const std::array<int,6> size{16,33,51,68,85,93};
    const auto look=[&](int k){
        const int box=extent(60,200,95+notice_shift,[](uint32_t v){return v==0x963c2c || v==0xef6545 || v==0;});
        CHECK(box>=size[k]-1 && box<=size[k]+1);
        const int frame=extent(233,366,k<5?106:90,[](uint32_t v){return v==0x321e19 || v==0x976140 || v==0x683727 || v==0xffe6a5 || v==0xcba368;});
        CHECK(k<5?frame<=126*(k+1)/6 && frame>=126*(k+1)/6-4:frame>=118); // small ones are all corner
        CHECK((at(s.canvas,332,97)==0xffe6a5)==(k==5));
    };
    const auto show_step=[&](int k){
        constexpr int bigger_each_picture=768; // of 4096, in game memory
        const auto ram=question_ram(std::min(4096,bigger_each_picture*(k+1)));
        at_once(s,steps[k],ram,{upper.data(),nullptr,nullptr});
    };
    for(int k=0;k<6;++k){show_step(k);CHECK(s.is_question_open);look(k);}
    for(int k=4;k>=0;--k){show_step(k);look(k);}
    show(notice,upper);CHECK(!s.is_question_open && at(s.canvas,300,106)!=0x683727);
}

// The footer pieces: one run of their colours from each edge, copied whole to the 16:9 corners, at rest and on the way.
static void test_footers(){
    const auto draw_pill=[](Screen& s,int x,int y,int w,int h){ // cut at the screen's edges, as the game's are
        const auto put=[&](int px,int py,uint32_t v){if(px>=0 && px<256 && py<192)s[static_cast<size_t>(py*256+px)]=v;};
        for(int j=0;j<h;++j)for(int i=0;i<w;++i)put(x+i,y+j,j==0 || j==h-1 || i==0 || i==w-1?0x652c0c:i>6 && i<20 && j==6?0x3c1c1c:0xe7a634);
    };
    for(const int moved:{0,30,70}){
        Screen s(256*192,0x142c2c);
        for(int x=0;x<20;++x)s[165*256+x]=0;           // black room pixels at the edge are no footer
        draw_pill(s,-4-moved,177,106,14);draw_pill(s,222+moved/3,173,60,19);
        const Screen plain=s;                          // a page's words right beside the pieces stay behind
        for(int y=178;y<188;++y)for(int x=0;x<256;++x)if(s[static_cast<size_t>(y*256+x)]==0x142c2c && x>=103-moved && x<120-moved)s[static_cast<size_t>(y*256+x)]=0xdfd7cf;
        Canvas c(static_cast<size_t>(width)*height,clear);Layout hits;
        draw_footers(s.data(),c,&hits);
        s=plain;
        int copied=0,want=0;
        for(int y=0;y<192;++y)for(int x=0;x<256;++x)want+=s[static_cast<size_t>(y*256+x)]!=0x142c2c && y!=165;
        for(int y=0;y<height;++y)for(int x=0;x<width;++x)if(at(c,x,y)!=clear){
            ++copied;
            CHECK((x<128 || x>=256) && at(c,x,y)==s[static_cast<size_t>((y-24)*256+(x<128?x:x-128))]);
        }
        CHECK(copied==want && hits.pieces.size()==2);
        const auto sort=viewer_clan::touch(hits,width,height,10,24+184),back=viewer_clan::touch(hits,width,height,380,24+184);
        CHECK(sort.x==10 && sort.y==192+184 && back.x==252 && back.y==192+184);
    }
    Screen none(256*192,0x142c2c);Canvas c(static_cast<size_t>(width)*height,clear);Layout hits;
    draw_footers(none.data(),c,&hits);
    CHECK(hits.pieces.empty() && std::count(c.begin(),c.end(),clear)==width*height);
}

// After a dispatch the game leaves its Gil bar over the B button (measured Dec 30: rows 180 to 191, from column 159 on).
// The card's button is whole all the same, wherever the button or the bar is on its way.
static void test_back_button_under_the_gil_bar() {
    constexpr uint32_t room = 0x142c2c, outline = 0x652c0c, body = 0xe7a634, bar_edge = 0xcf6d55, bar = 0x9e3424;
    constexpr int reach[] = {25, 27, 28, 29, 30, 31, 31, 32, 32, 32, 32, 32, 31, 31, 30, 29, 28, 27, 25};
    const auto screen_with = [&](int button_by, int bar_x) {
        Screen s(256 * 192, room);
        for (int row = 0; row < 19; ++row) {
            for (int column = button_by; column < reach[row]; ++column) {
                const bool is_badge = column > 16 && column < 27 && row > 3 && row < 15;
                const uint32_t colour = column == reach[row] - 1 ? outline : is_badge ? 0xffffef : body;
                s[static_cast<size_t>((173 + row) * 256 + 255 - (column - button_by))] = colour;
            }
        }
        for (int y = 180; y < 192; ++y) {
            for (int x = bar_x; x < 256; ++x) {
                s[static_cast<size_t>(y * 256 + x)] = y == 180 || x == bar_x ? bar_edge : bar;
            }
        }
        return s;
    };
    const auto footers_of = [](const uint32_t* lower) {
        Canvas canvas(static_cast<size_t>(width) * height, clear);
        Layout hits;
        draw_footers(lower, canvas, &hits);
        CHECK(hits.pieces.size() == 1);
        return canvas;
    };
    constexpr int no_bar = 256;
    const Screen whole = screen_with(0, no_bar);
    const Screen covered = screen_with(0, 159);
    BackButton button;
    CHECK(button.uncover(covered.data()) == covered.data()); // it has never been seen whole
    CHECK(button.uncover(whole.data()) == whole.data());
    CHECK(footers_of(covered.data()) != footers_of(whole.data())); // the fault
    for (const int button_by : {0, 1, 9, 20}) {
        const Screen uncovered = screen_with(button_by, no_bar);
        CHECK(button.uncover(uncovered.data()) == uncovered.data());
        for (const int bar_x : {159, 200, 235, 250}) {
            const Screen s = screen_with(button_by, bar_x);
            const Screen before = s;
            CHECK(footers_of(button.uncover(s.data())) == footers_of(uncovered.data()));
            CHECK(s == before);
        }
    }
    const Screen only_bar = screen_with(32, 159); // the button is not there
    CHECK(button.uncover(only_bar.data()) == only_bar.data());

    // A state saved under the bar, loaded by a new session. The edges of the wide picture stand before the button.
    auto& saved = pub_resume::covered_button;
    std::vector<uint32_t> data{1};
    const auto edges = sizeof(uint32_t);
    button.uncover(whole.data(), 49);
    saved.append(data, 49); // not covered: nothing to save
    CHECK(data.size() == 1);
    button.uncover(covered.data(), 50);
    saved.append(data, 51);
    CHECK(data.size() == 1);
    saved.append(data, 50);
    const auto bytes = data.size() * sizeof(uint32_t);
    CHECK(bytes > edges && saved.read(data.data(), bytes - 4, edges) == bytes - 4 && !saved.is_loaded);
    CHECK(saved.read(data.data(), bytes, edges) == edges && saved.is_loaded);
    BackButton of_new_session;
    CHECK(footers_of(of_new_session.uncover(covered.data(), 51)) == footers_of(whole.data()) && !saved.is_loaded);
    data[2] = 200; // a row that is longer than the button
    CHECK(saved.read(data.data(), bytes, edges) == edges);
    BackButton of_damaged_state;
    CHECK(of_damaged_state.uncover(covered.data(), 51) == covered.data());
    data[1] ^= 1; // another page's part
    CHECK(saved.read(data.data(), bytes, edges) == bytes && !saved.is_loaded);
    saved = {};
}

static void test_quest_page(){
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    const auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    CHECK(quest_page(nullptr)==QuestPage::none && quest_page(ram.data())==QuestPage::none);
    word(0x021310a8,1);word(0x02130fc8,0x02200000);word(0x02200000,0x020f8434);
    word(0x022000d0,0x02201000);word(0x02201000,0x021383fc);word(0x02201084,0x0201);
    CHECK(quest_page(ram.data())==QuestPage::list);
    CHECK(quest_list(ram.data())==QuestList::roster);
    word(0x02201084,0x30002);CHECK(quest_page(ram.data())==QuestPage::list && quest_list(ram.data())==QuestList::current);
    for(const uint32_t other:{0u,3u}){ // Rumors, Clan Trials
        word(0x02201084,other);CHECK(quest_page(ram.data())==QuestPage::none && quest_list(ram.data())==QuestList::none);
    }
    word(0x022000d0,0);word(0x022000d4,0x02202000);word(0x02202000,0x0213cc28);word(0x02202084,0x00170001);
    CHECK(quest_page(ram.data())==QuestPage::notice);
    word(0x02202084,0x00050006);CHECK(quest_page(ram.data())==QuestPage::none);                             // a trial
    // Accepted (kind 4): the game's record of the quest or trial decides. Without a record there is no card.
    constexpr uint32_t table=0x02300000;
    word(0x02202084,390u<<16|4);CHECK(quest_page(ram.data())==QuestPage::none);
    word(0x021314b0,table);CHECK(quest_page(ram.data())==QuestPage::none);              // type 0: no quest has it
    word(table+390*100,2);CHECK(quest_page(ram.data())==QuestPage::notice);
    word(0x02202084,390u<<16|0x204);CHECK(quest_page(ram.data())==QuestPage::notice);   // the picture after B
    word(table+85*100,4);word(0x02202084,85u<<16|4);CHECK(quest_page(ram.data())==QuestPage::none);
    word(0x02202084,600u<<16|4);CHECK(quest_page(ram.data())==QuestPage::none);         // no such number
    // Dispatched (kind 5): in the same way.
    word(0x02202084,390u<<16|5);CHECK(quest_page(ram.data())==QuestPage::notice);
    word(0x02202084,85u<<16|5);CHECK(quest_page(ram.data())==QuestPage::none);
    word(0x02202084,1);word(0x021310a8,65);CHECK(quest_page(ram.data())==QuestPage::none);
    word(0x021310a8,1);word(0x022000d4,0x02202001);CHECK(quest_page(ram.data())==QuestPage::none);
    // The barkeeper's speech: still on the screen, over, forgotten; and the other steps of the room.
    CHECK(!is_page_coming(nullptr) && !is_page_coming(ram.data()));
    word(0x0220007c,7);word(0x022000c8,0x02203000);word(0x02203000,0x020f68b4);word(0x02203080,7);
    CHECK(!is_page_coming(ram.data()));
    word(0x02203080,13);CHECK(is_page_coming(ram.data()));
    word(0x02203000,0x020e40bc);CHECK(!is_page_coming(ram.data())); // something else
    word(0x022000c8,0);CHECK(is_page_coming(ram.data()));
    State state;const Screen room(256*192,0x181028);
    state.update(room.data(),ram.data());CHECK(state.bare && !state.visible && state.quest==QuestPage::none);
    for(const uint32_t step:{4u,5u,6u,8u,9u,10u}){word(0x0220007c,step);CHECK(!is_page_coming(ram.data()));}
    state.update(room.data(),ram.data());CHECK(!state.bare);  // another page opened: its pieces stay
}

// A window in the game's list, as on the first Dispatch: 236 wide at 10,68, growing by 768 a picture. `options`: its answers, or none.
static Rect window_on(Screen& s,int size){ // as the game draws it: black, bright and flat edges, round corners, words when it is whole
    const Rect r=viewer_prompt::grown({10,68,236,56},size);
    if(!size)return r;
    fill(s,r.x+1,r.y+1,r.w-2,r.h-2,0);fill(s,r.x+2,r.y+2,r.w-5,r.h-5,0xef6545);fill(s,r.x+3,r.y+3,r.w-6,r.h-6,0x963c2c);
    s[static_cast<size_t>((r.y+1)*256+r.x+1)]=s[static_cast<size_t>((r.y+r.h-2)*256+r.x+r.w-2)]=0x456789; // the room at two corners
    if(size==4096)fill(s,22,80,200,6,0xdfd7cf);
    return r;
}
// On page 4 the card of the destination has the colours of the question. The box with the quests and the gil must not come up
// for it, and must not stop or go back while the question opens over it.
static void test_question_over_the_destination(){
    const Screen upper=clan_sheet();
    Screen page=notice_frame(false),asked=notice_frame(true);
    for(Screen* screen:{&page,&asked}){
        fill(*screen,17,37,228,32,0x1c0c0c);fill(*screen,18,38,226,30,0x963c2c);fill(*screen,48,53,196,15,0xd77d41);
    }
    State s;
    const BoardData data{upper.data(),nullptr,nullptr};
    for(int i=0;i<8;++i)at_once(s,page,pub_ram(QuestPage::notice),data);
    CHECK(s.page==Page::notice && s.question_step==0 && !s.is_question_open);
    int before=0;
    for(int size=768;size<4096+768;size+=768){
        at_once(s,size<4096?page:asked,question_ram(std::min(size,4096)),data);
        CHECK(s.question_step==before+1);
        before=s.question_step;
    }
    CHECK(before==question_steps);
}
// The layer of messages over all pages leaves out what this page draws itself (dev_message_layer.hpp).
static void test_page_names_its_messages() {
    constexpr uint32_t window = 0x021ddc60;
    const Screen notice = notice_frame(false), question = notice_frame(true), list = list_frame(1);
    auto ram = pub_ram(QuestPage::notice);
    State page;
    for (int i = 0; i < 4; ++i) page.update(notice.data(), ram.data());
    CHECK(page.visible && !page.messages.has(window));

    window_in(ram, 768); // a message begins to open: memory is one picture ahead of the screen
    page.update(notice.data(), ram.data());
    CHECK(page.messages.has(window) && !page.messages.has(window + 0x400));
    window_in(ram, 0);
    page.update(notice.data(), ram.data()); // its last picture
    CHECK(page.messages.has(window));
    page.update(notice.data(), ram.data());
    CHECK(!page.messages.has(window));

    const auto asked = question_ram();
    page.update(question.data(), asked.data());
    page.update(question.data(), asked.data());
    CHECK(page.page == Page::notice && page.messages.has(window));

    // Over the list this page does not draw a question, so the layer must show it.
    auto over_list = pub_ram(QuestPage::list);
    window_in(over_list, 4096, 0x000bffffu, 0x16);
    State other;
    for (int i = 0; i < 4; ++i) other.update(list.data(), over_list.data());
    CHECK(other.visible && other.page == Page::list && !other.messages.has(window));
}
// A quest that can only be accepted later (kind 3): the game's record says that it is a quest. So its page is ours, and
// "This quest can be accepted in 235 days' time." is drawn once, by the page, and not a second time over it.
static void test_message_over_a_quest_for_later() {
    constexpr uint32_t table = 0x02240000, number = 488, second_tab = 2;
    const auto notice_of = [&](uint8_t type, uint32_t kind = viewer_pub_notice::later_kind) {
        auto ram = pub_ram(QuestPage::notice);
        const auto word = [&](uint32_t address, uint32_t value) {
            std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, 4);
        };
        word(0x02202084, number << 16 | kind);
        word(viewer_pub_notice::record_table_pointer, table);
        ram[table + number * viewer_pub_notice::record_bytes - viewer_shop::ram_base] = type;
        return ram;
    };
    CHECK(quest_page(notice_of(2).data()) == QuestPage::notice);
    CHECK(quest_page(notice_of(viewer_pub_notice::trial_type).data()) == QuestPage::none);
    CHECK(quest_page(notice_of(0).data()) == QuestPage::none);
    // Recent uses the same notice for both cards. At most one may claim it, even with flags in the next byte.
    const auto recent = [&](uint8_t type, uint32_t flags, QuestPage quest, viewer_pub_trials::Page trial) {
        const auto ram = notice_of(type, second_tab | flags);
        CHECK(quest_page(ram.data()) == quest);
        CHECK(viewer_pub_trials::trials_page(ram.data()) == trial);
    };
    for (const uint32_t flags : {0u, 0x0200u}) {
        recent(2, flags, QuestPage::notice, viewer_pub_trials::Page::none);
        recent(viewer_pub_notice::trial_type, flags, QuestPage::none, viewer_pub_trials::Page::notice);
        recent(0, flags, QuestPage::none, viewer_pub_trials::Page::none);
    }

    const Screen plain = notice_frame(false);
    Screen with_message = plain;
    fill(with_message, 10, 68, 236, 56, 0x963c2c);
    State s;
    for (int i = 0; i < 4; ++i) {
        s.update(plain.data(), notice_of(2).data());
    }
    auto ram = notice_of(2);
    window_in(ram, viewer_prompt::full);
    s.update(plain.data(), ram.data());
    s.update(with_message.data(), ram.data());
    CHECK(s.visible && s.over_page.now.count == 1 && s.messages.has(s.over_page.now.all[0].address));
    CHECK(at(s.canvas, 20, 100) != 0x963c2c && at(s.canvas, 10 + message_x, 80 + message_y) == 0x963c2c);
}

// F8 must show the open question and the dispatch message on the first picture, before another update.
static void test_loaded_messages() {
    const Screen upper = clan_sheet();
    const Screen question = notice_frame(true);
    const auto asked = question_ram();
    State cards;
    cards.prepare_for_loaded_state(asked.data());
    cards.update(question.data(), asked.data(), {upper.data(), nullptr, nullptr});
    CHECK(cards.visible && cards.is_question_open && cards.question_step == question_steps);
    const auto first = cards.canvas;
    cards.update(question.data(), asked.data(), {upper.data(), nullptr, nullptr});
    CHECK(cards.canvas == first);

    cards.reset();
    auto ram = quest_ram(0, 0, false);
    window_in(ram, viewer_prompt::full);
    Screen header = notice_frame(false);
    fill(header, 0, 32, 256, 160, 0x203040);
    window_on(header, viewer_prompt::full);
    cards.prepare_for_loaded_state(ram.data());
    cards.update(header.data(), ram.data());
    CHECK(cards.visible && cards.over_page.now.count == 1);
    CHECK(at(cards.canvas, message_x + 22, message_y + 80) == 0xdfd7cf);
    cards.reset();
    cards.prepare_for_loaded_state(nullptr);
    CHECK(!cards.over_page.next.count && !cards.over_page.next.question.size);
}

static void test_messages(){
    const Screen notice=notice_frame(false),question=notice_frame(true);
    Screen header=notice;                                         // Dispatch: the text has left, the room shows under the header
    for(int y=32;y<192;++y)for(int x=0;x<256;++x)header[static_cast<size_t>(y*256+x)]=0x203040;
    fill(header,0,177,12,13,0xe7a634);
    auto ram=pub_ram(QuestPage::notice);
    for(const Screen& page:{notice,header}){
        const bool whole=page==notice;
        State s;window_in(ram,0);
        put_notice(ram,0,0);
        for(int i=0;i<4;++i)s.update(notice.data(),ram.data());
        put_notice(ram,0,0,whole);
        s.update(notice.data(),ram.data());CHECK(s.page==Page::notice); // memory is one picture ahead: the text is still there
        s.update(page.data(),ram.data());
        CHECK(s.visible && s.page==(whole?Page::notice:Page::moving));  // and leaves in the same picture as on the DS
        for(int i=0;i<9;++i)s.update(page.data(),ram.data());
        CHECK(s.visible && s.page==(whole?Page::notice:Page::moving) && s.over_page.now.count==0);
        const Canvas bare=s.canvas;
        // Game memory is one picture ahead of the screen. It opens, stands for 200 pictures, longer than any limit, and closes.
        std::vector<int> sizes;for(int k=768;k<4096;k+=768)sizes.push_back(k);
        sizes.insert(sizes.end(),200,4096);for(int k=3328;k>0;k-=768)sizes.push_back(k);sizes.push_back(0);
        int now=0;
        for(const int next:sizes){
            Screen lower=page;const Rect r=window_on(lower,now);
            window_in(ram,next);s.update(lower.data(),ram.data());
            CHECK(s.visible && s.bare && !s.native_pair && s.page==(whole?Page::notice:Page::moving));
            for(int y=0;y<height;++y)for(int x=0;x<width;++x){
                const int dx=x-64,dy=y-12;
                const bool in=now && dx>r.x && dx<r.x+r.w-1 && dy>r.y && dy<r.y+r.h-1 && lower[static_cast<size_t>(dy*256+dx)]!=0x456789;
                CHECK(at(s.canvas,x,y)==(in?lower[static_cast<size_t>(dy*256+dx)]:at(bare,x,y))); // whole, and the page as it was around it
            }
            if(now)CHECK(s.hits.pieces.size()==1); // the page under it is not to be touched
            now=next;
        }
        s.update(page.data(),ram.data());CHECK(s.canvas==bare);
        if(whole)continue;
        // Then Dispatch takes the rest away: the header leaves upwards and the buttons sideways, in the pictures right after the
        // message, although it stood longer than any limit.
        for(int up=3,left=2;up<48;up+=4,left+=2){
            Screen on_way(256*192,0x203040);
            for(int y=0;y<32-up;++y)for(int x=0;x<256;++x)on_way[static_cast<size_t>(y*256+x)]=page[static_cast<size_t>((y+up)*256+x)];
            for(int y=171;y<192;++y)for(int x=0;x<40-left;++x)on_way[static_cast<size_t>(y*256+x)]=page[static_cast<size_t>(y*256+x+left)];
            put_notice(ram,up,up*notice_text_travel/notice_header_travel,false);
            at_once(s,on_way,ram);
            CHECK(s.bare && !s.native_pair && s.over_page.now.count==0 && s.hits.pieces.empty());
            const Offset head=find_notice_parts({ram.data()}).header;
            CHECK(head.on==(up<notice_header_travel) && (!head.on || (head.dx==0 && head.dy==-up)));
            CHECK(s.visible==(head.on || left<12));
        }
    }
    put_notice(ram,0,0);
    {   // The Accept question has answers: it stays the notice's own.
        State s;window_in(ram,4096,0x000bffffu,0x16);
        for(int i=0;i<8;++i)s.update(question.data(),ram.data());
        CHECK(s.page==Page::notice && s.over_page.now.count==0 && s.question_step==question_steps && at(s.canvas,83,90+notice_shift)==0xef6545);
    }
    {   // A page nobody recognises under a message: the message is shown, and then both screens, as without one.
        Screen odd(256*192,0x203040);window_on(odd,4096);
        State s;window_in(ram,4096);unsigned shown=0;
        for(int i=0;i<90;++i){s.update(odd.data(),ram.data());shown+=s.visible;CHECK(!s.visible || i==0 || at(s.canvas,30+64,81+12)==0xdfd7cf);}
        CHECK(s.native_pair && !s.visible && shown>10 && shown<=State::slide_limit);
        s.update(notice.data(),pub_ram(QuestPage::none).data());CHECK(!s.native_pair && s.over_page.now.count==0);
    }
}

// The three languages the list has been seen in: the first and last column of its headings and tab words, their first row, the
// length of the Sort button. The words themselves are made up.
struct Language {std::array<std::array<int,2>,4> heads;std::array<std::array<int,2>,3> tabs;int accent,sort;};
static const std::array<Language,3> languages{{
    {{{{15,40},{151,172},{179,200},{219,232}}},{{{24,41},{86,114},{150,174}}},33,99},     // English
    {{{{12,49},{154,172},{181,204},{214,233}}},{{{24,64},{86,123},{150,196}}},30,126},    // French
    {{{{12,39},{152,172},{183,198},{209,234}}},{{{24,55},{86,125},{150,173}}},31,126}}};  // Spanish
static Screen list_in(const Language& l,int rows,int bar_up){
    Screen from=list_frame(1),s(256*192,0x203040);
    fill(from,4,31,248,10,heading_band_colour);
    for(const auto& h:l.heads){fill(from,h[0],33,h[1]-h[0]+1,6,heading_colour);fill(from,h[0]+4,l.accent,2,1,heading_colour);}
    fill(from,20,8,215,13,tab_bar_colour);fill(from,20,21,215,1,0x863c2c);
    for(const auto& t:l.tabs)fill(from,t[0],10,t[1]-t[0]+1,9,0x6d6965);
    for(int y=0;y<192;++y)for(int x=0;x<256;++x){
        const bool in_bar=y>=6 && y<=22,in_panel=y>=28 && y<160 && x>=1 && x<255;const int to=y+(in_bar?-bar_up:rows);
        if((in_bar || in_panel) && to>=0 && to<192)s[static_cast<size_t>(to*256+x)]=from[static_cast<size_t>(y*256+x)];
    }
    fill(s,0,177,l.sort-6,14,0xe7a634);fill(s,20,180,l.sort-34,8,0xdfd7cf);fill(s,l.sort-6,178,6,12,0xff9614); // Sort, its words, its end
    fill(s,224,173,32,19,0xe7a634);
    return s;
}
static void test_board(){
    CHECK(!read_board(nullptr).on && !read_board(pub_ram(QuestPage::none).data()).on && !read_board(pub_ram(QuestPage::notice).data()).on);
    CHECK(read_board(pub_ram(QuestPage::list).data()).rest);
    for(const uint32_t other:{0u,3u})CHECK(!read_board(pub_ram(QuestPage::list,0,other).data()).on); // same part, same frame, another list
    {   // All 28 places are read, the last one too; a count that no list has decides nothing.
        auto last=pub_ram(QuestPage::list);
        const auto word=[&](uint32_t address,uint32_t value){std::memcpy(last.data()+address-0x02000000,&value,4);};
        word(0x02130fd0,0);CHECK(!read_board(last.data()).on);
        word(0x02131034,0x02204000);CHECK(read_board(last.data()).rest);
        word(0x02131034,0);word(0x02131038,0x02204000);CHECK(!read_board(last.data()).on); // the drawing order begins here
        word(0x02131034,0x02204000);word(0x021310a8,29);CHECK(!read_board(last.data()).on);
    }
    // The way in as the game takes it, and where the panel and the bar were in the picture after each value.
    const std::array<std::array<int,3>,8> in{{{0,160,32},{799,129,26},{1567,99,20},{2276,72,15},{2896,47,10},{3406,27,6},{3784,13,3},{4017,4,1}}};
    auto ram=pub_ram(QuestPage::list,1);
    const auto way=[&](int value){const uint32_t word=0x00020000u|uint32_t(value);std::memcpy(ram.data()+0x204060,&word,4);return read_board(ram.data());};
    for(const auto& p:in){const Board b=way(p[0]);CHECK(b.on && !b.rest && b.panel_rows_to_go==p[1] && b.bar_rows_to_go==p[2]);}
    for(const Language& l:languages)for(int visit=0;visit<2;++visit){
        // Memory is one picture ahead: the first picture of the page comes with the second value.
        State s;
        const Screen room(256*192,0x203040);
        auto coming=pub_ram(QuestPage::list);coming[0x204078]=3;
        for(int i=0;i<3;++i)s.update(room.data(),coming.data());
        way(in[0][0]);s.update(room.data(),ram.data());CHECK(s.bare);
        for(size_t k=0;k<in.size();++k){
            if(k+1<in.size())way(in[k+1][0]);
            const auto next=k+1<in.size()?ram:pub_ram(QuestPage::list);
            s.update(list_in(l,in[k][1],in[k][2]).data(),next.data());
            CHECK(s.page==Page::moving && s.bare && !s.native_pair && s.hits.pieces.empty());
            const int up=Offset{true,0,in[k][1]}.card_rise();
            if(60+up<height)CHECK(at(s.canvas,250,60+up)==0xebd29a && (58+up<0 || at(s.canvas,150,58+up)==(l.heads[1][0]<=166?heading_colour:0x53251f)));
        }
        for(int i=0;i<40;++i){s.update(list_in(l,0,0).data(),pub_ram(QuestPage::list).data());CHECK(s.page==Page::list && s.row==1 && !s.hits.pieces.empty());}
        // Every column of every heading and tab word is there, in the panel as on the parchment, and none runs into the next.
        const int head_to[4]={8,-16,-19,-23},note_to[4]={0,89,146,67},tab_to[3]={19,7,1};
        for(int i=0;i<4;++i){
            for(int x=l.heads[size_t(i)][0];x<=l.heads[size_t(i)][1];++x){
                CHECK(at(s.canvas,x+head_to[i],57)==heading_colour);
                if(i)CHECK(at(s.canvas,x+note_to[i],163)==0x75462c);
            }
            CHECK(at(s.canvas,l.heads[size_t(i)][1]+1+head_to[i],57)!=heading_colour && at(s.canvas,l.heads[size_t(i)][0]+4+head_to[i],l.accent+22)==heading_colour);
            if(i)CHECK(l.heads[size_t(i)][1]+note_to[i]<364);
            if(i<3)CHECK(l.heads[size_t(i)+1][0]+head_to[i+1]-l.heads[size_t(i)][1]-head_to[i]>3); // three columns of the band between two
        }
        for(size_t i=0;i<3;++i)for(int x=l.tabs[i][0];x<=l.tabs[i][1];++x)CHECK(at(s.canvas,x+tab_to[i],42)==0x6d6965);
        CHECK(l.tabs[2][1]+tab_to[2]<205);
        // The Sort button is whole, however long its words are.
        for(int x=0;x<l.sort;++x)CHECK(at(s.canvas,x,205)!=clear);
        CHECK(at(s.canvas,l.sort-1,205)==0xff9614 && at(s.canvas,l.sort,205)==clear && at(s.canvas,352,200)==0xe7a634);
    }
}

// Where the header and the text stand in each picture of the game's own slide (measured on the DS screens, in and out).
static void test_notice_way(){
    struct Step {int way,header_rows,text_rows;};
    constexpr Step steps[]={{799,33,116},{1567,25,89},{2276,18,64},{2896,12,43},{3406,7,25},{3784,4,11},{4017,1,3}};
    auto ram=pub_ram(QuestPage::notice);
    const auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    word(0x02204078,0x107);word(0x02205078,0x107);
    for(const Step& step:steps){
        word(0x02204060,uint32_t(step.way));word(0x02205060,uint32_t(step.way));
        const NoticeParts parts=find_notice_parts({ram.data()});
        CHECK(!parts.rest() && parts.header.on && parts.text.on);
        CHECK(parts.header.dy==-step.header_rows && parts.text.dy==step.text_rows && !parts.header.dx && !parts.text.dx);
        // The picture is not asked, so the slide is the same whatever the title's letters cover.
        State s;const Screen room(256*192,0x203040);
        at_once(s,room,ram);
        CHECK(s.visible && s.page==Page::moving && s.hits.pieces.empty());
        const int rim_row=30+parts.header.card_dy();                // the header's lowest line but one
        if(rim_row>=0)CHECK(at(s.canvas,200,rim_row-1)==inner_rim_colour || at(s.canvas,200,rim_row-1)==outer_rim_colour);
    }
    CHECK(find_notice_parts({pub_ram(QuestPage::notice).data()}).rest());
    CHECK(!find_notice_parts({quest_ram(0,notice_text_travel).data()}).rest() && !find_notice_parts({quest_ram(0,notice_text_travel).data()}).text.on);
    const NoticeParts dispatch=find_notice_parts({quest_ram(0,0,false).data()});  // its part says "at rest", but nothing of it is drawn
    CHECK(dispatch.header.rest() && !dispatch.text.on && !dispatch.rest() && dispatch.shown());
    CHECK(!find_notice_parts({nullptr}).shown() && !find_notice_parts({pub_ram(QuestPage::list).data()}).shown());
    // At the beginning of its way the header is still above the screen, but the text's first rows are there.
    word(0x02204060,0);word(0x02205060,0);
    CHECK(find_notice_parts({ram.data()}).shown() && find_notice_parts({ram.data()}).text.dy==notice_text_travel);
    word(0x02205078,3);
    CHECK(!find_notice_parts({ram.data()}).shown());
}

// The bare room between two pages is the game's own only when memory says so.
static void test_between(){
    const auto with=[](std::vector<uint8_t> ram,uint32_t kind,uint32_t state,int way,bool text=true){
        const auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-0x02000000,&value,4);};
        word(0x021310a8,3);word(0x02130fd0,0x02204000);word(0x02204000,kind);word(0x02204078,state);word(0x02204060,uint32_t(way));
        if(kind==notice_header_part){word(0x02205078,text?state:3);word(0x02205060,uint32_t(way));}
        return ram;
    };
    const uint32_t list_part=0x02136af8,text_part=notice_header_part;
    const auto at_list=pub_ram(QuestPage::list),at_text=with(pub_ram(QuestPage::notice),text_part,0x7fc07,0);
    auto neither=pub_ram(QuestPage::none);                      // the room itself, step 11: no list and no text
    const Screen room(256*192,0x203040),list=list_frame(1),text=notice_frame(false);
    const Language& l=languages[1];
    State s;
    const auto step=[&](const Screen& lower,const std::vector<uint8_t>& next){s.update(lower.data(),next.data());return s.between;};
    // From the list to a quest, in the game's order; memory is one picture ahead. Three bare pictures.
    for(int i=0;i<5;++i)CHECK(!step(list,at_list));
    CHECK(!step(list,with(at_list,list_part,0x107,799)));
    CHECK(!step(list_in(l,129,26),with(at_list,list_part,3,799)) && s.visible);
    CHECK(step(room,with(at_list,list_part,3,799)) && s.bare && !s.visible);
    CHECK(step(room,with(pub_ram(QuestPage::notice),text_part,3,0)));
    CHECK(step(room,with(pub_ram(QuestPage::notice),text_part,0x7fd07,0,false)));   // the header starts one picture before the text
    CHECK(step(room,with(pub_ram(QuestPage::notice),text_part,0x7fd07,799))); // on its way, nothing of it on the screen before the next one
    CHECK(!step(room,at_text));                                          // now it should be: a picture without it is told
    for(int i=0;i<5;++i)CHECK(!step(text,at_text) && s.page==Page::notice);
    // And back. A quest that is there in memory and not recognised is never the game's own bare room.
    CHECK(!step(text,with(at_text,text_part,0x7fd07,799)));
    Screen leaving=room;for(int y=0;y<24;++y)for(int x=0;x<256;++x)leaving[static_cast<size_t>(y*256+x)]=text[static_cast<size_t>((y+8)*256+x)];
    CHECK(!step(leaving,with(at_text,text_part,0x7fc03,799)) && s.visible && s.page==Page::moving);
    CHECK(step(room,with(at_list,list_part,0x107,0)));
    CHECK(!step(room,with(at_list,list_part,0x107,799)) && s.visible);
    s.reset();CHECK(!s.between);
    for(int i=0;i<60;++i)CHECK(!step(room,at_text) && !s.visible && (s.bare || i>=30)); // the old fault, up to both DS screens
    s.reset();
    for(int i=0;i<5;++i)CHECK(!step(room,neither) && !s.bare);            // not ours: the game's pieces are in the picture
}

// What stands in the rows of the list. The shapes and places are measured on the DS.
constexpr uint32_t tick_edge = 0x7d2424, tick_gold = 0xffbe24;
constexpr uint32_t title_outline = 0x3c1c1c, title_letter = 0xdfd7cf, digit = 0xffffe7;
static void add_tick(Screen& screen, int row, int down = 0) {
    const int y = row_top + row * row_step + down;
    fill(screen, 15, y - 2, 2, 1, tick_edge);
    fill(screen, 8, y - 1, 2, 11, tick_gold);
    fill(screen, 6, y + 5, 1, 4, tick_edge);
}
static void add_quest(Screen& screen, int row) {
    constexpr int longest_title = 121; // with its outline, in all three languages
    const int y = row_top + row * row_step;
    fill(screen, 13, y + 3, longest_title, 10, title_outline);
    fill(screen, 14, y + 4, longest_title - 2, 8, title_letter);
    fill(screen, 158, y + 4, 13, 8, digit); // rank
    fill(screen, 184, y + 4, 15, 8, digit); // days
    fill(screen, 212, y + 4, 22, 8, digit); // fee
}
static Canvas draw_list(const Screen& list, int row, Layout& hits, int still_down = 0) {
    Canvas canvas;
    Note note;
    Tabs words;
    draw_board(DsPicture{list.data()}, canvas, hits, row, {true, 0, 0}, {true, 0, still_down}, {}, note, words, {});
    return canvas;
}
// The rows of the list with the ground at both sides, without the headings and the paper.
constexpr Rect our_list{14, 63, 213, 120};
struct Extent {
    int left = width, top = height, right = -1, bottom = -1, count = 0;
};
static Extent extent_of(const Canvas& canvas, uint32_t colour, Rect in = our_list) {
    Extent found;
    for (int y = in.y; y < in.y + in.h; ++y) {
        for (int x = in.x; x < in.x + in.w; ++x) {
            if (at(canvas, x, y) == colour) {
                found.left = std::min(found.left, x);
                found.top = std::min(found.top, y);
                found.right = std::max(found.right, x);
                found.bottom = std::max(found.bottom, y);
                ++found.count;
            }
        }
    }
    return found;
}

// A list of seven quests has no scroll bar on the DS, and none here. With the eighth the game's own comes, with both arrows,
// and nothing else changes.
static void test_scroll_bar_of_the_list() {
    const Screen eight = list_frame(2);
    Screen seven = eight;
    fill(seven, 240, 44, 12, 112, 0xa65138);
    Layout hits_of_seven, hits_of_eight;
    const Canvas without = draw_list(seven, 2, hits_of_seven), with_bar = draw_list(eight, 2, hits_of_eight);
    using viewer_scroll_bar::arrow_colour;
    using viewer_scroll_bar::brown;
    for (const uint32_t colour : {arrow_colour, brown.thumb, brown.track}) {
        CHECK(extent_of(without, colour).count == 0);
        CHECK(extent_of(with_bar, colour).count == std::count(eight.begin(), eight.end(), colour));
    }
    const Extent arrows = extent_of(with_bar, arrow_colour);
    CHECK(arrows.left == 214 && arrows.right == 225 && arrows.top == 65 && arrows.bottom == 176);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool is_bar = x >= 214 && x <= 225 && y >= 65 && y <= 176;
            CHECK(is_bar || at(without, x, y) == at(with_bar, x, y));
        }
    }
    const auto upper_arrow = viewer_clan::touch(hits_of_eight, width, height, 219, 68);
    CHECK(upper_arrow.x == 245 && upper_arrow.y == 192 + 47);
    const auto lower_arrow = viewer_clan::touch(hits_of_eight, width, height, 219, 173);
    CHECK(lower_arrow.x == 245 && lower_arrow.y == 192 + 152);
    CHECK(viewer_clan::touch(hits_of_seven, width, height, 219, 173).x < 0);
}

// Current Quests on the same board: two tabs with longer words, a sign in the place of the fee, and no fee on the paper.
// Tab words and signs stand where they were measured on the DS (Dec 30): English, French, Spanish.
static void test_current_quests() {
    constexpr uint32_t sign_edge = 0x14140c, dark = 0x753c34, gold = 0xffe700;
    constexpr int tabs[3][4] = {{24, 60, 149, 205}, {24, 65, 150, 191}, {24, 66, 150, 208}};
    for (const auto& words : tabs) {
        Screen list = list_frame(0, false);
        fill(list, 20, 8, 215, 13, tab_bar_colour);
        fill(list, words[0], 10, words[1] - words[0] + 1, 9, 0x6d6965);
        fill(list, words[2], 10, words[3] - words[2] + 1, 9, 0x6d6965);
        fill(list, 206, 30, 34, 10, heading_band_colour);
        fill(list, 206, 44, 28, 112, 0xa65138);
        const auto add_sign = [&](int row, int first_row, int last_row, uint32_t colour) {
            const int y = row_top + row * row_step;
            fill(list, 212, y + first_row, 16, last_row - first_row + 1, sign_edge);
            fill(list, 213, y + first_row + 1, 14, last_row - first_row - 1, colour);
        };
        add_sign(0, 0, 15, gold); // the golden one reaches lower, the dark one higher
        add_sign(1, -1, 13, dark);

        State s;
        auto ram = pub_ram(QuestPage::list, 0, 2);
        for (int picture = 0; picture < 4; ++picture) {
            s.update(list.data(), ram.data());
        }
        CHECK(s.page == Page::list && s.row == 0 && s.bare && !s.native_pair);
        for (int x = words[0]; x <= words[1]; ++x) {
            CHECK(at(s.canvas, x + 19, 42) == 0x6d6965);
        }
        for (int x = words[2]; x <= words[3]; ++x) {
            CHECK(at(s.canvas, x - 10, 42) == 0x6d6965);
        }
        CHECK(words[1] + 19 < words[2] - 10 && words[3] - 10 < 205);
        for (int row = 0; row < 2; ++row) {
            const int y = row_top + row * row_step + list_down_by + (row == 0 ? 0 : -1);
            CHECK(at(s.canvas, 189, y) == sign_edge && at(s.canvas, 204, y) == sign_edge);
            CHECK(at(s.canvas, 190, y + 1) == (row == 0 ? gold : dark) && at(s.canvas, 203, y + 1) == at(s.canvas, 190, y + 1));
            CHECK(at(s.canvas, 189, y + (row == 0 ? 14 : 13)) == sign_edge);
        }
        CHECK(at(s.canvas, 190, row_top + list_down_by + 15) == sign_edge); // the last row of the golden one
        for (int y = 158; y < 180; ++y) {
            for (int x = 270; x < 312; ++x) {
                CHECK(at(s.canvas, x, y) != note_colour && at(s.canvas, x, y) != note_heading_colour);
            }
        }
        // The Quest Roster has its own three tabs again.
        for (int picture = 0; picture < 4; ++picture) {
            s.update(list_in(languages[0], 0, 0).data(), pub_ram(QuestPage::list).data());
        }
        CHECK(at(s.canvas, 86 + 7, 42) == 0x6d6965 && at(s.canvas, 150 + 1, 42) == 0x6d6965);
    }
}

// The texts of the Pub in game memory, as far as the tabs need them: "a" for the first tab of a list, "b" for the others.
static void put_tab_words(std::vector<uint8_t>& ram, uint8_t lit) {
    constexpr uint32_t group = 0x0212e4e8, texts = 0x02220000, tab_count = 11;
    const auto put = [&](uint32_t address, uint32_t value, size_t bytes) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, bytes);
    };
    put(group + 4, 17000, 2);
    put(group + 0x10, texts, 4);
    put(texts, tab_count, 2);
    for (uint32_t i = 0; i < tab_count; ++i) {
        const uint32_t entry = texts + 2 + 10 * i;
        const uint32_t offset = 2 + 10 * tab_count + 2 * i;
        put(entry, 2, 4);
        put(entry + 4, offset, 4);
        put(texts + offset, i == 6 || i == 9 ? 3 : 4, 2);
    }
    constexpr uint32_t block = 0x02230000;
    put(dev_quest_numbers::pub_block_pointer, block, 4);
    put(block + dev_quest_numbers::block_tab, lit, 1);
}

// The board is in the picture before the DS's bar shows a word of its tabs: the words come with it all the same, the
// right one lit, and an arrow at each end. The Sort strip and the B button never lie on the board.
static void test_tabs_come_with_the_board() {
    viewer_law::Font font; // a space, a full stop, and two letters with one ink pixel each, in rows 5 and 7
    font.chars = {' ', '.', 'a', 'b'};
    font.width = {2, 1, 3, 3};
    font.image = {4, 0, 18, 0, 0, 0, 22, 0, 0, 0, 26, 0, 0, 0, 34, 0, 0, 0,
                  4, 0, 0, 0, 4, 0, 0, 0, 8, 0x50, 0, 0, 3, 0, 0, 0, 8, 0x70, 0, 0, 3, 0, 0, 0};
    const BoardData data{nullptr, &font};
    constexpr uint32_t lit_ink = 0xdfd7cf, dim_ink = 0x6d6965, pressed = 0xf76524;
    constexpr int rows_to_go = 72, bar_rows_to_go = 15;
    const int up = Offset{true, 0, rows_to_go}.card_rise();
    const int top = Tabs::card_y + up;
    const std::array<std::vector<int>, 2> columns{{{43, 93, 151}, {43, 140}}};
    for (const uint32_t kind : {1u, 2u}) {
        const auto& words = columns[kind - 1];
        for (size_t lit = 0; lit < words.size(); ++lit) {
            auto ram = pub_ram(QuestPage::list, rows_to_go, kind);
            put_tab_words(ram, static_cast<uint8_t>(lit));
            const Screen lower = list_in(languages[0], rows_to_go, bar_rows_to_go);
            State s;
            at_once(s, lower, ram, data);
            CHECK(s.page == Page::moving);
            for (size_t i = 0; i < words.size(); ++i) {
                CHECK(at(s.canvas, words[i], top + (i ? 7 : 5)) == (i == lit ? lit_ink : dim_ink));
                CHECK(at(s.canvas, words[i], top + (i ? 5 : 7)) == 0x682c25); // the empty bar
            }
            for (int x = 0; x < 19; ++x) { // the right arrow is the left one's mirror picture
                for (int y = 0; y < 15; ++y) {
                    CHECK(at(s.canvas, 18 + x, top + y) == at(s.canvas, 205 + 18 - x, top + y));
                }
            }
            CHECK(at(s.canvas, 18 + 4, top + 5) == pressed && at(s.canvas, 18 + 11, top + 5) == 0xffffef);
            for (int x = 0; x < width; ++x) {
                CHECK(at(s.canvas, x, 205) != 0xe7a634);
            }
            // Without the texts nothing is invented.
            State unknown;
            at_once(unknown, lower, pub_ram(QuestPage::list, rows_to_go, kind), data);
            CHECK(at(unknown.canvas, words[0], top + 5) == 0x682c25 && at(unknown.canvas, 22, top + 5) == 0x682c25);
        }
    }
    // The footers alone, before the board: the room stays as it is. At rest they are in their corners.
    State s;
    auto coming = pub_ram(QuestPage::list);
    const uint32_t not_yet = 3;
    std::memcpy(coming.data() + 0x204078, &not_yet, 4);
    const Screen lower = list_in(languages[0], 160, 32);
    at_once(s, lower, coming, data);
    CHECK(s.visible && std::all_of(s.canvas.begin(), s.canvas.end(), [](uint32_t pixel) { return pixel == clear; }));
    at_once(s, list_in(languages[0], 0, 0), pub_ram(QuestPage::list), data);
    CHECK(at(s.canvas, 2, 205) == 0xe7a634 && at(s.canvas, width - 3, 205) == 0xe7a634);
}

// The game's arrows move to and fro. The board's own stand still until the game's are in the same place, then they go
// along. Another tab on the same board does not stop them again.
static void test_arrows_wait_for_the_games() {
    viewer_law::Font font;
    font.chars = {' ', '.', 'a'};
    font.width = {2, 1, 3};
    font.image = {4, 0, 18, 0, 0, 0, 22, 0, 0, 0, 26, 0, 0, 0, 4, 0, 0, 0, 4, 0, 0, 0, 8, 0x50, 0, 0, 3, 0, 0, 0};
    TabWords names;
    names.words = {std::string(1, 3), std::string(1, 3), std::string(1, 3)};
    names.lit = 0;
    const auto bar_with_arrows = [](int columns_in) {
        Screen s(256 * 192, 0x682c25);
        draw_tab_arrow([&](int x, int y, uint32_t colour) {
            if (x >= 0) {
                fill(s, 2 + columns_in + x, 7 + y, 1, 1, colour);
                fill(s, 235 + 18 - columns_in - x, 7 + y, 1, 1, colour);
            }
        });
        return s;
    };
    const auto arrow_ink = [](const Tabs& tabs, int x) { // the upper edge of the control pad's middle
        return tabs.layer[static_cast<size_t>(Tabs::card_y * width + x)] == 0;
    };
    const auto left_at = [&](const Tabs& tabs, int columns_in) {
        return !arrow_ink(tabs, 18 + 6 + columns_in) && arrow_ink(tabs, 18 + 7 + columns_in);
    };
    const auto right_at = [&](const Tabs& tabs, int columns_in) {
        return !arrow_ink(tabs, 205 + 12 - columns_in) && arrow_ink(tabs, 205 + 11 - columns_in);
    };
    const Offset at_rest{true, 0, 0};
    Tabs tabs;
    const auto show = [&](int columns_in) {
        const Screen s = bar_with_arrows(columns_in);
        tabs.write(&font, names);
        tabs.read({s.data()}, at_rest);
    };
    for (const int away : {2, 1, 2}) {
        show(away);
        CHECK(left_at(tabs, 0) && right_at(tabs, 0));
    }
    for (const int columns_in : {0, 1, 2, 1}) {
        names.lit = columns_in;
        show(columns_in);
        CHECK(left_at(tabs, columns_in) && right_at(tabs, columns_in));
    }
    // An arrow that never looks the same is taken over in the end.
    tabs.forget();
    int pictures = 0;
    for (; pictures < 200 && !left_at(tabs, 2); ++pictures) {
        show(2);
    }
    CHECK(pictures > 1 && pictures <= 90);
}

// The longest title is whole and ends before the rank, and the fee ends before the scroll bar.
static void test_places_in_the_list() {
    Screen list = list_frame(1);
    add_quest(list, 3);
    Layout hits;
    const Canvas canvas = draw_list(list, 1, hits);
    constexpr Rect row{14, 65 + 3 * 16, 213, 16};
    const Extent title = extent_of(canvas, title_outline, row), digits = extent_of(canvas, digit, row);
    CHECK(title.left == 21 && title.right == 141 && title.top == row.y + 3 && title.bottom == row.y + 12);
    CHECK(digits.left == 143 && digits.right == 210 && digits.count == (13 + 15 + 22) * 8);
}

// The tick of a completed quest is whole, also under the cursor and while the list is still on its way in.
static void test_ticks_in_the_list() {
    for (const int cursor : {0, 1, 3}) {
        Screen list = list_frame(cursor);
        add_quest(list, 3);
        add_tick(list, 0);
        add_tick(list, 3);
        fill(list, 60, 100, 3, 3, tick_gold); // a spot of its colour elsewhere
        Layout hits;
        const Canvas canvas = draw_list(list, cursor, hits);
        const Extent gold = extent_of(canvas, tick_gold), edge = extent_of(canvas, tick_edge);
        CHECK(gold.count == 2 * 2 * 11 && gold.left == 16 && gold.right == 17 && gold.top == 64 && gold.bottom == 122);
        CHECK(edge.count == 2 * (2 + 4) && edge.left == 14 && edge.right == 24 && edge.top == 63);
    }
    constexpr int still_down = 20;
    Screen moving(256 * 192, 0x203040);
    add_tick(moving, 1, still_down);
    Layout hits;
    const Canvas canvas = draw_list(moving, -1, hits, still_down);
    const Extent gold = extent_of(canvas, tick_gold, {0, 0, width, height});
    const int first_row = row_top + row_step - 1 + list_down_by + Offset{true, 0, still_down}.card_rise();
    CHECK(gold.count == 2 * 11 && gold.left == 16 && gold.top == first_row && hits.pieces.empty());
}

// The cursor changes the ground of the two rows that it leaves and reaches, and nothing that stands in them. The paper beside
// the list is the chosen quest's own.
static void test_cursor_moves_nothing_in_the_list() {
    const auto draw = [](int cursor) {
        Screen list = list_frame(cursor);
        for (int row = 1; row < list_rows; ++row) {
            add_quest(list, row);
            add_tick(list, row);
        }
        Layout hits;
        return draw_list(list, cursor, hits);
    };
    const auto is_ground = [](uint32_t pixel) { return pixel == panel_colour || pixel == pill_rim_colour || pixel == pill_colour; };
    const Canvas before = draw(2), after = draw(3);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < our_list.x + our_list.w; ++x) {
            const uint32_t was = at(before, x, y), is = at(after, x, y);
            CHECK(was == is || (is_ground(was) && is_ground(is)));
        }
    }
}

// Two quests with one title, one below the other: the note has the text of the one at the cursor, also in the picture in
// which memory has moved on and the screen has not.
static void test_two_quests_with_one_title() {
    constexpr int first_number = 300;
    constexpr int second_number = 7;
    constexpr uint32_t block = 0x02210000;
    constexpr uint32_t record = block + dev_quest_numbers::block_records;
    const auto memory = [&](uint8_t cursor) {
        auto ram = pub_ram(QuestPage::list);
        const auto put = [&](uint32_t address, uint32_t value, size_t bytes) {
            std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, bytes);
        };
        put(dev_quest_numbers::pub_block_pointer, block, 4);
        put(block + dev_quest_numbers::block_items, first_number, 2);
        put(block + dev_quest_numbers::block_items + 2, second_number, 2);
        put(record + 1, cursor, 1);
        put(record + dev_quest_numbers::record_count, 2, 2);
        put(record + dev_quest_numbers::record_items, block + dev_quest_numbers::block_items, 4);
        return ram;
    };
    const auto screen = [](int cursor) {
        Screen s = list_frame(cursor);
        fill(s, 20, row_top + row_step + 5, 30, 6, 0xdfd7cf); // row 1 has the title of row 0
        return s;
    };

    viewer_law::Font font; // a space, a full stop, and two letters with their one ink pixel in different rows
    font.chars = {' ', '.', 'a', 'b'};
    font.width = {2, 1, 3, 3};
    font.image = {4, 0, 18, 0, 0, 0, 22, 0, 0, 0, 26, 0, 0, 0, 34, 0, 0, 0,
                  4, 0, 0, 0, 4, 0, 0, 0, 8, 0x50, 0, 0, 3, 0, 0, 0, 8, 0x70, 0, 0, 3, 0, 0, 0};
    viewer_clan::QuestCatalog catalog;
    const uint64_t key = viewer_clan::quest_title_key(screen(0).data(), row_top, 12, 149);
    using End = viewer_clan::QuestCatalog::End;
    using dev_quest_numbers::Kind;
    catalog.entries = {{false, key, "\3", "\3", End::complete, {Kind::quest, first_number}},
                       {false, key, "\3", "\4", End::complete, {Kind::quest, second_number}}};
    const BoardData data{nullptr, &font, &catalog};
    constexpr int body_y = 60; // under the title of one line and its rule
    constexpr uint32_t note_ink = 0x512e27;
    const auto shows = [&](const State& state, int letter_row) {
        const int other_row = 12 - letter_row;
        return at(state.canvas, 239, body_y + letter_row) == note_ink &&
               at(state.canvas, 239, body_y + other_row) != note_ink;
    };

    State state;
    for (int i = 0; i < 3; ++i) state.update(screen(0).data(), memory(0).data(), data);
    CHECK(state.page == Page::list && shows(state, 5));
    state.update(screen(0).data(), memory(1).data(), data);
    CHECK(shows(state, 5));
    state.update(screen(1).data(), memory(1).data(), data);
    CHECK(shows(state, 7));

    // The clan's name stands where the text has its mark. Without a name nobody knows how the text goes on: no text.
    catalog.entries[1].body = std::string(1, dev_clan_name::mark);
    auto named = memory(1);
    named[dev_clan_name::name_address - viewer_shop::ram_base] = 4;
    State clan, nameless;
    for (int i = 0; i < 3; ++i) {
        clan.update(screen(1).data(), named.data(), data);
        nameless.update(screen(1).data(), memory(1).data(), data);
    }
    CHECK(shows(clan, 7));
    CHECK(nameless.page == Page::list && !shows(nameless, 5) && !shows(nameless, 7));

    // Without the numbers nobody can tell: the title alone, as with an older catalogue.
    State unknown;
    for (int i = 0; i < 3; ++i) unknown.update(screen(0).data(), pub_ram(QuestPage::list).data(), data);
    CHECK(unknown.page == Page::list && !shows(unknown, 5) && !shows(unknown, 7));
}

// The tab over a quest's title is whole in every colour, with and without the medal of a quest completed before, and the
// title and the headings beside it stay where they are. (The medal used to hide the pixel by which the tab was found.)
struct TabColours {
    uint32_t light, middle, dark;
};

// The rows of the tab as recorded from the DS: first column without and with the medal, and last column.
constexpr int tab_first[17] = {5, 3, 2, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, -1, -1};
constexpr int medal_first[17] = {3, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3};
constexpr int tab_last[17] = {86, 87, 87, 86, 86, 85, 85, 84, 84, 83, 83, 82, 82, 81, 81, -1, -1};
constexpr int medal_last[17] = {13, 14, 15, 16, 16, 17, 17, 17, 17, 17, 17, 16, 16, 16, 15, 14, 13};

static Screen notice_with_tab(const TabColours& colours, bool has_medal) {
    Screen screen = notice_frame(false);
    fill(screen, 0, 0, 90, 15, 0x181028); // the room
    fill(screen, 4, 13, 249, 17, 0xa24938);
    fill(screen, 8, 18, 60, 11, 0xdfd7cf);
    fill(screen, 30, 29, 6, 1, 0x3c1c1c); // the lowest row of a "g"
    for (int y = 0; y < 17; ++y) {
        if (tab_first[y] >= 0) {
            fill(screen, tab_first[y], y, tab_last[y] - tab_first[y] + 1, 1, y < 5 ? colours.light : colours.middle);
            fill(screen, 30, y, 40, 1, colours.dark); // its word
            fill(screen, tab_first[y], y, 1, 1, 0x1c0c00);
            fill(screen, tab_last[y], y, 1, 1, 0x1c0c00);
        }
        if (has_medal) {
            fill(screen, medal_first[y], y, medal_last[y] - medal_first[y] + 1, 1, 0xdf5d2c);
            fill(screen, medal_first[y], y, 1, 1, y >= 5 && y <= 10 ? 0xffd775 : 0x3c140c);
        }
    }
    return screen;
}

// The arrows and the number of the page begin above their strip, in row 164. The strip begins in row 167, in Spanish in 168.
// Those rows used to be lost under our panel. A panel's edge at the same place is no sign.
static void test_page_number_is_whole() {
    constexpr uint32_t strip = 0xff8e0c, strip_light = 0xffbe4d, strip_edge = 0x650c14, white = 0xffffef, red = 0xf76524;
    constexpr int signs_y = 164, canvas_down = height - 192;
    for (const int strip_y : {167, 168}) for (const bool has_panel_edge : {false, true}) {
        Screen screen = notice_frame(false);
        fill(screen, 0, strip_y, 108, 1, strip_edge);
        fill(screen, 0, strip_y + 1, 108, 1, strip_light);
        fill(screen, 0, strip_y + 2, 108, 9, strip);
        fill(screen, 0, strip_y + 11, 108, 1, strip_light);
        fill(screen, 0, strip_y + 12, 108, 1, strip_edge);
        fill(screen, 6, signs_y, 5, 14, 0);
        fill(screen, 7, signs_y + 1, 3, 12, white);  // an arrow
        fill(screen, 86, signs_y + 1, 6, 12, 0);
        fill(screen, 88, signs_y + 2, 3, 10, red);   // the number
        if (has_panel_edge) fill(screen, 12, signs_y + 1, 60, 1, 0);

        Canvas canvas;
        Layout hits;
        draw_notice(DsPicture{screen.data()}, canvas, hits, {true, 0, 0}, {true, 0, 0});
        const auto shown = [&](int x, int y) { return canvas[static_cast<size_t>((y + canvas_down) * width + x)]; };
        CHECK(shown(6, signs_y) == 0 && shown(8, signs_y + 1) == white && shown(8, signs_y + 2) == white);
        CHECK(shown(86, signs_y + 1) == 0 && shown(89, signs_y + 2) == red);
        CHECK(shown(40, signs_y + 1) != 0);

        // Nothing of the signs stays between the text and the footer.
        constexpr int text_goes_down = 4;
        for (int x = 6; x < 108; ++x) {
            const uint32_t* below_text = canvas.data() + (signs_y - 1 + text_goes_down) * width + x;
            CHECK(below_text[0] != 0 && below_text[width] != 0 && below_text[2 * width] != 0);
        }
    }
}

// The DS page has round corners; their last pixel lies in column 6. On our larger page it was a bright speck.
static void test_corner_of_the_ds_page_is_not_copied() {
    constexpr uint32_t frame_colour = 0xc7823c;
    constexpr int corner_x = 6, corner_y = 171, text_goes_down = 4;
    Screen screen = notice_frame(false);
    fill(screen, corner_x, corner_y, 1, 1, frame_colour);
    Canvas canvas;
    Layout hits;
    draw_notice(DsPicture{screen.data()}, canvas, hits, {true, 0, 0}, {true, 0, 0});
    CHECK((canvas[static_cast<size_t>((corner_y + text_goes_down) * width + corner_x)] & 0xffffffu) != frame_colour);
}

static void test_tab_is_whole() {
    constexpr TabColours gold{0xffdf96, 0xcfae5d, 0x24342c}, green{0xb6ef7d, 0x2c9e7d, 0x1c5565},
        orange{0xffbe65, 0xd7552c, 0x862c14};
    for (const TabColours& colours : {gold, green, orange}) {
        for (const bool has_medal : {false, true}) {
            const Screen screen = notice_with_tab(colours, has_medal);
            Canvas canvas;
            Layout hits;
            draw_notice(DsPicture{screen.data()}, canvas, hits, {true, 0, 0}, {true, 0, 0});
            for (int y = 0; y < 17; ++y) {
                const int first = has_medal ? medal_first[y] : tab_first[y];
                const int last = tab_last[y] >= 0 ? tab_last[y] : has_medal ? medal_last[y] : -1;
                for (int x = first; first >= 0 && x <= last; ++x) {
                    CHECK(at(canvas, x, y) == screen[static_cast<size_t>(y * 256 + x)]);
                }
                for (int x = 0; x < 100; ++x) CHECK(at(canvas, x, y) != 0x181028); // nothing of the room
            }
            CHECK(at(canvas, 8, 18) == 0xdfd7cf && at(canvas, 67, 20) == 0xdfd7cf);
            CHECK(at(canvas, 30, 29) == 0x3c1c1c);
            CHECK(at(canvas, 150 + added_columns, 9) == heading_colour && at(canvas, 220 + added_columns, 9) == heading_colour);
        }
    }
}

int main(){
    test_corner_of_the_ds_page_is_not_copied();
    test_tab_is_whole();
    test_page_number_is_whole();
    test_two_quests_with_one_title();
    test_scroll_bar_of_the_list();
    test_current_quests();
    test_tabs_come_with_the_board();
    test_arrows_wait_for_the_games();
    test_places_in_the_list();
    test_ticks_in_the_list();
    test_cursor_moves_nothing_in_the_list();
    test_between();
    test_board();
    test_question_over_the_destination();
    test_page_names_its_messages();
    test_loaded_messages();
    test_messages();
    test_message_over_a_quest_for_later();
    test_pub_ledger();
    test_footers();
    test_back_button_under_the_gil_bar();
    test_quest_page();
    // Synthetic equal-width font. Strings are native codes; the display measures
    // in pixels and must never cut the last word or invent a continuation.
    viewer_law::Font f;
    f.chars={' ','.','a','b','c'};f.width={2,1,3,3,3};
    const std::string first(1,3),second(1,4),sp(1,1),br(1,0),dots(3,2);
    CHECK(excerpt_lines(f,first+sp+second,8,1)==std::vector<std::string>{first+sp+second});
    CHECK(excerpt_lines(f,first+sp+second+sp+br,8,1)==std::vector<std::string>{first+sp+second});
    CHECK(excerpt_lines(f,first+sp+second+sp+first,8,1)==std::vector<std::string>{first+dots});
    auto paragraphs=excerpt_lines(f,first+br+second,8,3);
    CHECK(paragraphs.size()==2 && paragraphs[0]==first && paragraphs[1]==second);
    CHECK(excerpt_lines(f,first+br+second,8,1)==std::vector<std::string>{first+dots});
    CHECK(excerpt_lines(f,std::string(15,3),8,2)==std::vector<std::string>{dots});
    // Three dots, never four: the full stop before them goes, also one that is last only after a word was taken away.
    const std::string stop(1, 2);
    CHECK(excerpt_lines(f, first + stop + br + second, 8, 1) == std::vector<std::string>{first + dots});
    CHECK(excerpt_lines(f, first + stop + sp + second + br + second, 9, 1) == std::vector<std::string>{first + dots});
    CHECK(excerpt_lines(f, first + dots + br + second, 8, 1) == std::vector<std::string>{first + dots});
    CHECK(excerpt_lines(f, first + stop, 8, 1) == std::vector<std::string>{first + stop});
    CHECK(excerpt_lines(f,first+sp+second,8,1,false).empty()); // A substitution or v1 with no known ending.
    CHECK(excerpt_lines(f,first+sp+second+sp+first,8,1,false)==std::vector<std::string>{first+dots});
    CHECK(excerpt_lines(f,sp+br,8,1).empty());
    // "b !": the kept space is as wide as any other, but the mark takes its word with it to the next line.
    const std::string mark(1, 5), kept(1, static_cast<char>(viewer_clan::kept_space));
    using Lines = std::vector<std::string>;
    CHECK(excerpt_lines(f, first + sp + second + sp + mark, 8, 2) == (Lines{first + sp + second, mark}));
    CHECK(excerpt_lines(f, first + sp + second + kept + mark, 8, 2) == (Lines{first, second + kept + mark}));
    CHECK(viewer_clan::quest_run_width(f, second + kept + mark, 0, 3) == 8);
    auto two=excerpt_lines(f,first+sp+second+sp+first,8,2);
    CHECK(two.size()==2 && two[0]==first+sp+second && two[1]==first);
    // --- page recognition ---
    Screen list=list_frame(2);
    CHECK(find_selected_row(DsPicture{list.data()})==2);
    const Screen first_notice=notice_frame(false);
    CHECK(!is_notice_page(DsPicture{list.data()}) && is_notice_page(DsPicture{first_notice.data()}));

    // --- the list card ---
    Canvas c;Layout hits;Note note;Tabs words;
    draw_board(DsPicture{list.data()},c,hits,2,{true,0,0},{true,0,0},{},note,words,{});
    CHECK(c.size()==static_cast<size_t>(width)*height && at(c,100,0)==clear);
    CHECK(at(c,200,71+16*2)==pill_colour && at(c,200,71+16)==panel_colour);
    CHECK(at(c,240,72)==0xebd29a && at(c,0,100)==clear);
    CHECK(at(c,22,55)!=heading_colour && at(c,23,55)==heading_colour && at(c,196,55)==heading_colour && at(c,210,55)!=heading_colour);
    CHECK(at(c,28,70)==0xdfd7cf && at(c,192,70)==0xffffe7);
    CHECK(at(c,219,73)==viewer_scroll_bar::brown.thumb && at(c,219,168)==viewer_scroll_bar::brown.track);
    CHECK(at(c,19,42)==0xffffef && at(c,45,42)==0xdfd7cf);
    const auto pick=viewer_clan::touch(hits,width,height,196,65+3*16+8);
    CHECK(pick.x>=4 && pick.x<235 && pick.y==192+row_top+row_step*3+8);
    const auto tab=viewer_clan::touch(hits,width,height,97,41);
    CHECK(tab.x==90 && tab.y==192+12);
    CHECK(viewer_clan::touch(hits,width,height,250,88).x<0); // The paper never accepts a native tap.

    // --- the notice card (after the list) ---
    Screen notice=notice_frame(true);
    fill(notice,0,167,110,25,0xff9614);fill(notice,224,173,32,19,0xe7a634); // the PAGE strip and the B pill
    draw_notice(DsPicture{notice.data()},c,hits,{true,0,0},{true,0,0},NoticeHeader::quest,{82,69,92,56});
    CHECK(at(c,200,0)==0x040408 && at(c,0,0)==clear);       // the header starts at the top row (round corner)
    CHECK(at(c,5,6)==0xcfae5d);                             // the tab, from the picture
    CHECK(at(c,25,20)==0xdfd7cf);                           // title left
    CHECK(at(c,150+added_columns,9)==heading_colour && at(c,149+added_columns,9)!=heading_colour && at(c,214+added_columns,20)==0xffffe7); // columns right
    CHECK(at(c,20,42+notice_shift)==0xdfd7cf);              // body text at its place
    CHECK(at(c,100,80+notice_shift)==0xdfd7cf && at(c,83,100+notice_shift)==0xef6545); // Accept box in place
    CHECK(at(c,300,190)==panel_colour && at(c,300,200)==clear); // the panel, and the room under it
    CHECK(at(c,0,191)==0xff9614 && at(c,109,215)==0xff9614 && at(c,110,205)==clear); // PAGE strip, whole, in the corner
    CHECK(at(c,352,197)==0xe7a634 && at(c,383,215)==0xe7a634 && at(c,351,205)==clear); // B, whole, in the other
    const auto q=viewer_clan::touch(hits,width,height,105,82+notice_shift);
    CHECK(q.x==105 && q.y==192+82);                         // only the Accept box takes the stylus
    CHECK(viewer_clan::touch(hits,width,height,20,205).x<0);
    Screen plain_notice=notice_frame(false);fill(plain_notice,0,167,110,25,0xff9614);
    draw_notice(DsPicture{plain_notice.data()},c,hits,{true,0,0},{true,0,0});
    const auto next=viewer_clan::touch(hits,width,height,20,205);
    CHECK(next.x==20 && next.y==192+181);                   // without the question the footers take it too

    // --- state: hold, visits, game state ---
    const auto on_list=pub_ram(QuestPage::list),on_notice=pub_ram(QuestPage::notice),closed=pub_ram(QuestPage::none);
    auto coming=on_list;coming[0x204078]=3;                 // the list is open, its panel is not up yet or not any more
    State state;
    Screen room(256*192,0x181028);
    state.update(room.data(),closed.data());
    CHECK(!state.visible && !state.bare);
    state.update(notice.data(),closed.data());
    CHECK(!state.visible && !state.bare);                   // a notice alone (another Pub list) stays native
    state.update(list.data(),closed.data());
    CHECK(!state.visible && !state.bare);                   // the same frame without the quest page: not ours
    state.update(room.data(),coming.data());
    CHECK(!state.visible && state.bare);                    // asked before the first pixel of the page
    at_once(state,list,on_list);
    CHECK(state.visible && state.bare && state.page==Page::list && state.row==2 && !state.hits.pieces.empty());
    const Screen quest_page_now=notice_frame(false);
    at_once(state,quest_page_now,on_notice);CHECK(state.page==Page::notice);
    state.update(room.data(),on_notice.data());
    CHECK(state.visible && state.page==Page::held && state.hits.pieces.empty()); // held, no stale targets
    for(unsigned i=1;i<State::long_hold;++i)state.update(room.data(),on_notice.data());
    CHECK(state.visible && state.page==Page::held && state.bare && !state.native_pair);
    // Still open and still not recognised: both DS screens, as long as that lasts. The bare picture stays asked for.
    for(int i=0;i<90;++i){state.update(room.data(),on_notice.data());CHECK(!state.visible && state.native_pair && state.bare);}
    at_once(state,list,on_list);
    CHECK(state.visible && !state.native_pair && state.page==Page::list);
    at_once(state,quest_page_now,on_notice);
    for(unsigned i=0;i<=State::long_hold;++i)state.update(room.data(),on_notice.data());
    CHECK(state.native_pair);
    state.update(room.data(),closed.data());CHECK(!state.native_pair); // closed: the room, as always
    // An open page of which only pieces are recognised: its footers alone, its header alone.
    // It may pass for a page on its way for a moment; then both DS screens, and no piece alone ends that.
    {
        const auto feet=[](Screen s){fill(s,0,167,110,25,0xff9614);fill(s,224,173,32,19,0xe7a634);return s;};
        const Screen good_list=feet(list),good_notice=feet(notice_frame(false));
        const auto dim=[](Screen s,int y0,int y1){ // the page's own columns in colours nobody knows
            for(int y=y0;y<y1;++y)for(int x=0;x<256;++x)s[static_cast<size_t>(y*256+x)]=0x30503a;
            return s;
        };
        const Screen feet_notice=dim(good_notice,0,165),head_notice=dim(good_notice,30,165);
        Canvas pieces(static_cast<size_t>(width)*height,clear);
        CHECK(draw_footers(feet_notice.data(),pieces,nullptr));
        CHECK(!is_notice_page(DsPicture{feet_notice.data()}) && !is_notice_page(DsPicture{head_notice.data()}));
        const auto stuck=[&](const Screen& bad,const std::vector<uint8_t>& bad_ram,bool settled_before){
            const auto& ram=on_notice;const Screen& good=good_notice;
            State t;at_once(t,good_list,on_list);
            if(settled_before)at_once(t,good,ram);
            else for(unsigned i=0;i<=State::short_hold;++i)t.update(room.data(),closed.data()); // the page opens anew
            unsigned first_pair=0;
            for(unsigned i=1;i<=90;++i){
                at_once(t,bad,bad_ram);
                CHECK(t.visible!=t.native_pair && t.bare && t.hits.pieces.empty());
                if(t.native_pair && !first_pair)first_pair=i;
                CHECK(!first_pair || t.native_pair);                 // once up, the pair stays
            }
            CHECK(first_pair && first_pair<=State::slide_limit+1);
            at_once(t,good,ram);
            CHECK(t.visible && !t.native_pair && t.page==Page::notice);
            at_once(t,bad,bad_ram);CHECK(t.visible);            // a new count after every settled page
            for(int i=0;i<90;++i)at_once(t,bad,bad_ram);
            CHECK(t.native_pair);
            for(unsigned i=0;i<=State::visit_frames;++i)at_once(t,room,closed);
            CHECK(!t.visible && !t.native_pair && !t.bare && !t.is_visiting);
            return first_pair;
        };
        CHECK(stuck(feet_notice,on_notice,true)==State::long_hold+1);
        CHECK(stuck(feet_notice,on_notice,false)==State::slide_limit+1);
        CHECK(stuck(head_notice,quest_ram(0,0,false),true)==State::slide_limit+1);
        // A list that never arrives ends the same way, and is back as soon as it stands.
        State slow;const auto half=pub_ram(QuestPage::list,80);unsigned shown=0;
        for(int i=0;i<90;++i){slow.update(good_list.data(),half.data());shown+=slow.visible;CHECK(slow.visible!=slow.native_pair);}
        CHECK(shown==State::slide_limit && slow.native_pair);
        at_once(slow,good_list,on_list);CHECK(slow.page==Page::list && !slow.native_pair);
    }
    state.reset();at_once(state,list,on_list);
    at_once(state,notice,on_notice);
    CHECK(state.page==Page::notice && state.bare);
    for(unsigned i=0;i<State::short_hold;++i)state.update(room.data(),closed.data());
    CHECK(state.visible);
    state.update(room.data(),closed.data());
    CHECK(!state.visible && !state.bare && state.is_visiting);    // gone after the short hold once the page is closed
    for(unsigned i=0;i<State::visit_frames;++i)state.update(room.data(),closed.data());
    CHECK(!state.is_visiting);                                    // the visit ends with no Pub piece on screen
    // The page stays open without a piece of it on screen (somebody speaks): the game's pieces come back, once.
    state.reset();
    for(unsigned i=0;i<State::visit_frames;++i){state.update(room.data(),coming.data());CHECK(state.bare);}
    for(unsigned i=0;i<3*State::visit_frames;++i){state.update(room.data(),coming.data());CHECK(!state.bare);}
    // Absent selection clears an old row rather than displaying another quest.
    Screen blink=list;fill(blink,12,row_top+2*row_step+2,224,12,0xa65138);
    at_once(state,list,on_list);state.update(blink.data(),on_list.data());
    CHECK(state.row==-1);
    // Stylus on the overlay: covered card pixels map; the room around it is not covered.
    bool covered=false;
    state.update(list.data(),on_list.data());
    state.touch(1920,1080,960,5,covered);CHECK(!covered);
    const auto r=state.touch(1920,1080,196*5,(65+8)*5,covered);
    CHECK(covered && r.x>=4 && r.x<235 && r.y==192+row_top+8);
    // --- slides: the bar comes down from the top, the panel up from below, all on the lower screen ---
    {
        const auto moved=[&](const Screen& from,int bar_dy,int dy){
            Screen w(256*192,0x203040);
            for(int y=0;y<192;++y)for(int x=0;x<256;++x){
                const uint32_t v=from[y*256+x];
                const bool in_bar=y>=6 && y<=22;
                const int ty=y+(in_bar?bar_dy:dy);
                if((in_bar || (y>=28 && y<160 && x>=1 && x<255)) && ty>=0 && ty<192)w[ty*256+x]=v;
            }
            fill(w,0,177,40,13,0xe7a634);              // Y Sort on its way in
            return w;
        };
        const Screen settled=list_frame(1);
        const auto w=moved(settled,-8,40);
        const DsPicture src{w.data()};
        const auto way=[](int rows){return pub_ram(QuestPage::list,rows);};
        const Board place=read_board(way(40).data());
        CHECK(place.on && !place.rest && place.panel_rows_to_go==40 && place.bar_rows_to_go==8);
        const Offset pan{true,0,40};
        CHECK(find_selected_row(src,pan)==1);
        State moving;
        moving.update(w.data(),closed.data());CHECK(!moving.visible);
        at_once(moving,w,way(40));
        CHECK(moving.visible && moving.bare && moving.page==Page::moving && moving.hits.pieces.empty() && moving.row==1);
        CHECK(pan.card_rise()==83);
        CHECK(at(moving.canvas,250,80+83)==0xebd29a && at(moving.canvas,200,35)==clear);
        CHECK(at(moving.canvas,100,5)==clear && at(moving.canvas,0,5)==clear); // nothing is laid over the room any more
        CHECK(at(moving.canvas,45,42+83)==0xdfd7cf && at(moving.canvas,45,42-9)==clear); // the tabs travel with the panel
        {
            // The bar's own reds are not copied with the words, and a word that is partly above the DS screen is left out, or
            // stays as it was read when it was whole.
            Screen tinted=settled;
            for(int x=150;x<178;++x)tinted[21*256+x]=0x8e4528;
            State t;at_once(t,moved(tinted,-15,72),way(72));
            const int far=(72*9+2)/5+11;
            CHECK(t.page==Page::moving && at(t.canvas,45,42+far)!=0xdfd7cf && at(t.canvas,19,42+far)!=0xffffef);
            at_once(t,tinted,on_list);
            CHECK(t.page==Page::list && at(t.canvas,45,42)==0xdfd7cf && at(t.canvas,19,42)==0xffffef);
            for(int x=151;x<179;++x)CHECK(at(t.canvas,x,50)!=0x8e4528);
            at_once(t,moved(tinted,-15,72),way(72));
            CHECK(t.page==Page::moving && at(t.canvas,45,42+far)==0xdfd7cf && at(t.canvas,19,42+far)==0xffffef);
            // The bar comes down (tops at -15, -8, -3 and 6 of its 17 rows): the words and both arrows are in the card from the
            // same picture on, and none is gone again later. The arrows' ink begins in row 7, the words' in row 10.
            Screen with_arrows=settled;fill(with_arrows,3,7,10,9,0xffffef);fill(with_arrows,237,7,10,9,0xffffef);
            State u;
            for(int visit=0;visit<2;++visit){
                bool before=false;
                for(const int up:{-24,-15,-11,-10,-9,-8,-7,-3,0}){
                    const int distance=-up*5,low=(distance*9+2)/5+std::min(distance,11);
                    at_once(u,up?moved(with_arrows,up,distance):with_arrows,way(distance));
                    const auto dot=[&](int x,int y){return y<height?at(u.canvas,x,y):clear;};
                    const bool word=dot(45,42+low)==0xdfd7cf,left=dot(19,40+low)==0xffffef,right=dot(207,40+low)==0xffffef;
                    CHECK(word==(up>=-10) && left==word && right==word && (!before || word));before=word;
                    // Whole from the second visit on; the very first time its rows above the DS screen are missing.
                    if(word)CHECK((dot(19,36+low)==0xffffef)==(visit || up>=-7) && (dot(207,36+low)==0xffffef)==(visit || up>=-7));
                }
                for(unsigned i=0;i<=State::visit_frames+1;++i)u.update(room.data(),closed.data());
                CHECK(!u.is_visiting);
            }
        }
        CHECK(at(moving.canvas,0,201)==clear && at(moving.canvas,39,213)!=0xe7a634); // the board is still over the footers' place
        // Only a footer left: without the board it is not shown.
        Screen last=room;fill(last,0,177,12,13,0xe7a634);
        moving.update(last.data(),coming.data());
        CHECK(moving.visible && moving.page==Page::moving && at(moving.canvas,11,205)!=0xe7a634 && at(moving.canvas,100,100)==clear);
        // Slid away: nothing is held over the room.
        moving.update(room.data(),coming.data());
        CHECK(!moving.visible && moving.bare && moving.is_visiting);
        // The words on the parchment and the Quests Accepted strip travel with the panel: each picture of the way shows
        // the settled one, moved. On the way back from a quest a row that is still off screen has its last words.
        const Screen sheet=clan_sheet();
        const auto on_paper=[&](const Canvas& rest,const Canvas& shown,int up,bool is_whole){
            int seen=0;
            for(int y=30;y+up<176;++y)for(int x=233;x<370;++x){ // above the footers, whose places are fixed
                const bool ink=at(rest,x,y)==0x512e27;seen+=ink;
                if(is_whole?at(shown,x,y+up)!=at(rest,x,y):ink && at(shown,x,y+up)==0x512e27)return -1;
            }
            return seen;
        };
        for(const int row:{0,5}){
            const Screen from=list_frame(row);
            State known;at_once(known,from,on_list,{sheet.data(),nullptr,nullptr});
            const Canvas rest=known.canvas;
            CHECK(at(rest,222,206)==0xffe6a5 && (row || on_paper(rest,rest,0,true)>20));
            State fresh;
            for(int dy=90;dy>0;--dy){
                known.slide_pictures=fresh.slide_pictures=0;             // every height once, more pictures than any slide has
                const auto step=moved(from,-(dy+4)/5,dy);
                const int up=Offset{true,0,dy}.card_rise();
                at_once(known,step,way(dy),{sheet.data(),nullptr,nullptr});
                CHECK(known.page==Page::moving && on_paper(rest,known.canvas,up,true)>=0);
                CHECK(206+up>=height || at(known.canvas,222,206+up)==0xffe6a5);
                at_once(fresh,step,way(dy),{sheet.data(),nullptr,nullptr});
                const bool whole=row_top+row*row_step+dy+row_step<=192;
                CHECK(fresh.page==Page::moving && on_paper(rest,fresh.canvas,up,whole)>=0);
            }
        }
        {
            // R on an open quest turns to the next one: on the way back the low row's old words are not shown.
            const Screen from=list_frame(5);
            State turned;at_once(turned,from,on_list);
            const Canvas rest=turned.canvas;
            Screen first_quest=notice_frame(false),second_quest=first_quest;
            fill(first_quest,10,18,40,2,0xdfd7cf);fill(second_quest,10,18,60,2,0xdfd7cf);
            const auto back=moved(from,-15,72);
            const int up=(72*9+2)/5+11;
            turned.update(first_quest.data(),on_notice.data());turned.update(first_quest.data(),on_notice.data());
            State same=turned;at_once(same,back,way(72));
            CHECK(same.row==5 && on_paper(rest,same.canvas,up,true)>=0);
            turned.update(second_quest.data(),on_notice.data());at_once(turned,back,way(72));
            CHECK(turned.row==-1 && turned.note.row==-1 && turned.page==Page::moving);
        }
        {
            // Back from Dispatch: the visit is long over and the quest slides in without the list. It is ours from its first
            // piece on. The same pictures without the quest in game memory (a trial's notice) stay native.
            const Screen quest_frame=notice_frame(false);
            State back,other;
            at_once(back,settled,on_list);at_once(other,settled,on_list);
            for(unsigned i=0;i<100;++i){back.update(room.data(),closed.data());other.update(room.data(),closed.data());}
            CHECK(!back.is_visiting && !back.visible && !back.bare);
            for(int dy=126;dy>=0;dy-=18){
                Screen in(256*192,0x203040);
                for(int y=0;y<192;++y)for(int x=0;x<256;++x){
                    const bool head=y<30;const int to=y+(head?-dy/4:dy);
                    if(y<172 && to>=0 && to<192 && (head?to<30-dy/4:to>=32+dy))in[static_cast<size_t>(to*256+x)]=quest_frame[static_cast<size_t>(y*256+x)];
                }
                if(dy)for(int y=33+dy;y<192;++y){in[static_cast<size_t>(y*256+4)]=0x040408;in[static_cast<size_t>(y*256+5)]=outer_rim_colour;in[static_cast<size_t>(y*256+6)]=inner_rim_colour;}
                else in=quest_frame;
                at_once(back,in,quest_ram(dy/4,dy));other.update(in.data(),closed.data());
                CHECK(back.visible && back.is_visiting && back.bare && back.page==(dy?Page::moving:Page::notice));
                CHECK(!other.visible && !other.is_visiting && !other.bare);
            }
        }
        test_notice_way();
    }
    std::puts("dev_window_pub_cards: PASS");
    return 0;
}
