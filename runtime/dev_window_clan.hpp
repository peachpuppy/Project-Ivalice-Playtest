#pragma once
#include "dev_window_hud.hpp"
#include "dev_window_law.hpp"
#include <algorithm>
#include <vector>

// One native-sized pixel grid for all the text and icons. Only the surrounding
// parchment is extended. Both paint and stylus mapping use the same lower crop.
namespace viewer_clan {
using viewer_layout::Rect;
constexpr int width=384,height=216;
enum class Page {home,quest_list,quest_report,other,ledger};
struct QuestCatalog;
struct DrawData {
    const viewer_law::Assets* assets=nullptr;
    const QuestCatalog* catalog=nullptr;
    int home_row=-1;
};
struct Piece {Rect source;int x,y;bool paint=true;};
struct Layout {
    std::vector<Piece> pieces;
    void add(Rect src,int x,int y){pieces.push_back({src,x,y,true});}
    void map(Rect src,int x,int y){pieces.push_back({src,x,y,false});}
};
inline viewer_layout::Point touch(const Layout& layout,int w,int h,int x,int y){
    if(x<0 || y<0 || x>=w || y>=h)return {};
    const int cx=static_cast<int>(int64_t(x)*width/w),cy=static_cast<int>(int64_t(y)*height/h);
    for(auto i=layout.pieces.rbegin();i!=layout.pieces.rend();++i){
        const int dx=cx-i->x,dy=cy-i->y;
        if(dx>=0 && dx<i->source.w && dy>=0 && dy<i->source.h)
            return {i->source.x+dx,192+i->source.y+dy};
    }
    return {};
}
inline void copy(const uint32_t* src,Piece piece,std::vector<uint32_t>& canvas){
    const Rect r=piece.source;
    for(int y=0;y<r.h;++y)
        std::copy_n(src+(r.y+y)*256+r.x,r.w,canvas.data()+(piece.y+y)*width+piece.x);
}
// A mirrored repeat has no jump between the first and last texel.
inline int mirror(int value,int span){
    const int step=value%(2*span);
    return step<span?step:2*span-1-step;
}
inline void paper(const uint32_t* parchment,const uint32_t* upper,std::vector<uint32_t>& canvas){
    canvas.resize(width*height);
    for(int y=0;y<height;++y){
        const int sy=y*191/(height-1);
        for(int x=0;x<width;++x){
            if(!parchment){
                canvas[y*width+x]=upper[39*256+108];
                continue;
            }
            // The quiet strip to the right of the native command panel contains
            // a single continuous painted sheet, including its watermark. Use
            // each part once; keep the native edge and the full header weave.
            int sx=0;
            if(y<28)sx=x*255/(width-1);
            else if(x<12)sx=255-x;
            else if(x>=width-12)sx=256-(width-x);
            else sx=88+(x-12)*156/(width-25);
            canvas[y*width+x]=parchment[sy*256+sx];
        }
    }
}
inline void band(std::vector<uint32_t>& canvas,int x,int y,int w,int h,uint32_t color){
    for(int row=0;row<h;++row)std::fill_n(canvas.data()+(y+row)*width+x,w,color);
}
// Stepped corners and quiet, continuous edges on the game's native pixel grid.
inline int rounded_inset(int row,int h,int radius){
    const int d=std::min(row,h-1-row);
    return d>=radius?0:(radius-d)*(radius-d)/radius;
}
inline void rounded(std::vector<uint32_t>& c,int x,int y,int w,int h,int radius,uint32_t color){
    for(int r=0;r<h;++r){
        const int inset=rounded_inset(r,h,radius);
        band(c,x+inset,y+r,w-2*inset,1,color);
    }
}
constexpr int card_inner_radius=4;
inline void card(std::vector<uint32_t>& c,int x,int y,int w,int h){
    rounded(c,x,y,w,h,6,0x91623e);
    rounded(c,x+1,y+1,w-2,h-2,5,0xf2d394);
    rounded(c,x+2,y+2,w-4,h-4,card_inner_radius,0xe8cc90);
}
// System pages may be visited before the player has ever opened Clan Home.
// The live Save/Load framebuffer already contains a header and is not blank paper.
inline void system_paper(const uint32_t* home,std::vector<uint32_t>& canvas){
    if(home){paper(home,home,canvas);return;}
    canvas.assign(width*height,0x6d3c14);
    rounded(canvas,4,0,width-8,height,4,0x965d2c);
    rounded(canvas,8,2,width-16,height-4,4,0xae7d3c);
}
inline int label(std::vector<uint32_t>& c,const DrawData& data,int x,int y,const std::string& text,
                 uint32_t outline,uint32_t shadow,uint32_t ink){
    if(!data.assets || !data.assets->font.ok())return x;
    const auto& f=data.assets->font;
    // Draw outlines first so overlapping bearings never erase a previous letter's ink.
    const uint32_t colors[]={0,outline,shadow,ink};
    int end=x;
    for(int level=1;level<=3;++level){
        end=x;
        for(unsigned char ch:text){
            const int idx=f.index(viewer_law::codepoint(ch));
            for(int dy=0;dy<16 && y+dy<height;++dy)for(int dx=0;dx<16 && end+dx<width;++dx)
                if(y+dy>=0 && end+dx>=0 && f.level(idx,dx,dy)==level)c[(y+dy)*width+end+dx]=colors[level];
            end+=f.advance(idx);
        }
    }
    return end;
}
inline void shell(std::vector<uint32_t>& c,int top=17,int bottom=202){
    const int h=bottom-top;
    rounded(c,7,top+2,370,h,7,0x795637);
    card(c,7,top,370,h);
    rounded(c,11,top+4,362,24,5,0x813e2c);
    band(c,16,top+26,352,1,0xb77b48);
    band(c,17,bottom-21,350,1,0xc39f66);
    band(c,17,bottom-20,350,1,0xf2dca1);
}
inline bool calendar_outline(uint32_t rgb,bool countdown){
    return rgb==0x381818 || (countdown && rgb==0x106141);
}
// Read the live text bounds. Its bright fill only belongs to a glyph between
// the outlines (the source's pale decorative paper also uses this ink).
inline Rect calendar_ink(const uint32_t* upper,Rect area,bool countdown){
    std::array<bool,256> outline{};
    int seed=-1;
    for(int y=area.y;y<area.y+area.h;++y)for(int x=area.x;x<area.x+area.w;++x){
        const uint32_t rgb=upper[y*256+x]&0xffffffu;
        outline[x]=outline[x] || calendar_outline(rgb,countdown);
        if(rgb==0x381818)seed=x; // The date and the countdown's number each use a dark outline.
    }
    if(seed<0)return {};
    int first=seed,last=seed;
    for(int x=seed-1;x>=area.x && first-x<=16;--x)if(outline[x])first=x;
    for(int x=seed+1;x<area.x+area.w && x-last<=16;++x)if(outline[x])last=x;
    return {first,area.y,last-first+1,area.h};
}
inline void calendar_line(const uint32_t* upper,std::vector<uint32_t>& canvas,Rect ink,int left,int top,bool countdown){
    for(int y=ink.y;y<ink.y+ink.h;++y){
        int first=ink.x+ink.w,last=ink.x-1;
        for(int x=ink.x;x<ink.x+ink.w;++x)if(calendar_outline(upper[y*256+x]&0xffffffu,countdown)){
            first=std::min(first,x);last=x;
        }
        for(int x=first;x<=last;++x){
            const uint32_t pix=upper[y*256+x],rgb=pix&0xffffffu;
            if(calendar_outline(rgb,countdown) || rgb==0xdbd3cb || (countdown && rgb==0xb2cb82))
                canvas[(top+y-ink.y)*width+left+x-ink.x]=pix;
        }
    }
}
inline int home_row(const uint32_t* lower){
    const int ys[]={62,78,94,110,126,156,172};
    for(int row=0;row<7;++row)for(int y=ys[row]-4;y<=ys[row]+4;++y)
        for(int x=6;x<=14;++x)if((lower[y*256+x]&0xffffff)==0xffffa6)return row;
    return -1;
}
inline std::string auction_text(const uint32_t* upper,const DrawData& data,Rect line){
    if(!data.assets || !data.assets->font.ok() || !line.w)return {};
    const auto& f=data.assets->font;
    int first=256,last=-1;
    for(int y=177;y<=186;++y)for(int x=line.x;x<line.x+line.w;++x)
        if((upper[y*256+x]&0xffffff)==0x381818){first=std::min(x,first);last=std::max(x,last);}
    if(last<first)return {};
    std::string digits;
    for(int pos=first-2;pos<=last && digits.size()<4;){
        bool found=false;
        for(char digit='0';digit<='9' && !found;++digit){
            const int idx=f.index(digit),adv=f.advance(idx);
            if(adv<=0)continue;
            for(int adj=0;adj<=3 && !found;++adj){
                const int left=pos+adj;
                if(left<0 || left+adv>=256)continue;
                bool same=true;
                for(int y=177;y<=186 && same;++y)for(int dx=0;dx<adv;++dx)
                    if((f.level(idx,dx,y-174)==3)!=((upper[y*256+left+dx]&0xffffff)==0xdbd3cb)){same=false;break;}
                if(same){digits+=digit;pos=left+adv;found=true;}
            }
        }
        if(!found){if(pos<last-1)return {};break;}
    }
    if(digits.empty())return {};
    return first-line.x>16?"Auction ends in "+digits+" day(s).":digits+" day(s) until next auction.";
}
inline void home_ledger(const uint32_t* upper,const uint32_t* lower,std::vector<uint32_t>& canvas,
                        const DrawData& data,Layout& hits){
    // Draw the live command ink and selection on the same copper panel as the other lists.
    rounded(canvas,12,47,89,134,4,0xa85b3d);
    // Close four blank scanlines between the command groups. This leaves
    // the native Laws lettering and its selector above the footer rule.
    for(const Piece& group:{Piece{{0,40,84,92},12,44},Piece{{0,136,84,45},12,136}}){
        if(!lower)break; // cold Clan entry: stats are ready; the command list is still sliding
        for(int row=0;row<group.source.h;++row){
            const int y=group.source.y+row;
            if(y<43 || y>180)continue;
            for(int x=4;x<83;++x){
                const uint32_t pix=lower[y*256+x],r=(pix>>16)&255,g=(pix>>8)&255;
                if(r<120 || r>222 || g>r)canvas[(group.y+row)*width+group.x+x]=pix;
            }
        }
        hits.map(group.source,group.x,group.y);
    }
    band(canvas,104,48,1,130,0xb98e53);
    band(canvas,259,48,1,130,0xb98e53);
    for(int y=7;y<24;++y)for(int x=41;x<148;++x){
        const uint32_t pix=upper[y*256+x],rgb=pix&0xffffffu;
        if(rgb==0x381818 || rgb==0xdbd3cb)canvas[(y+15)*width+x+105]=pix;
    }
    // The crest extends above and below its disc. Preserve each complete scanline
    // between its outer ink pixels, without carrying the green rectangular banner.
    for(int y=0;y<48;++y){
        int left=40,right=-1;
        for(int x=4;x<40;++x){
            const uint32_t v=upper[y*256+x]&0xffffffu;
            if(v==0x282859 || v==0x080818 || ((v>>16)>140 && (v&255)<75)){
                left=std::min(left,x);right=std::max(right,x);
            }
        }
        if(left<=right)copy(upper,{{left,y,right-left+1,1},104+left,15+y},canvas);
    }
    // Exclude the green backing of the old stats panel, leaving its native
    // ink, dimmed labels, coloured bullets and variable totals on the ledger.
    for(int y=47;y<153;++y)for(int x=11;x<145;++x){
        if(y<61 && x<36)continue;
        const uint32_t pix=upper[y*256+x],rgb=pix&0xffffffu;
        const int r=(rgb>>16)&255,g=(rgb>>8)&255,b=rgb&255;
        if(r>=119 && g>=r && g>b)continue;
        canvas[(y+16)*width+104+x]=pix;
    }
    // Animated stat bullets pass through green hues also used by the backing.
    // Copy their original eight-pixel silhouettes, independent of their hue.
    for(const int sy:{68,108,124,140}){
        const int sx=sy==68?12:11;
        constexpr int inset[]={2,1,0,0,0,0,1,2};
        for(int row=0;row<8;++row)
            copy(upper,{{sx+inset[row],sy+row,8-2*inset[row],1},104+sx+inset[row],16+sy+row},canvas);
    }
    // Keep all four talent rows and every digit. Their original base paper
    // matches the common ledger, including the gold space between bars.
    for(int y=20;y<34;++y)for(int x=155;x<256;++x)
        if((upper[y*256+x]&0xffffffu)==0x9a4130)
            canvas[(25+y-20)*width+266+x-155]=0xffdda2;
    copy(upper,{{155,36,101,100},266,49},canvas);
    for(int y=140;y<168;++y)for(int x=155;x<256;++x){
        const uint32_t v=upper[y*256+x]&0xffffffu;
        if(v!=0xd3c379 && v!=0xb2a269)canvas[(153+y-140)*width+266+x-155]=v;
    }
    // Move the lower talent totals up into their own footer column so both
    // date fields can use the entire bottom line.
    const Rect date=calendar_ink(upper,{36,163,114,12},false);
    const Rect countdown=calendar_ink(upper,{36,177,204,10},true);
    const std::string notice=auction_text(upper,data,countdown);
    calendar_line(upper,canvas,date,17,186,false);
    if(notice.empty())calendar_line(upper,canvas,countdown,367-countdown.w,187,true);
    else{
        int pixels=0;
        for(unsigned char ch:notice)pixels+=data.assets->font.advance(data.assets->font.index(ch));
        label(canvas,data,367-pixels,183,notice,0x381818,0x381818,0xdbd3cb);
    }
}

#include "dev_window_clan_pills.hpp"
#include "dev_window_clan_ledger.hpp"
#include "dev_window_clan_report.hpp"
#include "dev_window_clan_quests.hpp"
#include "dev_window_clan_territory.hpp"

inline Page page(const uint32_t* upper,const uint32_t* lower){
    const auto matches=[&](int x,int y,uint32_t rgb){return viewer_hud::close_to(lower[y*256+x],rgb,6);};
    if(viewer_hud::clan_menu(upper,lower) && matches(6,45,0x551c1c) && matches(2,54,0xaa5134))return Page::home;
    if(report_page(lower))return Page::quest_report;
    if(quests_page(lower))return Page::quest_list;
    if(ledger_page(lower))return Page::ledger;
    return Page::other;
}
inline void compose(const uint32_t* upper,const uint32_t* lower,std::vector<uint32_t>& canvas,
                    const uint32_t* home_lower=nullptr,const DrawData& data={},Layout* mapped=nullptr){
    Layout local;
    Layout& hits=mapped?*mapped:local;
    hits.pieces.clear();
    const Page p=page(upper,lower);
    paper(p==Page::home?lower:home_lower,upper,canvas);
    if(p!=Page::other)shell(canvas);
    switch(p){
        case Page::home:home_ledger(upper,lower,canvas,data,hits);break;
        case Page::quest_report:draw_report(upper,lower,canvas,hits,data);break;
        case Page::quest_list:draw_quests(upper,lower,canvas,hits,data);break;
        case Page::ledger:draw_ledger(upper,lower,canvas,hits,data);break;
        case Page::other:
            // v0.4.3: Clan Territory has its own 16:9 layout; the full quest detail keeps the game's page.
            if(territory_page(lower))draw_territory(upper,lower,canvas,hits,data);
            else hits.add({0,0,256,192},64,12);
            break;
    }
    for(const Piece& q:hits.pieces)if(q.paint)copy(lower,q,canvas);
}
} // namespace viewer_clan
