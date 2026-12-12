#include "dev_window_clan.hpp"
#include "dev_clan_transition.hpp"
#include <cstdio>
#include <cstdlib>
#include <tuple>

using namespace viewer_clan;
static void check(bool ok,int line){
    if(!ok){std::fprintf(stderr,"Clan card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(x) check((x),__LINE__)

int main(){
    std::vector<uint32_t> upper(256*192),lower(upper.size()),canvas;
    Layout hits;
    for(size_t i=0;i<lower.size();++i)lower[i]=0x600000+static_cast<unsigned>(i);
    compose(upper.data(),lower.data(),canvas,nullptr,{},&hits);
    CHECK(hits.pieces.size()==1);
    for(int y=0;y<192;++y)for(int x=0;x<256;++x){
        CHECK(canvas[(12+y)*width+64+x]==lower[y*256+x]);
        const auto pos=touch(hits,width,height,x+64,y+12);
        CHECK(pos.x==x && pos.y==y+192);
    }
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
    pixel(4,129,0xa6553c);pixel(3,160,0xa6553c);pixel(252,190,0xa6553c);
    CHECK(viewer_clan_transition::native_document(lower.data()));
    observe();CHECK(transition.visible);
    transition.reset();
    // Loot's body arrives before its independently moving category strip.
    // A full list with a header rim inside the ink crop is still in transit.
    std::fill(lower.begin(),lower.end(),0x863824);
    pixel(3,26,0x1c1004);pixel(7,122,0xc7823c);pixel(248,122,0xc7823c);pixel(4,4,0);
    for(int x=0;x<256;++x)pixel(x,17,0);
    CHECK(!ledger_page(lower.data()));
    for(int x=0;x<256;++x){pixel(x,17,0x863824);pixel(x,20,0);}
    for(int x=70;x<118;++x)pixel(x,20,0xffcf6d); // live material icon colours
    CHECK(loot_ledger(lower.data()));

    // v0.4.3 (audit #28): Clan Territory in its 16:9 layout. Map frame 1:1 on the left with
    // its missing top edge mirrored from its bottom edge, the Back button's corner completed
    // from the mirror image, the CHAMP column on the right, the Back pill at the card's corner.
    {
        std::fill(lower.begin(),lower.end(),0x753c2c);                    // surround
        for(int y=0;y<120;++y)for(int x=12;x<243;++x)pixel(x,y,0xa6653c); // map ground
        for(int y=125;y<192;++y)for(int x=1;x<256;++x)pixel(x,y,0xa6553c); // CHAMP panel
        for(int y=116;y<120;++y)for(int x=7;x<248;++x)pixel(x,y,0xcfa65d+static_cast<unsigned>(y-116)); // bottom edge rows
        pixel(2,65,0x3c1c1c);pixel(100,40,0x123456);                      // a place name at the far left, a map mark
        pixel(30,114,0x654321);                                           // frame detail mirrored under the pill
        for(int y=112;y<132;++y)for(int x=223;x<256;++x)pixel(x,y,0xe7a634);
        for(int x=230;x<256;++x)pixel(x,112,0x652c0c);                    // the pill's top outline (first = 230)
        for(int x=9;x<50;x+=3)pixel(x,123,0xf78e14);                      // CHAMP lettering
        pixel(10,124,0xf78e14);pixel(20,124,0xf78e14);pixel(9,124,0x4d241c);pixel(2,125,0x4d241c); // its fixed live pixels
        for(int y=135;y<146;++y)for(int x=14;x<137;++x)pixel(x,y,0x9e3c34);  // name bar
        for(int x=20;x<60;++x){pixel(x,138,x%7?0xdfd7cf:0x3c1c1c);}         // name ink
        for(int w=0;w<12;++w)for(int x=8+w*20;x<8+w*20+16;++x)pixel(x,152,0xdfd7cf); // 12 description words
        pixel(3,31,0x753c2c);pixel(4,110,0x753c2c);pixel(4,129,0xa6553c);pixel(3,160,0xa6553c);pixel(252,190,0xa6553c);
        CHECK(territory_page(lower.data()) && viewer_clan_transition::native_document(lower.data()));
        CHECK(page(upper.data(),lower.data())==Page::other);
        compose(upper.data(),lower.data(),canvas,nullptr,{},&hits);
        constexpr int mx=territory::map_x,my=territory::map_y,cx=territory::column_x;
        auto at=[&](int x,int y){return canvas[y*width+x]&0xffffffu;};
        CHECK(at(mx+0,my+4+65)==0x3c1c1c && at(mx+98,my+4+40)==0x123456); // 1:1, x 2 at the frame's left
        CHECK(at(mx+20,my)==0xcfa65d+3 && at(mx+20,my+3)==0xcfa65d);       // top edge = rows 119..116
        CHECK(at(mx+(254-30)-2,my+4+114)==0x654321);                       // under the pill: its mirror image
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
        CHECK(pos.x>=223 && pos.y>=192+112 && pos.y<192+132);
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
        // The Clan Menu's parchment, seen once, stays behind Territory after the window let go of it.
        {
            viewer_clan_transition::State kept;
            std::vector<uint32_t> parchment(256*192);
            for(size_t i=0;i<parchment.size();++i)parchment[i]=0x800000u+static_cast<uint32_t>(i%97);
            kept.update(upper.data(),black.data(),nullptr,256,true,parchment.data(),{});
            kept.update(upper.data(),bright.data(),nullptr,256,false,nullptr,{});
            std::vector<uint32_t> with;Layout with_hits;
            compose(upper.data(),bright.data(),with,parchment.data(),{},&with_hits);
            CHECK(kept.visible && kept.canvas==with && kept.canvas!=full);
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
