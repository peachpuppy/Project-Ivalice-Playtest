// Widescreen Auction House: the page readers (runtime/dev_window_auction.hpp) and the v0.4.3 house card
// (runtime/dev_auction_house.hpp). Authored pages only: the palette and places of the Moorabella / Camoa /
// Fluorgis house pages (ground 0x924959, area bands every 32 px from row 50, champ pills at x 145..255),
// with blocks of the text colours standing in for the game's glyphs.
#include "dev_auction_house.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_auction;
namespace house=viewer_auction_house;
using Screen=std::vector<uint32_t>;

static void put(Screen& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256u+static_cast<size_t>(x)]=c;}
static void block(Screen& s,int x,int y,int w,int h,uint32_t c){for(int j=0;j<h;++j)for(int i=0;i<w;++i)put(s,x+i,y+j,c);}
// "Glyphs": columns of outline and fill, one blank column after every 5, a 3-column space after every 30.
static void text(Screen& s,int x,int y,int w,uint32_t fill=0xdbd3cb,uint32_t outline=0x381818){
    for(int i=0;i<w;++i){
        if(i%6==5 || i%33>=30)continue;
        for(int j=0;j<12;++j)put(s,x+i,y+j,(i+j)%3==0?outline:fill);
    }
}
struct Page {int rows=3;int own=-1;int area_w=50,champ_w=60;int champ_x=141,champ_label=39;bool crown=true;bool arrow=false;int arrow_row=0;};
// A house page as the game draws it (the probes of viewer_hud::auction_page included).
static Screen page(const Page& o){
    Screen s(256u*192u,0x924959u);
    block(s,0,0,256,23,0xb26971);put(s,9,0,0x594979);put(s,246,0,0x594979);put(s,80,0,0x924959);put(s,100,20,0x924959);
    put(s,182,18,0x924959);
    text(s,80,3,96);                                             // "Camoa Auction House"
    block(s,8,25,242,15,0x612841);text(s,16,26,31);              // Tokens bar, "Tokens"
    for(int k=0;k<3;++k){block(s,109+48*k,26,9,10,0x49badb);block(s,121+48*k,26,20,10,0xfbfbeb);} // coin and "x06"
    block(s,17,47,30,7,0xf38a10);block(s,o.champ_x,47,o.champ_label,7,0xf38a10); // AREA, CHAMP
    put(s,17,47,0x511828);put(s,o.champ_x+o.champ_label-1,53,0x511828);
    for(int r=0;r<o.rows;++r){
        const int sy=55+32*r;
        block(s,6,sy-5,250,28,0x692849);block(s,6,sy+22,250,1,0x200810);
        block(s,20,sy+3,14,14,0x512030);                          // the bubble behind the name
        text(s,24,sy+4,o.area_w);
        if(r==o.own){block(s,145,sy+1,111,16,0xf3a259);block(s,147,sy+2,109,14,0xa24951);}
        else block(s,145,sy+2,111,14,0x8a4159);
        text(s,152,sy+4,o.champ_w);
        if(o.crown && r==o.own)block(s,5,sy+5,11,10,0xfbc351);
        if(o.arrow && r==o.arrow_row)block(s,2,sy,11,17,0xeb8a00);   // the arrow: x 2..12, rows sy..sy+16 (frame 4300)
    }
    return s;
}
static int tally(const std::vector<uint32_t>& c,house::Rect r,uint32_t colour){
    int n=0;
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)n+=(c[static_cast<size_t>(y*house::width+x)]&0xffffffu)==colour;
    return n;
}
static int tally(const Screen& s,int x0,int y0,int w,int h,uint32_t colour){
    int n=0;
    for(int y=y0;y<y0+h;++y)for(int x=x0;x<x0+w;++x)n+=s[static_cast<size_t>(y)*256u+static_cast<size_t>(x)]==colour;
    return n;
}

