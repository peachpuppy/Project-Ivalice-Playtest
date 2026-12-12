// Widescreen Pub quest list and notice cards (dev_pub_cards.hpp). Authored pixels only: every
// frame below is drawn by this test from the colour constants; nothing comes from a game.
#include "dev_pub_cards.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void check(bool value,int line){
    if(!value){std::fprintf(stderr,"Pub card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

using namespace viewer_pub_cards;
using Screen=std::vector<uint32_t>;
static void fill(Screen& s,int x,int y,int w,int h,uint32_t v){
    for(int j=0;j<h;++j)for(int i=0;i<w;++i)s[(y+j)*256+x+i]=v;
}
static uint32_t at(const Canvas& c,int x,int y){return c[static_cast<size_t>(y)*width+x];}

// A settled quest list: tab bar, list panel with QUEST and FEE headings, one title, one number,
// the selection pill on `row`, a scroll thumb over the first half of the track.
static Screen list_frame(int row,bool fee=true){
    Screen s(256*192,0x18142c);
    fill(s,0,6,256,1,0);fill(s,0,7,256,1,bar_lit);fill(s,0,8,256,13,bar);fill(s,0,21,256,1,0x863c2c);fill(s,0,22,256,1,0);
    fill(s,3,12,10,4,0xffffef);                 // a "D-pad" glyph
    fill(s,26,10,8,8,0xdfd7cf);                 // the selected tab's lettering
    fill(s,1,28,254,1,0x040408);fill(s,2,29,252,1,rim_outer);fill(s,2,30,252,1,rim_inner);
    fill(s,4,31,247,10,heading_band);         // the band spans columns 4..250
    fill(s,15,33,26,6,heading_ink);             // QUEST
    fill(s,152,33,18,6,heading_ink);            // RANK
    fill(s,180,33,18,6,heading_ink);            // DAYS
    if(fee)fill(s,218,33,13,6,heading_ink);     // FEE
    fill(s,3,41,250,118,0xa65138);              // the see-through body
    fill(s,12,row_top+row*row_step+2,224,12,pill);
    fill(s,20,row_top+5,30,6,0xdfd7cf);         // row 0 title
    fill(s,214,row_top+5,10,6,0xffffe7);        // row 0 fee
    fill(s,244,46,2,4,arrow);fill(s,244,150,2,4,arrow);
    fill(s,241,track_top,8,47,thumb);fill(s,241,track_top+47,8,47,track);
    return s;
}
static Screen notice_frame(bool modal){
    Screen s(256*192,0x181028);
    fill(s,4,2,249,1,0x040408);fill(s,4,3,249,28,0xa24938);
    fill(s,90,7,158,6,heading_band);           // ends at column 247
    fill(s,150,8,20,4,heading_ink);fill(s,190,8,20,4,heading_ink);fill(s,220,8,20,4,heading_ink); // RANK FEE DAYS
    fill(s,0,7,1,1,0x1c0c00);fill(s,1,2,80,11,0xcfae5d);              // the tab
    fill(s,20,18,30,6,0xdfd7cf);                                     // title
    fill(s,214,18,10,6,0xffffe7);                                    // fee value
    fill(s,4,31,249,1,0);
    fill(s,4,32,249,140,0xa65138);
    fill(s,12,40,60,6,0xdfd7cf);                                     // body text
    if(modal){
        fill(s,82,69,92,56,0x963c2c);fill(s,82,69,1,56,0);fill(s,83,69,1,53,0xef6545);
        fill(s,82,69,90,1,0);fill(s,172,69,2,56,0);fill(s,82,122,92,2,0);
        fill(s,100,80,20,6,0xdfd7cf);
    }
    return s;
}

static void test_pub_ledger(){
    Screen upper(256*192),elsewhere(256*192);
    upper[120*256+24]=upper[137*256+99]=0xc3d392;
    upper[156*256+105]=0x71ba82;upper[156*256+182]=0xd3c379;
    fill(upper,24,125,30,2,0x206949);fill(upper,235,157,12,2,0x188259);
    upper[130*256+115]=0x002849; // A changing occupied-slot digit.
    upper[158*256+215]=0x491810; // A changing Gil digit.
    CHECK(clan_ledger(upper.data()) && !clan_ledger(elsewhere.data()) && !clan_ledger(nullptr));
    State s;auto roster=list_frame(1),question=notice_frame(true),notice=notice_frame(false);
    auto show=[&](const Screen& scene,const Screen& sheet){
        s.update(scene.data(),nullptr,256,nullptr,{sheet.data(),nullptr,nullptr});
    };
    show(roster,upper);
    CHECK(s.roster_ledger.valid && at(s.canvas,218,206)==0xffe6a5 && at(s.canvas,286,201)==0xffe6a5);
    show(question,elsewhere);
    CHECK(s.accept_open && at(s.canvas,332,97)==0xffe6a5 && at(s.canvas,322,111)==0xffe6a5);
    CHECK(at(s.canvas,105,82+notice_shift)==0xdfd7cf); // The native choices stay exposed.
    show(notice,elsewhere);CHECK(!s.roster_ledger.valid);
    show(question,elsewhere);CHECK(at(s.canvas,332,97)!=0xffe6a5); // No reuse after acceptance or cancellation.
    s.reset();show(roster,elsewhere);CHECK(!s.roster_ledger.valid);
}

int main(){
    test_pub_ledger();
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
    CHECK(excerpt_lines(f,first+sp+second,8,1,false).empty()); // A substitution or v1 with no known ending.
    CHECK(excerpt_lines(f,first+sp+second+sp+first,8,1,false)==std::vector<std::string>{first+dots});
    CHECK(excerpt_lines(f,sp+br,8,1).empty());
    auto two=excerpt_lines(f,first+sp+second+sp+first,8,2);
    CHECK(two.size()==2 && two[0]==first+sp+second && two[1]==first);
    // --- page recognition ---
    Screen list=list_frame(2);
    CHECK(list_page(list.data()) && list_row(list.data())==2);
    CHECK(!list_page(list_frame(2,false).data()));          // Accepted / Dispatched: no FEE column
    Screen no_bar=list;fill(no_bar,0,6,256,17,0x18142c);
    CHECK(!list_page(no_bar.data()));                       // Rumors / Clan Trials: no tab bar
    Screen shop=list;fill(shop,204,33,8,6,heading_ink);
    CHECK(!list_page(shop.data()));                         // the Shop's EQUIPPED fills the gap before FEE
    CHECK(!notice_page(list.data()) && notice_page(notice_frame(false).data()));
    CHECK(!list_page(notice_frame(false).data()));

    // --- the list card ---
    Canvas c;Layout hits;
    draw_board(source(list.data(),nullptr,256),list.data(),c,hits,2,{true,0,0},{true,0,0},{},{});
    CHECK(c.size()==static_cast<size_t>(width)*height && at(c,100,0)==clear);
    CHECK(at(c,200,71+16*2)==pill && at(c,200,71+16)==panel_ink);
    CHECK(at(c,240,72)==0xebd29a && at(c,0,100)==clear);
    CHECK(at(c,19,55)!=heading_ink && at(c,20,55)==heading_ink && at(c,198,55)==heading_ink);
    CHECK(at(c,26,70)==0xdfd7cf && at(c,196,70)==0xffffe7);
    CHECK(at(c,221,69)==thumb && at(c,221,168)==track);
    CHECK(at(c,19,42)==0xffffef && at(c,45,42)==0xdfd7cf);
    const auto pick=viewer_clan::touch(hits,width,height,196,65+3*16+8);
    CHECK(pick.x>=4 && pick.x<235 && pick.y==192+row_top+row_step*3+8);
    const auto tab=viewer_clan::touch(hits,width,height,97,41);
    CHECK(tab.x==90 && tab.y==192+12);
    CHECK(viewer_clan::touch(hits,width,height,250,88).x<0); // The paper never accepts a native tap.

    // --- the notice card (after the list) ---
    Screen notice=notice_frame(true);
    std::vector<uint32_t> wide(342*192,0x203040);
    for(int y=0;y<192;++y)std::memcpy(wide.data()+y*342+43,notice.data()+y*256,256*4);
    for(int y=176;y<190;++y)for(int x=50;x<120;++x)wide[y*342+x]=0xff8e0c; // the live PAGE strip
    CHECK(modal_box(notice.data()).x==82 && modal_box(notice.data()).w==92);
    draw_notice(notice.data(),wide.data(),342,c,hits);
    CHECK(at(c,200,0)==0x040408 && at(c,0,0)==clear);       // the header starts at the top row (round corner)
    CHECK(at(c,5,6)==0xcfae5d);                             // the tab, from the picture
    CHECK(at(c,25,20)==0xdfd7cf);                           // title left
    CHECK(at(c,150+shift+2,9)==heading_ink && at(c,214+shift,20)==0xffffe7); // columns right
    CHECK(at(c,20,42+notice_shift)==0xdfd7cf);              // body text at its place
    CHECK(at(c,100,80+notice_shift)==0xdfd7cf && at(c,83,100+notice_shift)==0xef6545); // Accept box in place
    CHECK(at(c,300,190)!=clear);                            // covers the game's lower panel edge
    CHECK(at(c,(60*width)/342,(180*height)/192)==clear);   // the live footer shows through
    const auto q=viewer_clan::touch(hits,width,height,105,82+notice_shift);
    CHECK(q.x==105 && q.y==192+82);                         // only the Accept box takes the stylus

    // --- state: hold, visits, game state ---
    State state;
    Screen room(256*192,0x181028);
    state.update(notice.data(),wide.data(),342,nullptr);
    CHECK(!state.visible);                                  // a notice alone (another Pub list) stays native
    state.update(list.data(),nullptr,256,nullptr);
    CHECK(state.visible && state.page==Page::list && state.row==2 && !state.hits.pieces.empty());
    state.update(room.data(),nullptr,256,nullptr);
    CHECK(state.visible && state.page==Page::held && state.hits.pieces.empty()); // held, no stale targets
    state.update(notice.data(),wide.data(),342,nullptr);
    CHECK(state.page==Page::notice);
    for(unsigned i=0;i<State::short_hold;++i)state.update(room.data(),nullptr,256,nullptr);
    CHECK(state.visible);
    state.update(room.data(),nullptr,256,nullptr);
    CHECK(!state.visible && state.visit);                   // gone after the short hold without game state
    for(unsigned i=0;i<State::visit_frames;++i)state.update(room.data(),nullptr,256,nullptr);
    CHECK(!state.visit);                                    // the visit ends with no Pub piece on screen
    // With game state: the list widget keeps the card up through a long transition.
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
    word(0x021310a8,2);word(0x02130fc8,0x02200000);word(0x02130fcc,0x02200010);
    word(0x02200000,0x020def9c);word(0x02200010,0x021383fc);
    CHECK(pub_owner(ram.data()).list && !pub_owner(ram.data()).notice && pub_owner(ram.data()).known);
    state.update(list.data(),nullptr,256,ram.data());
    for(int i=0;i<60;++i)state.update(room.data(),nullptr,256,ram.data());
    CHECK(state.visible && state.page==Page::held);
    word(0x02200010,0x0213cc28);
    CHECK(pub_owner(ram.data()).notice);
    word(0x021310a8,1);                                    // the Pub's widgets are gone
    for(unsigned i=0;i<=State::short_hold;++i)state.update(room.data(),nullptr,256,ram.data());
    CHECK(!state.visible);
    // Absent selection clears an old row rather than displaying another quest.
    Screen blink=list;fill(blink,12,row_top+2*row_step+2,224,12,0xa65138);
    state.update(list.data(),nullptr,256,nullptr);state.update(blink.data(),nullptr,256,nullptr);
    CHECK(state.row==-1);
    // Stylus on the overlay: covered card pixels map; the room around it is not covered.
    bool covered=false;
    state.update(list.data(),nullptr,256,nullptr);
    state.touch(1920,1080,960,5,covered);CHECK(!covered);
    const auto r=state.touch(1920,1080,196*5,(65+8)*5,covered);
    CHECK(covered && r.x>=4 && r.x<235 && r.y==192+row_top+8);
    // --- slides: the game moves the bar down from the top and the panel along a curve ---
    {
        const auto moved=[&](const Screen& from,int bar_dy,int dx,int dy){
            std::vector<uint32_t> w(342*192,0x203040);
            for(int y=0;y<192;++y)for(int x=0;x<256;++x){
                const uint32_t v=from[y*256+x];
                const bool in_bar=y>=6 && y<=22;
                const int ty=y+(in_bar?bar_dy:dy),tx=x+43+(in_bar?0:dx);
                if(y>=28 && y<160 && x>=1 && x<255 && ty>=0 && ty<192 && tx>=0 && tx<342)w[ty*342+tx]=v;
                if(in_bar && ty>=0 && ty<192)w[ty*342+x+43]=v;
            }
            return w;
        };
        const Screen settled=list_frame(1);
        auto w=moved(settled,-9,-27,40);
        Screen centre(256*192);
        for(int y=0;y<192;++y)std::memcpy(centre.data()+y*256,w.data()+y*342+43,256*4);
        const Src src=source(centre.data(),w.data(),342);
        CHECK(!list_page(src));
        const Off pan=panel_at(src),b=bar_at(src);
        CHECK(pan.on && pan.dx==-27 && pan.dy==40 && b.on && b.dx==0 && b.dy==-9);
        CHECK(list_row(src,pan)==1);
        State moving;
        moving.update(centre.data(),w.data(),342,nullptr);
        CHECK(moving.visible && moving.page==Page::moving && moving.hits.pieces.empty() && moving.row==1);
        // The card's pieces moved by the same amount on the card grid (342 -> 384, 192 -> 216).
        CHECK(pan.cx()==-30 && pan.cy()==45 && b.cy()==-10);
        CHECK(at(moving.canvas,250,80+45)==0xebd29a && at(moving.canvas,100,5)==0x71442f && at(moving.canvas,0,5)==clear);
        CHECK(at(moving.canvas,200,panel_y+5)==clear);
        // Slid away: nothing is held over the room.
        moving.update(room.data(),nullptr,256,nullptr);
        CHECK(!moving.visible && moving.visit);
        // The notice body slides the same way; the header straight down.
        Screen n=notice_frame(false);
        std::vector<uint32_t> nw(342*192,0x203040);
        for(int y=0;y<192;++y)for(int x=0;x<256;++x){
            const int ty=y<32?y-4:y+30,tx=x+43+(y<32?0:-20);
            if(ty>=0 && ty<192 && tx>=0)nw[ty*342+tx]=n[y*256+x];
        }
        for(int y=63;y<192;++y){nw[y*342+43+4-20]=0x040408;nw[y*342+43+5-20]=rim_outer;nw[y*342+43+6-20]=rim_inner;}
        Screen nc(256*192);
        for(int y=0;y<192;++y)std::memcpy(nc.data()+y*256,nw.data()+y*342+43,256*4);
        const Src ns=source(nc.data(),nw.data(),342);
        const Off h=header_at(ns),body=body_at(ns);
        CHECK(!notice_page(ns) && h.on && h.dx==0 && h.dy==-4 && body.on && body.dx==-20 && body.dy==30);
        moving.update(nc.data(),nw.data(),342,nullptr);
        CHECK(moving.visible && moving.page==Page::moving);
    }
    std::puts("dev_window_pub_cards: PASS");
    return 0;
}
