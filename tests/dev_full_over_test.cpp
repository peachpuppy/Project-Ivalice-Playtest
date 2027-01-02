// SPDX-License-Identifier: GPL-3.0-or-later
// The DS's sprites over a full-screen picture's 16:9 version (runtime/dev_full_over.hpp). Authored data only.
#include "../runtime/dev_full_over.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::printf("full over check failed line %d\n",__LINE__);std::exit(1);}}while(0)
using namespace full_over;
namespace {
constexpr int margin=43;
std::array<uint8_t,1024> oam;std::array<uint16_t,256> palette;std::array<uint8_t,65536> tiles;
void clear(){oam.fill(0);for(int i=0;i<128;++i)oam[static_cast<size_t>(8*i+1)]=2;palette.fill(0);tiles.fill(0);}
void put(int i,unsigned a,unsigned b,unsigned c){
    const unsigned v[3]={a,b,c};
    for(int k=0;k<3;++k){oam[static_cast<size_t>(8*i+2*k)]=static_cast<uint8_t>(v[k]);oam[static_cast<size_t>(8*i+2*k+1)]=static_cast<uint8_t>(v[k]>>8);}
}
Sprites read(uint32_t dispcnt=0x11f18u,unsigned front=0){
    Sprites s;s.read(dispcnt,oam.data(),palette.data(),[](unsigned a){return static_cast<unsigned>(tiles[a&65535u]);},front,margin);return s;
}
uint32_t shown(uint32_t c){return (((c&63u)*4u)<<16)|((((c>>8)&63u)*4u)<<8)|(((c>>16)&63u)*4u);}
constexpr uint32_t rgb(unsigned r,unsigned g,unsigned b){return r|(g<<8)|(b<<16);}
constexpr uint32_t solid=31u<<24;

void reading(){
    clear();
    palette[16+3]=0x7fff;palette[16+5]=31;palette[2*16+3]=31u<<10;
    tiles[32*4]=0x53;                 // tile 4, row 0: pixel 0 = 3, pixel 1 = 5
    tiles[32*4+7*4+3]=0x30;           // tile 4, row 7: pixel 7 = 3
    put(3,0x0400|254,251|0x8000,4|(1<<12));      // half-transparent, 32x32, crosses the top and the right edge
    tiles[32*(4+4)+2*4]=0x03;         // the second tile row (four tiles wide), row 2, pixel 0
    Sprites s=read();
    CHECK(s.any() && !s.at(251,0).drawn);        // row 0 of the sprite lies above the screen
    CHECK(s.at(258,5).drawn && s.at(258,5).mixed && s.at(258,5).color==rgb(62,62,62));   // past the DS edge
    CHECK(s.at(251,8).drawn && !s.at(252,8).drawn);
    put(3,20,300,4|(1<<12));CHECK(!read().any());   // parked beside the DS screen
    put(3,20,100|0x1000,4|(1<<12));s=read();     // 8x8, mirrored, not transparent
    CHECK(s.at(107,20).color==rgb(62,62,62) && s.at(106,20).color==rgb(62,0,0) && !s.at(107,20).mixed && s.at(100,27).drawn);
    put(3,20,100|0x2000,4|(1<<12));s=read();
    CHECK(s.at(100,27).drawn && s.at(101,27).color==rgb(62,0,0) && s.at(107,20).drawn);
    put(3,20,100,4|(1<<12));put(4,20,100,4|(2<<12));CHECK(read().at(100,20).color==rgb(62,62,62));   // the earlier one wins
    put(3,20,100,4|(1<<12)|(1<<10));CHECK(read(0x11f18u,1).at(100,20).color==rgb(0,0,62));            // unless it lies deeper
    CHECK(read().at(100,20).color==rgb(0,0,62));
    put(4,512,0,0);CHECK(!read().any() && read(0x11f18u,1).any());     // behind the picture
    CHECK(!read(0x10f18u,1).any());                                     // sprites off
    put(3,0x0120,100,4|(1<<12));CHECK(!read().any());                  // turned
    put(3,0x0800|20,100,4|(1<<12));CHECK(!read().any());               // window
    put(3,0x2000|20,100,4);palette[9]=31u<<5;tiles[32*4+9]=9;           // 256 colours: one byte a pixel
    CHECK(read().at(101,21).color==rgb(0,62,0) && !read().at(100,21).drawn);
    CHECK(!read(0x80011f18u).any());                                    // its own palettes: not read
    clear();palette[1]=31;put(0,20,100|0x4000,1);tiles[(1+32)*32]=1;    // tiles in a 32-wide sheet
    CHECK(read(0x11f08u).at(100,28).drawn && !read().any());
}
void mixing(){
    CHECK(mix(rgb(62,10,0),rgb(40,20,63),7,16)==rgb(63,24,63));
    CHECK(mix(rgb(3,0,0),rgb(3,0,0),8,8)==rgb(3,0,0) && mix(rgb(1,0,0),0,8,0)==rgb(1,0,0));
    const Sprite glass{rgb(62,10,0),0,true,true},paper{rgb(62,10,0),0,true,false};
    CHECK(over(glass,solid|rgb(4,20,8),0x10070940u)==rgb(31,24,8));
    CHECK(over(glass,rgb(4,20,8),0x10070840u)==glass.color && over(paper,rgb(4,20,8),0x10070940u)==paper.color);
}
void fades(){   // numbers worked out by hand from the DS formulas
    CHECK(fade(rgb(40,1,63),false,5,7)==rgb(40-12,1,63-20) && fade(rgb(40,1,63),true,5,8)==rgb(40+7,1+19,63));
    CHECK(fade(rgb(63,1,0),false,16,7)==0 && fade(rgb(63,1,0),true,16,8)==rgb(63,63,63));
    CHECK(plain_rgb(rgb(63,32,1),0)==0xff8204u);
    CHECK(plain_rgb(rgb(40,40,40),0x8005u)==0x6d6d6du && plain_rgb(rgb(40,40,40),0x4005u)==0xbebebeu);   // 40-13, 40+7
    // The table for a whole picture gives the same colours: every level, without and with both kinds of fade.
    for (const uint32_t blend : {0u, 0x3fu, 0x81u, 0xbfu, 0xc1u, 0xffu}) {
        for (const uint32_t master : {0u, 0x4007u, 0x8009u, 0x4010u, 0x8010u}) {
            const ShownColours colours(blend, 5, master);
            for (uint32_t i = 0; i < 64u; ++i) {
                const uint32_t colour = 0x1f000000u | i | ((i * 7u) & 63u) << 8 | (63u - i) << 16;
                CHECK(colours(colour) == shown_rgb(colour, blend, 5, master));
            }
        }
    }
    CHECK(shown_rgb(rgb(40,40,40),0xffu,5,0)==0x717171u && shown_rgb(rgb(40,40,40),0xbfu,5,0)==0xbebebeu);
    CHECK(shown_rgb(rgb(40,40,40),0xfeu,5,0)==shown_rgb(rgb(40,40,40),0x7fu,5,0) && shown_rgb(rgb(40,40,40),0xfeu,5,0)==0xa2a2a2u);
}
void rows(){
    clear();palette[16+3]=(20u)|(10u<<5);
    for(unsigned i=0;i<32*16;++i)tiles[i]=0x33;
    put(0,0x0400|0,251|0x4000,1<<12);            // half-transparent, columns 251..266
    put(1,0,100,1<<12);                          // solid, columns 100..107
    const Sprites s=read();const uint32_t blend=0x10070940u;
    std::array<uint32_t,256> own,native;std::array<uint32_t,342> wide,dst;Counts counts;
    for(unsigned x=0;x<256;++x)own[x]=solid|rgb(x&31u,5,40);
    for(unsigned x=0;x<342;++x)wide[x]=solid|rgb(9,(x*7u)&63u,2);
    const auto show=[](uint32_t c,unsigned){return shown(c);};
    for(unsigned x=0;x<256;++x)native[x]=0xff000000u|shown(s.at(static_cast<int>(x),0).drawn?over(s.at(static_cast<int>(x),0),own[x],blend):own[x]);
    native[30]=0xff123456u;                      // something this file does not know
    wide[43+40]=0;wide[5]=0;dst.fill(77);
    write_row(dst.data(),native.data(),own.data(),wide.data(),margin,0,s,blend,counts,show,shown);
    CHECK(counts.sprite==8u+5u && counts.kept==1u);
    CHECK(dst[0]==shown(wide[0]) && dst[5]==77u && dst[43+7]==shown(wide[43+7]) && dst[43+30]==0xff123456u && dst[43+40]==native[40]);
    CHECK(dst[43+100]==shown(rgb(40,20,0)) && dst[43+108]==shown(wide[43+108]));
    for(unsigned col=43+251;col<43+267;++col)CHECK(dst[col]==shown(mix(rgb(40,20,0),wide[col]&0xffffffu,7,16)));   // on across the DS edge
    CHECK(dst[43+267]==shown(wide[43+267]));
    Unexplained u;std::array<uint32_t,256> plain_row;for(unsigned x=0;x<256;++x)plain_row[x]=shown(own[x]);
    unexplained_row(plain_row.data(),own.data(),u,show);CHECK(!u.all);
    plain_row[7]^=1;plain_row[8]^=1;plain_row[247]^=1;plain_row[248]^=1;plain_row[255]^=1;
    unexplained_row(plain_row.data(),own.data(),u,show);CHECK(u.all==5 && u.left==1 && u.right==2);
    native[255]^=0x40u;counts={};                // the mix is not what the DS shows: leave the DS pixel
    write_row(dst.data(),native.data(),own.data(),wide.data(),margin,0,s,blend,counts,show,shown);
    CHECK(dst[43+255]==native[255] && counts.kept==2u);
}
}
int main(){reading();mixing();fades();rows();std::puts("sprites over a full picture in 16:9 PASS");return 0;}
