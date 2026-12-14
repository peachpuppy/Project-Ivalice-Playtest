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

// The floor behind the Unit Info cards (Jobs, Set Abilities, Unit Menu, Equipment) and around the Change Jobs accept
// card's frame. v0.4.3 (owner, Dec 12: no snapping): it is the game frame's own floor, placed where the frame sits on the
// canvas (RosterBackdrop::frame_dx, frame_dy), with each row's own shading, continued above and to the right, so the
// diamonds never shift when one card hands over to the next. (Until then: the frame's top 32 rows tiled at another
// phase, 11 columns and 8 rows away from the frame's own floor and lighter towards the bottom.)
inline int backdrop_frame_dx(int stride){return 86-74-(stride-256)/2;} // RosterBackdrop::frame_dx (declared below)
constexpr int backdrop_frame_dy=24;
inline void draw_backdrop(std::vector<uint32_t>& canvas, const uint32_t* wide, int stride) {
    constexpr int width = 384, height = 216;
    canvas.resize(width * height);
    if (!wide || stride < 32) {
        std::fill(canvas.begin(), canvas.end(), 0x003051u);
        return;
    }
    const Floor f = floor_of(wide, stride);
    const int dx = backdrop_frame_dx(stride);
    for (int y = 0; y < height; ++y) {
        const int sy = y - backdrop_frame_dy;
        const int row = sy >= 0 && sy < 192 ? sy : ((sy % 16) + 16) % 16;  // above the frame: its top rows' shading
        const int pattern = sy >= 0 && sy < 192 ? f.row_pattern[static_cast<size_t>(sy)] : ((sy % 16) + 16) % 16;
        uint32_t light = f.row_light[static_cast<size_t>(row)], dark = f.row_dark[static_cast<size_t>(row)];
        if (dark == 0xff000000u) dark = 0x003051u;
        if (light == 0xff000000u) light = dark;
        for (int x = 0; x < width; ++x) {
            const int px = (((x - dx) % 32) + 32) % 32;
            canvas[static_cast<size_t>(y) * width + x] = f.light[static_cast<size_t>(pattern * 32 + px)] ? light : dark;
        }
    }
}

// The native Jobs list covers the roster. Remember the unobstructed sliver
// from the parent Unit Menu for this visit. An in-menu snapshot may have no
// parent picture, in which case the same live floor fills the gap.
struct RosterBackdrop {
    // Carry the roster all the way behind the right-hand card and down its
    // narrow gutter. A fixed square can end in the middle of a unit's face.
    static constexpr int left=86, top=112, right=156, bottom=216;
    static constexpr int width=right-left, height=bottom-top;
    // v0.4.3 (owner, Dec 12: no snapping between cards): where the game's frame sits on the 384x216 canvas, shared
    // with the Change Jobs accept card (dev_jobs_accept_card.hpp): frame row 0 on canvas row 24 (the frame's last row
    // on the canvas's last, as the portrait the Jobs card draws), frame column frame_left+margin on canvas column left.
    // Until then the sliver came from frame rows 83.. (5 rows lower than the portrait's place).
    static constexpr int frame_dy=24, frame_left=74;
    static constexpr int frame_dx(int stride){return left-frame_left-(stride-256)/2;}
    std::array<uint32_t, width * height> roster{};
    bool available = false;

    void reset() { available = false; }

    void capture(const uint32_t* wide, int stride) {
        const int margin = (stride - 256) / 2;
        if (!wide || margin < 32) { reset(); return; }
        for (int y = 0; y < height; ++y) {
            const uint32_t* row = wide + (top - frame_dy + y) * stride;
            // The native floor is a 32-pixel horizontal repeat with shading
            // by scanline. Use both floor colours from this exact scanline.
            const uint32_t a = row[0] & 0xffffffu;
            uint32_t b = a;
            for (int i = 1; i < 32 && b == a; ++i) b = row[i] & 0xffffffu;
            for (int x = 0; x < width; ++x) {
                const uint32_t pixel = row[margin + frame_left + x] & 0xffffffu;
                // The parent window's HP plate enters the lower-left of this
                // source crop. The Jobs vitals panel covers that portion.
                const bool below_vitals = top+y >= 157 && left+x < 146;
                roster[y * width + x] = below_vitals || pixel == a || pixel == b ? 0 : 0xff000000u | pixel;
            }
        }
        available = true;
    }

    void draw(std::vector<uint32_t>& canvas, const uint32_t* wide, int stride) const {
        draw_backdrop(canvas, wide, stride);
        if (!available) return;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const uint32_t pixel = roster[y * width + x];
                if (pixel) canvas[(top + y) * 384 + left + x] = pixel & 0xffffffu;
            }
        }
    }
};

// v0.4.3 (owner, Dec 12: "Yes, B + rework"): one roster placement for every Unit Info picture. The game's 16:9 frame
// at RosterBackdrop::frame_dx/frame_dy (-31,+24 at 342 wide) over the floor above (draw_backdrop), whole: the change Jobs
// accept card, the reworked cards and the plain roster screen with no card all show the grid on the same pixels, so a
// hand-off between them never moves or rescales it.
// v0.4.3 (owner, Dec 12: "make sure no cutoffs or fake backgrounds"; then "Yes, do that"): the frame's left edge on the
// canvas's left edge (nothing of it cut), its last row on the canvas's last row; where it does not reach (the top 24 rows,
// the right 42 columns at 342 wide) the picture is plain black, never a painted floor.
constexpr int roster_x=0,roster_y=24;
constexpr uint32_t outside_frame=0x000000;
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
}
// The roster's floor in the frame's top-left 32x16 corner: two colours in the diamond pattern (the light diamond 0, 4,
// ..., 28, 30, 28, ..., 4 pixels wide on rows 0-15; native frames 21090, 21250). Other scenes (a fade to black, the
// Item List, a battle) are not shown as the roster.
inline bool roster_floor(const uint32_t* wide,int stride){
    if(!wide || stride<32)return false;
    static constexpr int widths[16]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    const uint32_t a=wide[0]&0xffffffu;uint32_t b=a;
    for(int r=0;r<16 && b==a;++r)for(int x=0;x<32 && b==a;++x)b=wide[static_cast<size_t>(r)*stride+x]&0xffffffu;
    if(a==b)return false;
    auto bright=[](uint32_t p){return ((p>>16)&255u)+((p>>8)&255u)+(p&255u);};
    const uint32_t light=bright(a)>bright(b)?a:b,dark=light==a?b:a;
    for(int r=0;r<16;++r){
        int n=0;
        for(int x=0;x<32;++x){const uint32_t p=wide[static_cast<size_t>(r)*stride+x]&0xffffffu;if(p!=light && p!=dark)return false;n+=p==light;}
        if(n!=widths[r])return false;
    }
    return true;
}

} // namespace viewer_jobs
