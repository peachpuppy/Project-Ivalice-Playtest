// SPDX-License-Identifier: GPL-3.0-or-later
// The title in 16:9 (runtime/dev_title_wide.hpp): the enlarged crest, its slide, and the upper half's picture.
// Piece positions and texture sizes were measured in the game; every picture here is invented.
#include "dev_full_picture_types.hpp"
#include "dev_title_wide.hpp"
#include <cmath>
using namespace title_wide;
constexpr std::uint32_t upper=upper_texture(0x60000);

struct Shown {std::vector<int> row=std::vector<int>(342*192,-1),col=std::vector<int>(342*192,-1);}; // crest row 0..383 and column
static Shown show(const List& out,unsigned n,const List& game,unsigned count){
    Shown s;
    for(unsigned i=0;i<n;++i){
        const Polygon& p=*out[i];const bool top=p.TexParam==upper;
        if(!top && p.TexParam!=page_texture)continue;
        CHECK(std::find(game.begin(),game.begin()+count,out[i])==game.begin()+count); // a copy, never the game's piece
        draw(p,[&](int x,int y,int u,int v){const size_t k=static_cast<size_t>(y*342+x);
            CHECK(s.row[k]<0 && u>=0 && u<256 && v>=0 && v<192);s.row[k]=v+(top?0:192);s.col[k]=u;});
    }
    return s;
}

// A piece that crosses itself gains many corners at the edges of the picture: these ten become 27 on the way. The game's
// own lights have four corners and do not do this.
static void check_piece_that_crosses_itself() {
    constexpr int places[10][2] = {{700, -200}, {-300, 400}, {400, -200}, {-50, 230}, {400, -40},
                                   {-50, 400},  {700, -200}, {-300, 230}, {700, 150}, {-300, 230}};
    std::array<Vertex, 10> vertices{};
    Polygon piece;
    piece.NumVertices = 10;
    for (unsigned i = 0; i < 10; ++i) {
        vertices[i].FinalPosition[0] = places[i][0];
        vertices[i].FinalPosition[1] = places[i][1];
        piece.Vertices[i] = &vertices[i];
    }
    const auto same = [](int value) { return static_cast<double>(value); };
    Light<Polygon, Vertex> light;
    CHECK(!light.place(piece, same, same, 342)); // more corners than a piece can have: it is left out
}

