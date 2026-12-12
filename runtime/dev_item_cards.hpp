#pragma once
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

namespace viewer_item_cards {
using viewer_clan::Rect;
using viewer_clan::width;
using Canvas=std::vector<uint32_t>;
using Screen=const uint32_t*;
enum class Page { none,list,jobs,abilities,help,hint,sort };
enum class Owner { unknown,item_list,roster,equipment };
constexpr int pixels=256*192;
inline Owner menu_owner(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    if(!ram)return Owner::unknown;
    constexpr uint32_t widget_base=0x02130fc8,count_address=0x021310a8;
    constexpr std::array<uint32_t,7> roster_widgets{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14};
    constexpr std::array<uint32_t,4> item_widgets{0x02139d68,0x020deb14,0x0213ae54,0x0213ae54};
    const uint32_t count=r.u32(count_address);
    if(count<roster_widgets.size() || count>28)return Owner::unknown;
    std::array<uint32_t,28> types{};
    for(unsigned i=0;i<count;++i){
        const auto address=r.u32(widget_base+4*i);
        if(address%4 || !r.ok(address,4))return Owner::unknown;
        types[i]=r.u32(address);
        if(types[i]%4 || !r.ok(types[i],4))return Owner::unknown;
    }
    if(std::equal(roster_widgets.begin(),roster_widgets.end(),types.begin())){
        if(count==roster_widgets.size())return Owner::roster;
        // The equipment inventory reuses the Item List controls. Its six-row
        // slot picker (five worn items + Optimize) and footer precede them.
        // Those children can still be allocated after Back. Treating them as
        // the standalone Item List freezes its parent picture indefinitely.
        if(count>=13 && types[7]==0x021367e4 && types[8]==0x020deb14 &&
           std::equal(item_widgets.begin(),item_widgets.end(),types.begin()+9)){
            const auto slots=r.u32(widget_base+7*4);
            const auto list=r.u32(slots+8);
            if(r.ok(list,0xa0) && r.u32(list)==0x020b31e8 && r.u16(list+0x9c)==6){
                // After returning to the party, X reopens the same allocated
                // inventory for the standalone Item List. The parent footer
                // changes from equipment (0x20) to the Unit Menu (0x23).
                // The list stays drawn and active during its first-use hint
                // and sort question even though its selection loses focus.
                const auto parent_footer=r.u32(widget_base+5*4);
                const auto items=r.u32(widget_base+9*4);
                if(r.u32(0x021326d4)==0 && r.u32(parent_footer+0x7c)==0x23)
                    return (r.u32(items+0x78)&4)?Owner::item_list:Owner::roster;
                return Owner::equipment;
            }
        }
    }
    return std::search(types.begin(),types.begin()+count,item_widgets.begin(),item_widgets.end())!=types.begin()+count?
        Owner::item_list:Owner::unknown;
}
struct ItemDialog {
    Page page=Page::none;
    bool settled=false;
    int cursor=-1;
    bool inspected=false;
};
// The Item List owns a first-visit instruction and a two-choice sort prompt.
// Its Ability Help uses the same message box with a different mode. A live
// node identifies the dialog before its text appears and throughout Back.
inline ItemDialog item_dialog(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    const uint32_t manager=r.u32(0x021299ec);
    if(manager%4 || !r.ok(manager,4))return {};
    const uint32_t modal=r.u32(0x021299f0);
    uint32_t node=r.u32(manager),previous=0;
    ItemDialog found;
    for(unsigned count=0;node;++count){
        // Verify the entire doubly-linked list before trusting any match.
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x358) && r.u32(node+0x274)==node){
            const auto mode=r.u32(node+0x270),phase=r.u32(node+0x288);
            const auto choices=r.u8(node+0x318);
            const auto first=r.u16(node+0x320),second=r.u16(node+0x322);
            ItemDialog match;
            // Answer slots are allocated by the message manager. The same
            // sort question used 3/4 directly and 12/13 after Equipment.
            // Its native box is 233x72 at (11,16) in both entry routes.
            if((mode==0x166 || mode==0x176 || mode==0x170) && choices==2 &&
               first!=0xffff && second!=0xffff && first!=second &&
               r.u32(node+0x10)==0x0010000b && r.u32(node+0x14)==0x004800e9){
                match.page=Page::sort;
                const int row=r.u16(node+0x31c);
                if(phase==7 && mode==0x176 && modal==node && row<2){
                    match.settled=true;match.cursor=row;
                }
            }else if((mode==0x106 || mode==0x100) && !choices && first==0xffff && second==0xffff &&
                     modal!=node && r.u32(node+0x350)==1 && r.u16(node+0x356)==0xffff &&
                     r.u32(node+0x10)==0x00100031 && r.u32(node+0x14)==0x0018009e){
                // The first-use sort hint is the centered 158x24 message at (49,16).
                // Its one inline Y button has a runtime slot (+354), which changes
                // after another menu uses the message manager and is freed on Back.
                match={Page::hint,phase==2 && mode==0x106 && r.u16(node+0x354)!=0xffff};
            }
            if(match.page!=Page::none){
                if(found.page!=Page::none)return {};
                found=match;
            }
        }
        previous=node;node=r.u32(node+4);
    }
    found.inspected=true;return found;
}
inline uint32_t at(Screen s,int x,int y){return s[y*256+x]&0xffffffu;}
inline bool glyph(uint32_t p){return p==0x1c243c || p==0xcfe7df;}
inline bool pointer(uint32_t p){return p==0xff8600 || p==0xdf4500 || p==0xffcf55 || p==0xffffa6;}
inline bool any(Screen s,Rect area,bool (*predicate)(uint32_t)){
    for(int y=area.y;y<area.y+area.h;++y)for(int x=area.x;x<area.x+area.w;++x)
        if(predicate(at(s,x,y)))return true;
    return false;
}
struct JobPalette {
    int light=0;
    uint32_t legend=0;
    bool matches_shade(uint32_t p,uint32_t base)const{
        for(int shift:{0,8,16}){
            const int expected=(int((base>>shift)&255)*light+125)/251;
            if(std::abs(int((p>>shift)&255)-expected)>5)return false;
        }
        return true;
    }
};
inline JobPalette job_palette(Screen upper){
    // Both eligibility and native fade change the colors of the cells. The
    // legend is a fixed, two-ink line, independent of the highlighted jobs.
    JobPalette p;
    const uint32_t ground=at(upper,0,183);
    if((ground>>16)>8 || (ground&255)>80 || (ground&255)<20)return p;
    int dots=0;
    for(int y=177;y<189;y+=2)for(int x=18;x<238;x+=3){
        const auto ink=at(upper,x,y);
        if(ink==ground)continue;
        if(!dots){p.legend=ink;p.light=int(ink>>16);}
        if(ink!=p.legend)return {};
        ++dots;
    }
    if(dots<24 || p.light<75 || !p.matches_shade(p.legend,0xfbdb79) || !p.matches_shade(ground,0x001841))return {};
    int seams=0;
    for(int y:{80,120})for(int x:{63,127,191})if(p.matches_shade(at(upper,x,y),0x184159))++seams;
    if(seams<4)return {};
    return p;
}
inline bool roster_floor(Screen lower){
    return at(lower,117,164)==0x517155 && at(lower,151,169)==0x597d61 && at(lower,216,160)==0x517155;
}
inline bool roster(Screen upper,Screen lower){
    // A roster has equipment and learned abilities on the upper plane, and
    // the floor where the item list footer would otherwise appear below.
    return viewer_shop::close_to(at(upper,226,46),0x2c65be) &&
           viewer_shop::close_to(at(upper,241,132),0x089e9e) &&
           roster_floor(lower);
}
inline int list_slide(Screen lower){
    // The translucent face changes color over each roster tile during the
    // slide. Its opaque outline and deep blue heading retain their geometry.
    for(int y=23;y<189;++y){
        if(at(lower,30,y-1)!=0x0c0c24 || at(lower,90,y-1)!=0x0c0c24 || at(lower,229,y-1)!=0x0c0c24)continue;
        if(at(lower,30,y+3)!=0x0c1c86 || at(lower,90,y+3)!=0x0c1c86)continue;
        if(viewer_shop::close_to(at(lower,30,y),0x71baeb,26) &&
           viewer_shop::close_to(at(lower,229,y),0x71baeb,26))return y-23;
    }
    return -1;
}
inline bool description_in_place(Screen s){
    return at(s,5,113)==0x140c0c && at(s,127,113)==0x140c0c && at(s,249,113)==0x140c0c;
}
inline bool opening_row(Screen lower,int y){
    // The footer slides horizontally over the incoming list at native y=176.
    // Wait for the entire row (including its icon) to clear that foreground.
    return y>=0 && y+16<=176 && any(lower,{46,y,109,16},glyph) &&
           any(lower,{162,y,65,16},[](uint32_t p){return p==0xcff7f7;});
}
inline int selected_row(Screen s){
    for(int row=0;row<4;++row)if(any(s,{19,39+row*18,11,16},pointer))return row;
    return -1;
}
inline Rect message_box(Screen lower){
    // Hint, sort and ability help share the same message backing. Find its
    // extent instead of assuming that all localized messages have one width.
    bool seed=false;
    for(int y=8;y<42 && !seed;y+=4)for(int x=8;x<252 && !seed;x+=12)
        seed=at(lower,x,y)==0x247d86;
    if(!seed)return {};
    int l=256,r=-1,t=112,b=-1,count=0;
    for(int y=3;y<112;++y)for(int x=2;x<254;++x)if(at(lower,x,y)==0x247d86){
        l=std::min(l,x);r=std::max(r,x);t=std::min(t,y);b=std::max(b,y);++count;
    }
    return count>500 && r-l>50 && b-t>12?Rect{l,t,r-l+1,b-t+1}:Rect{};
}
inline bool message_text(Screen lower,Rect box){
    int ink=0,first=256,last=-1;
    for(int y=box.y+1;y<box.y+box.h-1;++y)for(int x=box.x+2;x<box.x+box.w-2;++x)
        if(at(lower,x,y)==0xcfe7df){++ink;first=std::min(first,x);last=std::max(last,x);}
    return ink>=12 && last-first>=12;
}
struct Painter {
    Canvas& c;
    viewer_clan::Layout& hits;
    const viewer_law::Assets* assets;
    static constexpr uint32_t brown=0x563323,gold=0xffe5a6;
    void text(int x,int y,const std::string& s,bool light=false){
        viewer_clan::label(c,{assets},x,y,s,light?0x452620:0xf1d798,light?0x793b29:0xd5b576,light?gold:brown);
    }
    void line(int x,int y,int w){viewer_clan::band(c,x,y,w,1,0xc39f66);viewer_clan::band(c,x,y+1,w,1,0xf2dca1);}
    // Preserve original stylus semantics throughout a wider or taller hit.
    void map(Rect src,int x,int y,int w,int h){
        if(src.w<=0 || src.h<=0)return;
        for(int j=0;j<h;j+=src.h)for(int i=0;i<w;i+=src.w)
            hits.map({src.x,src.y,std::min(src.w,w-i),std::min(src.h,h-j)},x+i,y+j);
    }
    template<class F>void mask(Screen s,Rect r,int dx,int dy,F color){
        for(int j=0;j<r.h;++j)for(int i=0;i<r.w;++i){
            const int ink=color(at(s,r.x+i,r.y+j));
            if(ink>=0)c[(dy+j)*width+dx+i]=static_cast<uint32_t>(ink);
        }
    }
    void letters(Screen s,Rect r,int x,int y,bool light){
        mask(s,r,x,y,[=](uint32_t p)->int{
            if(p==0x1c243c || p==0x001c2c)return light?0x623a2e:0xdcc08a;
            if(p==0xcfe7df || p==0xcff7f7)return light?gold:brown;
            return -1;
        });
    }
    void icon(Screen s,int sx,int sy,int x,int y){
        // Remove only *connected* list blue from the perimeter. Blue inside
        // an item outline (e.g. a Potion) belongs to the game sprite.
        bool outside[256]{};int stack[256],end=0;
        auto visit=[&](int k){
            if(outside[k])return;
            const uint32_t p=at(s,sx+k%16,sy+k/16);
            const int r=p>>16,g=(p>>8)&255,b=p&255;
            if(b>r+40 && b>g+9 && r>=32 && g>=43 && b>=110){outside[k]=true;stack[end++]=k;}
        };
        for(int i=0;i<16;++i){visit(i);visit(240+i);visit(16*i);visit(16*i+15);}
        for(int j=0;j<end;++j){int k=stack[j];if(k%16)visit(k-1);if(k%16!=15)visit(k+1);if(k>=16)visit(k-16);if(k<240)visit(k+16);}
        for(int i=0;i<256;++i)if(!outside[i])c[(y+i/16)*width+x+i%16]=at(s,sx+i%16,sy+i/16);
    }
    void header(Screen s){
        letters(s,{19,5,108,14},41,24,true);
        for(int sx=0;sx<256;++sx)for(int sy=2;sy<20;++sy){
            if(sx>=19 && sx<129)continue;
            const auto p=at(s,sx,sy);const int r=p>>16,g=(p>>8)&255,b=p&255;
            const bool warm=r>55 && r>g && g>b+19;
            const bool edge=sx<19 || sx>=235;
            if(!edge && p==0 && sx>129 && sx+1<235 && at(s,sx-1,sy)==0 && at(s,sx+1,sy)==0 &&
               (sy<6 || sy>=17))continue;
            if(!((warm || p==0xffffef || p==0x5d2400) ||
                 (sy>=5 && (p==0 || p==0x45758e || p==0x1c556d || p==0x00344d))))continue;
            if(edge && (sy<3 || sy>17) && !warm)continue;
            c[(19+sy)*width+(sx<19?sx+18:sx+106)]=p;
        }
        map({0,2,18,16},17,20,24,22);
        map({129,2,106,16},235,20,106,22);
        map({235,2,20,16},341,20,24,22);
    }
    void pill(Screen s,bool help,int x,int w){
        const int sx=help?166:2,sw=help?36:76,sy=help?177:178,h=help?13:12;
        if(help){
            if(at(s,171,177)!=0 || at(s,168,182)!=0xffffef || at(s,175,181)!=0xffffef)return;
        }else if(at(s,4,179)!=0xffffef || at(s,20,179)!=0xffffef || at(s,2,179)!=0 || at(s,18,179)!=0)return;
        viewer_clan::rounded(c,x,184,w,15,6,0x714114);
        viewer_clan::rounded(c,x+1,185,w-2,13,5,0xe7a634);
        for(int j=0;j<h;++j)for(int i=0;i<sw;++i){
            const uint32_t p=at(s,sx+i,sy+j);
            const bool button=help?sx+i<=177:sx+i<=32;
            if(glyph(p) || (button && (p==0 || p==0xffffef || p==0xaeae96 || p==0x6d6d5d)))
                c[(185+j)*width+x+(w-sw)/2+i]=p;
        }
        map({sx,178,sw,12},x,184,w,15);
    }
    void footer(Screen s,bool info){
        pill(s,false,15,97);
        if(info)pill(s,true,302,68);else viewer_clan::clan_back_pill(s,c,hits);
    }
    void rows(Screen s,bool narrow){
        const int w=narrow?101:190;
        viewer_clan::card(c,12,47,w,132);
        viewer_clan::rounded(c,15,50,w-6,126,3,0xa55e40);
        text(19,51,"ITEM",true);
        if(!narrow){text(102,51,"EQUIPPED",true);text(164,51,"HELD",true);}
        viewer_clan::band(c,17,68,w-10,1,0xce9363);
        for(int i=0;i<4;++i){
            const int sy=39+i*18,dy=73+i*22;
            if(!any(s,{46,sy,109,16},glyph))continue;
            const bool selected=any(s,{19,sy,11,16},pointer);
            const int row_y=narrow?71+i*17:dy;
            if(selected)viewer_clan::rounded(c,17,row_y-1,w-13,17,2,0xc97445);
            icon(s,30,sy,19,row_y);
            letters(s,{46,sy,narrow?73:110,16},37,row_y,true);
            if(!narrow){letters(s,{162,sy,29,16},127,dy,true);letters(s,{198,sy,29,16},158,dy,true);}
            else if(selected){
                text(18,143,"EQUIPPED",true);letters(s,{162,sy,29,16},74,143,true);
                text(18,158,"HELD",true);letters(s,{198,sy,29,16},74,158,true);
            }
            map({19,sy,206,16},17,row_y-1,w-15,narrow?17:18);
        }
        if(!narrow){
            bool scroll=false;
            for(int yy=37;yy<109;++yy)if(at(s,233,yy)==0xf7961c || at(s,233,yy)==0x00ffff)scroll=true;
            if(scroll){
                mask(s,{228,37,12,73},187,72,[](uint32_t p)->int{
                    const int r=p>>16,g=(p>>8)&255,b=p&255;
                    return (r>160 && g>68 && b<95) || (r<25 && g>120 && b>175) || p==0x143c55?static_cast<int>(p):-1;
                });
                map({228,37,12,73},187,72,12,73);
            }
        }
    }
    int wrap(Screen s,Rect area,int left,int y,int right){
        // A word includes its outline. Leave the native glyphs and their
        // lettering intact when the narrower card changes a line break.
        int x=left;
        for(int sy=area.y;sy<area.y+area.h;sy+=14){
            const int h=std::min(14,area.y+area.h-sy);
            int first=-1,last=-1;
            for(int col=area.x;col<=area.x+area.w+3;++col){
                if(col<area.x+area.w && any(s,{col,sy,1,h},glyph)){if(first<0)first=col;last=col;}
                if(first<0 || col-last<3)continue;
                const int w=last-first+1;if(x>left && x+w>right){x=left;y+=14;}
                if(y+h>179)return y;
                letters(s,{first,sy,std::min(w,right-x),h},x,y,false);
                x+=w+3;first=-1;
            }
        }
        return y+14;
    }
    void description(Screen lower,const viewer_shop::Item& item){
        const int selected=selected_row(lower);
        if(selected>=0){
            const int sy=39+18*selected;
            icon(lower,30,sy,208,48);letters(lower,{46,sy,113,16},228,48,false);
        }else if(item.ok)text(209,48,item.name);
        letters(lower,{4,113,161,15},208,65,false);
        line(208,81,153);
        int end=85;
        if(item.ok && item.effect){
            // Effect and flavor occupy separate lines on the original page.
            // A new wrap must never attach the next sentence to "Remove Doom".
            end=wrap(lower,{6,130,246,14},209,end,366);
            end=wrap(lower,{6,144,246,28},209,end,366);
        }else end=wrap(lower,{6,130,246,42},209,end,366);
        int index=0;
        for(int i=0;i<viewer_shop::stat_count;++i)if(item.ok && item.stat[i]){
            const int y=end+3+(index/2)*14;
            if(y+14>179)break;
            const int x=209+(index%2)*82;
            text(x,y,std::string(viewer_shop::stat_label[i])+" "+std::to_string(item.stat[i]));++index;
        }
    }
    static int stat_rows(const viewer_shop::Item& item){
        return item.ok?static_cast<int>(std::count_if(item.stat.begin(),item.stat.end(),[](int value){return value!=0;})):0;
    }
    void item_summary(Screen lower,const viewer_shop::Item& item){
        viewer_clan::card(c,12,47,190,132);
        viewer_clan::rounded(c,15,50,184,126,3,0xa55e40);
        text(19,51,"ITEM",true);
        int selected=-1;
        if(lower)for(int row=0;row<4;++row)if(any(lower,{19,39+row*18,11,16},pointer))selected=row;
        if(selected>=0){
            const int sy=39+selected*18;
            icon(lower,30,sy,21,72);letters(lower,{46,sy,111,16},42,72,true);
        }else text(21,72,item.name,true);
        viewer_clan::band(c,19,92,173,1,0xce9363);
        text(19,95,"EFFECTS",true);
        int pos=0;
        for(int i=0;i<viewer_shop::stat_count;++i)if(item.stat[i]){
            text(20+86*(pos%2),112+15*(pos/2),std::string(viewer_shop::stat_label[i])+" +"+std::to_string(item.stat[i]),true);
            ++pos;
        }
    }
    void abilities(Screen s,const viewer_shop::Item& item){
        if(stat_rows(item)>2){
            text(208,54,item.name);
        }else{
            text(208,47,"EFFECTS");
            int position=0;
            for(int i=0;i<viewer_shop::stat_count;++i)if(item.ok && item.stat[i]){
                text(208+position*81,62,std::string(viewer_shop::stat_label[i])+" +"+std::to_string(item.stat[i]));
                ++position;
            }
        }
        line(208,80,154);text(209,82,"ABILITIES");
        for(int i=0;i<3;++i){
            const int sy=64+i*36,y=101+i*26;
            if(!any(s,{124,sy,107,14},glyph))continue;
            if(any(s,{112,sy,12,13},pointer))viewer_clan::rounded(c,206,y-1,159,25,3,0xeabc77);
            mask(s,{124,sy,119,14},210,y,[](uint32_t p)->int{
                return glyph(p)?static_cast<int>(p):-1;
            });
            // Value, progress and job are original pixels. AP and mastery
            // values come from the actual unit, never an inferred stat.
            mask(s,{137,sy+12,26,12},208,y+13,[](uint32_t p)->int{
                return p==0xffffef?0x563323:p==0x002c4d?0xe3c581:-1;
            });
            viewer_clan::copy(s,{{162,sy+14,64,7},235,y+15},c);
            mask(s,{187,sy+19,65,12},300,y+12,[](uint32_t p)->int{
                return p==0xdfcf75?0x563323:-1;
            });
            map({113,sy,137,34},206,y-1,159,26);
        }
    }
    void jobs(Screen upper,int left=115,int top=48){
        const JobPalette colors=job_palette(upper);
        if(!colors.light)return;
        for(int row=0;row<14;++row)for(int col=0;col<4;++col){
            const int sx=col*64,sy=6+row*12,x=left+sx,y=top+row*8;
            const bool eligible=colors.matches_shade(at(upper,sx+2,sy+1),0xd35138) || colors.matches_shade(at(upper,sx+50,sy+1),0xd35138);
            if(eligible)viewer_clan::band(c,x,y,63,8,0xae593a);
            mask(upper,{sx,sy,64,8},x,y,[&](uint32_t p)->int{
                if(p==colors.legend)return 0xffe8ac;
                if(colors.matches_shade(p,0x41829a))return 0x674b36;
                return -1;
            });
        }
        mask(upper,{0,175,256,14},left,top+116,[&](uint32_t p)->int{return p==colors.legend?0x63402c:-1;});
    }
    void dialog(Screen lower,Rect box,Page mode,int cursor=-1){
        // Retain the game's inline symbols, selection, translated words and
        // soft glyph outlines. Discard its square blue frame and backing.
        const int w=mode==Page::sort?300:box.w+18,h=box.h+16,x=(width-w)/2,y=(216-h)/2;
        for(auto& p:c)p=((p&0xfefefe)>>1)+((p&0xfcfcfc)>>2);
        viewer_clan::card(c,x,y,w,h);hits.pieces.clear();
        Rect body{box.x+2,box.y+1,box.w-4,box.h-2};
        auto message_ink=[](uint32_t p)->int{
            if(p==0x247d86 || p==0x75dfd7)return -1;
            if(p==0x1c243c)return 0xd8ba80;
            if(p==0xcfe7df)return 0x563323;
            if(p==0xff4d0c)return 0x9e3e19;
            return static_cast<int>(p);
        };
        if(mode==Page::sort){
            const int first=box.y+box.h-34;
            mask(lower,{body.x,body.y,body.w,first-body.y},x+13,y+7,message_ink);
            line(x+12,y+45,w-24);
            // Both stock cursor tiles stay available on the screen. Reuse them
            // and the original glyph outlines at the selection the game owns.
            const int tile_width=14;
            int highlighted=-1;
            if(cursor>=0){
                for(int row=0;row<2;++row)
                    if(any(lower,{body.x,first+row*16,tile_width,16},pointer))highlighted=row;
            }
            for(int row=0;row<2;++row){
                const int sx=body.x,sy=first+row*16,dx=x+45+row*142;
                if(cursor<0)mask(lower,{sx,sy,90,16},dx,y+55,message_ink);
                else{
                    const int tile=highlighted<0?row:(row==cursor?highlighted:1-highlighted);
                    mask(lower,{sx,first+tile*16,tile_width,16},dx,y+55,message_ink);
                    mask(lower,{sx+tile_width,sy,90-tile_width,16},dx+tile_width,y+55,[&](uint32_t p){
                        if(p==0x1c243c || p==0xff4d0c)return row==cursor?0x9e3e19:0xd8ba80;
                        if(p==0xcfe7df || p==0xffcf6d)return row==cursor?0xffcf6d:0x563323;
                        return message_ink(p);
                    });
                }
                map({sx,sy,90,16},dx-12,y+51,109,22);
            }
        }else{
            mask(lower,body,x+11,y+9,message_ink);
            map(body,x+9,y+8,box.w,box.h);
        }
    }
};
inline void jobs(Canvas& canvas,Screen upper,int x=115,int y=48){
    if(!upper || x<0 || y<0 || x+256>width || y+130>viewer_clan::height ||
       canvas.size()!=static_cast<size_t>(width*viewer_clan::height))return;
    viewer_clan::Layout unused;Painter{canvas,unused,nullptr}.jobs(upper,x,y);
}
inline uint32_t lift_hint(uint32_t p){
    // The first native hint precedes every undimmed list. Only recover its
    // backing. The dialog itself always uses the original, untouched plane.
    switch(p&0xffffffu){
    case 0x0c101c:return 0x1c243c;case 0x5d6965:return 0xcfe7df;
    case 0x000c14:return 0x001c2c;case 0x5d7171:return 0xcff7f7;
    case 0x753c00:return 0xff8600;case 0x651c00:return 0xdf4500;
    case 0x755d24:return 0xffcf55;case 0x694d18:return 0xe7a634;
    case 0x2c1404:return 0x652c0c;case 0x1c3441:return 0x45758e;
    case 0x0c2430:return 0x1c556d;case 0x001820:return 0x00344d;
    case 0x75756d:return 0xffffef;case 0x1c5169:return 0x3caee7;
    }
    auto lift=[](uint32_t v){return std::min(255u,((v&255)*255+58)/117);};
    return (lift(p>>16)<<16)|(lift(p>>8)<<8)|lift(p);
}

