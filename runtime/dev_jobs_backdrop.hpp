#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace viewer_jobs {

// The floor: a two-colour diamond pattern 32 columns wide and 16 rows tall, shaded row by row. Its 16 pattern rows come
// from the frame's own top-left 32x16 corner (always floor: frames 21250/21560/21900, the jobsaccept and jobsback routes).
// Down the frame each row is the next pattern row, except that the floor slips one pattern row at frame row 96 (native
// frames 21090 and 21250: rows 95 and 96 both show the diamonds' tips), so each row's pattern row and colours are
// read from the row itself: the first 32-pixel stretch that follows the expected pattern row (or the one after, for the
// slip) in two colours close to the row above's floor colours. A game window's flat or two-tone run (the JOBS list's
// blue on the jobsback route) is never taken for floor; a row with no floor anywhere continues the sequence.
struct Floor {
    std::array<bool,32*16> light{};   // pattern place is the light diamond colour
    std::array<uint8_t,192> row_pattern{};
    std::array<uint32_t,192> row_light{},row_dark{};
    bool at(int x,int y) const{return light[static_cast<size_t>(row_pattern[static_cast<size_t>(y)]*32+x%32)];}
    bool is(const uint32_t* wide,int stride,int x,int y) const{
        const uint32_t p=wide[static_cast<size_t>(y)*stride+x]&0xffffffu;
        return p==(at(x,y)?row_light:row_dark)[static_cast<size_t>(y)];
    }
};
inline Floor floor_of(const uint32_t* wide,int stride){
    Floor f;
    auto bright=[](uint32_t p){return static_cast<int>(((p>>16)&255)+((p>>8)&255)+(p&255));};
    int lo=1<<30,hi=-1;
    for(int r=0;r<16;++r)for(int x=0;x<32;++x){const int b=bright(wide[static_cast<size_t>(r)*stride+x]&0xffffffu);lo=std::min(lo,b);hi=std::max(hi,b);}
    for(int r=0;r<16;++r){
        const uint32_t* row=wide+static_cast<size_t>(r)*stride;
        uint32_t a=row[0]&0xffffffu,b=a;
        for(int x=1;x<32 && b==a;++x)b=row[x]&0xffffffu;
        // A row of one colour (the diamonds' tips meet) is all light or all dark: the nearer end of the corner's range.
        const uint32_t light=a==b?(hi-bright(a)<bright(a)-lo?a:0xff000000u):(bright(a)>bright(b)?a:b);
        for(int x=0;x<32;++x)f.light[static_cast<size_t>(r*32+x)]=(row[x]&0xffffffu)==light;
    }
    constexpr uint32_t unset=0xff000000u;
    auto close=[](uint32_t p,uint32_t q){
        if(q==0xff000000u)return true;
        for(int s=0;s<24;s+=8){const int d=static_cast<int>((p>>s)&255u)-static_cast<int>((q>>s)&255u);if(d<-24 || d>24)return false;}
        return true;
    };
    uint32_t last_light=unset,last_dark=unset;
    int pattern=15; // row 0 is pattern row 0
    for(int y=0;y<192;++y){
        const uint32_t* row=wide+static_cast<size_t>(y)*stride;
        const int expect=(pattern+1)%16;
        int found_pattern=-1;uint32_t found_light=unset,found_dark=unset;
        for(int k=0;k<(y<16?1:2) && found_pattern<0;++k){
            const int r=y<16?y:(expect+k)%16;
            bool need_light=false,need_dark=false;
            for(int x=0;x<32;++x)(f.light[static_cast<size_t>(r*32+x)]?need_light:need_dark)=true;
            for(int x0=0;x0+32<=stride;++x0){
                uint32_t l=unset,d=unset;bool ok=true;
                for(int i=0;i<32 && ok;++i){
                    const int x=x0+i;const uint32_t p=row[x]&0xffffffu;
                    uint32_t& want=f.light[static_cast<size_t>(r*32+x%32)]?l:d;
                    if(want==unset)want=p;else ok=p==want;
                }
                if(!ok || (need_light && need_dark && l==d))continue;
                if(y>=16 && ((need_light && !close(l,last_light)) || (need_dark && !close(d,last_dark))))continue;
                found_pattern=r;found_light=l;found_dark=d;break;
            }
        }
        if(found_pattern>=0){
            pattern=found_pattern;
            if(found_light!=unset)last_light=found_light;
            if(found_dark!=unset)last_dark=found_dark;
        }else pattern=expect;
        f.row_pattern[static_cast<size_t>(y)]=static_cast<uint8_t>(pattern);
        f.row_light[static_cast<size_t>(y)]=last_light;f.row_dark[static_cast<size_t>(y)]=last_dark;
    }
    // Rows before the first found colour of a kind take the first found one.
    for(int pass=0;pass<2;++pass){
        auto& v=pass?f.row_light:f.row_dark;uint32_t first=unset;
        for(uint32_t c:v)if(c!=unset){first=c;break;}
        for(auto& c:v){if(c!=unset)break;c=first;}
    }
    return f;
}