int main(){
    check_piece_that_crosses_itself();
    Made crest(page_texture,43,0,299,192,0,0,4096,3072);
    Made logo(texture(6,5,3,0x42000),43,1,260,51,0,0,3488,800),a2(texture(1,4,3,0x40000),198,0,300,56,0,47,1609,960);
    Made ring(texture(6,4,4,0x47400),107,13,235,141,0,0,2048,2048),mote(texture(6,2,2,0x46000),50,150,60,160,0,0,512,512);
    Made menu(texture(1,5,5,0x1db80),104,96,232,116,0,1280,2048,1600);
    List game{&crest.p,&ring.p,&mote.p,&logo.p,&a2.p,&menu.p};constexpr unsigned count=6;
    Pictures<Polygon,Vertex> pictures;List out{};
    {   // At rest: the crest covers all 342 columns and 192 rows, evenly enlarged, its bottom at the bottom.
        const unsigned n=pictures.build(game,count,0,342,0,0,out);CHECK(n==count);
        const Shown s=show(out,n,game,count);
        for(int y=0;y<192;++y)for(int x=0;x<342;++x){const size_t k=static_cast<size_t>(y*342+x);
            CHECK(std::abs(s.col[k]+0.5-(x+0.5)*256/342)<=0.6 && std::abs(s.row[k]+0.5-(384-(191.5-y)*256/342))<=0.6);}
        CHECK(s.row[0]==240 && s.row[191*342]==383 && s.col[0]==0 && s.col[341]==255);
        // Lettering and menu are the game's own pieces, where it put them, in the same order.
        CHECK(out[3]==&logo.p && out[4]==&a2.p && out[5]==&menu.p && logo.v[0].FinalPosition[0]==43);
        // The lights lie on the crest: the ring's middle (DS 128,77) is at (171, 38.4), 171 wide.
        full_picture::Quad q;CHECK(quad_of(*out[1],q) && q.x0==86 && q.x1==257 && q.y0==0 && q.y1==124 && q.s0==0 && q.s1==2048 && q.t0>550 && q.t0<570 && q.t1==2048);
        CHECK(quad_of(*out[2],q) && q.x0==9 && q.y0==136 && q.x1==23);
        CHECK(out[1]->YTop==0 && out[1]->YBottom==124 && out[1]->FinalZ[2]==ring.p.FinalZ[0]);
        CHECK(ring.v[0].FinalPosition[0]==107 && crest.v[0].FinalPosition[0]==43);
    }
    {   // The whole slide: no gap, no jump, both halves joined row to row, columns never move.
        Slide slide;slide.update(true,true);CHECK(slide.rows(342)==321 && !slide.resting());
        int before=321,frames=0;std::vector<int> last;
        for(;!slide.resting();slide.update(true,false),++frames){
            const int rows=slide.rows(342);CHECK(rows<=before && before-rows<=4);
            const unsigned n=pictures.build(game,count,0,342,rows,upper,out);
            const Shown s=show(out,n,game,count);
            for(int y=0;y<192;++y){const size_t k=static_cast<size_t>(y*342+171);
                CHECK(s.row[k]>=0 && s.row[k-171]==s.row[k] && s.row[k+170]==s.row[k]);
                if(y)CHECK(s.row[k]-s.row[k-342]>=0 && s.row[k]-s.row[k-342]<=1);
                if(!last.empty() && y+before-rows<192)CHECK(std::abs(s.row[k]-last[static_cast<size_t>(y+before-rows)])<=1);} // the picture moves as one piece
            if(!frames)CHECK(s.row[0]==0);
            last.resize(192);for(int y=0;y<192;++y)last[static_cast<size_t>(y)]=s.row[static_cast<size_t>(y*342)];
            before=rows;
        }
        CHECK(frames==Slide::wait+Slide::frames && before<=1 && slide.rows(342)==0);
        for(int i=0;i<500;++i){slide.update(true,true);CHECK(slide.rows(342)==0);} // once
    }
    {   // Without the upper half's picture the crest is shown at rest, never with an empty band.
        const unsigned n=pictures.build(game,count,0,342,0,0,out);const Shown s=show(out,n,game,count);
        CHECK(std::find(s.row.begin(),s.row.end(),-1)==s.row.end());
    }
    {   // Coming back from a page of the menu: at rest from the first picture. A new opening slides again.
        Slide slide;slide.update(true,false);CHECK(slide.resting() && slide.rows(342)==0);
        slide.update(false,false);CHECK(slide.rows(342)==0);
        slide.update(true,true);CHECK(slide.rows(342)==321);
        slide.update(false,false);slide.update(true,false);CHECK(slide.rows(342)==0); // left in the middle of it
        CHECK(slide.rows(256)>=0 && slide.rows(448)==0);
    }
    {   // A small light that turns, and one the DS screen's top edge has already cut to five corners (measured).
        Made turned(texture(6,2,2,0x46000),0,0,1,1,0,0,512,512);
        const int at[4][2]={{125+43,125},{135+43,146},{155+43,136},{145+43,115}};
        for(unsigned i=0;i<4;++i)for(unsigned k=0;k<2;++k)turned.v[i].FinalPosition[k]=at[i][k];
        List small{&crest.p,&turned.p};
        CHECK(pictures.build(small,2,0,342,0,0,out)==2 && out[1]->NumVertices==4);
        const int want[4][2]={{167,102},{180,131},{207,117},{194,89}};
        for(unsigned i=0;i<4;++i)for(unsigned k=0;k<2;++k)CHECK(std::abs(out[1]->Vertices[i]->FinalPosition[k]-want[i][k])<=1);
        CHECK(out[1]->VTop==3 && out[1]->VBottom==1 && out[1]->YTop==89 && out[1]->YBottom==131 && out[1]->Vertices[2]->TexCoords[0]==512);
        // The same light near the edges: cut there, never past them, its texels still in place.
        for(int dx=-190;dx<=190;++dx)for(int dy=-160;dy<=80;dy+=20){
            for(unsigned i=0;i<4;++i){turned.v[i].FinalPosition[0]=at[i][0]+dx;turned.v[i].FinalPosition[1]=at[i][1]+dy;}
            if(pictures.build(small,2,0,342,0,0,out)<2)continue;
            const Polygon& p=*out[1];CHECK(p.NumVertices>=3 && p.NumVertices<=8 && p.YTop<p.YBottom);
            for(unsigned v=0;v<p.NumVertices;++v){const Vertex& c=*p.Vertices[v];
                CHECK(c.FinalPosition[0]>=0 && c.FinalPosition[0]<=342 && c.FinalPosition[1]>=0 && c.FinalPosition[1]<=192);
                CHECK(c.TexCoords[0]>=0 && c.TexCoords[0]<=512 && c.TexCoords[1]>=0 && c.TexCoords[1]<=512);}
        }
        Vertex fifth=turned.v[3];turned.p.Vertices[4]=&fifth;turned.p.NumVertices=5;
        const int five[5][2]={{126+43,130},{159+43,138},{167+43,104},{146+43,100},{133+43,100}};
        for(unsigned i=0;i<5;++i)for(unsigned k=0;k<2;++k)turned.p.Vertices[i]->FinalPosition[k]=five[i][k];
        CHECK(pictures.build(small,2,0,342,0,0,out)==2 && out[1]->NumVertices==5 && out[1]->YTop==69);
    }
    {   // Not a full-screen picture at that place: nothing is built.
        CHECK(!pictures.build(game,count,3,342,0,0,out) && !pictures.build(game,count,9,342,0,0,out));
    }
    {   // The upper screen: two 256-colour text layers, 0 = see-through, flips and priority.
        std::vector<std::uint8_t> bg(0x20000);std::array<std::uint16_t,256> palette{};
        for(unsigned i=0;i<256;++i)palette[i]=static_cast<std::uint16_t>(i*3u);
        const auto tile=[&](unsigned map,unsigned x,unsigned y,unsigned e){bg[map+2*(y*32+x)]=static_cast<std::uint8_t>(e);bg[map+2*(y*32+x)+1]=static_cast<std::uint8_t>(e>>8);};
        for(unsigned i=0;i<64;++i){bg[0x4000+64+i]=static_cast<std::uint8_t>(i+1);bg[0x14000+128+i]=200;}
        tile(0,0,0,1);tile(0,1,0,1|0x400);tile(0,2,0,1|0x800);tile(0x1000,0,0,2);tile(0x1000,31,23,2);
        const auto read=[&](unsigned a){return static_cast<unsigned>(bg[a&0x1ffff]);};
        std::vector<std::uint16_t> made(256*192);
        const std::array<std::uint16_t,4> control{0x0084,0x0295,0,0}; // maps 0x0 and 0x1000, tiles 0x4000 and 0x14000
        CHECK(decode_upper(0x10300,control,read,palette.data(),made.data()));
        CHECK(made[0]==(0x8000|3) && made[7]==(0x8000|24) && made[8]==(0x8000|24) && made[16]==(0x8000|57*3) && made[256*191+255]==(0x8000|600) && made[100]==0x8000);
        CHECK(!decode_upper(0x10000,control,read,palette.data(),made.data()));       // nothing switched on
        CHECK(!decode_upper(0x300,control,read,palette.data(),made.data()));         // display off
        CHECK(!decode_upper(0x10380,control,read,palette.data(),made.data()));       // blanked
        // As on the title: the crest on layers 0 and 2, two 16-colour layers over them, empty but for one tile here.
        const auto two=made;const std::array<std::uint16_t,4> four{0x0087,0x010e,0x0295,0x031c};
        bg[0x4000+64+3]=0;   // a hole, so the layer order shows
        CHECK(decode_upper(0x11f10,four,read,palette.data(),made.data()) && made[0]==(0x8000|600) && made[8]==(0x8000|24) && made[256*191+255]==two[256*191+255]);
        tile(0x1800,1,0,0x3002|0x400);bg[0x1c000+64]=0x21;   // palette 3, mirrored: colours 1 and 2 at its right end
        CHECK(decode_upper(0x11f10,four,read,palette.data(),made.data()) && made[15]==(0x8000|49*3) && made[14]==(0x8000|50*3) && made[13]==two[13]);
        CHECK(!decode_upper(0x10405,{0,0,0x0084,0},read,palette.data(),made.data()));      // a turned layer
    }
    std::puts("dev_title_wide_test ok");
}
