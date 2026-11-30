// Widescreen battle HUD grouping (runtime/dev_ui_shift.hpp). Card boxes are
// polygon boxes measured with IVALICE_DEV_POLY_DUMP on 961-27 battle-start
// (middle-256 DS px, inclusive), frames 10790 (aiming) and 10815 (aiming, Back).
#include "dev_ui_shift.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using dev_ui::Card;

static const std::vector<Card> height_card={{-8,2,8,9},{-2,0,25,11},{26,0,45,11},{10,0,19,11},{18,0,27,11},{31,0,40,11},{27,7,30,11}};
static const std::vector<Card> header_bar={{0,12,5,17},{6,12,248,17},{249,12,254,17},{0,18,5,29},{6,18,248,29},{249,18,254,29},
                                           {0,30,5,35},{6,30,248,35},{249,30,254,35}};
static const std::vector<Card> header_text={{114,16,128,31},{119,16,133,31},{123,16,137,31},{127,16,141,31},{131,16,146,31},{135,16,150,31}};
static const std::vector<Card> back_button={{238,2,253,17},{227,2,242,17},{223,0,242,19},{243,0,274,19}};
static const std::vector<Card> nameplate={{-2,92,125,189}};

static void run(const std::vector<std::vector<Card>>& parts,std::vector<Card>& all,dev_ui::Result& r){
    all.clear();for(const auto& p:parts)all.insert(all.end(),p.begin(),p.end());
    dev_ui::plan(all.data(),static_cast<int>(all.size()),43,r);
}

