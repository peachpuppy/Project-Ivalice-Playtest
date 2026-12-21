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
        for(size_t i=0;i<all.size();++i)CHECK(r.dx[i]==44 && !r.bar[i]); // v0.4: ends at 254, flush with the widened edge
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
    // Intro law banner at rest (966-79 dump, frame 20440): bar core 44..282 with its left
    // slices 28..43 and -4..27 (same texture), the Judge medallion -6..46 over its end,
    // the FORBIDDEN header, and the description box below (26..228, sides 20..25 and
    // 229..234, bottom 26..228 x 160..165) with its text. Nothing moves: the banner and its
    // box stay one composition (before: medallion, box sides, bottom and text went 43 px
    // left while the box's top and middle stayed).
    {
        auto t=[](Card c,uint32_t tex){c.tex=tex;return c;};
        const std::vector<Card> law={t({44,64,282,127},7),t({28,64,43,127},7),t({-4,64,27,127},7),t({-6,33,46,137},9),
                                     t({38,62,164,77},11),t({20,110,25,115},5),t({26,110,228,115},5),t({229,110,234,115},5),
                                     t({20,116,25,159},5),t({26,116,228,159},5),t({229,116,234,159},5),t({26,160,228,165},5),
                                     t({28,114,43,129},13),t({46,114,61,129},13)};
        run({law},all,r);
        for(size_t i=0;i<all.size();++i)CHECK(r.dx[i]==0);
        CHECK(r.bar[1] && r.bar[2] && r.bar[3]);
        // v0.4: the medallion pulses; at its smallest (Pearls in the Deep, 966-59 dumps 9060/9090:
        // 1..39 x 46..124) it still belongs to the bar, so nothing jumps.
        for(const Card m:{Card{1,46,39,124},Card{0,45,40,125},Card{-10,24,50,146}}){
            std::vector<Card> pulse=law;pulse[3]=t(m,9);
            run({pulse},all,r);
            for(size_t i=0;i<all.size();++i)CHECK(r.dx[i]==0);
            CHECK(r.bar[3]);
        }
        // Without texture identity (older callers) the slices are not joined: as before.
        std::vector<Card> plain=law;for(auto& c:plain)c.tex=0;
        run({plain},all,r);
        CHECK(r.dx[3]==-43);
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
    // v0.4 area map badge: badge pieces (depth 4.0-4.1M, top left) move with the frame corner;
    // map drawings (4.12M+) and markers (3.2-3.8M) do not.
    {
        CHECK(dev_ui::region_badge({-27,0,36,39},4048384) && dev_ui::region_badge({55,0,70,14},4009472) && dev_ui::region_badge({-2,0,39,43},4068864));
        CHECK(!dev_ui::region_badge({60,6,298,191},4120064) && !dev_ui::region_badge({92,45,107,75},3585536) && !dev_ui::region_badge({0,0,43,46},8297984));
        CHECK(!dev_ui::region_badge({8,50,20,70},4040000)); // below the badge
        // Dec 12: Targ Wood's back ring layer and dark face disc sit just past the depth window; inside the badge's
        // box they belong to it. The map drawing (x 60+) and the markers never fit inside.
        const dev_ui::Card box{-27,0,39,43};
        CHECK(!dev_ui::region_badge({-2,0,39,43},4105728) && dev_ui::inside_badge({-2,0,39,43},4105728,box));
        CHECK(!dev_ui::region_badge({7,15,32,40},4109824) && dev_ui::inside_badge({7,15,32,40},4109824,box));
        CHECK(!dev_ui::inside_badge({60,6,298,191},4120064,box) && !dev_ui::inside_badge({8,16,20,30},3585536,box));
        const dev_ui::Card wide_box{-27,0,80,47}; // a wider badge box still never takes the map drawing or the far frame art
        CHECK(!dev_ui::inside_badge({62,10,78,40},4120064,wide_box) && !dev_ui::inside_badge({0,0,43,46},8297984,wide_box));
        CHECK(dev_ui::region_name_letter({90,0,105,15},4009472) && dev_ui::region_name_letter({6,0,21,14},4011520)); // a long name's tail too
        CHECK(!dev_ui::region_name_letter({92,45,107,75},3585536) && !dev_ui::region_name_letter({8,16,19,39},4042240));
    }
    // v0.4.3 world map dial (owner Dec 12, "the top left thing is cut off"; main PC build 50 dump, world map frame
    // 4700): the ring and the dark face sit just past the area map's badge window; both are the dial and move with
    // the 16:9 edge by the whole extra width (the window edge cuts the ring where the DS screen edge does).
    {
        CHECK(dev_ui::world_dial({-2,0,39,43},4111872) && dev_ui::world_dial({7,15,32,40},4115968));       // ring, face
        CHECK(!dev_ui::region_badge({-2,0,39,43},4111872) && !dev_ui::region_badge({7,15,32,40},4115968)); // the old gap
        CHECK(dev_ui::world_dial({-27,0,36,39},4052480) && dev_ui::world_dial({-2,0,39,43},4077056));      // area-map layers too
        // Not the dial: the world map itself (8.38M), the map's region highlights (8.34M), the player (7.7M), the
        // region-name label and markers (edge cards, < 3M), and an area map drawing (4.128M).
        CHECK(!dev_ui::world_dial({-40,0,298,191},8384000) && !dev_ui::world_dial({20,23,78,77},8336896));
        CHECK(!dev_ui::world_dial({39,32,61,63},7714304) && !dev_ui::world_dial({8,145,23,160},2000) && !dev_ui::world_dial({98,57,112,84},2848256));
        CHECK(!dev_ui::world_dial({66,8,298,191},4128256) && !dev_ui::world_dial({8,50,20,70},4111872)); // below the dial
        CHECK(dev_ui::world_dial_dx(43)==-43 && dev_ui::world_dial_dx(0)==0);
        // Build 80 first try, frame 4433 (area map frame gone, its name still drawn): the whole name moves, its letters
        // past the dial's corner too ("The Rupie Mountains": cells x 6..105 at 4,019,712 and 4,021,760); a letter is
        // never dial art, and dial art is never taken as a letter.
        CHECK(dev_ui::world_dial_piece({6,0,21,14},4019712,true) && dev_ui::world_dial_piece({90,0,105,14},4019712,true));
        CHECK(dev_ui::world_dial_piece({91,0,106,15},4021760,true) && !dev_ui::world_dial_piece({8,145,23,160},4019712,true));
        CHECK(!dev_ui::world_dial_piece({7,15,22,30},4111872,true) && dev_ui::world_dial_piece({-2,0,39,43},4111872,false));
        CHECK(!dev_ui::world_dial_piece({90,0,105,14},4019712,false)); // as art it is outside the corner
        // The ring's cut column (DS x -2) lands 2 px past the 16:9 edge, exactly as far past as on the DS.
        CHECK(-2+dev_ui::world_dial_dx(43)==-43-2);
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
        CHECK(a.rows==3 && a.grow==0);
        CHECK(no[0][0]==-5 && no[0][1]==138 && no[13][0]==-5+58 && no[13][1]==138);   // name at the text origin, first row
        CHECK(do_[0][0]==-5 && do_[0][1]==151);                                     // "This" starts row 1
        for(size_t i=0;i<nazan.size();++i)CHECK(do_[i][1]==151 || do_[i][1]==164);    // two rows
        for(size_t i=0;i<nazan.size();++i)if(!nazan[i].space)CHECK(do_[i][0]+5<=283+5 && do_[i][0]>=-5);
        // Letters inside a word keep their DS spacing; "Smugglers" ends line 1 (it fits now).
        CHECK(do_[40][0]-do_[39][0]==43-38 && do_[39][1]==151);
        // A line-ending "." measured from its ink (advance 2): one normal space after it, not a wide gap.
        {
            std::vector<G> m=nazan;m[38].adv=2;
            dev_ui::flow_panel(nazan_name.data(),14,m.data(),static_cast<int>(m.size()),-5,283,137,no,do_);
            CHECK(do_[39][0]-do_[38][0]==2+4 && do_[39][1]==do_[38][1]);
        }
        // Larva Den: the quest title "Pearls in the Deep" (the game's own first line) joins the
        // location on row 0 after a separator; the rest rewraps to two rows: the DS height.
        const dev_ui::PanelFlow b=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),-5,283,137,no,do_);
        CHECK(b.rows==3 && b.grow==0 && b.sep);
        CHECK(no[0][0]==-5 && no[0][1]==138);
        const int name_end=-5+(144-106)+5;                 // last name cell + its advance
        CHECK(b.sep_x==name_end+4 && b.sep_y==138);
        CHECK(do_[0][0]==name_end+4+dev_ui::panel_sep_w+4 && do_[0][1]==138 && do_[17][1]==138);
        CHECK(do_[18][0]==-5 && do_[18][1]==151);          // "Go" starts row 1 (the game's own break)
        CHECK(do_[larva.size()-1][1]==164);                // "monsters!" ends row 2
        // A first line ending in a sentence mark ("...ground.") is not a quest title: no separator.
        {
            std::vector<G> m=larva;m[17].mark=true;
            const dev_ui::PanelFlow q=dev_ui::flow_panel(larva_name.data(),9,m.data(),static_cast<int>(m.size()),-5,283,137,no,do_);
            CHECK(!q.sep && q.grow==1 && do_[0][0]==-5 && do_[0][1]==q.sep_y+13); // title on its own row; the panel grows one row
        }
        // Tramdine Trail has no title (its first line runs on): no separator.
        CHECK(!a.sep);
        // A title too long for the name row goes on its own row (no separator).
        const dev_ui::PanelFlow t=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),-5,120,137,no,do_);
        CHECK(!t.sep && do_[0][1]==t.sep_y+13);
        // Same text in a narrower area (4:3-like width) wraps more and grows more; the name always row 0.
        const dev_ui::PanelFlow c=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),38,240,137,no,do_);
        CHECK(c.rows>=3 && no[0][0]==38);
        // No text: nothing grows.
        const dev_ui::PanelFlow e=dev_ui::flow_panel<128>(nullptr,0,nullptr,0,-5,283,137,no,do_);
        CHECK(e.rows==0 && e.grow==0);
        // v0.4 next: a very narrow area (long text for its width) grows past 2 rows, up to the cap,
        // and every row stays inside the grown panel (none below the screen's bottom).
        const dev_ui::PanelFlow tall=dev_ui::flow_panel(larva_name.data(),9,larva.data(),static_cast<int>(larva.size()),38,110,137,no,do_);
        CHECK(tall.grow>2 && tall.grow<=dev_ui::panel_grow_max);
        for(size_t i=0;i<larva.size();++i)if(!larva[i].space)CHECK(do_[i][1]+16<=192 || tall.rows>dev_ui::panel_rows_ds+dev_ui::panel_grow_max);
    }
    // v0.4 next: the grown panel's copies (dev_ui::panel_copies). The DS panel is 55 rows (137..191).
    {
        constexpr int height=55;
        for(int rows=1;rows<=dev_ui::panel_grow_max;++rows){
            const int grow=rows*dev_ui::panel_line_pitch;
            std::array<dev_ui::PanelCopy,dev_ui::panel_copies_max> c{};
            const int n=dev_ui::panel_copies(height,grow,c.data());
            CHECK(n>=1);
            // They tile the rows below the original's split exactly, down to the grown bottom.
            int y=dev_ui::panel_split;
            for(int j=0;j<n;++j){CHECK(c[static_cast<size_t>(j)].y==y && c[static_cast<size_t>(j)].h>0);y+=c[static_cast<size_t>(j)].h;}
            CHECK(y==height+grow);
            // Only plain middle rows are repeated; the last copy ends with the panel's own bottom rows.
            for(int j=0;j+1<n;++j)CHECK(c[static_cast<size_t>(j)].tex==dev_ui::panel_plain_from &&
                                        c[static_cast<size_t>(j)].tex+c[static_cast<size_t>(j)].h<=dev_ui::panel_split);
            CHECK(c[static_cast<size_t>(n-1)].tex>=dev_ui::panel_plain_from && c[static_cast<size_t>(n-1)].tex+c[static_cast<size_t>(n-1)].h==height);
            // Up to 2 rows: the single copy of v0.4.0 (texture from split-grow, at the split).
            if(rows<=2)CHECK(n==1 && c[0].tex==dev_ui::panel_split-grow && c[0].y==dev_ui::panel_split);
        }
        std::array<dev_ui::PanelCopy,dev_ui::panel_copies_max> c{};
        CHECK(dev_ui::panel_copies(height,0,c.data())==0);
    }
    // 16:9 cell boxes -> DS origins (966-64 dumps, frame 4100, "Galerria Highroad"): the 16:9
    // box, the DS origin from the 4:3 run. "H" 128..142 is DS 128; "i" 133..148 is DS 134
    // (it was 1 px too close to the "H" and hid under its outline); cells left of the centre exact.
    {
        CHECK(dev_ui::ds_cell_left(92,107)==92 && dev_ui::ds_cell_left(113,127)==113 && dev_ui::ds_cell_left(119,133)==119);
        CHECK(dev_ui::ds_cell_left(128,142)==128 && dev_ui::ds_cell_left(133,148)==134 && dev_ui::ds_cell_left(135,150)==136);
        CHECK(dev_ui::ds_cell_left(159,174)==160 && dev_ui::ds_cell_left(128,143)==129);
        // Every DS origin 0..240 comes back from the box the 16:9 renderer draws (edges > 128 one px left).
        for(int ds=0;ds<=240;++ds){const int lx=ds>128?ds-1:ds,rx=ds+16>128?ds+15:ds+16;CHECK(dev_ui::ds_cell_left(lx,rx-1)==ds);}
    }
    // Map load and ferry: only a full pair from the same scene qualifies.
    {
        constexpr dev_ui::Card full{-43,0,298,191};
        dev_ui::WorldMapLayers load,travel,reject;
        CHECK(!load.observe(full,8384000,830,8093,8188,43));
        CHECK(load.observe({-43,0,295,191},8367616,830,1087,6528,43));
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
    // First unframed map picture and first 1:1 picture: widen only the flat backing.
    {
        constexpr uint32_t texture=0x2ee00000;
        CHECK(dev_ui::world_map_fill({-31,0,298,191},8384000,texture,8064,8152,43));
        CHECK(dev_ui::world_map_fill({-29,0,298,191},8384000,texture,8064,8154,43));
        CHECK(!dev_ui::world_map_fill({11,0,298,161},8367616,texture,0,4469,43)); // map art
        CHECK(!dev_ui::world_map_fill({-31,0,298,191},8384000,texture,0,8152,43));
        CHECK(!dev_ui::world_map_fill({-31,0,298,191},8384000,0x2e400000,8064,8152,43));
        CHECK(!dev_ui::world_map_fill({-31,0,298,191},8310272,texture,8064,8152,43));
        CHECK(!dev_ui::world_map_fill({-43,0,298,191},8384000,texture,8064,8152,43)); // already full
    }
    // v0.4 region overworld camera limit (966-61 dumps): art edge at middle -3 (frame 5700), 0 (6560),
    // -61 (6600, the camera scrolled east): the scene moves 40, 43, 0 px left; continuous in between.
    {
        CHECK(dev_ui::overworld_shift(-3,43)==-40 && dev_ui::overworld_shift(0,43)==-43 && dev_ui::overworld_shift(-61,43)==0);
        CHECK(dev_ui::overworld_shift(-43,43)==0 && dev_ui::overworld_shift(-42,43)==-1 && dev_ui::overworld_shift(20,43)==-43);
        for(int a=-80;a<40;++a)CHECK(std::abs(dev_ui::overworld_shift(a+1,43)-dev_ui::overworld_shift(a,43))<=1); // nothing jumps
        CHECK(dev_ui::ribbon_next_block(0)==44 && dev_ui::ribbon_next_block(44)==104 && dev_ui::ribbon_next_block(104)==148);
        CHECK(dev_ui::ribbon_next_block(148)==-1 && dev_ui::ribbon_next_block(7)==-1);
    }
    // v0.4.3 dialogue slide (owner: boxes overshoot, then settle). Bazaar tutorial, Wood Village
    // shop, v043-fixes-02 polygon dump (frames 6416, 6420, 6424): the shopkeeper's box slides in
    // from the right while it widens; the portrait follows. Texture identities as the runtime
    // builds them (palette | format | depth): box 0x4e61ab, portrait 0x4681c5.
    {
        constexpr uint32_t box=0x4e61ab,face=0x4681c5;
        auto card=[](int x0,int y0,int x1,int y1,uint32_t tex){Card c{x0,y0,x1,y1};c.tex=tex;return c;};
        const std::vector<Card> f6416={card(187,18,298,81,box),card(159,18,186,81,box)};
        const std::vector<Card> f6420={card(241,0,288,75,face),card(225,52,240,75,face),card(217,68,224,75,face),
                                       card(92,18,288,81,box),card(64,18,91,81,box)};
        const std::vector<Card> f6424={card(207,0,254,75,face),card(191,52,206,75,face),card(183,68,190,75,face),
                                       card(58,18,254,81,box),card(30,18,57,81,box)};
        std::array<dev_ui::Moved,dev_ui::max_moved> moved{};int moved_n=0;
        auto frame=[&](const std::vector<Card>& f,dev_ui::Result& res,bool remember){
            dev_ui::plan(f.data(),static_cast<int>(f.size()),43,res,remember?moved.data():nullptr,remember?moved_n:0);
            if(remember)moved_n=dev_ui::remember_moved(f.data(),static_cast<int>(f.size()),res,moved.data());
        };
        // Before (no memory, the v0.4.2 rule): 6420 is taken for a banner and stays at its DS place.
        dev_ui::Result a,b,c;
        frame(f6416,a,false);frame(f6420,b,false);frame(f6424,c,false);
        CHECK(a.dx[0]==43 && b.dx[3]==0 && b.bar[3] && c.dx[3]==44);
        // The drawn left edge: 159+43=202, then 64 (past the resting 30+44=74), then 74: the overshoot.
        CHECK(64+b.dx[4]<30+c.dx[4]);
        // After: the box continues the card moved at 6416, so it moves with its portrait every frame.
        frame(f6416,a,true);CHECK(moved_n==2);
        frame(f6420,b,true);
        for(size_t k=0;k<f6420.size();++k)CHECK(!b.bar[k] && b.dx[k]==43);
        frame(f6424,c,true);
        for(size_t k=0;k<f6424.size();++k)CHECK(!c.bar[k] && c.dx[k]==44);
        // Monotonic: the left edge goes 202 -> 107 -> 74 and never passes its resting place.
        CHECK(159+a.dx[1]>64+b.dx[4] && 64+b.dx[4]>30+c.dx[4]);
        // Slide-out (the same frames in reverse): the box leaving past the edge stays a card too.
        moved_n=0;frame(f6424,c,true);frame(f6420,b,true);
        for(size_t k=0;k<f6420.size();++k)CHECK(!b.bar[k] && b.dx[k]==43);
        // Banners never moved as cards stay bars; a moved card of another texture does not change that.
        const Card banner=card(44,40,282,63,0x1234u);
        const std::vector<Card> objective={banner};
        moved_n=0;frame(f6424,c,true);frame(objective,a,true);CHECK(a.bar[0] && a.dx[0]==0);
        // Same texture but elsewhere on the screen (no overlap): still a bar.
        dev_ui::Moved far{0,150,40,170,0x1234u};
        dev_ui::plan(objective.data(),1,43,a,&far,1);CHECK(a.bar[0]);
        // The Attack header (frame 10790) after a frame that moved the height card: the header stays a bar.
        std::vector<Card> hc=height_card,hb=header_bar;
        for(Card& x:hc)x.tex=0x77u;
        for(Card& x:hb)x.tex=0x99u;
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
        auto card=[](int x0,int y0,int x1,int y1,uint32_t tex){Card c{x0,y0,x1,y1};c.tex=tex;return c;};
        const std::vector<Card> f24030={card(99,64,114,127,bar),card(115,64,298,127,bar),card(67,64,98,127,bar),
                                        card(76,54,107,117,medal),card(71,44,111,126,medal),card(109,62,235,77,text)};
        const std::vector<Card> f24031={card(90,64,105,127,bar),card(106,64,298,127,bar),card(58,64,89,127,bar),
                                        card(67,54,98,117,medal),card(62,44,102,126,medal),card(100,62,226,77,text)};
        const std::vector<Card> rest={card(44,64,282,127,bar),card(28,64,43,127,bar),card(-4,64,27,127,bar),
                                      card(3,51,37,119,medal),card(38,62,164,77,text)};
        std::array<dev_ui::Moved,dev_ui::max_moved> moved{};int moved_n=0;
        auto frame=[&](const std::vector<Card>& f,dev_ui::Result& res){
            dev_ui::plan(f.data(),static_cast<int>(f.size()),43,res,moved.data(),moved_n);
            dev_ui::ease_moves(f.data(),static_cast<int>(f.size()),res,moved.data(),moved_n);
            moved_n=dev_ui::remember_moved(f.data(),static_cast<int>(f.size()),res,moved.data());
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
            if(!c.bar[0])CHECK(282+d+dev_ui::card_end_right(rest[0],d,43)>=298);
        }
        CHECK(shift==0);
        dev_ui::Result z;frame(rest,z);CHECK(z.bar[0] && z.dx[0]==0); // at rest: the ws6 bar again
    }
    // v0.4.3 Change Jobs accept card: left-only keeps every right-edge group at its DS place (Back, a bar's right end)
    // and moves the left-edge groups exactly as the full shift does (portrait + HP card, height card).
    {
        run({height_card,back_button,nameplate},all,r);
        dev_ui::Result full=r;
        dev_ui::keep_left_only(r,static_cast<int>(all.size()),43);
        for(size_t k=0;k<all.size();++k){
            CHECK(r.dx[k]==(full.dx[k]<0?full.dx[k]:0));
            CHECK((r.follow[k]&2)==0);
        }
        size_t k=0;
        for(size_t i=0;i<height_card.size();++i,++k)CHECK(r.dx[k]==-43);
        for(size_t i=0;i<back_button.size();++i,++k)CHECK(r.dx[k]==0 && full.dx[k]==43);
        for(size_t i=0;i<nameplate.size();++i,++k)CHECK(r.dx[k]==-43);
        // A bar whose right end followed Back no longer reaches out.
        dev_ui::Result follow{};follow.follow[0]=3;follow.dx[1]=43;follow.dx[2]=-43;
        dev_ui::keep_left_only(follow,3,43);
        CHECK(follow.follow[0]==1 && follow.dx[1]==0 && follow.dx[2]==-43);
        // A smaller amount (the accept card: 12 px) moves every left group by exactly that much.
        run({height_card,back_button,nameplate},all,r);
        dev_ui::keep_left_only(r,static_cast<int>(all.size()),12);
        for(size_t k=0;k<all.size();++k)CHECK(r.dx[k]==(full.dx[k]<0?-12:0));
    }
    std::puts("dev_ui_shift: left-only shift (Change Jobs accept card) PASS");
    std::puts("dev_ui_shift: Klesta law banner glides in, no 43 px jump PASS");
    std::puts("dev_ui_shift: sliding dialogue box never taken for a banner (no overshoot) PASS");
    std::puts("dev_ui_shift: area map badge and location panel PASS");
    std::puts("dev_ui_shift: area map frame pieces PASS");
    {
        // v0.4.3 roster-only frames (dev_ui::hide_piece): real pieces of the Change Jobs screen, main PC build 67
        // polygon dump at frame 21306 (boxes in middle-256 px; TexParam as dumped).
        const Card portrait_tile{0,156,31,187},nameplate_back{-2,144,100,189},hp_glyph{42,166,59,174};
        const Card menu_entry{283,86,298,101},menu_bullet{261,90,268,97};
        const uint32_t portrait_tex=0x32a08000u,nameplate_tex=0x26308480u,glyph_tex=0x2eb08828u,entry_tex=0x2b9093f8u,bullet_tex=0x2c80b64cu;
        CHECK(dev_ui::portrait_art(portrait_tex) && !dev_ui::portrait_art(nameplate_tex) && !dev_ui::portrait_art(glyph_tex) &&
              !dev_ui::portrait_art(entry_tex) && !dev_ui::portrait_art(bullet_tex));
        // QA: every UI piece but the portrait.
        const dev_ui::HideRect all[]={dev_ui::every_ui_piece};
        CHECK(!dev_ui::hide_piece(portrait_tile,portrait_tex,all,1));
        CHECK(dev_ui::hide_piece(nameplate_back,nameplate_tex,all,1) && dev_ui::hide_piece(hp_glyph,glyph_tex,all,1));
        CHECK(dev_ui::hide_piece(menu_entry,entry_tex,all,1) && dev_ui::hide_piece(menu_bullet,bullet_tex,all,1));
        // A card's own rectangles: only pieces wholly inside are left out (the UNIT MENU list here), never a piece that
        // merely overlaps (the nameplate reaching x 100), and never the portrait even inside a rectangle.
        const dev_ui::HideRect menu[]={{255,80,300,170}},bottom_left[]={{-8,140,130,191}};
        CHECK(dev_ui::hide_piece(menu_entry,entry_tex,menu,1) && dev_ui::hide_piece(menu_bullet,bullet_tex,menu,1));
        CHECK(!dev_ui::hide_piece(nameplate_back,nameplate_tex,menu,1) && !dev_ui::hide_piece(portrait_tile,portrait_tex,menu,1));
        CHECK(dev_ui::hide_piece(nameplate_back,nameplate_tex,bottom_left,1) && !dev_ui::hide_piece(portrait_tile,portrait_tex,bottom_left,1));
        const dev_ui::HideRect narrow[]={{0,144,90,191}};
        CHECK(!dev_ui::hide_piece(nameplate_back,nameplate_tex,narrow,1)); // runs past the rectangle: stays
        CHECK(!dev_ui::hide_piece(menu_entry,entry_tex,nullptr,0));         // off: nothing hidden
        // The presentation while a Unit Info card is up keeps the game's HP card and the portrait, drops the windows.
        CHECK(!dev_ui::presented_leave_out(portrait_tile,portrait_tex) && !dev_ui::presented_leave_out(nameplate_back,nameplate_tex) &&
              !dev_ui::presented_leave_out(hp_glyph,glyph_tex));
        CHECK(dev_ui::presented_leave_out(menu_entry,entry_tex) && dev_ui::presented_leave_out(menu_bullet,bullet_tex));
        const Card jobs_window_tile{3,96,34,113},dialog_piece{119,49,131,51};
        const Card crystal{161,16,172,38};const uint32_t crystal_tex=0x2d10b774u; // build 67 dump, party roster 3740
        CHECK(dev_ui::pointer_piece(crystal,crystal_tex) && !dev_ui::presented_leave_out(crystal,crystal_tex));
        CHECK(!dev_ui::pointer_piece(Card{161,16,172,38},entry_tex));
        // The HUD that moves to the left edge in the presentation: the portrait tiles and the HP card, nothing else.
        CHECK(dev_ui::presented_hud(portrait_tile,portrait_tex) && dev_ui::presented_hud(nameplate_back,nameplate_tex) &&
              dev_ui::presented_hud(hp_glyph,glyph_tex));
        // All the tiles above the face must follow it to the left edge, including
        // the adjacent column. Keep artwork on the far side of the screen put.
        for(int y=28;y<=156;y+=32)for(int x : {0,32})
            CHECK(dev_ui::presented_hud(Card{x,y,x+31,y+31},portrait_tex));
        CHECK(!dev_ui::presented_hud(Card{160,60,191,91},portrait_tex));
        CHECK(!dev_ui::presented_hud(menu_entry,entry_tex) && !dev_ui::presented_hud(jobs_window_tile,glyph_tex) &&
              !dev_ui::presented_hud(crystal,crystal_tex));
        CHECK(dev_ui::presented_leave_out(jobs_window_tile,glyph_tex) && dev_ui::presented_leave_out(dialog_piece,entry_tex));
        std::puts("dev_ui_shift: roster-only frames hide UI pieces, never the portrait PASS");
    }
    std::puts("dev_ui_shift: bar ends reach the widened edge PASS");
    std::puts("dev_ui_shift: tile pointer stays over its tile PASS");
    std::puts("dev_ui_shift: bars stay, height/queue left, Back right PASS");
    return 0;
}
