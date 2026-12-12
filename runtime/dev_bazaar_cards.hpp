#pragma once
#include "dev_window_clan.hpp"
#include "dev_window_page_memory.hpp"

namespace viewer_bazaar {
using viewer_clan::Rect;
using Screen=const uint32_t*;
using Canvas=std::vector<uint32_t>;
enum class Page {none,transition,recipes,materials,confirm,other_message};
struct Reading {Page page=Page::none;int cursor=-1;bool interactive=false;};

// Bazaar and ordinary shopping share the scene. The 4a/4b pair of footer
// widgets belongs to trading loot; ordinary Buy/Sell uses 49 instead.
inline Reading read(const uint8_t* ram){
    namespace pm=viewer_page_memory;
    const pm::Mem m{ram};pm::Widgets w;
    if(m.u32(pm::scene_addr)!=0x00090002 || !pm::read_widgets(m,w) || w.n<5 ||
       w.has(pm::clan_menu) || w.has(pm::shop_list) || w.cls[2]!=0x020deb14 || w.cls[4]!=0x020deb14 ||
       m.u32(w.obj[2]+0x7c)!=0x4a || m.u32(w.obj[4]+0x7c)!=0x4b)return {};
    Page page=Page::transition;
    if(w.has(pm::loot_owner) && w.has(pm::loot_list) && w.has(pm::loot_picker))page=Page::materials;
    else if(w.has(pm::list_box) && !w.has(pm::loot_picker) && !w.has(pm::loot_list))page=Page::recipes;
    const auto manager=m.u32(0x021299ec),active=m.u32(0x021299f0);
    if(!m.ok(manager,4) || (manager&3u))return {Page::other_message};
    auto node=m.u32(manager);uint32_t prev=0;bool message=false;
    bool focused=false,moving=false;
    for(unsigned i=0;i<w.n;++i){
        if(w.cls[i]==0x0210b2c0 || w.cls[i]==pm::loot_owner)
            moving|=(m.u32(w.obj[i]+0x78)&0x100)!=0;
        if((page==Page::recipes && w.cls[i]==pm::list_box) ||
           (page==Page::materials && w.cls[i]==0x0210ba24)){
            const auto list=m.u32(w.obj[i]+8);
            focused|=m.u32(list)==0x020b31e8 && m.u32(w.obj[i]+0x78)==7 && (m.u32(list+0x78)&0x10)!=0;
        }
    }
    Reading result{page,-1,focused && !moving};
    for(unsigned count=0;node;++count){
        if(count>=128 || !m.ok(node,8) || (node&3u) || m.u32(node)!=prev)return {Page::other_message};
        if(m.ok(node,0x324) && m.u32(node+0x274)==node){
            if(message)return {Page::other_message};
            message=true;
            const auto options=m.u32(node+0x320),mode=m.u32(node+0x270);
            const int row=int(m.u32(node+0x31c)&0xffff);
            if(page!=Page::materials || m.u32(node+0x10)!=0x00440031 ||
               m.u32(node+0x14)!=0x0038009d || (m.u32(node+0x318)&0xff)!=2 ||
               (options&0xffff)==0xffff || (options>>16)==0xffff ||
               (options&0xffff)==(options>>16) || (mode!=0x16 && mode!=0x06 && mode!=0x10))
                return {Page::other_message};
            result=(mode==0x16 && m.u32(node+0x288)==7 && active==node && row<2)?
                Reading{Page::confirm,row,true}:Reading{Page::transition};
        }
        prev=node;node=m.u32(node+4);
    }
    return result;
}

inline uint32_t pixel(Screen s,int x,int y){return s[y*256+x]&0xffffffu;}
inline int header_y(Screen lower){
    // Both list widgets slide vertically before settling. Locate their own
    // ten-pixel header so the row names stay attached to the correct counts.
    for(int y=4;y<=45;++y)
        if(pixel(lower,6,y)==0x4d1c1c && pixel(lower,6,y-1)!=0x4d1c1c &&
           pixel(lower,6,y+9)==0x4d1c1c)return y;
    return -1;
}
inline bool text_pixel(uint32_t p){
    return p==0x3c1c1c || p==0xdfd7cf || p==0x381818 || p==0xdbd3cb;
}
inline bool warm_back(uint32_t p){
    const int r=int(p>>16),g=int((p>>8)&255),b=int(p&255);
    return r>=86 && g>=36 && g<150 && b<99 && 100*r>=145*g && g<=b+65;
}
constexpr int skip=-1;
struct Painter {
    Canvas& canvas;viewer_clan::Layout& hits;const viewer_law::Assets* assets;
    void box(Rect r,uint32_t edge,uint32_t fill){
        viewer_clan::rounded(canvas,r.x,r.y,r.w,r.h,3,edge);
        viewer_clan::rounded(canvas,r.x+1,r.y+1,r.w-2,r.h-2,2,fill);
    }
    void label(int x,int y,const char* s,bool dark=false){
        viewer_clan::label(canvas,{assets},x,y,s,dark?0xd8b985:0x512d24,dark?0xf1d5a1:0x7c422a,dark?0x573023:0xffefcd);
    }
    template<class F>void draw(Screen s,Rect src,int x,int y,F ink){
        for(int j=0;j<src.h;++j)for(int i=0;i<src.w;++i){
            const int p=ink(pixel(s,src.x+i,src.y+j));
            if(p!=skip)canvas[(y+j)*viewer_clan::width+x+i]=static_cast<uint32_t>(p);
        }
    }
    static int paper_text(uint32_t p){
        if(p==0xdfd7cf || p==0xdbd3cb)return 0x573023;
        if(p==0x3c1c1c || p==0x381818)return 0xe8c993;
        if(p==0x6d6965)return 0x78664e; // Materials this recipe cannot use.
        if(p==0x1c0c0c)return 0xe4c998;
        return skip;
    }
    static int light_text(uint32_t p){return text_pixel(p)?int(p):skip;}
    static int original(uint32_t p){return int(p);}
    static int on_merchant(uint32_t p){return warm_back(p)?skip:int(p);}
    // Preserve native-sized glyphs. For a long name, take back the blank
    // columns first. Exceptionally dense names also get their full header.
    bool row_name(Screen s,int sy,int x,int y,int available,bool selected){
        std::array<bool,126> ink{};int end=0;
        for(int i=0;i<126;++i)for(int j=0;j<16;++j)
            if(paper_text(pixel(s,36+i,sy+j))!=skip){ink[i]=true;end=i+1;break;}
        if(!end)return false;
        int excess=std::max(0,end-available);
        const int blanks=static_cast<int>(std::count(ink.begin(),ink.begin()+end,false));
        const bool dense=excess>blanks;
        const int limit=available-(dense?5:0);
        int dx=0;
        for(int i=0;i<end && dx<limit;++i){
            if(!ink[i] && excess){--excess;continue;}
            draw(s,{36+i,sy,1,16},x+dx++,y,paper_text);
        }
        if(dense){
            for(int i=0;i<3;++i)canvas[(y+11)*viewer_clan::width+x+limit+i*2]=0x573023;
            if(selected)draw(s,{36,sy,126,16},65,12,[](uint32_t p){
                return p==0x6d6965?0xd5c7a0:p==0x1c0c0c?0x563323:light_text(p);});
        }
        return true;
    }
    void shell(){
        viewer_clan::system_paper(nullptr,canvas);
        viewer_clan::card(canvas,5,6,374,209);
        box({9,9,366,21},0xc89a60,0x7b3e2d);
        box({10,32,207,143},0xa47c53,0xe9cd95);
        box({220,32,154,143},0x765333,0x176870);
        viewer_clan::band(canvas,12,174,359,1,0xb49365);
        label(15,12,"BAZAAR");
    }
    void chart(Screen upper){
        const bool reward=pixel(upper,144,168)==0x924138;
        bool long_name=false;
        if(reward)for(int y=158;y<175 && !long_name;++y)for(int x=84;x<184;++x)
            if(text_pixel(pixel(upper,x,y))){long_name=true;break;}
        for(int row=0;row<3;++row){
            const int sy=23+row*32,y=(long_name?33:35)+row*(long_name?33:38);
            const bool picked=pixel(upper,175,sy+7)==0xfbba41;
            const uint32_t fill=picked?0xfbba41:0x69cb9a;
            box({223,y,148,long_name?32:35},0x0a555f,fill);
            auto foreground=[&](uint32_t p){
                return p==fill || p==0x08828a || p==0x08718a || p==0x089a8a?skip:int(p);};
            draw(upper,{0,sy,17,18},226,y+1,foreground);
            draw(upper,{20,sy,51,18},244,y+1,light_text);
            draw(upper,{186,sy+1,65,16},303,y+1,foreground);
            // The complete chosen item fits on its own line under the category;
            // the game's empty slot remains visible until a material is chosen.
            draw(upper,{72,sy+1,111,15},243,y+(long_name?16:18),foreground);
        }
        if(!reward)return;
        const int y=long_name?132:148;
        box({223,y,148,173-y},0x61362d,0x924138);
        draw(upper,{9,158,long_name?144:80,16},225,y+2,[](uint32_t p){return p==0x924138?skip:int(p);});
        draw(upper,{186,155,65,23},304,long_name?149:y+1,original);
    }
    void description(Screen lower){
        // Three full native 12-pixel lines fit beside the footer pills. Keep
        // each whole line; trimming the final scanlines would cut its letters.
        std::array<Rect,3> lines{};int count=0;bool previous=false;
        for(int y=124;y<181;++y){
            bool ink=false;
            const int x0=y>=176?98:7,x1=y>=176?223:249;
            for(int x=x0;x<x1 && !ink;++x)ink=text_pixel(pixel(lower,x,y));
            if(ink){
                if(!previous){if(count==3)break;lines[count++]={7,y,242,0};}
                ++lines[count-1].h;
            }
            previous=ink;
        }
        int out=count==3?175:179;
        for(int i=0;i<count;++i){
            if(out+lines[i].h>214)break;
            draw(lower,lines[i],14,out,paper_text);out+=lines[i].h+1;
        }
    }
    void pill(Screen lower,bool remove){
        const int x=remove?267:338,w=remove?66:34;
        int sx=remove?4:229,sy=-1;bool enabled=true;
        for(int y=169;y<184 && sy<0;++y)for(int dx=0;dx<=(remove?0:1);++dx){
            // The cap of the game's round badge is six black pixels wide.
            const int left=sx+dx;
            if(pixel(lower,left+3,y)!=0 || pixel(lower,left+8,y)!=0 ||
               pixel(lower,left+5,y-1)==0)continue;
            const auto face=pixel(lower,left+5,y+1);
            if(face!=0xffffef && face!=0x7d7d75)continue;
            sy=y;sx=left;enabled=face==0xffffef;break;
        }
        viewer_clan::rounded(canvas,x,188,w,17,6,0x68401f);
        viewer_clan::rounded(canvas,x+1,189,w-2,15,5,enabled?0xe7a634:0xb79556);
        if(sy<0)return;
        draw(lower,{sx,sy,12,std::min(13,192-sy)},x+3,190,[](uint32_t p){
            return p==0 || p==0xffffef || p==0xaeae96 || p==0x6d6d5d ||
                   p==0x7d7d75 || p==0x555549 || p==0x34342c?int(p):skip;});
        if(remove)draw(lower,{18,sy,44,std::min(13,192-sy)},x+18,190,[](uint32_t p){
            return text_pixel(p) || p==0x6d6965 || p==0x1c0c0c?int(p):skip;});
        else draw(lower,{240,sy-1,12,std::min(14,193-sy)},x+17,189,[](uint32_t p){
            return p==0xc75d24 || p==0x7d2c14 || p==0xbe6514 || p==0xdf7d14?int(p):skip;});
        if(enabled)hits.map({sx,sy,remove?55:26,std::min(15,192-sy)},x+2,189);
    }
    void rows(Screen lower,int h,bool recipe,bool confirm,int& selected){
        const int first=h+(recipe?25:12),dy=recipe?19:18,top=recipe?73:69;
        box({12,34,203,22},0x653224,0x854631);
        if(recipe){
            label(16,37,"Recipes");label(157,37,"GRADE");
            draw(lower,{168,h+12,61,12},141,57,[](uint32_t p){return warm_back(p)?skip:int(p);});
        }else{
            // Category name, left/right arrows and material-class symbols.
            auto arrow=[](uint32_t p){return p==0xe7a634 || p==0xffcf55 || p==0xf76524 || p==0xffffef || p==0?int(p):skip;};
            draw(lower,{0,6,18,13},14,39,arrow);
            draw(lower,{19,4,116,16},33,37,light_text);
            draw(lower,{189,0,45,21},147,35,[](uint32_t p){
                return p==0x0c0000 || p==0x6d341c || p==0x4d1c0c || p==0x5d1c00 || p==0xf78e1c ||
                       p==0xae4d14 || p==0xd7751c?int(p):skip;});
            draw(lower,{235,6,21,13},191,39,arrow);
            label(16,54,"ITEM",true);label(145,54,"HELD",true);label(181,54,"RANK",true);
            hits.map({0,2,18,16},14,37);hits.map({235,2,20,16},193,37);
        }
        // A native purchase question covers rows 3-5. Paint neither the
        // underlying choices nor values that the player can't currently see.
        const int n=confirm?2:5;
        for(int i=0;i<n;++i){
            const int sy=first+16*i,y=top+dy*i;
            if(sy+16>157)break;
            const bool active=pixel(lower,228,sy+6)==0xff7d4d;
            if(active)selected=i;
            if(active)viewer_clan::rounded(canvas,13,y,197,16,3,0xf58a4e);
            draw(lower,{8,sy,11,16},12,y,on_merchant);
            draw(lower,{20,sy,16,16},22,y,on_merchant);
            const bool named=row_name(lower,sy,38,y,recipe?102:104,active);
            if(recipe)draw(lower,{168,sy,61,16},141,y,[](uint32_t p){
                return p==0x8e4534 || p==0xff7d4d || p==0xcf653c?skip:int(p);});
            else{
                draw(lower,{172,sy,29,16},142,y,[](uint32_t p){return p==0xffffe7?0x573023:paper_text(p);});
                draw(lower,{201,sy,32,16},177,y,on_merchant);
            }
            if(named)hits.map({7,sy,188,16},13,y);
        }
        if(!confirm){
            draw(lower,{235,first,14,80},201,top,[](uint32_t p){
                return p==0x552424 || p==0xf7961c || p==0xae5938 || p==0xffae24?int(p):skip;});
            hits.map({235,first,14,80},201,top);
        }
    }
    void question(Screen lower,int cursor){
        box({12,104,203,68},0x46261e,0x8c412f);
        draw(lower,{53,69,152,16},19,109,light_text);
        hits.pieces.clear();
        int native_cursor=cursor;
        for(int i=0;i<2;++i)for(int y=86+i*16;y<102+i*16;++y)
            for(int x=55;x<68;++x)if(pixel(lower,x,y)==0xffcf55)native_cursor=i;
        for(int i=0;i<2;++i){
            const int sy=86+16*i,y=127+i*18;
            if(i==cursor)viewer_clan::rounded(canvas,20,y,185,17,3,0xac522e);
            const int pointer_row=i==cursor?native_cursor:1-native_cursor;
            draw(lower,{55,86+16*pointer_row,13,16},23,y,[](uint32_t p){
                return p==0xffcf55 || p==0xff9e34 || p==0xff4d0c?int(p):skip;});
            draw(lower,{68,sy,64,16},36,y,[&](uint32_t p){
                if(p==0x3c1c1c || p==0xff4d0c)return i==cursor?0x9e3e19:0x512d24;
                if(p==0xdfd7cf || p==0xffcf6d)return i==cursor?0xffcf6d:0xffefcd;
                return skip;});
            hits.map({55,sy,143,16},20,y);
        }
    }
};

struct State {
    bool visible=false;
    Canvas canvas,title;
    viewer_clan::Layout hits;
    void reset(){visible=false;title.clear();hits.pieces.clear();}
    void update(Screen upper,Screen lower,const uint8_t* ram,const viewer_law::Assets* assets){
        const auto state=read(ram);
        if(!upper || !lower || state.page==Page::none){reset();return;}
        hits.pieces.clear();
        if(state.page==Page::other_message){visible=false;return;}
        Painter paint{canvas,hits,assets};
        const int h=header_y(lower);
        if(state.page==Page::transition || h<0){
            if(!visible)paint.shell();
            visible=true;return;
        }
        const bool recipe=state.page==Page::recipes,confirm=state.page==Page::confirm;
        visible=true;paint.shell();int selected=-1;
        paint.rows(lower,h,recipe,confirm,selected);
        if(recipe){
            title.clear();
            if(selected>=0){
                const int sy=h+25+selected*16;
                title.resize(126*16);
                for(int j=0;j<16;++j)std::copy_n(lower+(sy+j)*256+36,126,title.data()+126*j);
            }
        }
        if(!title.empty())for(int j=0;j<16;++j)for(int i=0;i<126;++i){
            const int p=Painter::light_text(title[j*126+i]&0xffffffu);
            if(p!=skip)canvas[(12+j)*viewer_clan::width+231+i]=static_cast<uint32_t>(p);
        }
        paint.chart(upper);paint.description(lower);
        if(!recipe)paint.pill(lower,true);
        paint.pill(lower,false);
        if(confirm)paint.question(lower,state.cursor);
        if(!state.interactive)hits.pieces.clear();
    }
};
}
