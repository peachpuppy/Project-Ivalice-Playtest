#pragma once
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"
#include "dev_jobs_portrait.hpp"
#include <array>
#include <cstdlib>

namespace viewer_dispatch {
using viewer_clan::Layout;
using viewer_layout::Rect;
using Canvas=std::vector<uint32_t>;
using viewer_shop::px;
enum class LayoutStage {leader,place};
// Pieces of the game's lower screen that are drawn whole elsewhere: while a
// unit is browsed for placement, its portrait (exact catalog pixels) and the
// name/HP plate; while a native question is open, its window. The field,
// banner and bottom row leave these pixels to the floor.
struct Hidden {
    const viewer_jobs_portrait::Portrait* face=nullptr;
    Rect box{};
    bool portrait(int x,int y) const{
        if(!face)return false;
        const int fx=x-int(face->left),fy=y-int(face->top);
        return fx>=0 && fy>=0 && fx<int(face->width) && fy<int(face->height) &&
               face->pixels[size_t(fy)*face->width+fx];
    }
    bool plate(int x,int y) const{return face && x<122 && y>=144;} // narrow portraits show the plate to x 0
    bool question(int x,int y) const{return box.w && x>=box.x-2 && x<box.x+box.w+2 && y>=box.y-2 && y<box.y+box.h+2;}
    bool operator()(int x,int y) const{return portrait(x,y) || plate(x,y) || question(x,y);}
};

// A swap can leave one neighbour left of the ring: up to 178 columns of roster
// (spare, 2026-12-10). The card spans canvas x 198-383, just clear of the field.
constexpr int roster_width=180, field_width=198, card_x=field_width, card_content_x=card_x+3;
constexpr int field_source_x=(256-field_width)/2;
inline bool parchment(uint32_t p){
    switch(p){
    case 0xebd38a:case 0xebc369:case 0xeba210:case 0xebaa28:case 0xebb241:
    case 0xebc361:case 0xebcb71:case 0xebcb79:case 0xebd382:return true;
    default:return false;
    }
}
inline bool pip(uint32_t p){
    return p==0x00e3fb || p==0x102828 || p==0x103882 || p==0x10baf3 || p==0x188aba || p==0x2059c3;
}
// The original panel has a plain parchment well underneath the heading.
// A condition, additional requirement, or active message can fill that space.
// Only remove it if it is still the original empty well at every pixel.
inline bool empty_well(const uint32_t* upper){
    for(int y=26;y<91;++y)for(int x=0;x<256;++x){
        const auto background=x<4 || x>=252?0xebc369u:0xebd38au;
        if(px(upper,x,y)!=background)return false;
    }
    return true;
}
// Keep every visible sprite on *both* sides of the ring, every page marker
// and arrow, plus room for the top heading. If this roster cannot fit in the
// available width, keep the original screens instead of trimming neighbors.
inline int roster_start(const uint32_t* upper){
    int first=256,last=-1;
    for(int y=91;y<192;++y)for(int x=0;x<256;++x)
        if(!parchment(px(upper,x,y))){first=std::min(first,x);last=std::max(last,x);}
    // Back from Equip Units the ring is drawn a few frames before its units:
    // an empty roster still fits (main-PC run, build 20, frames 11215-11245).
    if(first>last)first=last=256-roster_width;
    if(last-first+1>roster_width)return -1;
    for(int y=0;y<26;++y)for(int x=roster_width;x<256;++x){
        const auto p=px(upper,x,y);
        if(y<18 ? p!=px(upper,255,y) : !parchment(p))return -1;
    }
    return std::clamp(80,std::max(0,last-roster_width+1),std::min(first,256-roster_width));
}
inline bool floor_colour(uint32_t p){
    const unsigned r=p>>16,g=(p>>8)&255,b=p&255;
    return g>r && g>b && b>=70 && b<=135;
}
inline bool empty_field_edges(const uint32_t* lower,const Hidden& hidden={}){
    // Test the bands removed from the outer edges against floor shades
    // actually present on the same scanline. A wider board, cursor, text or
    // even one unit pixel in the gutter sends this state to the complete pair.
    for(int y=70;y<160;++y){
        std::array<uint32_t,64> colours{};
        int n=0;
        for(int base:{32,192})for(int x=base;x<base+32;++x){
            // A browsed unit's portrait or plate can cover a sample: take the
            // same floor phase one period to the right instead.
            int sx=x;
            while(hidden(sx,y) && sx+32<field_source_x+field_width)sx+=32;
            const auto p=px(lower,sx,y);
            if(floor_colour(p) && std::find(colours.begin(),colours.begin()+n,p)==colours.begin()+n)
                colours[n++]=p;
        }
        for(int x=0;x<256;++x){
            if(x>=field_source_x && x<field_source_x+field_width)continue;
            if(hidden(x,y))continue;
            const auto p=px(lower,x,y);
            if(x==255 && p==0)continue; // Last column of the 3D plane.
            if(std::find(colours.begin(),colours.begin()+n,p)==colours.begin()+n)return false;
        }
    }
    return true;
}
inline void copy(Canvas& c,const uint32_t* source,Rect r,int dx,int dy){
    viewer_clan::copy(source,{r,dx,dy,true},c);
}
inline void lower_piece(Canvas& c,Layout& hits,const uint32_t* lower,Rect r,int dx,int dy,const Hidden& hidden={}){
    if(hidden.face || hidden.box.w){
        for(int y=0;y<r.h;++y)for(int x=0;x<r.w;++x){
            const int cx=dx+x,cy=dy+y;
            if(cx<0 || cy<0 || cx>=viewer_clan::width || cy>=viewer_clan::height || hidden(r.x+x,r.y+y))continue;
            c[size_t(cy)*viewer_clan::width+cx]=px(lower,r.x+x,r.y+y);
        }
    }else copy(c,lower,r,dx,dy);
    hits.map(r,dx,dy);
}
// Pick a blank native column between the title and its numerical fields.
// Preserve the full header if there is no such column in a longer title.
inline int split_header(const uint32_t* lower){
    for(int x=141;x>=112;--x){
        bool blank=true;
        for(int y=0;y<31 && blank;++y){
            const auto p=px(lower,x,y);
            for(int i=-3;i<=3;++i){
                const auto q=px(lower,x+i,y);
                for(int shift:{0,8,16})
                    blank&=std::abs(int((q>>shift)&255)-int((p>>shift)&255))<=8;
            }
        }
        if(blank)return x;
    }
    return -1;
}
inline void floor(Canvas& c,const uint32_t* lower,int column=0){
    c.resize(viewer_clan::width*viewer_clan::height);
    for(int y=0;y<viewer_clan::height;++y){
        int sy=y-9;
        if(sy<70)sy=70+(sy-70+96)%32;
        if(sy>=160)sy=128+(sy-128)%32;
        const auto* row=lower+256*sy;
        for(int x=0;x<viewer_clan::width;++x)c[y*viewer_clan::width+x]=row[column+(x+field_source_x)%32]&0xffffffu;
    }
}
inline bool plain_floor(const uint32_t* lower,Rect area,const Hidden& hidden={}){
    for(int y=area.y;y<area.y+area.h;++y)for(int x=area.x;x<area.x+area.w;++x){
        if(hidden(x,y))continue;
        const auto p=px(lower,x,y);
        if(!floor_colour(p) && !(x==255 && p==0))return false;
    }
    return true;
}
inline bool draw(Canvas& c,Layout& hits,const uint32_t* upper,const uint32_t* lower,LayoutStage stage,
                 const Hidden& hidden={}){
    hits.pieces.clear();
    if(!upper || !lower || !empty_well(upper))return false;
    const int roster=roster_start(upper);
    if(roster<0 || !empty_field_edges(lower,hidden))return false;
    const bool place=stage==LayoutStage::place;
    if(place && (!plain_floor(lower,{0,32,34,38},hidden) || !plain_floor(lower,{126,160,4,32},hidden) ||
                 !plain_floor(lower,{223,32,33,12},hidden) || !plain_floor(lower,{223,64,33,6},hidden)))return false;
    if(!place && !plain_floor(lower,{198,160,25,32},hidden))return false;
    // A browsed unit's portrait fills the left columns; take the floor's
    // phase from columns that are always plain floor (not the black last one).
    floor(c,lower,hidden.face?192:0);
    const int split=split_header(lower);
    if(split<0){
        lower_piece(c,hits,lower,{0,0,256,32},0,0);
    }else{
        lower_piece(c,hits,lower,{0,0,split,32},0,0);
        for(int y=0;y<32;++y)viewer_clan::band(c,split,y,128,1,px(lower,split,y));
        lower_piece(c,hits,lower,{split,0,256-split,32},split+128,0);
    }
    if(place){
        // Capacity/destination on the left, original Back tab at the right.
        // The native banner is entirely within the first 223 columns.
        lower_piece(c,hits,lower,{34,32,189,38},7,37,hidden);
        lower_piece(c,hits,lower,{223,44,33,20},351,32);
    }else{
        // The original also shows the leader prompt, its selector and six
        // suitability indicators. Keep this entire row above the party card.
        lower_piece(c,hits,lower,{0,32,256,38},0,34);
    }
    lower_piece(c,hits,lower,{field_source_x,70,field_width,90},0,79,hidden);
    if(place){
        lower_piece(c,hits,lower,{0,160,128,32},0,184,hidden);
        lower_piece(c,hits,lower,{128,160,128,32},256,184);
    }else{
        // The unassigned-leader screen has Back at bottom right. It is also
        // possible for a tutorial to occupy the bottom before then: the
        // caller keeps both original screens throughout that modal.
        lower_piece(c,hits,lower,{0,160,198,32},0,184);
        lower_piece(c,hits,lower,{223,160,33,32},351,34);
    }
    const int y=place?52:75;
    viewer_clan::rounded(c,card_x,y,roster_width+6,132,4,0x53372b);
    viewer_clan::rounded(c,card_x+1,y+1,roster_width+4,130,3,0xa88455);
    viewer_clan::rounded(c,card_x+2,y+2,roster_width+2,128,2,0xebd38a);
    copy(c,upper,{0,0,roster_width,26},card_content_x,y+3);
    // The whole last scanline is part of the original markers. Leave a pixel
    // of parchment below their dark edge even at this compact card size.
    copy(c,upper,{roster,91,roster_width,101},card_content_x,y+29);
    for(int i=0;i<roster_width;++i){
        const auto p=px(upper,roster+i,191);
        if(pip(p))c[(y+130)*viewer_clan::width+card_content_x+i]=0x102828;
    }
    if(hidden.box.w){
        // The native question, whole, where the field puts it; its answers stay tappable.
        const Rect b{hidden.box.x-2,hidden.box.y-2,hidden.box.w+4,hidden.box.h+4};
        lower_piece(c,hits,lower,b,b.x-field_source_x,b.y+9);
    }
    if(hidden.face){
        // The browsed unit's portrait, name/HP plate and A/R tabs stay together as the
        // DS stacks them, bottom at the screen edge (the bottom row's own offset).
        const auto& f=*hidden.face;
        for(int y=0;y<192;++y)for(int x=0;x<128;++x){
            const int cy=y+24;
            if(cy>=viewer_clan::height)continue;
            const auto v=px(lower,x,y);
            const bool plate=hidden.plate(x,y) && v!=px(lower,192+x%32,y<160?y:128+(y-128)%32);
            if(hidden.portrait(x,y) || plate)c[size_t(cy)*viewer_clan::width+x]=v;
        }
        (void)f;
    }
    return true;
}

} // namespace viewer_dispatch
