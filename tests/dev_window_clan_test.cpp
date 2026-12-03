#include "dev_window_clan.hpp"
#include "dev_clan_transition.hpp"
#include <cstdio>
#include <cstdlib>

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
    // Territory can be a standalone map after a full scene change. The
    // same upper-screen stats do not give Clan ownership of that map.
    transition.reset();std::fill(lower.begin(),lower.end(),0x753c2c);
    pixel(4,129,0xa6553c);pixel(3,160,0xa6553c);pixel(252,190,0xa6553c);
    CHECK(viewer_clan_transition::native_document(lower.data()));
    observe();CHECK(!transition.visible);
    // Loot's body arrives before its independently moving category strip.
    // A full list with a header rim inside the ink crop is still in transit.
    std::fill(lower.begin(),lower.end(),0x863824);
    pixel(3,26,0x1c1004);pixel(7,122,0xc7823c);pixel(248,122,0xc7823c);pixel(4,4,0);
    for(int x=0;x<256;++x)pixel(x,17,0);
    CHECK(!ledger_page(lower.data()));
    for(int x=0;x<256;++x){pixel(x,17,0x863824);pixel(x,20,0);}
    for(int x=70;x<118;++x)pixel(x,20,0xffcf6d); // live material icon colours
    CHECK(loot_ledger(lower.data()));
    std::puts("Clan cards, native map and input passed");
}
