// Widescreen Auction House (runtime/dev_window_auction.hpp). Page geometry from the
// Moorabella house page (966-25 captures, frames 21150..23200): ground 0x924959, area
// bands 0x8a4159 every 32 px from row 50, three areas listed.
#include "dev_window_auction.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_auction;

static std::vector<uint32_t> page(int areas){
    std::vector<uint32_t> s(256u*192u,0x924959u);
    for(int r=0;r<areas;++r)for(int y=50+32*r;y<78+32*r;++y)for(int x=6;x<256;++x)s[static_cast<size_t>(y)*256u+static_cast<size_t>(x)]=0x8a4159u;
    return s;
}

int main(){
    // Rows the house lists (Moorabella: 3), 1..4; an arrow on the left does not count.
    for(int n=1;n<=4;++n){auto s=page(n);CHECK(rows(s.data())==n);}
    {auto s=page(3);for(int y=88;y<=104;++y)for(int x=0;x<=10;++x)s[static_cast<size_t>(y)*256u+static_cast<size_t>(x)]=0xeb8a00u;CHECK(rows(s.data())==3);}
    CHECK(rows(nullptr)==3);
    std::puts("dev_window_auction: area rows PASS");

    // The column: every piece inside the page and inside the column, in reading order
    // (each piece's top at or below the one before), each area row followed by its champ.
    for(int n=1;n<=max_rows;++n){
        const Column c=column(n);
        CHECK(c.n==5+2*n && c.h>0);
        int last=-1;
        for(int k=0;k<c.n;++k){const Piece& q=c.p[static_cast<size_t>(k)];
            CHECK(q.src.x>=0 && q.src.y>=0 && q.src.x+q.src.w<=page_w && q.src.y+q.src.h<=192);
            CHECK(q.x>=0 && q.x+q.src.w<=col_w && q.y>=0 && q.y+q.src.h<=c.h);
            CHECK(q.y>=last);last=q.y;}
        for(int r=0;r<n;++r){const Piece& a=c.p[static_cast<size_t>(5+2*r)];const Piece& b=c.p[static_cast<size_t>(6+2*r)];
            CHECK(a.src.y==b.src.y && a.src.x==0 && b.src.x==136 && b.y==a.y+a.src.h && b.x>a.x);}
    }
    CHECK(column(3).h==251);
    std::puts("dev_window_auction: column pieces PASS");

    // Layout: the play view at full height with the column beside it at a fixed share of its scale.
    {
        const Layout L=layout(1920,1080,column(3).h,21);
        CHECK(L.play.w==1440 && L.play.h==1080 && L.play.y==0 && L.s1000==3000);
        CHECK(L.col.x>=L.play.x+L.play.w && L.col.x+L.col.w<=1920 && L.col.y==0 && L.col.h==1080); // full height (owner)
        CHECK(L.px(column(3).h+bottom_src.h)<=1080);                     // content + bottom border fit at 3x
    }
    {
        const Layout L=layout(1280,720,column(3).h,14);
        CHECK(L.play.w==960 && L.play.h==720 && L.s1000==2000 && L.col.w==288 && L.col.y==0 && L.col.h==720);
    }
    // No snap inside a house: the play view is the same whatever the column holds.
    for(int w:{1280,1616,1920,2560})for(int h:{720,909,1080,1440}){
        const Layout a=layout(w,h,column(1).h,h/50),b=layout(w,h,column(4).h,h/50);
        CHECK(a.play.h==b.play.h && a.play.w==b.play.w);
        CHECK(a.col.x+a.col.w<=w && b.col.y==0 && b.col.h==h && b.px(column(4).h+bottom_src.h)<=h+1);
    }
    // v0.4.1 (owner: "keep it all relative"): in 16:9 windows the column keeps the same size next to
    // the play view at every size (no whole-number jumps: 1616x909 is 2.525x, not 2x).
    for(int h:{720,909,1080,1200,1440}){
        const int w=h*16/9;const Layout L=layout(w,h,column(3).h,h/50);
        const double ratio=double(L.s1000)/1000.0/(double(L.play.h)/192.0);
        CHECK(ratio>0.530 && ratio<0.536);
    }
    // Narrow windows (4:3 and taller): the play view gives way so the column still fits at 1x.
    {
        const Layout L=layout(1024,768,column(3).h,15);
        CHECK(L.s1000>=1000 && L.col.x+L.col.w<=1024 && L.play.w+L.col.w<=1024);
    }
    std::puts("dev_window_auction: layout PASS");

    // The page during a fade: every colour times one factor (frame 20600: ~0.31).
    {
        std::vector<uint32_t> s(256u*192u,0x924959u);
        const int pts[][3]={{9,0,0x594979},{80,0,0x924959},{160,0,0xb26971},{246,0,0x594979},{44,5,0xb26971},{100,20,0x924959},
                            {182,18,0x924959},{1,60,0x924959},{100,44,0x924959},{1,150,0x924959},{254,150,0x924959}};
        for(const auto& q:pts)s[static_cast<size_t>(q[1])*256u+static_cast<size_t>(q[0])]=static_cast<uint32_t>(q[2]);
        auto scaled=[&](int k100){std::vector<uint32_t> d(s.size());
            for(size_t i=0;i<s.size();++i){uint32_t v=0;for(int sh=0;sh<24;sh+=8){const int c=static_cast<int>((s[i]>>sh)&255u)*k100/100;v|=static_cast<uint32_t>(c&~7)<<sh;}d[i]=v;}
            return d;};
        CHECK(page_dim(s.data()));
        for(int k:{100,70,31,15})CHECK(page_dim(scaled(k).data()));
        CHECK(!page_dim(scaled(5).data()));                       // nearly black: not claimed
        std::vector<uint32_t> black(256u*192u,0u);CHECK(!page_dim(black.data()));
        auto other=scaled(31);other[60u*256u+1u]=0x406080u;CHECK(!page_dim(other.data())); // a different screen
        CHECK(!page_dim(nullptr));
    }
    std::puts("dev_window_auction: page during the door's fade PASS");
    return 0;
}