struct State {
    bool visible=false;
    Page page=Page::none;
    Canvas canvas;
    viewer_clan::Layout hits;
    Canvas list,ability;
    bool dismissed=false,valid_list=false,had_item_widget=false,entering=false,hold_previous_parent=false;
    int cached_id=-1;
    unsigned pending=0;
    static constexpr unsigned bridge=36;
    void reset(){visible=false;page=Page::none;pending=0;hits.pieces.clear();list.clear();ability.clear();dismissed=false;valid_list=false;cached_id=-1;
        had_item_widget=false;entering=false;hold_previous_parent=false;}
    void update(Screen upper,Screen lower,const viewer_shop::Tracker& shop,const viewer_law::Assets* assets,
                Screen parchment=nullptr,bool returned_to_roster=false,const uint8_t* ram=nullptr){
        const Owner widget=menu_owner(ram);
        if(!upper || !lower || shop.visit.list || widget==Owner::equipment){reset();return;}
        const bool owned=widget==Owner::item_list;
        if(owned && !had_item_widget && !visible && !dismissed)entering=true;
        had_item_widget=owned;
        if(!owned){entering=false;hold_previous_parent=false;}
        if(entering && visible && page!=Page::none && !returned_to_roster)entering=false;
        const bool main=viewer_shop::item_list(lower),top=viewer_shop::item_top(upper);
        const bool modal=viewer_shop::item_list_dimmed(lower);
        const int entry_shift=widget==Owner::item_list && page==Page::none?list_slide(lower):-1;
        const bool bare_floor=visible && page!=Page::none && !shop.active && roster_floor(lower);
        // The native child widgets can outlive their visible screens. A
        // named roster, or its actual bare floor after the old tracker closes,
        // wins even while an Item List allocation is still present.
        if(widget==Owner::roster || (!entering && (returned_to_roster || (entry_shift<0 && roster(upper,lower)) || bare_floor))){
            const bool had_page=visible || dismissed;
            reset();had_item_widget=owned;dismissed=had_page && owned;return;
        }
        if(dismissed){
            if(widget!=Owner::item_list || main || modal)dismissed=false;
            else return;
        }
        const JobPalette grid=(main || shop.unit_list || widget==Owner::item_list)?job_palette(upper):JobPalette{};
        const bool jobs=grid.light!=0;
        const bool owner=widget==Owner::item_list || shop.unit_list || ((main || modal) && (top || jobs));
        const Rect box=(modal || visible || owner)?message_box(lower):Rect{};
        const ItemDialog dialog=owned?item_dialog(ram):ItemDialog{};
        const bool moving=dialog.page!=Page::none &&
            (!dialog.settled || (dialog.page==Page::sort && box.h<35) || !message_text(lower,box));
        if(moving && visible){
            hits.pieces.clear();return; // Keep the complete previous card while the native body moves.
        }
        Page next=Page::none;
        const bool info=viewer_shop::item_info(lower);
        if(dialog.page!=Page::none){
            if(!moving)next=dialog.page;
        }else if(owner && (main || modal)){
            if(modal && box.w && !dialog.inspected)next=box.h>40?Page::sort:Page::hint;
            else if(!modal && main && (top || jobs || (widget==Owner::item_list && page==Page::none)))next=jobs?Page::jobs:Page::list;
        }else if(owner && info)next=Page::abilities;
        if(dialog.page==Page::none && owner && box.w && !main && !modal){
            const bool live_abilities=any(lower,{124,64,117,14},glyph) &&
                viewer_shop::close_to(at(lower,103,150),0x3c6dd7,20);
            if((!ability.empty() && (page==Page::abilities || page==Page::help)) || live_abilities){
                next=Page::help;
                if(ability.empty())ability.assign(lower,lower+pixels);
            }
        }
        if(dialog.page==Page::none && (next==Page::help || next==Page::hint || next==Page::sort) && !message_text(lower,box))next=Page::none;
        if(next==Page::none){
            hits.pieces.clear();
            if(widget==Owner::item_list){
                // The incoming parent and the native list are both moving.
                // Keep the real parent until its replacement actually has a
                // rim, then use the visible rows in their eventual positions.
                const int shift=entry_shift;
                const bool first_row=shift>=0 && opening_row(lower,39+shift);
                if(first_row){
                    list.assign(pixels,0);
                    for(int row=0;row<4;++row){
                        const int dest=39+18*row,source=dest+shift;
                        if(opening_row(lower,source))std::copy_n(lower+source*256,16*256,list.begin()+dest*256);
                    }
                    viewer_clan::system_paper(parchment,canvas);viewer_clan::shell(canvas);
                    Painter paint{canvas,hits,assets};paint.text(23,24,"ITEM",true);paint.rows(list.data(),false);
                    if(selected_row(list.data())>=0)paint.description(list.data(),shop.item);
                    visible=true;hits.pieces.clear();hold_previous_parent=false;
                }
                if(entering && !visible)hold_previous_parent=true;
                pending=0;return;
            }
            if(!visible || ++pending>bridge)reset();
            return;
        }
        pending=0;visible=true;page=next;hold_previous_parent=false;
        if(main && (next==Page::list || next==Page::jobs)){
            if(description_in_place(lower)){list.assign(lower,lower+pixels);valid_list=true;}
            else{
                if(list.empty())list.assign(pixels,0);
                std::copy_n(lower,112*256,list.begin());std::copy(lower+176*256,lower+pixels,list.begin()+176*256);
                if(cached_id!=shop.shown_id)std::fill(list.begin()+112*256,list.begin()+176*256,0);
            }
            cached_id=shop.shown_id;
        }
        if(!valid_list && next==Page::hint){
            list.resize(pixels);std::transform(lower,lower+pixels,list.begin(),lift_hint);
        }
        if(next==Page::abilities)ability.assign(lower,lower+pixels);
        hits.pieces.clear();viewer_clan::system_paper(parchment,canvas);viewer_clan::shell(canvas);
        Painter paint{canvas,hits,assets};
        const bool learning=next==Page::abilities || next==Page::help;
        if(!list.empty()){
            paint.header(list.data());
            if(learning && Painter::stat_rows(shop.item)>2)paint.item_summary(list.data(),shop.item);
            else paint.rows(list.data(),jobs);
            if(jobs)paint.jobs(upper);
            else if(!learning)paint.description(list.data(),shop.item);
        }else if(next==Page::hint || next==Page::sort){
            // On the first visit the hint precedes the first undimmed list.
            // The game has already supplied the hovered item and its name.
            paint.text(21,24,"ITEM",true);paint.text(28,62,shop.item.name,true);
        }else if(learning)paint.item_summary(nullptr,shop.item);
        if(learning){
            // Lower's stock list is no longer a touch surface on the R page.
            hits.pieces.clear();paint.abilities(ability.data(),shop.item);paint.footer(lower,true);
        }else if(!list.empty())paint.footer(list.data(),false);
        if(next==Page::hint || next==Page::sort || next==Page::help){
            paint.dialog(lower,box,next,dialog.cursor);
            if(owned && !dialog.inspected && (next==Page::sort || next==Page::hint))hits.pieces.clear();
            if(next==Page::help)paint.map({160,178,42,12},302,184,68,15);
        }
        if(next==Page::jobs && grid.light<246)hits.pieces.clear();
    }
};
} // namespace viewer_item_cards