static Screen faded(const Screen& page, int level) {
    Screen result(page.size());
    for (size_t i = 0; i < page.size(); ++i) {
        result[i] = house::fade(page[i], level);
    }
    return result;
}

// One page of the house fades out and another one with more or fewer rows fades in: it has its own rows at once.
static void check_rows_after_black(const Screen& lower) {
    const Screen black(256u * 192u, 0);
    for (int before = 1; before <= 4; ++before) {
        for (int after = 1; after <= 4; ++after) {
            Page first, second;
            first.rows = before;
            second.rows = after;
            const Screen old_page = page(first), new_page = page(second);
            house::Card card;
            for (int level = 16; level >= 1; --level) {
                card.update(faded(old_page, level).data(), lower.data());
                CHECK(card.rows == before && card.level == level);
            }
            card.update(black.data(), black.data());
            CHECK(card.level == 0);
            card.update(faded(new_page, 1).data(), black.data());
            for (int level = 2; level <= 16; ++level) {
                const Screen upper = faded(new_page, level);
                card.update(upper.data(), lower.data());
                house::Card only_this;
                only_this.update(upper.data(), lower.data());
                CHECK(card.rows == after && card.level == level && card.canvas == only_this.canvas);
            }
        }
    }
}

int main(){
    // ---- page readers ----
    for(int n=1;n<=4;++n){Page o;o.rows=n;auto s=page(o);CHECK(rows(s.data())==n);}
    {Page o;o.arrow=true;o.arrow_row=1;auto s=page(o);CHECK(rows(s.data())==3);}  // the arrow does not count
    CHECK(rows(nullptr)==3);
    // v0.4.3: a house listing four areas is still the house page (the probe at (254,150) was inside row 4).
    for(int n=1;n<=4;++n){Page o;o.rows=n;auto s=page(o);CHECK(viewer_hud::auction_page(s.data()) && page_dim(s.data()));}
    std::puts("dev_window_auction: area rows PASS");
    {   // The page during a fade: every colour times one factor (frame 20600: ~0.31).
        Page o;const auto s=page(o);
        auto scaled=[&](int k100){Screen d(s.size());
            for(size_t i=0;i<s.size();++i){uint32_t v=0;for(int sh=0;sh<24;sh+=8){const int c=static_cast<int>((s[i]>>sh)&255u)*k100/100;v|=static_cast<uint32_t>(c&~7)<<sh;}d[i]=v;}
            return d;};
        for(int k:{100,70,31,15})CHECK(page_dim(scaled(k).data()));
        CHECK(!page_dim(scaled(5).data()));                       // nearly black: not claimed
        Screen black(256u*192u,0u);CHECK(!page_dim(black.data()));
        auto other=scaled(31);other[60u*256u+1u]=0x406080u;CHECK(!page_dim(other.data())); // a different screen
        CHECK(!page_dim(nullptr));
        // The card's brightness from the probe colours, under the game's fade (main PC frames 3790 / 3800).
        for(int k:{4,8,12}){Screen f(s.size());for(size_t i=0;i<s.size();++i)f[i]=house::fade(s[i],k);CHECK(house::page_level(f.data())==k);}
        CHECK(house::page_level(s.data())==16 && house::page_level(black.data())==0 && house::page_level(nullptr)==0);
    }
    std::puts("dev_window_auction: page during the door's fade PASS");

    // ---- the house card ----
    Screen lower(256u*192u);
    for(size_t i=0;i<lower.size();++i)lower[i]=0x101010u+static_cast<uint32_t>(i%251);
    {   // Nothing to show before the house page was read once (here a black screen, then no screen): the window keeps
        // the game's own picture.
        house::Card c;Screen black(256u*192u,0u);
        c.update(black.data(),lower.data());CHECK(!c.visible && c.canvas.empty());
        c.update(nullptr,lower.data());CHECK(!c.visible);
    }
    for(int n=1;n<=4;++n)for(int own=-1;own<n;++own){
        // Every row filled, with the longest names the panel takes without dropping a column.
        Page o;o.rows=n;o.own=own;o.area_w=95;o.champ_w=94;
        const auto up=page(o);
        house::Card c;c.update(up.data(),lower.data());
        CHECK(c.visible && c.level==16 && c.rows==n && c.canvas.size()==static_cast<size_t>(house::width*house::height));
        // The arena is the lower screen, unchanged, where the lot preview and the bidding show theirs.
        for(int y=0;y<192;++y)for(int x=0;x<256;++x)
            CHECK(c.canvas[static_cast<size_t>((house::arena_y+y)*house::width+house::arena_x+x)]==lower[static_cast<size_t>(y)*256u+static_cast<size_t>(x)]);
        // Taps on the arena reach the game's lower screen at the same DS place.
        const auto t=viewer_clan::touch(c.hits,house::width*3,house::height*3,(house::arena_x+100)*3+1,(house::arena_y+50)*3+1);
        CHECK(t.x==100 && t.y==192+50);
        CHECK(viewer_clan::touch(c.hits,house::width,house::height,300,100).x<0); // the panel is not the touch screen
        // Every copied pixel keeps 3 px of panel before the gold border (lead's check: ink ends at 371, border 375).
        constexpr int gold_edge = 375; // the panel's own line at its right end
        for(int y=0;y<house::height;++y)for(int x=house::panel_right+1;x<gold_edge;++x){
            const uint32_t v=c.canvas[static_cast<size_t>(y*house::width+x)]&0xffffffu;
            CHECK(v!=0xdbd3cb && v!=0x381818 && v!=0x49badb && v!=0xfbfbeb && v!=0xf38a10 && v!=0xfbc351);
        }
        // Nothing of the panel reaches past its edge or into the arena; every text pixel of the page is in the card.
        const house::Rect right{house::panel_right+1,0,house::width-house::panel_right-1,house::height};
        CHECK(tally(c.canvas,right,0xdbd3cb)==0 && tally(c.canvas,right,0x381818)==0);
        CHECK(tally(c.canvas,{0,0,house::width,house::height},0xdbd3cb)==tally(up,0,0,256,192,0xdbd3cb)+tally(lower,0,0,256,192,0xdbd3cb));
        CHECK(tally(c.canvas,{0,0,house::width,house::height},0x381818)==tally(up,0,0,256,192,0x381818)+tally(lower,0,0,256,192,0x381818));
        CHECK(tally(c.canvas,{0,0,house::width,house::height},0x49badb)==3*90 && tally(c.canvas,{0,0,house::width,house::height},0xfbfbeb)==3*200);
        CHECK(tally(c.canvas,{0,0,house::width,house::height},0xf38a10)==tally(up,0,0,256,192,0xf38a10));
        for(int r=0;r<n;++r){
            const house::Rect a=house::area_band(r),h=house::champ_band(r);
            CHECK(a.x>house::panel.x && a.y+a.h<house::panel.y+house::panel.h && h.x+h.w<=house::panel.x+house::panel.w);
            // Each row's names inside their own bands, every glyph pixel kept.
            const int area_ink=tally(up,24,55+32*r,95,16,0xdbd3cb),champ_ink=tally(up,152,55+32*r,94,16,0xdbd3cb);
            CHECK(tally(c.canvas,{a.x,a.y,a.w,a.h},0xdbd3cb)==area_ink);
            CHECK(tally(c.canvas,{h.x,h.y,h.w,h.h},0xdbd3cb)==champ_ink);
            // The bubble behind the name's first letter, inside the band and clear of the crown / arrow slot.
            {const int in=tally(c.canvas,{house::bubble_x,a.y,16,a.h},0x512030),out=tally(c.canvas,{a.x,a.y,house::bubble_x-a.x,a.h},0x512030);
             if(!(in>=20 && out==0))std::printf("bubble in=%d out=%d row=%d\n",in,out,r);
             CHECK(in>=20 && out==0);} // (the test's solid "glyphs" cover most of it)
            // The player's own champ keeps the game's orange pill; the crown sits in the area band.
            CHECK((tally(c.canvas,{h.x,h.y,h.w,h.h},house::own_pill)>0)==(r==own));
            CHECK((tally(c.canvas,{a.x-1,a.y,18,a.h},0xfbc351)==110)==(r==own));
        }
        if(n<4)CHECK(tally(c.canvas,{263,house::row_top+house::row_step*n,111,18},house::band)==0); // no empty rows drawn
        // The title over the arena, inside its band.
        CHECK(tally(c.canvas,house::title_band,0xdbd3cb)==tally(up,80,3,96,12,0xdbd3cb));
    }
    std::puts("dev_window_auction: house card, every row filled PASS");
    {   // A name longer than its place drops blank columns, never a letter.
        Page o;o.rows=4;o.own=3;o.area_w=114;o.champ_w=104;
        const auto up=page(o);house::Card c;c.update(up.data(),lower.data());
        for(int r=0;r<4;++r){
            const house::Rect a=house::area_band(r),h=house::champ_band(r);
            CHECK(tally(c.canvas,{a.x,a.y,a.w,a.h},0xdbd3cb)==tally(up,22,55+32*r,118,16,0xdbd3cb));
            CHECK(tally(c.canvas,{h.x,h.y,h.w,h.h},0xdbd3cb)==tally(up,145,55+32*r,111,16,0xdbd3cb));
        }
        const house::Rect right{house::panel_right+1,0,house::width-house::panel_right-1,house::height};
        CHECK(tally(c.canvas,right,0xdbd3cb)==0);
    }
    {   // The word over the champions is as long as the language makes it: columns 141-179, 141-187 and 136-197. All of it
        // is copied, it ends at the panel's edge and stays clear of the word over the areas.
        const int words[3][2]={{141,39},{141,47},{136,62}};
        for(const auto& q:words)for(int k:{16,8}){
            Page o;o.champ_x=q[0];o.champ_label=q[1];
            auto up=page(o);for(auto& v:up)v=house::fade(v,k);
            house::Card c;c.update(up.data(),lower.data());
            CHECK(c.visible);
            const uint32_t ink=house::fade(0xf38a10,k);
            CHECK(tally(c.canvas,{262,37,house::width-262,12},ink)==tally(up,0,45,256,12,ink));
            CHECK(tally(c.canvas,{house::panel_right-q[1]+1,37,q[1],12},ink)==tally(up,q[0],45,q[1],12,ink) && tally(up,q[0]+q[1]-1,45,1,12,ink)>0);
            CHECK(tally(c.canvas,{house::panel_right-q[1]-5,37,6,12},ink)==0);
        }
    }
    std::puts("dev_window_auction: long names PASS");
    {   // The Areas page's arrow (x 0..10) shows in the selected row's band, left of the name.
        Page o;o.rows=4;o.arrow=true;o.arrow_row=2;o.own=-1;
        const auto up=page(o);house::Card c;c.update(up.data(),lower.data());
        const house::Rect a=house::area_band(2);
        CHECK(tally(c.canvas,{a.x-2,a.y-1,16,a.h+3},0xeb8a00)==tally(up,0,55+64,18,22,0xeb8a00) && tally(up,0,55+64,18,22,0xeb8a00)==11*17);
        CHECK(tally(c.canvas,{house::area_band(1).x-2,house::area_band(1).y-1,16,22},0xeb8a00)==0);
    }
    {   // The Areas page's text palette (0x382018 / 0xe3dbd3): title, Tokens and champ names are all kept.
        Page o;o.rows=3;o.arrow=true;o.arrow_row=1;
        auto up=page(o);
        for(auto& v:up){if(v==0x381818u)v=0x382018u;else if(v==0xdbd3cbu)v=0xe3dbd3u;}
        house::Card c;c.update(up.data(),lower.data());
        CHECK(c.visible && c.rows==3);
        CHECK(tally(c.canvas,house::title_band,0xe3dbd3)==tally(up,80,3,96,12,0xe3dbd3) && tally(c.canvas,house::title_band,0xe3dbd3)>0);
        for(int r=0;r<3;++r){const house::Rect h=house::champ_band(r);
            CHECK(tally(c.canvas,{h.x,h.y,h.w,h.h},0xe3dbd3)==tally(up,152,55+32*r,60,16,0xe3dbd3));}
        CHECK(tally(c.canvas,{262,3,112,17},0xe3dbd3)==tally(up,16,26,31,12,0xe3dbd3));
    }
    std::puts("dev_window_auction: area arrow PASS");
    {   // Fades: the panel is read from the faded page and fades with it (paper and bands too); black when the lower
        // screen is black; a moment of another upper screen keeps the last panel.
        Page o;o.rows=4;o.own=2;o.area_w=90;o.champ_w=90;const auto up=page(o);
        house::Card c;c.update(up.data(),lower.data());
        const auto full=c.canvas;
        auto outside_arena=[](size_t i){const int x=static_cast<int>(i)%house::width,y=static_cast<int>(i)/house::width;
            return x<house::arena_x || x>=house::arena_x+256 || y<house::arena_y || y>=house::arena_y+192;};
        for(int k:{12,8,5}){
            Screen dim(up.size());for(size_t i=0;i<up.size();++i)dim[i]=house::fade(up[i],k);
            c.update(dim.data(),lower.data());
            CHECK(c.visible && c.level==k && c.rows==4 && c.hits.pieces.empty());
            for(size_t i=0;i<full.size();++i)if(outside_arena(i))CHECK(c.canvas[i]==house::fade(full[i],k));
            // The game's own fade is one 6-bit step off on about one pixel in ten: every glyph pixel is still read.
            Screen rough=dim;for(size_t i=0;i<rough.size();i+=7)if((rough[i]&255u)>=4)rough[i]-=4;
            c.update(rough.data(),lower.data());
            const house::Ink ink(k);int got=0,want=0;
            for(int y=0;y<192;++y)for(int x=0;x<256;++x)want+=up[static_cast<size_t>(y)*256u+static_cast<size_t>(x)]==0xdbd3cb;
            for(size_t i=0;i<c.canvas.size();++i)if(outside_arena(i))got+=ink.is_text(c.canvas[i]) && house::distance(c.canvas[i],house::fade(0xdbd3cb,k))<=4;
            CHECK(got==want);
        }
        {   // A fade between whole levels (door fade-in, frame 3801: the ground 6 off level 14): coins and counts kept.
            Screen mid(up.size());for(size_t i=0;i<up.size();++i)mid[i]=house::fade(up[i],14);
            const uint32_t g=house::fade(0x924959,14),g6=g+0x060506;
            for(auto& v:mid)if(v==g)v=g6;
            CHECK(house::page_level(mid.data())==14);
            house::Card m;m.update(mid.data(),lower.data());
            CHECK(tally(m.canvas,{263,19,111,14},house::fade(0x49badb,14))==3*90 && tally(m.canvas,{263,19,111,14},house::fade(0xfbfbeb,14))==3*200);
        }
        Screen black(256u*192u,0u),dark(256u*192u,0u);
        c.update(black.data(),dark.data());
        CHECK(c.visible && c.level==0 && c.canvas[static_cast<size_t>(100*house::width+300)]==0);
        c.update(up.data(),lower.data());CHECK(c.level==16 && c.canvas==full);
        Screen elsewhere(256u*192u,0x203040u);
        c.update(elsewhere.data(),lower.data());CHECK(c.visible && c.level==16 && c.canvas==full);
        c.reset();CHECK(!c.visible && c.canvas.empty());
    }
    {   // When the window shows the card (viewer_auction_house::shows): game memory, or the house page itself at any
        // brightness with its structure (so the card fades in and out with the game), never a uniform dark screen.
        Page o;const auto up=page(o);
        Screen elsewhere(256u*192u,0x203040u),brown(256u*192u,0x100c08u),black(256u*192u,0u);
        viewer_hud::Tracker::MemoryPage no_memory, in_town, in_battle;
        in_town.known = in_battle.known = true;
        in_town.outside_battle = true;
        // A battle's scene may have the house page's colours (Gaia's Wrath, pictures 37726 and 37727): no card then,
        // neither a new one nor one that was up.
        in_battle.page = viewer_hud::Page::battle;
        CHECK(house::shows(false, in_town, up.data()));
        CHECK(!house::shows(false, in_battle, up.data()));
        CHECK(!house::shows(false, in_battle, up.data(), true));
        CHECK(house::shows(true,in_town,elsewhere.data()) && house::shows(true,no_memory,nullptr)); // game memory: Auction House
        CHECK(!house::shows(false,no_memory,up.data()));                                // no game memory: memory page only
        // Door fade-in / leaving: every level from 2/16 (at 1/16 the title ground's red is 8, below page_dim's floor of 15:
        // such a frame is all but black and cannot be told apart from one).
        for(int k=2;k<=16;++k){Screen f(up.size());for(size_t i=0;i<up.size();++i)f[i]=house::fade(up[i],k);
            CHECK(house::shows(false,in_town,f.data()));}
        CHECK(!house::shows(false,in_town,elsewhere.data()) && !house::shows(false,in_town,black.data()));
        CHECK(house::page_level(brown.data())>0 && !house::shows(false,in_town,brown.data())); // Klesta brown fade (review finding 4)
        {   // The fade's last step (1/16): keeps a card that is up (it fades out to the end), never starts one.
            Screen f1(up.size());for(size_t i=0;i<up.size();++i)f1[i]=house::fade(up[i],1);
            Screen dark(256u*192u,0x080404u);
            CHECK(house::faint_page(f1.data()) && house::shows(false,in_town,f1.data(),true) && !house::shows(false,in_town,f1.data(),false));
            CHECK(!house::faint_page(dark.data()) && !house::shows(false,in_town,dark.data(),true));
            Page o2;o2.rows=3;o2.own=2;const auto up2=page(o2);Screen g1(up2.size());for(size_t i=0;i<up2.size();++i)g1[i]=house::fade(up2[i],1);
            house::Card c;c.update(up2.data(),lower.data());c.update(g1.data(),lower.data());CHECK(c.visible && c.level==1 && c.rows==3);
            // only the player's own row keeps the orange pill at 1/16
            for(int r=0;r<3;++r){const house::Rect h=house::champ_band(r);
                CHECK((tally(c.canvas,{h.x,h.y,h.w,h.h},house::fade(house::own_edge,1))>20)==(r==2));} // (fill and plain pill fade alike; the edge does not)
        }
    }
    {   // Rows never pop during fades (review finding 1): a faded page keeps the rows of the visit's last full page, and
        // without one, rows are still counted at brightness 2 and 3.
        for(int n=1;n<=4;++n){
            Page o;o.rows=n;const auto up=page(o);
            for(int k:{2,3}){Screen f(up.size());for(size_t i=0;i<up.size();++i)f[i]=house::fade(up[i],k);
                CHECK(house::rows_at(f.data())==n);
                house::Card c;c.update(up.data(),lower.data());CHECK(c.rows==n);
                c.update(f.data(),lower.data());CHECK(c.rows==n && c.level==k);}
        }
    }
    check_rows_after_black(lower);
    std::puts("dev_window_auction: fades PASS");
    return 0;
}