int main(){
    std::vector<Card> all;dev_ui::Result r;
    // Commands (no header): the height card moves left as before.
    run({height_card,nameplate},all,r);
    for(size_t k=0;k<all.size();++k)CHECK(r.dx[k]==-43 && !r.bar[k]);
    // Aiming with the Attack header (frame 10790): height still moves left with
    // the turn queue; the bar and its text stay where the game draws them.
    run({height_card,header_bar,header_text,nameplate},all,r);
    size_t k=0;
    for(size_t i=0;i<height_card.size();++i,++k)CHECK(r.dx[k]==-43 && !r.bar[k]);
    for(size_t i=0;i<header_bar.size();++i,++k)CHECK(r.dx[k]==0 && r.bar[k]);
    for(size_t i=0;i<header_text.size();++i,++k)CHECK(r.dx[k]==0 && r.bar[k]);
    CHECK(r.dx[k]==-43);
    // Frame 10815: Back appears at the upper right over the bar's end: it moves
    // right (to the widened edge, clear of the helm); the bar still stays.
    run({height_card,header_bar,header_text,back_button},all,r);
    k=0;
    for(size_t i=0;i<height_card.size();++i,++k)CHECK(r.dx[k]==-43);
    for(size_t i=0;i<header_bar.size()+header_text.size();++i,++k)CHECK(r.dx[k]==0);
    for(size_t i=0;i<back_button.size();++i,++k)CHECK(r.dx[k]==43 && !r.bar[k]);
    const Card g=dev_ui::group_box(all.data(),static_cast<int>(all.size()),r,r.root[k-1]);
    CHECK(g.x0==223 && g.y0==0 && g.x1==274 && g.y1==19);
    // A full-screen fade still keeps everything in place.
    run({{{0,0,255,191}},height_card,back_button},all,r);
    for(size_t i=0;i<all.size();++i)CHECK(r.dx[i]==0);
    // Pearls Move, 961-72 dump frame 10719: the tile pointer (12x23) overlaps the
    // height readout; it must stay over its tile while the readout moves left.
    // Frame 10767: pointer clear of the readout, also stays.
    {
        Card pointer{31,1,42,23};pointer.pointer=true;
        run({height_card,{pointer}},all,r);
        for(size_t i=0;i<height_card.size();++i)CHECK(r.dx[i]==-43);
        CHECK(r.dx[height_card.size()]==0 && !r.bar[height_card.size()]);
        Card lower{42,15,53,37};lower.pointer=true;
        run({height_card,{lower}},all,r);
        CHECK(r.dx[height_card.size()]==0);
        // Unmarked, the same box is glued to the readout (the 961-60 defect).
        run({height_card,{{31,1,42,23}}},all,r);
        CHECK(r.dx[height_card.size()]==-43);
        // A pointer at the left edge alone still stays (it belongs to its tile).
        Card edge{0,100,11,122};edge.pointer=true;
        run({{edge}},all,r);
        CHECK(r.dx[0]==0);
    }
    // Bar ends (ws6): Larva Den objective banner middle slice x 44..282 (8787).
    CHECK(dev_ui::bar_end_right(282,43)==298);   // overshoot 27 -> at the 16:9 edge
    CHECK(dev_ui::bar_end_right(254,43)==254);   // Attack header ends inside: unchanged
    CHECK(dev_ui::bar_end_right(255,43)==255);
    CHECK(dev_ui::bar_end_right(256,43)==257);   // continuous while a banner slides
    CHECK(dev_ui::bar_end_right(270,43)==285);
    CHECK(dev_ui::bar_end_right(298,43)==298);   // already at/past the widened edge (Commence)
    CHECK(dev_ui::bar_end_right(320,43)==320);
    CHECK(dev_ui::bar_end_left(0,43)==0 && dev_ui::bar_end_left(-10,43)==-20 && dev_ui::bar_end_left(-43,43)==-43);
    for(int x=256;x<298;++x)CHECK(dev_ui::bar_end_right(x+1,43)>=dev_ui::bar_end_right(x,43)); // never jumps back
    // Wood Village tavern dialogue (961-81 dump, frame 2299): a 219 px box touching
    // only the right edge plus portrait pieces above and inside its rows: the whole
    // dialogue moves right together (no piece left behind).
    {
        const std::vector<Card> dialogue={{36,18,254,81},{223,0,254,19},{215,0,222,19},{223,20,254,51},{207,20,222,51},
                                          {191,36,206,51},{223,52,254,67},{191,52,222,67},{175,60,190,75},{191,68,222,75},{223,68,254,75}};
        run({dialogue},all,r);
        for(size_t i=0;i<all.size();++i)CHECK(r.dx[i]==43 && !r.bar[i]);
        CHECK(!dev_ui::bar_core({36,18,254,81}) && dev_ui::bar_core({6,12,248,17}) && dev_ui::bar_core({44,64,282,127}) && dev_ui::bar_core({-43,88,298,95}));
    }
    // Pub quest notice (966-73 dump, frame 16900): the "Available" tab at the top-left
    // edge with the full-width header bar running through it, the quest title below.
    // The tab stays with the bar, so the title (not at an edge) stays too: one page.
    {
        const std::vector<Card> notice={{7,7,247,12},{0,0,87,14},{136,3,175,18},{18,15,33,30},{23,15,38,30},{57,15,72,30},
                                        {12,35,27,50},{87,74,167,117}};
        run({notice},all,r);
        for(size_t i=0;i<all.size();++i)CHECK(r.dx[i]==0);
        CHECK(r.bar[1]);
    }
    // Area map frame (961-82 dump, frame 6299; middle coordinates).
    {
        using dev_ui::FramePiece;using dev_ui::frame_piece;
        CHECK(frame_piece({44,0,248,5})==FramePiece::bar);      // top bar 87..292 wide
        CHECK(frame_piece({6,186,248,191})==FramePiece::bar);   // bottom bar
        CHECK(frame_piece({0,0,43,46})==FramePiece::left);      // top-left corner block
        CHECK(frame_piece({0,47,5,185})==FramePiece::left);     // left border
        CHECK(frame_piece({249,6,254,185})==FramePiece::right); // right border
        CHECK(frame_piece({249,0,254,5})==FramePiece::right);   // top-right corner
        CHECK(frame_piece({52,18,201,117})==FramePiece::none);  // map parchment
        // Parchment fill (Nazan Mines 966-71 frame 4400, extra 43): poly 0..308 x 0..192, 2 texels wide.
        CHECK(dev_ui::menu_fill({-43,0,264,191},2,43));
        CHECK(dev_ui::menu_fill({-20,0,298,191},2,43));          // mirrored: short on the left
        CHECK(!dev_ui::menu_fill({-43,0,298,191},2,43));         // already reaches both edges
        CHECK(!dev_ui::menu_fill({-43,0,224,191},134,43));       // the map drawing (134 texels over 268 px)
        CHECK(!dev_ui::menu_fill({-43,0,264,111},2,43));         // not full height
        CHECK(!dev_ui::menu_fill({10,0,264,191},2,43));          // does not cover the old left edge
        CHECK(dev_ui::frame_border({0,47,5,185},false) && dev_ui::frame_border({249,6,254,185},true));
        CHECK(!dev_ui::frame_border({0,0,43,46},false));
        // Shared corner vertex x=87 (wide): the corner block's right edge and the bar's left end agree.
        CHECK(dev_ui::frame_vertex_x(FramePiece::left,87,0,0,43)==44 && dev_ui::frame_vertex_x(FramePiece::bar,87,87,292,43)==44);
        CHECK(dev_ui::frame_vertex_x(FramePiece::bar,292,87,292,43)==335 && dev_ui::frame_vertex_x(FramePiece::right,292,0,0,43)==335);
    }
    // Area map info panel (961-84): preview picture and its plate at the left edge move
    // left; the wide text strip (a bar, past the right edge) stays and its left end follows.
    {
        run({{{3,139,34,186},{9,137,36,191},{37,137,257,191}}},all,r);
        CHECK(r.dx[0]==-43 && r.dx[1]==-43 && r.bar[2] && r.dx[2]==0 && r.follow[2]==1);
        run({header_bar,height_card},all,r); // the Attack header does not follow the height card (not touching its end)
        for(size_t i=0;i<header_bar.size();++i)CHECK(r.follow[i]==0);
    }
    std::puts("dev_ui_shift: area map frame pieces PASS");
    std::puts("dev_ui_shift: bar ends reach the widened edge PASS");
    std::puts("dev_ui_shift: tile pointer stays over its tile PASS");
    std::puts("dev_ui_shift: bars stay, height/queue left, Back right PASS");
    return 0;
}
