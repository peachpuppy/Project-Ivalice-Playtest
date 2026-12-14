#pragma once

#include "dev_window_fitting.hpp"
#include "dev_shop_cards.hpp"
#include "dev_item_cards.hpp"
#include "dev_item_description.hpp"
#include "dev_input.h"
#include <unordered_map>

// The shop's Fitting Room has a dedicated owner flag. Several unrelated menus
// share the same unit tracker, so the caller also checks that owner explicitly.
namespace viewer_fitting_cards {
using viewer_shop_cards::Canvas;
using viewer_clan::Layout;
using viewer_clan::DrawData;
using viewer_fitting_room::Tracker;
using viewer_fitting_room::Step;
using viewer_shop::px;
using viewer_layout::Rect;
constexpr int width=viewer_clan::width,height=viewer_clan::height;
inline bool guest_owner(const uint8_t* ram,bool visiting=false,const uint32_t* upper=nullptr,const uint32_t* lower=nullptr){
    const viewer_shop::Ram r{ram};
    const uint32_t step=r.u32(viewer_fitting_room::fitting_room_step_addr);
    if(!ram || r.u32(viewer_fitting_room::fitting_room_flag_addr)!=1 || step>2)return false;
    const uint32_t unit=r.u32(viewer_fitting_room::unit_ptr_addr);
    // The eligible-jobs widget deliberately clears the unit pointer for its
    // whole lifetime. The room and the stock chooser still own this visit.
    if(!unit && step==1)return visiting || (upper && lower && viewer_shop::buy_list(lower) &&
                                          viewer_item_cards::job_palette(upper).light>0);
    return viewer_fitting_room::record_ok(r,unit) && viewer_fitting_room::read_unit(r,unit).ok;
}

inline std::string health(int a,int b){return std::to_string(a)+"/"+std::to_string(b);}
inline void word(Canvas& c,const DrawData& d,int x,int y,const std::string& s,bool paper=true){
    viewer_shop_cards::text(c,d,x,y,s,paper);
}
inline void right(Canvas& c,const DrawData& d,int edge,int y,const std::string& s,bool paper=true){
    word(c,d,edge-viewer_shop_cards::advance(d,s),y,s,paper);
}
inline void rule(Canvas& c,int x,int y,int w){
    viewer_clan::band(c,x,y,w,1,0xc39f66);viewer_clan::band(c,x,y+1,w,1,0xf2dca1);
}
inline void panel(Canvas& c,int x,int y,int w,int h){
    viewer_clan::card(c,x,y,w,h);
    viewer_clan::rounded(c,x+2,y+2,w-4,h-4,3,0xa55d3f);
}
inline void metadata(Canvas& c,const DrawData& d,const Tracker& t,int y=23){
    word(c,d,19,y,"Fitting Room",false);
    std::string name=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
    const std::string level="Lv. "+std::to_string(t.unit.level);
    const int level_right=302,level_left=level_right-viewer_shop_cards::advance(d,level);
    const int pair_width=viewer_shop_cards::advance(d,name)+7+viewer_shop_cards::advance(d,t.job_name);
    const int start=std::clamp(level_left-pair_width-5,19+viewer_shop_cards::advance(d,"Fitting Room")+5,106);
    word(c,d,start,y,name,false);
    word(c,d,start+viewer_shop_cards::advance(d,name)+7,y,t.job_name,false);
    right(c,d,level_right,y,level,false);
    right(c,d,364,y,"EXP. "+std::to_string(t.unit.exp),false);
}
inline const viewer_shop::Item* equipped_at(const Tracker& t,int slot){
    if(slot<0 || slot>=viewer_fitting_room::equipment_slots)return nullptr;
    const auto& item=t.equipment[slot];
    return item.id==t.unit.equipment[slot] && (item.id==0 || item.ok)?&item:nullptr;
}
inline int replacement_change(const viewer_shop::Item& tried,const viewer_shop::Item& equipped,viewer_shop::Stat stat){
    // The unit contributes the same base to both totals. Only the one slot
    // being tried changes in the game's additive equipment calculation.
    return tried.stat[stat]-(equipped.ok?equipped.stat[stat]:0);
}
inline void native_change(Canvas& c,const uint32_t* upper,int row,int edge,int y){
    // A cold snapshot can start inside comparison without the previous slot.
    // Preserve the real signed digits and their outline in that case.
    const int sy=viewer_fitting_room::PageDigits::row_y[row];
    constexpr uint32_t positive=0x28d3e3,negative=0xeb8271;
    for(int j=-1;j<=8;++j)for(int x=94;x<=121;++x){
        const uint32_t p=px(upper,x,sy+j);
        uint32_t ink=p;
        if(p==positive)ink=0xb6ef98;
        else if(p==negative)ink=0xffb188;
        else if(p==0x081828){
            bool adjacent=false;for(int yy=-1;yy<=1 && !adjacent;++yy)for(int xx=-1;xx<=1 && !adjacent;++xx){
                const uint32_t v=px(upper,x+xx,sy+j+yy);adjacent=v==positive || v==negative;
            }
            if(!adjacent)continue;
            ink=0x563323;
        }else continue;
        c[(y+3+j)*width+edge-121+x]=ink;
    }
}
inline void stats(Canvas& c,const DrawData& d,const Tracker& t,int x,int y,int dy,int edge,bool changes,
                  const uint32_t* upper=nullptr,const viewer_shop::Item* equipped=nullptr){
    for(int i=0;i<viewer_shop::stat_count;i++){
        auto stat=viewer_fitting_room::page_stats[i];
        word(c,d,x,y+i*dy,viewer_shop::stat_label[stat]);
        const int drawn=upper?t.digits.read(upper,i):-1;
        const int value=drawn>=0?drawn:t.value(stat);
        if(value>=0)right(c,d,edge,y+i*dy,std::to_string(value));
        if(changes && t.shown.ok && equipped){
            const int change=replacement_change(t.shown,*equipped,stat);
            if(change){
                std::string s=(change>0?"+":"")+std::to_string(change);
                viewer_clan::label(c,d,366-viewer_shop_cards::advance(d,s),y+i*dy,s,
                    change>0?0x30603d:0x702d1d,change>0?0x5d885b:0x9c4a33,change>0?0xb6ef98:0xffb188);
            }
        }else if(changes && upper)native_change(c,upper,i,366,y+i*dy);
    }
}
inline bool fit_letters(uint32_t v){
    return v==0xcfe7df || v==0x1c243c || viewer_shop_cards::lettering(v);
}
inline bool dim_letters(uint32_t v){return v==0x65716d || v==0x0c101c || v==0x6d6965 || v==0x1c0c0c;}
struct Money {
    std::array<uint32_t,60*10> total{},gil{};
    std::array<uint32_t,11*10> coin{};
    bool have_total=false,have_gil=false;
    // Wallet and total come from separate native panels. The comparison list
    // shows only the total, and either panel can still be sliding on entry.
    void observe(const uint32_t* l){
        auto extract=[&](int sy,uint32_t bg,std::array<uint32_t,600>& saved){
            if(sy<1 || sy+10>192 || px(l,198,sy)!=bg || px(l,198,sy+9)!=bg ||
               px(l,250,sy+2)!=0x551400 || px(l,250,sy+7)!=0x551400)return false;
            std::array<uint32_t,600> digits{};
            bool any=false;
            for(int j=0;j<10;++j)for(int i=0;i<60;++i){
                uint32_t v=px(l,177+i,sy+j);
                if(v==0xffe7a6 || v==0xffefbe || v==0xffffe7){digits[j*60+i]=v;any=true;}
            }
            if(any)saved=digits;
            return any;
        };
        for(int y=87;y<=182;++y){
            if(px(l,252,y)==0xc75d24 && px(l,246,y)==0xc75d24 && extract(y,0xc75d24,total))
                have_total=true;
            if(px(l,252,y-1)!=0xcf6d55 || !extract(y,0x9e3424,gil))continue;
            have_gil=true;
            for(int j=0;j<10;++j)for(int i=0;i<11;++i){
                const auto v=px(l,162+i,y+j);
                coin[j*11+i]=(v==0x9e3424 || v==0xcf6d55 || !v)?0:v;
            }
        }
    }
    void paint(Canvas& c,const DrawData& d,int y=184)const{
        auto amount=[&](const std::array<uint32_t,600>& a,int& x){
            int minx=60,maxx=-1;
            for(int j=0;j<10;++j)for(int i=0;i<60;++i)if(a[j*60+i]){
                minx=std::min(minx,i);maxx=std::max(maxx,i);
            }
            for(int j=0;j<10;++j)for(int i=minx;i<=maxx;++i)if(a[j*60+i])
                c[(y+3+j)*width+x+i-minx]=0x492923;
            x+=maxx-minx+4;
            word(c,d,x,y,"Gil");x+=viewer_shop_cards::advance(d,"Gil")+7;
        };
        int x=17;
        if(have_total){word(c,d,x,y,"TOTAL");x+=viewer_shop_cards::advance(d,"TOTAL")+5;amount(total,x);}
        if(have_gil){
            for(int j=0;j<10;++j)for(int i=0;i<11;++i)if(coin[j*11+i])
                c[(y+3+j)*width+x+i]=coin[j*11+i];
            x+=13;amount(gil,x);
        }
    }
};
inline bool slots(const uint32_t* l){
    return px(l,130,81)==0x0c0c24 && px(l,131,81)==0x34beff &&
           px(l,132,28)==0x3c6dd7 && px(l,252,97)==0x3c6dd7 && px(l,235,10)==0x3c6dd7;
}
inline bool item_sheet(const uint32_t* upper){
    return px(upper,220,46)==0x000830 && px(upper,132,137)==0x69bafb && px(upper,135,137)==0x41389a;
}
// The inventory chooser and roster have identical blue header colours. These
// are the two stationary panel rims on the roster, plus its settled Back pill.
inline bool roster_ready(const uint32_t* upper,const uint32_t* lower){
    return px(upper,220,6)==0x000830 && px(upper,135,46)==0x69bafb &&
           px(upper,220,94)==0x000830 && px(upper,220,95)==0x38f3fb &&
           px(lower,249,0)==0x652c0c && px(lower,249,1)==0xffcf55 &&
           px(lower,229,8)==0;
}
// The DS master fade rounds each six-bit colour component to one of 16
// brightness steps before expanding it into the host frame.
inline uint32_t native_fade(uint32_t p,int level){
    uint32_t out=0;
    for(int s:{0,8,16}){
        const uint32_t v=((((p>>s)&255u)>>2)*level+8)>>4;
        out|=((v<<2)|(v>>4))<<s;
    }
    return out;
}
struct RosterLight{int upper=0,lower=0;};
inline RosterLight roster_light(const uint32_t* upper,const uint32_t* lower){
    if(roster_ready(upper,lower))return {16,16};
    RosterLight light;
    const auto u=px(upper,135,46),l=px(lower,249,1);
    for(int n=1;n<=16;++n){
        if(u==native_fade(0x69bafb,n) && px(upper,220,6)==native_fade(0x000830,n) &&
           px(upper,220,94)==native_fade(0x000830,n) && px(upper,220,95)==native_fade(0x38f3fb,n))light.upper=n;
        if(l==native_fade(0xffcf55,n) && px(lower,249,0)==native_fade(0x652c0c,n) &&
           px(lower,229,8)==0)light.lower=n;
    }
    // The Back pill enters from the right *after* the room begins lighting up.
    // Until it settles, measure the two-tone floor, which stays put behind it.
    if(light.upper && !light.lower){
        for(int n=1;n<16;++n){
            if(px(lower,4,4)==native_fade(0xaeb67d,n) && px(lower,20,4)==native_fade(0x929a69,n) &&
               px(lower,4,34)==native_fade(0x869265,n) && px(lower,20,84)==native_fade(0x718661,n)){
                light.lower=n;break;
            }
        }
    }
    return light;
}
inline const uint32_t* roster_pixels(const uint32_t* src,int level,Canvas& scratch){
    if(level==16)return src;
    // Draw the card at full strength once; avoid dimming the player's glyph
    // or sprite twice. Restore the known roster UI inks exactly where possible.
    std::unordered_map<uint32_t,uint32_t> lookup;
    for(uint32_t v:{0x0u,0xcbe3dbu,0x182038u,0x3071dbu,0x1859bau,0x61fbfbu,0x652c0cu,0xffcf55u,
                    0xc75d24u,0x551400u,0xcf6d55u,0x9e3424u,0xffe7a6u,0xffefbeu,0xffffe7u,0xffffefu,
                    0x6d6d5du,0xaeae96u,0xae5d14u,0x7d2c14u,0xdf7d14u,0xbe6514u,0x247d86u,0x75dfd7u})
        lookup.try_emplace(native_fade(v,level),v);
    scratch.resize(256*192);
    for(size_t i=0;i<scratch.size();++i){
        const uint32_t p=src[i]&0xffffffu;
        auto [found,inserted]=lookup.try_emplace(p,0);
        if(inserted)for(int shift:{0,8,16}){
            const uint32_t v=std::min(63u,(((p>>shift)&255u)/4*16+level/2)/level);
            found->second|=((v<<2)|(v>>4))<<shift;
        }
        scratch[i]=found->second;
    }
    return scratch.data();
}
inline bool roster_banner(const uint32_t* lower){
    // Remnants of the retracting welcome can be only a few pixels tall,
    // below the threshold for a real message. It overlaps the room crop.
    for(int y=4;y<100;++y)for(int x=100;x<248;x+=4){
        const uint32_t v=px(lower,x,y);
        if((v==0x247d86 || v==0x75dfd7) && px(lower,x+1,y)==v && px(lower,x+2,y)==v)return true;
    }
    return false;
}
inline bool screen_black(const uint32_t* s){
    return std::all_of(s,s+256*192,[](uint32_t p){return (p&0xffffffu)==0;});
}
inline int slot_cursor(const uint32_t* l){
    for(int i=0;i<6;i++){
        const int y=17+16*i;
        for(int j=0;j<17;j++)for(int x=131;x<144;x++){
            auto p=px(l,x,y+j);if(p==0xffcf55 || p==0xffdb71)return i;
        }
    }
    return -1;
}
inline void stat_item(Canvas& c,const DrawData& d,const Tracker& t,int& y){
    std::string line;
    for(auto s:viewer_fitting_room::page_stats){
        int value=t.shown.stat[s];if(!value)continue;
        std::string entry=std::string(viewer_shop::stat_label[s])+" +"+std::to_string(value);
        if(!line.empty() && viewer_shop_cards::advance(d,line+"   "+entry)>163){
            word(c,d,190,y,line);y+=13;line.clear();
        }
        line+=(line.empty()?"":"   ")+entry;
    }
    if(!line.empty()){word(c,d,190,y,line);y+=13;}
}
inline bool named_slot(const uint32_t* lower,int slot){
    if(slot<0 || slot>=5)return false;
    for(int y=18+16*slot;y<33+16*slot;++y)for(int x=158;x<248;++x)
        if(fit_letters(px(lower,x,y)))return true;
    return false;
}
template<class F>inline int wrapped_lines(const DrawData& d,const std::string& value,int w,int limit,F line){
    size_t start=0;
    int count=0;
    while(start<value.size() && count<limit){
        size_t pos=start,space=start;
        int used=0;
        while(pos<value.size()){
            char ch=value[pos];int glyph=d.assets->font.index(static_cast<uint8_t>(ch));
            int dx=d.assets->font.advance(glyph);if(used+dx>w)break;
            used+=dx;if(ch==' ')space=pos;++pos;
        }
        if(pos==start)break;
        if(pos<value.size() && space>start)pos=space;
        line(count++,start,pos-start);
        while(pos<value.size() && value[pos]==' ')++pos;
        start=pos;
    }
    return count;
}
inline int wrap(Canvas& c,const DrawData& d,const std::string& value,int x,int y,int w,int end){
    return y+13*wrapped_lines(d,value,w,std::max(0,(end-y)/13),[&](int i,size_t a,size_t n){
        word(c,d,x,y+i*13,value.substr(a,n));
    });
}
// The game draws an AP gauge (frame and fill) on rows 14..16 under an ability it is teaching this job;
// otherwise those rows are the sheet's plain teal (measured on Luso's Bronze Shield, frame 4410).
inline bool ap_gauge(const uint32_t* upper,int sy){
    int ink=0;
    for(int y=sy+14;y<sy+17;++y)for(int x=150;x<220;++x){const uint32_t v=px(upper,x,y);ink+=v!=0x08b2b2 && v!=0x30c39a;}
    return ink>=40;
}
inline void slot_page(Canvas& c,Layout& h,const DrawData& d,const Tracker& t,
                      const uint32_t* lower,const uint32_t* upper,const std::string& description){
    metadata(c,d,t);
    panel(c,12,48,166,130);word(c,d,18,50,"EQUIPMENT",false);
    int selected=slot_cursor(lower);
    
    for(int i=0;i<6;i++){
        const int y=68+16*i;
        if(i==selected){
            viewer_clan::rounded(c,18,y-1,154,16,3,0xcd7446);
            viewer_shop_cards::ink(lower,c,{133,18+16*i,10,14},17,y,viewer_item_cards::pointer);
        }
        if(i<5){
            const bool full=named_slot(lower,i);
            if(full){
                viewer_shop_cards::ink(lower,c,{143,19+16*i,16,16},27,y-1,[&](uint32_t v){return viewer_shop_cards::palette_pixel(*d.assets,v);});
                viewer_shop_cards::ink(lower,c,{158,18+16*i,96,15},47,y-1,fit_letters);
            }else viewer_clan::rounded(c,31,y+2,9,9,4,0x794b35);
        }else word(c,d,27,y-1,"Original Equipment",false);
        h.map({135,17+i*16,121,15},18,y);
    }
    const bool shown=selected>=0 && selected<5 && named_slot(lower,selected) && t.shown.ok;
    if(shown){
        word(c,d,188,48,t.shown.name);rule(c,188,64,178);
        int y=66;stat_item(c,d,t,y);
        if(t.shown_effect_line[0])y=wrap(c,d,t.shown_effect_line.data(),188,y,177,130);
        if(t.shown.ability_count){
            // Abilities need room for their AP and job in this view. The
            // original full item description is always available in Y Help.
            y=wrap(c,d,description,188,y,177,176-21*t.shown.ability_count);
        }else y=wrap(c,d,description,188,y,177,147);
        if(t.shown.ability_count){
            word(c,d,189,y,"ABILITIES");y+=14;
            for(int i=0;i<t.shown.ability_count && y+13<178;i++){
                const int sy=89+32*i;
                if(item_sheet(upper))viewer_shop_cards::ink(upper,c,{137,sy,16,14},188,y,
                    [](uint32_t v){return v!=0x08b2b2 && v!=0x2092aa && v!=0x30c39a;});
                word(c,d,204,y-1,t.shown.ability_name[i].data());
                const int both=viewer_shop_cards::advance(d,t.shown.ability_name[i].data())+
                               viewer_shop_cards::advance(d,t.shown.job_name[i].data())+4;
                right(c,d,369,both<=165?y-1:y+9,t.shown.job_name[i].data());
                // v0.4.3: only a row with an AP gauge; for a job the unit is not learning (Warrior, Fencer on
                // Luso's Bronze Shield) the strip held just the top edge of the job badge, a stray blue line.
                if(item_sheet(upper) && ap_gauge(upper,sy))viewer_shop_cards::ink(upper,c,{144,sy+13,85,8},200,y+12,
                    [](uint32_t v){return v!=0x08b2b2 && v!=0x30c39a;});
                y+=20;
            }
        }else word(c,d,189,y,"Teaches none");
    }
    if(!shown || t.shown.ability_count==0){
        word(c,d,188,159,"HP "+health(t.unit.hp,t.unit.max_hp));
        word(c,d,281,159,"MP "+health(t.unit.mp,t.unit.max_mp));
    }
}
inline void page_sprite(Canvas& c,const viewer_shop::PageArt& art,const viewer_shop::PageSprite& s,int x,int y){
    if(c.size()<static_cast<size_t>(width)*height)return;
    for(int j=0;j<s.h;j++)for(int i=0;i<s.w;i++){
        if(x+i<0 || x+i>=width || y+j<0 || y+j>=height)continue;
        const int index=art.at(s.tile,s.w,i,j);
        if(index)c[(y+j)*width+x+i]=art.rgb[s.pal*16+index];
    }
}
// Keep the roster, stats and ability columns fixed as party members change.
constexpr int roster_top=4,roster_bottom=213,roster_footer=roster_bottom-18;
constexpr Rect roster_scene{91,0,158,131};
constexpr int roster_scene_x=14,roster_scene_y=36;
inline void roster_picture(Canvas& c,const uint32_t* lower,Layout* hits=nullptr){
    // Keep the party at native size. The native back control covers a corner of
    // the scene; it has its own control in the footer, so leave it out here.
    constexpr Rect scene=roster_scene;
    for(int j=0;j<scene.h;++j){
        const int inset=viewer_clan::rounded_inset(j,scene.h,viewer_clan::card_inner_radius);
        const int end=scene.w-inset;
        for(int i=inset;i<end;++i){
            const int sx=scene.x+i,sy=scene.y+j;
            // Behind the B pill is a regular, 64-pixel-wide repeat of the floor.
            c[(roster_scene_y+j)*width+roster_scene_x+i]=px(lower,sx>=222 && sy<20?sx-192:sx,sy);
        }
        if(hits){
            // Painted floor replacing the native Back pill is decorative.
            const int touch_end=j<20?std::min(end,222-scene.x):end;
            const Rect row{scene.x+inset,scene.y+j,touch_end-inset,1};
            if(j && hits->pieces.back().source.x==row.x && hits->pieces.back().source.w==row.w)
                ++hits->pieces.back().source.h;
            else hits->map(row,roster_scene_x+inset,roster_scene_y+j);
        }
    }
}
inline void roster_page(Canvas& c,Layout& h,const DrawData& d,const Tracker& t,
                        const uint32_t* lower,const uint32_t* upper){
    metadata(c,d,t,roster_top+6);
    viewer_clan::card(c,roster_scene_x-2,roster_scene_y-2,roster_scene.w+4,roster_scene.h+4);
    roster_picture(c,lower,&h);
    word(c,d,15,173,"HP "+health(t.unit.hp,t.unit.max_hp));
    word(c,d,88,173,"MP "+health(t.unit.mp,t.unit.max_mp));
    viewer_shop_cards::ink(upper,c,{98,176,26,8},139,178,[&](uint32_t v){return v!=px(upper,94,175);});
    stats(c,d,t,176,34,13,253,false,upper);
    word(c,d,263,34,"EQUIPMENT");rule(c,263,49,104);
    for(int i=0;i<5;i++){
        const int sy=15+16*i,y=51+16*i;
        bool occupied=false;
        for(int j=0;j<15 && !occupied;++j)for(int k=155;k<245 && !occupied;++k)occupied=px(upper,k,sy+j)==0xcbe3db;
        if(!occupied)continue; // X may have cleared preview equipment before the user purchases it.
        const auto& item=t.equipment[i];
        const int pal=item.ok?viewer_shop::nearest_palette(upper,d.assets->icons,item.id,138,sy):-1;
        if(pal>=0)viewer_shop::Canvas{c.data(),width,height}.item_icon(260,y,d.assets->icons,item.id,pal);
        else viewer_shop_cards::ink(upper,c,{138,sy,16,16},260,y,[](uint32_t v){return v!=0x3071db && v!=0x1859ba;});
        for(int j=0;j<14;++j)for(int x=0;x<97;++x){
            const auto v=px(upper,154+x,sy+j);
            if(v==0xcbe3db || v==0x182038)c[(y+j)*width+277+x]=v==0xcbe3db?0x492923:0xe8cc90;
        }

    }
    constexpr int ability_x=175;
    word(c,d,ability_x,141,"ABILITIES");rule(c,ability_x,156,368-ability_x);
    const viewer_shop::PageSprite tags[]={viewer_shop::sprite_tag_a,viewer_shop::sprite_tag_a,
                                          viewer_shop::sprite_tag_r,viewer_shop::sprite_tag_p};
    for(int i=0;i<4;i++){
        const std::string name=t.ability_line[i].data();
        // The widest action set uses 85 pixels after its icon. The right
        // column still has room for the 72-pixel reaction name and its arrow.
        const int x=i<2?ability_x:280;
        const int y=159+i%2*16;
        page_sprite(c,d.assets->page_art,tags[i],x,y);word(c,d,x+17,y-1,name);
    }

}

inline void fitting_pill(const uint32_t* lower,Canvas& c,Layout& h,Rect content,int x,int w){
    viewer_shop_cards::button_body(c,x,184,w);
    viewer_shop_cards::ink(lower,c,content,x+4,186,[](uint32_t v){
        return fit_letters(v) || dim_letters(v) || v==0xffffef || v==0 || v==0x6d6d5d || v==0xaeae96;
    });
    viewer_item_cards::Painter{c,h,nullptr}.map(content,x,184,w,16);
}
// The original Y Help badge slides in independently of the blue Item Info
// page. Resolve its live coordinates only once the full native label fits.
inline bool info_help(const uint32_t* lower,Canvas& c,Layout& hits){
    for(int sx=150;sx+36<=256;++sx){
        if(px(lower,sx+5,178)!=0xaeae96 || px(lower,sx+6,178)!=0xffffef ||
           px(lower,sx+7,178)!=0xffffef || px(lower,sx+8,178)!=0xaeae96 ||
           px(lower,sx+4,177)!=0 || px(lower,sx+2,182)!=0xffffef ||
           px(lower,sx+10,181)!=0xffffef)continue;
        viewer_shop_cards::button_body(c,304,184,65);
        viewer_shop_cards::ink(lower,c,{sx,177,13,13},318,185,[](uint32_t v){
            return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96;
        });
        viewer_shop_cards::ink(lower,c,{sx+13,177,23,13},331,185,fit_letters);
        viewer_item_cards::Painter{c,hits,nullptr}.map({sx,177,36,13},304,184,65,16);
        return true;
    }
    return false;
}
inline bool has_stock_name(const uint32_t* lower,int sy){
    for(int j=0;j<15;++j)for(int x=29;x<92;++x)
        if(fit_letters(px(lower,x,sy+j)) || dim_letters(px(lower,x,sy+j)))return true;
    return false;
}
// The descriptor can move down to make room for up to six complete native rows.
// A card with room for four always follows the native highlighted row.
struct StockWindow{
    int native=0,count=0,first=0,selected=-1;
    StockWindow(const uint32_t* lower,int total,int capacity=4){
        native=std::clamp((total-viewer_shop::list_icon_y)/viewer_shop::list_row_h,0,viewer_shop::list_rows);
        count=std::min(capacity,native);
        for(int n=0;n<native;++n)if(viewer_shop_cards::row_selected(lower,37+17*n))selected=n;
        first=std::clamp(selected-count+1,0,native-count);
    }
    int source(int j)const{return viewer_shop::list_icon_y+(j+first)*viewer_shop::list_row_h;}
};
inline bool row_ink(uint32_t v){return fit_letters(v)||dim_letters(v);}
inline void stock_name(const uint32_t* l,Canvas& c,int sy,int dx,int dy,int space){
    constexpr int sx=29;
    int end=0;
    std::array<bool,107> used{};
    for(int i=0;i<static_cast<int>(used.size());++i)for(int y=sy;y<sy+15;++y)
        if(row_ink(px(l,sx+i,y))){used[i]=true;end=i+1;break;}
    if(end<=space){viewer_shop_cards::ink(l,c,{sx,sy,end,16},dx,dy,row_ink);return;}
    // In the narrow job-grid pane, wrap the real raster at an empty inter-word
    // column. Every inked column, including the outline, is retained.
    int split=space;
    const int min_split=std::max(2,end-space);
    for(int i=space-1;i>=min_split;--i)if(!used[i] && !used[i-1]){split=i;break;}
    if(split==space)for(int i=space-1;i>=min_split;--i)if(!used[i]){split=i;break;}
    viewer_shop_cards::ink(l,c,{sx,sy,split,16},dx,dy,row_ink);
    while(split<end && !used[split])++split;
    viewer_shop_cards::ink(l,c,{sx+split,sy,end-split,16},dx,dy+12,row_ink);
}
inline void numeric_column(const uint32_t* l,Canvas& c,int sx,int sw,int sy,int right_edge,int dy){
    int last=sw;
    auto numbered=[](uint32_t v){return viewer_shop_cards::number(v) || v==0x7d7d71;};
    while(last){
        bool used=false;for(int y=sy;y<sy+16;++y)used|=numbered(px(l,sx+last-1,y));
        if(used)break;
        --last;
    }
    viewer_shop_cards::ink(l,c,{sx,sy,last,16},right_edge-last,dy,numbered);
}
inline void stock_scroll(const uint32_t* l,Canvas& c,Layout& h,const StockWindow& window,int x,int y,int dest_h,bool arrows_only=false){
    if(!window.native || !dest_h)return;
    const int native_h=17*window.native;
    const auto colored=[](uint32_t v){return v==0xffef6d || v==0xf7961c || v==0x552424;};
    bool scrollable=false;
    for(int j=0;j<native_h && !scrollable;++j)for(int i=0;i<14 && !scrollable;++i)
        scrollable=px(l,236+i,37+j)==0xf7961c;
    if(!scrollable)return;
    // The arrows keep their original pixel sizes; compress only the track.
    constexpr int cap=8;
    for(int j=0;j<dest_h;++j){
        if(arrows_only && j>=cap && j<dest_h-cap)continue;
        const int sy=37+(j<cap?j:j>=dest_h-cap?native_h-dest_h+j:cap+(j-cap)*(native_h-2*cap)/(dest_h-2*cap));
        viewer_shop_cards::ink(l,c,{236,sy,14,1},x,y+j,colored);
        h.map({236,sy,14,1},x,y+j);
    }
}
inline int total_top(const uint32_t* lower){
    for(int y=90;y<156;++y)
        if(px(lower,239,y)==0xc75d24 && px(lower,250,y+2)==0x551400 && px(lower,250,y+7)==0x551400)
            return y;
    return -1;
}
// v0.4.3 (owner playtest #6, "partial duplicate Bronze Shield" with Luso): opening a stock list, the game
// slides the list panel up into place and its description panel separately (about six frames) while the
// TOTAL bar stays put. Rows, the type line and the description were copied from the moving panels: half
// rows, a stray strip of the unit sprites and a cut "Shield" line over the description. Both have landed
// when the list's header band starts at row 25 and the description panel's top edge is 6 rows below TOTAL
// (measured on the spare: Shields and Edged Weapons lists, every frame of the slide).
inline bool list_landed(const uint32_t* lower,int total){
    return total>=0 && px(lower,60,24)!=0x4d1c1c && px(lower,60,25)==0x4d1c1c && px(lower,200,25)==0x4d1c1c &&
           px(lower,4,total+6)==0x24241c && px(lower,4,total+8)==0x000000 && px(lower,4,total+9)==0x965134;
}
// A cart can be showing a description before its text table is available to
// the viewer. Reflow complete visible native words, including those beyond
// the new column's right edge.
inline std::vector<Rect> description_raster(const uint32_t* lower,int total,int width_limit){
    std::vector<Rect> lines;
    for(int y=total+28;y+12<176;y+=13){
        std::array<bool,246> ink{};
        int end=0;
        for(int x=0;x<static_cast<int>(ink.size());++x)
            for(int j=0;j<13;++j)if(fit_letters(px(lower,4+x,y+j))){ink[x]=true;end=x+1;break;}
        for(int left=0;left<end;){
            while(left<end && !ink[left])++left;
            if(left==end)break;
            int stop=std::min(left+width_limit,end);
            if(stop<end)for(int i=stop;i>left+1;--i)if(!ink[i] && !ink[i-1]){stop=i;break;}
            lines.push_back({4+left,y,stop-left,13});
            left=stop;
        }
    }
    return lines;
}
inline void compare_page(Canvas& c,Layout& h,const DrawData& d,const Tracker& t,bool ready,int slot,
                         const uint32_t* upper,const uint32_t* lower,int total,const std::string& flavor){
    word(c,d,19,23,"Fitting Room",false);
    viewer_shop_cards::category(lower,c,h,112,23);
    panel(c,12,48,213,130);
    const auto* equipped=ready?equipped_at(t,slot):nullptr;
    if(equipped && equipped->ok && equipped->name[0]){
        word(c,d,18,46,"Original Equipment",false);right(c,d,218,46,equipped->name,false);
    }
    viewer_clan::band(c,16,63,204,10,0x75412f);
    auto label=[](uint32_t v){return v==0xc78665;};
    viewer_shop_cards::ink(lower,c,{15,25,25,10},20,63,label);
    viewer_shop_cards::ink(lower,c,{145,25,26,10},121,63,label);
    viewer_shop_cards::ink(lower,c,{173,25,40,10},148,63,label);
    viewer_shop_cards::ink(lower,c,{215,25,24,10},190,63,label);
    const auto raster=flavor.empty()?description_raster(lower,total,200):std::vector<Rect>{};
    const int lines=flavor.empty()?static_cast<int>(raster.size()):
        wrapped_lines(d,flavor,200,32,[](int,size_t,size_t){});
    // Each extra 13-pixel description line borrows room from the stock pane.
    // The smaller viewport continues to follow the same native selection.
    const int row_capacity=std::clamp((179-74-13-lines*13)/16,1,4);
    const StockWindow rows(lower,total,row_capacity);
    int last=-1;
    for(int j=0;j<rows.count;++j){
        const int sy=rows.source(j),dy=74+j*16;
        if(!has_stock_name(lower,sy))continue;
        last=j;
        if(rows.selected==j+rows.first)viewer_clan::rounded(c,15,dy,203,16,3,0xcd7446);
        viewer_shop_cards::ink(lower,c,{13,sy,16,16},16,dy,[&](uint32_t v){return viewer_shop_cards::palette_pixel(*d.assets,v);});
        stock_name(lower,c,sy,33,dy,97);
        numeric_column(lower,c,136,40,sy,162,dy);
        numeric_column(lower,c,179,32,sy,185,dy);
        numeric_column(lower,c,211,25,sy,207,dy);
        h.map({13,sy,201,16},15,dy);
    }
    stock_scroll(lower,c,h,rows,209,74,rows.count*16);
    const int line_y=std::min(137,74+16*(last+1));
    rule(c,16,line_y,201);
    // Preserve the native type line (including colour and the affinity icon)
    // and wrap the player's own description in the remaining width.
    const int sy=total+11;
    auto original_ink=[](uint32_t v){return fit_letters(v)||viewer_shop_cards::affinity_ink(v);};
    viewer_shop_cards::ink(lower,c,{4,sy,190,15},18,line_y+1,original_ink);
    const int flavor_y=line_y+13;
    if(!flavor.empty())wrap(c,d,flavor,18,flavor_y,200,179);
    else for(size_t i=0;i<raster.size();++i){
        const int y=flavor_y+13*static_cast<int>(i);
        if(y+13>178)break;
        viewer_shop_cards::ink(lower,c,raster[i],18,y,fit_letters);
    }
    if(ready){
        std::string name=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
        const std::string level="Lv. "+std::to_string(t.unit.level),exp="EXP. "+std::to_string(t.unit.exp);
        if(viewer_shop_cards::advance(d,name)+viewer_shop_cards::advance(d,t.job_name)+4>132){
            word(c,d,233,46,name);right(c,d,370,46,level);
            word(c,d,233,58,t.job_name);right(c,d,370,58,exp);
        }else{
            word(c,d,234,46,name);right(c,d,366,46,t.job_name);
            word(c,d,234,58,level);right(c,d,366,58,exp);
        }
        word(c,d,234,70,"HP "+health(t.unit.hp,t.unit.max_hp));right(c,d,366,70,"MP "+health(t.unit.mp,t.unit.max_mp));
        rule(c,233,84,134);
        stats(c,d,t,234,85,11,328,true,item_sheet(upper)?upper:nullptr,equipped);
    }
}
enum class Page{none,opening,roster,slots,compare,jobs,info,help};
struct State{
    static constexpr unsigned settle_frames=12; // v0.4.3: longest hold of a stock list that has not landed
    bool visible=false;
    Page page=Page::none;
    Canvas canvas;
    Layout hits;
    void reset(){
        visible=false;page=Page::none;canvas.clear();previous.clear();last_dialog.clear();base.clear();roster_base.clear();paper_known=false;
        hits.pieces.clear();money={};reader.reset();buttons.clear();lr={};back_art={};has_unit=false;
        original_unit=0;original_slot=-1;settle=0;
    }
    uint32_t key_at(int x,int y)const{
        for(const auto& b:buttons)if(b.area.contains(x,y))return b.key;
        return 0;
    }
    bool confirm_at(int x,int y)const{return key_at(x,y)==DEV_BUTTON_A;}
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const Tracker& live,const viewer_law::Assets& a,const viewer_shop::IconMemory& icons,bool owned,
                const uint8_t* ram,const uint32_t* parchment=nullptr){
        if(!owned || !upper || !lower || !a.font.ok()){if(visible)reset();return;}
        // Shop, Fitting and Item renderers take the same pair of native
        // screens. Fitting reads original icons from their on-screen palette.
        (void)wide;(void)stride;(void)icons;
        const viewer_shop::Ram guest{ram};
        const uint32_t current_unit=guest.u32(viewer_fitting_room::unit_ptr_addr);
        const uint32_t hovered=guest.u32(viewer_shop::selected_item_addr);
        const auto matches=[&](const Tracker& track){
            return track.unit.ok && track.unit.record==current_unit && track.shown.id==static_cast<int>(hovered);
        };
        // The older stat panel's active flag requires verified Evasion. A
        // freshly decoded party member and slot are valid independently of
        // that one number during an L/R unit change.
        const bool current=ram?matches(live):live.active;
        if(current && (!has_unit || last_unit.version!=live.version)){
            last_unit=live;has_unit=true;
        }
        const auto guest_step=guest.u32(viewer_fitting_room::fitting_room_step_addr);
        const bool child=ram && !current_unit && guest_step==1;
        const bool retained=ram && has_unit && (matches(last_unit) ||
            (child && hovered==static_cast<unsigned>(last_unit.shown.id)));
        const bool ready=current || retained;
        const Tracker& t=!current && retained?last_unit:live;
        const bool choose_slot=ram?guest_step==2:t.step==Step::choose_slot;
        const bool choose_unit=ram?guest_step==0:t.step==Step::choose_unit;
        const bool compare=ram?guest_step==1:true;
        const DrawData draw{&a};
        if(base.empty() || (parchment && !paper_known)){
            viewer_clan::system_paper(parchment,base);
            roster_base=base;viewer_clan::shell(roster_base,roster_top,roster_bottom);
            viewer_clan::shell(base);paper_known=parchment!=nullptr;
        }
        if(!visible){
            visible=true;canvas=choose_unit?roster_base:base;
            word(canvas,draw,19,choose_unit?roster_top+6:23,"Fitting Room",false);
            page=Page::opening;previous=canvas;
        }
        hits.pieces.clear();buttons.clear();
        money.observe(lower);capture_buttons(lower);
        const int total=total_top(lower);
        const bool list=total>=0 && px(lower,60,30)==0x4d1c1c && px(lower,128,30)==0x4d1c1c;
        const bool jobs=viewer_item_cards::job_palette(upper).light>0;
        const Rect dialog=viewer_item_cards::message_box(lower);
        const bool blue=viewer_shop_cards::info_left(lower)>0 &&
            !slots(lower) && !list && !jobs;
        if(dialog.w && dialog.h && viewer_item_cards::message_text(lower,dialog)){
            // A tooltip overlays the previous verified page. No old slot, row,
            // or try-on action remains active under the modal.
            canvas=previous;
            viewer_item_cards::Painter{canvas,hits,&a}.dialog(lower,dialog,viewer_item_cards::Page::help);
            last_dialog=canvas;
            page=Page::help;return;
        }
        if(!last_dialog.empty()){
            if(roster_banner(lower)){canvas=last_dialog;return;}
            last_dialog.clear();
        }
        // v0.4.3: while a stock list is still sliding in, keep the last page (never copy its moving rows).
        // A list that never matches the landed pattern is drawn after settle_frames, so nothing can stick.
        if(list && compare && !list_landed(lower,total) && settle<settle_frames){++settle;hold(upper,lower);return;}
        if(!list || list_landed(lower,total))settle=0;
        if(jobs && list && compare){
            shell();word(canvas,draw,19,23,"Fitting Room",false);viewer_shop_cards::category(lower,canvas,hits,112,23);
            panel(canvas,12,47,99,131);
            const StockWindow rows(lower,total);
            for(int i=0;i<rows.count;++i){
                const int y=58+i*27,sy=rows.source(i);
                if(!has_stock_name(lower,sy))continue;
                if(rows.selected==rows.first+i)viewer_clan::rounded(canvas,15,y,93,28,3,0xcd7446);
                viewer_shop_cards::ink(lower,canvas,{13,sy,16,16},17,y,[&](uint32_t v){return viewer_shop_cards::palette_pixel(a,v);});
                stock_name(lower,canvas,sy,35,y,72);
                viewer_item_cards::Painter{canvas,hits,&a}.map({13,sy,93,16},15,y,93,28);
            }
            stock_scroll(lower,canvas,hits,rows,16,49,125,true);
            viewer_item_cards::jobs(canvas,upper,115,48);
            shoulders(draw,164,89);back_button(draw);page=Page::jobs;
        }else if(blue && compare){
            shell();
            if(ready)metadata(canvas,draw,t);else word(canvas,draw,19,23,"Fitting Room",false);
            word(canvas,draw,19,48,"Item Info");
            int x=viewer_shop_cards::info_left(lower);
            panel(canvas,13,67,175,109);word(canvas,draw,20,68,"ABILITIES",false);
            for(int i=0;ready && i<t.shown.ability_count;++i){
                const auto y=85+i*26;word(canvas,draw,19,y,t.shown.ability_name[i].data(),false);
                right(canvas,draw,181,y,t.shown.job_name[i].data(),false);
                hits.map({x,63+i*35,std::min(161,256-x),22},19,y);
            }
            if(!t.shown.ability_count && ready)word(canvas,draw,19,88,"Teaches none",false);
            if(!ready)for(int i=0;i<3;++i){
                const int w=std::min(156,256-x);
                viewer_shop_cards::ink(lower,canvas,{x,63+i*35,w,32},18,77+i*32,fit_letters);
                hits.map({x,63+i*35,w,32},18,77+i*32);
            }
            if(ready){
                int y=68;word(canvas,draw,195,48,t.shown.name);stat_item(canvas,draw,t,y);
                wrap(canvas,draw,reader.get(ram,t.text.charset,t.shown.id),190,y,175,176);
            }
            shoulders(draw,164,89);
            if(info_help(lower,canvas,hits))buttons.push_back({{304,184,65,16},DEV_BUTTON_Y});
            page=Page::info;
        }else if(list && compare){
            int slot=original_unit==current_unit?original_slot:-1;
            if(ready && slot<0 && t.was_id>0){
                const auto& gear=t.unit.equipment;
                auto found=std::find(gear.begin(),gear.end(),t.was_id);
                if(found!=gear.end())slot=static_cast<int>(found-gear.begin());
            }
            shell();compare_page(canvas,hits,draw,t,ready,slot,upper,lower,total,reader.get(ram,t.text.charset,t.shown.id));
            shoulders(draw,161,85);
            viewer_shop_cards::action(canvas,draw,252,184,"Buy");
            buttons.push_back({{252,184,51,16},DEV_BUTTON_A});back_button(draw);page=Page::compare;
        }else if(ready && choose_slot && slots(lower)){
            shell();slot_page(canvas,hits,draw,t,lower,upper,reader.get(ram,t.text.charset,t.shown.id));
            fitting_pill(lower,canvas,hits,{156,129,96,13},160,105);
            fitting_pill(lower,canvas,hits,{166,145,35,13},268,46);
            const int sel=slot_cursor(lower);
            if(sel>=0){original_unit=current_unit;original_slot=sel<viewer_fitting_room::equipment_slots?sel:-1;}
            if(sel>=0 && named_slot(lower,sel))buttons.push_back({{160,184,105,16},DEV_BUTTON_X});
            buttons.push_back({{268,184,46,16},DEV_BUTTON_Y});
            back_button(draw);page=Page::slots;
        }else if(ready && choose_unit){
            const auto light=roster_light(upper,lower);
            if(!light.upper || !light.lower){hold(upper,lower);return;}
            const bool fading=light.upper!=16 || light.lower!=16;
            const uint32_t* scene=roster_pixels(lower,light.lower,roster_lower);
            if(roster_banner(scene)){hold(upper,lower);return;}
            const uint32_t* unit_info=roster_pixels(upper,light.upper,roster_upper);
            original_unit=0;original_slot=-1;
            if(fading){money.observe(scene);capture_buttons(scene);}
            canvas=roster_base;roster_page(canvas,hits,draw,t,scene,unit_info);
            back_button(draw,roster_footer);page=Page::roster;
            if(fading){
                money.paint(canvas,draw,page==Page::roster?roster_footer:184);previous=canvas;
                for(int y=0;y<height;++y)for(int x=0;x<width;++x){
                    const int n=(x>=174 && y>=34 && y<192)?light.upper:light.lower;
                    if(n<16)canvas[y*width+x]=native_fade(canvas[y*width+x],n);
                }
                // The actual scene is already at precisely the intended brightness.
                roster_picture(canvas,lower);
                hits.pieces.clear();buttons.clear();return;
            }
        }else{hold(upper,lower);return;}
        money.paint(canvas,draw,page==Page::roster?roster_footer:184);previous=canvas;
    }
private:
    struct Button{Rect area;uint32_t key;};
    std::vector<Button> buttons;
    Money money;viewer_item_description::Reader reader;Canvas previous,last_dialog,base,roster_base,roster_lower,roster_upper;bool paper_known=false;
    Tracker last_unit;bool has_unit=false;
    unsigned settle=0; // frames a sliding stock list was held (settle_frames at most)
    uint32_t original_unit=0;int original_slot=-1;
    void shell(){canvas=base;}
    void hold(const uint32_t* upper,const uint32_t* lower){
        canvas=previous;
        // Use the game's actual fade level during transitions; never expose
        // transient stock fragments or leave a ghost input on the last page.
        const int fade=viewer_fitting_room::info_level(upper);
        if(fade>=246 || (!fade && !viewer_fitting_room::dark(upper)))return;
        // The top screen also fades on its own during an internal handover.
        // Fade the composition only if the original room has faded with it.
        for(int y=4;y<192;y+=8)for(int x=4;x<256;x+=8){
            const uint32_t p=px(lower,x,y);
            if(static_cast<int>(std::max({p>>16,(p>>8)&255,p&255}))>fade+16)return;
        }
        for(auto& p:canvas){
            unsigned r=((p>>16)&255)*fade>>8,g=((p>>8)&255)*fade>>8,b=(p&255)*fade>>8;
            p=(r<<16)|(g<<8)|b;
        }
    }
    std::array<uint32_t,76*12> lr{};
    std::array<uint32_t,25*13> back_art{};
    void capture_buttons(const uint32_t* lower){
        int white=0;
        for(int y=179;y<=187;++y)for(int x=3;x<34;++x)white+=px(lower,x,y)==0xffffef;
        if(white>120 && (px(lower,6,178)==0 || px(lower,24,178)==0)){
            for(int j=0;j<12;++j)for(int i=0;i<76;++i){
                auto v=px(lower,i+2,j+178);
                lr[j*76+i]=(v==0 || v==0xffffef || v==0x6d6d5d || fit_letters(v))?0x1000000|v:0;
            }
        }
        for(int y=0;y<179;++y){
            if(y>3 && y<170)continue;
            if(px(lower,249,y)!=0x652c0c || px(lower,250,y)!=0x652c0c || px(lower,249,y+1)!=0xffcf55)continue;
            int bright=0;
            for(int j=3;j<14;++j)for(int i=229;i<245;++i)bright+=px(lower,i,y+j)==0xffffef;
            if(bright<20)continue;
            for(int j=0;j<13;++j)for(int i=0;i<25;++i){
                auto v=px(lower,229+i,y+3+j);
                const bool ink=v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96 || v==0xae5d14 ||
                   v==0x7d2c14 || v==0xc75d24 || v==0xdf7d14 || v==0xbe6514;
                back_art[j*25+i]=ink?0x1000000|v:0;
            }
            break;
        }
    }
    void shoulders(const DrawData& d,int left,int w){
        viewer_shop_cards::button_body(canvas,left,184,w);
        if(std::any_of(lr.begin(),lr.end(),[](auto u){return u!=0;})){
            for(int j=0;j<12;++j)for(int i=0;i<76;++i)if(lr[j*76+i])
                canvas[(186+j)*width+left+4+i]=lr[j*76+i]&0xffffffu;
        }else viewer_clan::label(canvas,d,left+5,184,"L/R Item Info",0xe7a634,0xcd8e3c,0x392419);
        buttons.push_back({{left,184,w/2,16},DEV_BUTTON_L});
        buttons.push_back({{left+w/2,184,w-w/2,16},DEV_BUTTON_R});
    }
    void back_button(const DrawData& draw,int y=184){
        viewer_shop_cards::button_body(canvas,328,y,40);
        if(std::any_of(back_art.begin(),back_art.end(),[](auto u){return u!=0;})){
            for(int j=0;j<13;++j)for(int i=0;i<25;++i)if(back_art[j*25+i])
                canvas[(y+1+j)*width+334+i]=back_art[j*25+i]&0xffffffu;
        }else{
            viewer_clan::rounded(canvas,334,y+2,12,12,5,0x241914);
            viewer_clan::rounded(canvas,335,y+3,10,10,4,0xffffef);
            viewer_clan::label(canvas,draw,337,y,"B",0xffffef,0x998d68,0x201810);
            viewer_clan::label(canvas,draw,348,y,"Back",0xe7a634,0xcd8e3c,0x392419);
        }
        buttons.push_back({{328,y,40,16},DEV_BUTTON_B});
    }
};
} // namespace viewer_fitting_cards