// v0.4.3 (owner, Dec 12: "Yes, B + rework"): one roster placement for every Unit Info picture. The game's 16:9 frame
// stands at one place, whole: the change Jobs accept card, the reworked cards and the plain roster screen with no card
// all show the grid on the same pixels, so a hand-off between them never moves or rescales it.
// v0.4.3 (owner, Dec 12: "make sure no cutoffs or fake backgrounds"; then "Yes, do that"): the frame's left edge on the
// canvas's left edge (nothing of it cut), its last row on the canvas's last row; where it does not reach (the top 24 rows,
// the right 42 columns at 342 wide) the picture is plain black, never a painted floor.
// v0.4.7 (owner, Dec 22: "the floor continues behind the panels"): there the game's own floor goes on now, worked out from
// its pieces of the same picture (dev_roster_floor.hpp). Black stays where those are not known.
constexpr int roster_x=0,roster_y=24;
constexpr uint32_t outside_frame=0x000000;
// Of the picture on show, set before each picture's cards are drawn (dev_window_roster_floor): 384x216, the frame `frame`
// columns wide. No pixels: not known.
struct FloorBeyond {const uint32_t* pixel=nullptr;int frame=0;};
inline FloorBeyond floor_beyond;
inline void roster_scene(std::vector<uint32_t>& c,const uint32_t* wide,int stride){
    constexpr int width=384,height=216;
    c.assign(static_cast<size_t>(width)*height,outside_frame);
    if(!wide || stride<256)return;
    const int dx=roster_x;
    for(int sy=0;sy<192;++sy){
        const int y=sy+roster_y;
        if(y<0 || y>=height)continue;
        const uint32_t* row=wide+static_cast<size_t>(sy)*stride;
        uint32_t* out=c.data()+static_cast<size_t>(y)*width;
        for(int sx=0;sx<stride;++sx){const int x=sx+dx;if(x>=0 && x<width)out[x]=row[sx]&0xffffffu;}
    }
    const FloorBeyond f=floor_beyond;
    if(!f.pixel || f.frame!=stride)return;
    std::copy_n(f.pixel,static_cast<size_t>(roster_y)*width,c.data());
    for(int y=roster_y;y<height && stride<width;++y)
        std::copy_n(f.pixel+static_cast<size_t>(y)*width+stride,width-stride,c.data()+static_cast<size_t>(y)*width+stride);
}
// The roster's floor in the frame's top-left 32x16 corner: two colours in the diamond pattern (the light diamond 0, 4,
// ..., 28, 30, 28, ..., 4 pixels wide on rows 0-15; native frames 21090, 21250). Other scenes (a fade to black, the
// Item List, a battle) are not shown as the roster.
// The game shades the floor row by row, and a step of the shading can lie inside these 16 rows (party roster, story
// file 1, frame 2716: 0xaeb67d/0x929a69 on rows 0-7, 0xaab27d/0x8e9669 from row 8). So each row has its own two
// colours, each close to the row above's.
inline bool roster_floor(const uint32_t* wide,int stride){
    if(!wide || stride<32)return false;
    static constexpr int widths[16]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    auto bright=[](uint32_t p){return ((p>>16)&255u)+((p>>8)&255u)+(p&255u);};
    auto close=[](uint32_t p,uint32_t q){
        for(int s=0;s<24;s+=8){
            const int d=static_cast<int>((p>>s)&255u)-static_cast<int>((q>>s)&255u);
            if(d<-8 || d>8)return false;
        }
        return true;
    };
    uint32_t light=0,dark=wide[0]&0xffffffu;
    for(int r=0;r<16;++r){
        const uint32_t* row=wide+static_cast<size_t>(r)*stride;
        const uint32_t a=row[0]&0xffffffu;uint32_t b=a;
        for(int x=1;x<32 && b==a;++x)b=row[x]&0xffffffu;
        if(!r){if(a!=b)return false;continue;}      // the diamonds' tips meet: one colour, the dark one
        if(a==b)return false;
        const uint32_t l=bright(a)>bright(b)?a:b,d=l==a?b:a;
        if(!close(d,dark) || (r>1 && !close(l,light)))return false;
        int n=0;
        for(int x=0;x<32;++x){const uint32_t p=row[x]&0xffffffu;if(p!=l && p!=d)return false;n+=p==l;}
        if(n!=widths[r])return false;
        light=l;dark=d;
    }
    return true;
}

} // namespace viewer_jobs
