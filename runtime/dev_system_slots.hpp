#pragma once

#include "dev_window_clan.hpp"
#include "dev_input.h"

// Save and Load are vertical on the DS. Keep the game's save system and menu
// state authoritative: the horizontal cards only rearrange its live pixels.
namespace viewer_system_slots {
using viewer_clan::Rect;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using Canvas=std::vector<uint32_t>;
enum class Page { none, save, load };
enum class Stage { pick, confirm, message };
struct State {
    Page page=Page::none;
    Stage stage=Stage::pick;
    int selected=-1;
    bool visible=false, wide_message=false;
    bool empty[2]{};
    Rect dialog{};
    Canvas cards;   // Unobscured rows of the current page, for modal dialogs.
};
inline uint32_t pixel(const uint32_t* src,int x,int y){return src[y*256+x]&0xffffffu;}
inline bool active(const State& s){return s.visible;}
inline Page page_type(const uint32_t* lower){
    if(!lower || pixel(lower,5,10)!=0x964534 || pixel(lower,9,23)!=0x141414)return Page::none;
    const auto a=pixel(lower,2,31),b=pixel(lower,2,169);
    if(a==0x966d5d && b==0x382c28)return Page::save;
    if(a==0x204d55 && b==0x79ba9e)return Page::load;
    return Page::none;
}
inline int focus(const uint32_t* lower){
    for(int n=0;n<2;++n)for(int y=36+70*n;y<=43+70*n;++y)
        for(int x=7;x<=14;++x)if(pixel(lower,x,y)==0xffefbe)return n;
    return -1;
}
inline bool filled(const uint32_t* src,int n){
    // The native Clan Members icon has a dark outline and a cream fill.
    // An unrecognised/empty card stays in the original game layout.
    for(int y=74+n*70;y<89+n*70;++y)for(int x=30;x<43;++x)
        if(pixel(src,x,y)==0xe7e7ae)return true;
    return false;
}
inline bool empty_card(const uint32_t* src,int n){
    const int y=70*n;
    return pixel(src,21,39+y)==0x6d5d45 && pixel(src,40,50+y)==0x866d55 &&
           pixel(src,60,58+y)==0x4d3c34 && pixel(src,100,66+y)==0x4d3c34;
}
constexpr uint32_t modal_ground=0x963c2c;
inline Rect dialog_bounds(const uint32_t* lower,int stride=256){
    int left=stride,right=-1,top=128,bottom=-1;
    for(int y=57;y<126;++y)for(int x=0;x<stride;++x)
        if((lower[y*stride+x]&0xffffffu)==modal_ground){
            left=std::min(left,x);right=std::max(right,x);
            top=std::min(top,y);bottom=std::max(bottom,y);
        }
    return right<left?Rect{}:Rect{left,top,right-left+1,bottom-top+1};
}
inline void update(State& s,const uint32_t* lower,const uint32_t* wide=nullptr,int stride=0){
    const Page p=page_type(lower);
    const int selected=p==Page::none?-1:focus(lower);
    if(p==Page::none || p!=s.page)s={};
    s.visible=false;s.wide_message=false;
    if(p==Page::none)return;
    // At the start of writing, the game slides its warning across the native
    // centre crop. The complete book icon and BOTH lines live on the wide frame.
    if(selected<0){
        if(s.page==p && !s.cards.empty() && wide && stride>256 && stride<=448){
            const Rect wide_box=dialog_bounds(wide,stride);
            if(wide_box.h==36 && wide_box.y==66 && wide_box.x>1 &&
               wide_box.x+wide_box.w<stride-1 && wide_box.w>150 && wide_box.w<338){
                s.visible=true;s.stage=Stage::message;s.wide_message=true;s.dialog=wide_box;
            }
        }
        return;
    }
    const Rect dialog=dialog_bounds(lower);
    if(dialog.w==0){
        for(int n=0;n<2;++n){
            s.empty[n]=empty_card(lower,n);
            if(!s.empty[n] && !filled(lower,n)){s={};return;}
        }
        s.cards.assign(lower,lower+256*192);
        s.page=p;s.selected=selected;s.visible=true;s.stage=Stage::pick;s.dialog={};return;
    }
    // Do not invent details from a restored state, an empty file, a moving
    // box, or an unrecognised confirmation. Native presentation handles them.
    if(s.page!=p || s.cards.empty())return;
    for(int n=0;n<2;++n){
        const bool header_empty=pixel(lower,21,39+n*70)==0x6d5d45;
        if(s.empty[n]!=header_empty){
            // A newly written slot has new stats as well as a different
            // heading. Only refresh it after all of its data is visible.
            if(dialog.y<90+n*70 && dialog.y+dialog.h>37+n*70)return;
            if(!header_empty && !filled(lower,n))return;
            s.empty[n]=header_empty;
        }
    }
    if(dialog.x<2 || dialog.x+dialog.w>=255 ||
       dialog.y!=66 || (dialog.h!=52 && dialog.h!=20))return;
    s.dialog=dialog;s.selected=selected;s.visible=true;
    s.stage=dialog.h==52?Stage::confirm:Stage::message;
    // Refresh the unobscured area, e.g. the newer time after a successful save.
    const int x0=dialog.x-2,x1=dialog.x+dialog.w+2;
    for(int y=0;y<192;++y){
        auto* dest=s.cards.data()+y*256;const auto* src=lower+y*256;
        if(y<dialog.y-2 || y>=dialog.y+dialog.h+2){std::copy_n(src,256,dest);continue;}
        std::copy_n(src,x0,dest);std::copy(src+x1,src+256,dest+x1);
    }
}
inline uint32_t directions(const State& s,uint32_t held){
    if(!active(s) || s.stage==Stage::message)return held;
    uint32_t out=held&~(DEV_BUTTON_LEFT|DEV_BUTTON_RIGHT);
    if(held&DEV_BUTTON_LEFT)out|=DEV_BUTTON_UP;
    if(held&DEV_BUTTON_RIGHT)out|=DEV_BUTTON_DOWN;
    return out;
}
template<class Keep>
inline void ink(const uint32_t* src,Canvas& c,Rect r,int dx,int dy,Keep keep){
    for(int j=0;j<r.h;++j)for(int i=0;i<r.w;++i){
        const auto v=pixel(src,r.x+i,r.y+j);if(keep(v))c[(dy+j)*viewer_clan::width+dx+i]=v;
    }
}
inline bool header_ink(uint32_t v){return v!=0x864534 && v!=0xbe653c && v!=0xc78655;}
inline bool name_ink(uint32_t v){return v!=0xbe653c && v!=0xd77555 && v!=0xe78e5d && v!=0xc78655;}
inline bool stat_ink(uint32_t v){return v!=0xbe653c && v!=0x8e342c && v!=0xb66555 && v!=0xffffe7;}
inline bool modal_ink(uint32_t v){return v!=modal_ground;}
inline void draw_slot(const State& s,Canvas& c,int n,int x){
    using namespace viewer_clan;
    const auto* src=s.cards.data();constexpr int y=50,w=174,h=86;
    const int sy=70*n;const bool selected=n==s.selected;
    rounded(c,x,y,w,h,5,selected?0x693828:0xa47752);
    rounded(c,x+1,y+1,w-2,h-2,4,selected?0xffb441:0xe0be85);
    rounded(c,x+3,y+3,w-6,h-6,3,s.empty[n]?0x4d3c34:0xbe653c);
    rounded(c,x+4,y+4,w-8,17,2,s.empty[n]?0x866d55:0xca8761);
    if(selected){
        constexpr int edge[]={3,2,1,0,0,0,0,0,1,2,3};
        for(int j=0;j<11;++j){const int e=edge[j];copy(src,{{5+e,35+sy+j,11-2*e,1},x+9+e,y+7+j},c);}
    }
    if(s.empty[n]){
        ink(src,c,{19,39+sy,36,11},x+23,y+7,[](uint32_t v){return v==0x1c242c || v==0x4d1c24;});
        // Preserve the game's own centred "No data." glyphs at native size.
        ink(src,c,{85,58+sy,86,24},x+(w-86)/2,y+42,[](uint32_t v){return v==0x3c1c1c || v==0xdfd7cf;});
        return;
    }
    ink(src,c,{19,39+sy,36,11},x+23,y+7,header_ink);
    // A long custom name may occupy the whole native name strip. Move the
    // clock into the header only when it would overlap the name.
    bool long_name=false;
    for(int j=56+sy;j<71+sy && !long_name;++j)for(int i=95;i<174;++i)
        if(name_ink(pixel(src,i,j))){long_name=true;break;}
    ink(src,c,{62,38+sy,34,12},x+(long_name?60:w-46),y+7,header_ink);
    ink(src,c,{20,56+sy,154,15},x+11,y+26,name_ink);
    ink(src,c,{163,38+sy,75,13},x+w-80,y+(long_name?7:26),header_ink);
    rounded(c,x+7,y+44,w-14,38,3,0x8e342c);
    for(int row=0;row<2;++row){
        const int left=row?122:30,top=74+sy,dy=y+47+17*row;
        ink(src,c,{left,top,row?87:72,15},x+13,dy,stat_ink);
        const int start=row?208:100,end=row?237:120;
        int right=-1;
        for(int i=start;i<end;++i)for(int j=top;j<top+15;++j)
            if(pixel(src,i,j)==0xffffe7)right=i;
        if(right>=start)ink(src,c,{start,top,right-start+1,15},x+w-17-(right-start),dy,
                            [](uint32_t v){return v==0xffffe7;});
    }
}
inline void slot_hits(Layout& hits,int n,int x){
    // Every point inside the rebuilt card maps into its original file row.
    for(int dy=0;dy<86;dy+=40){
        int h=std::min(40,86-dy);
        hits.map({37,44+70*n,174,h},x,50+dy);
    }
}
inline void footer(const uint32_t* wide,int stride,Canvas& c,Layout& hits){
    // The native B control is moved to the true bottom-right in the game's wide
    // buffer. Recover its rightmost 40 columns and reuse the Clan rim builder.
    if(!wide || stride<256)return;
    int y=168;while(y<192 && (wide[y*stride+stride-6]&0xffffffu)!=0x652c0c)++y;
    if(y==192)return;
    const auto at=[&](int sx,int sy){return wide[sy*stride+stride-256+sx];};

    constexpr int x=331,dy=174,w=39;
    constexpr int inset[]={7,5,4,3,2,1,1,0,0,0,0,0,0,1,1,2,3,4,5,7};
    int first=250;while(first>216 && (at(first-1,y)&0xffffffu)==0x652c0c)--first;
    if(first<228 || first>233)return;
    const int left=first-7;
    for(int j=0;j<20;++j){
        const int e=inset[j],sy=y+j;
        for(int i=e;i<w-e;++i){
            const int r=std::min(i,w-1-i),sx=i>=w-1-e-3?left+r:std::min(left+i,255);
            uint32_t color=0;
            if(sy<192)color=at(sx,sy);
            else if(r!=e && j!=19 && !(j==18 && r==e+1))color=j==18 || r==e+1?0xae5d14:0xe7a634;
            c[(dy+j)*viewer_clan::width+x+i]=color;
        }
        const int count=std::min(w-e,256-left)-e;
        hits.map({left+e,std::min(sy,191),count,1},x+e,dy+j);
        if(int tip=w-2*e-count;tip>0)hits.map({256-tip,std::min(sy,191),tip,1},x+e+count,dy+j);
    }
}
inline void compose(const State& s,const uint32_t*,const uint32_t* lower,Canvas& c,
                    const uint32_t* parchment,const DrawData& data,Layout& hits,
                    const uint32_t* wide=nullptr,int stride=0){
    using namespace viewer_clan;
    hits.pieces.clear();system_paper(parchment,c);
    rounded(c,7,19,370,178,7,0x795637);card(c,7,17,370,178);
    const bool load=s.page==Page::load;
    rounded(c,11,21,362,24,5,load?0x385852:0x813e2c);
    band(c,16,43,352,1,load?0x73917c:0xb77b48);
    label(c,data,21,24,load?"Load":"Save",0x402823,0x85432e,0xffe5ba);
    draw_slot(s,c,0,15);draw_slot(s,c,1,195);
    rounded(c,15,141,354,30,4,load?0x92a792:0xb77955);
    rounded(c,16,142,352,28,3,load?0x48695e:0x884931);
    if(s.stage==Stage::pick){
        // Cut only the original live glyphs; select the full text, in the
        // player's supported language, by its native contrasting ink.
        const auto line_ink=[](uint32_t v){return v!=0x964534;};
        int first=256,last=-1;
        for(int i=15;i<241;++i)for(int j=9;j<=20;++j)
            if(line_ink(pixel(lower,i,j))){first=std::min(first,i);last=std::max(last,i);}
        if(last>=first)ink(lower,c,{first,9,last-first+1,12},23,151,line_ink);
        slot_hits(hits,0,15);slot_hits(hits,1,195);
    }else if(s.stage==Stage::confirm){
        const Rect r=s.dialog;
        ink(lower,c,{r.x+3,69,r.w-6,14},22,149,modal_ink);
        band(c,150,145,1,21,load?0x80978c:0xb77b48);
        for(int row=0;row<2;++row){
            const int left=row?289:155,sy=84+16*row;
            ink(lower,c,{r.x+3,sy,12,14},left+4,149,modal_ink);
            // Save uses the live answer glyphs, including the orange ink
            // that follows the game's cursor. Load keeps its neutral labels.
            const int action_w=std::min(row?46:110,r.w-18);
            for(int j=0;j<14;++j)for(int i=0;i<action_w;++i){
                auto rgb=pixel(lower,r.x+15+i,sy+j);
                if(rgb==modal_ground)continue;
                if(load && rgb==0xff4d0c)rgb=0x3c1c1c;
                if(load && rgb==0xffcf6d)rgb=0xdfd7cf;
                c[(149+j)*width+left+18+i]=rgb;
            }
            const int target_w=row?63:122;
            // Both choices are vertical in the original dialog.
            for(int i=0;i<target_w;i+=40)hits.map({r.x+5,sy,std::min(40,target_w-i),14},left+i,149);
        }
    }else{
        const Rect r=s.dialog;
        if(s.wide_message && wide && stride>256){
            // Rasterise the game's two lines uncut into a taller message rail.
            rounded(c,15,137,354,38,4,load?0x48695e:0x884931);
            for(int j=2;j<r.h-1;++j)for(int i=3;i<r.w-2;++i){
                const auto rgb=wide[(r.y+j)*stride+r.x+i]&0xffffffu;
                if(rgb!=modal_ground)c[(137+j)*width+(width-r.w)/2+i]=rgb;
            }
        }else{
            ink(lower,c,{r.x+3,r.y+2,r.w-6,r.h-4},(width-r.w+6)/2,148,modal_ink);
            hits.map({r.x+3,r.y+2,r.w-6,r.h-4},(width-r.w+6)/2,148);
        }
    }
    if(!s.wide_message)band(c,17,172,350,1,0xc39f66);
    footer(wide,stride,c,hits);
}
} // namespace viewer_system_slots

