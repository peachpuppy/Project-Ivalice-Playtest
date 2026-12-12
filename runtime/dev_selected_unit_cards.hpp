#pragma once
#include "dev_jobs_cards.hpp"
#include "dev_selected_unit_state.hpp"

namespace viewer_selected_unit {
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_fitting_room::Tracker;
using viewer_jobs_cards::box;
using viewer_jobs_cards::text;
using viewer_shop::px;

constexpr Rect select_pill{196,194,48,16},items_pill{247,194,74,16},return_pill{324,194,49,16};
inline uint32_t key_at(int x,int y){
    if(select_pill.contains(x,y))return DEV_BUTTON_A;
    if(items_pill.contains(x,y))return DEV_BUTTON_X;
    if(return_pill.contains(x,y))return DEV_BUTTON_B;
    return 0;
}
inline void items_legend(Canvas& c,const DrawData& d,const uint32_t* lower){
    const Rect r=items_pill;
    const char* label="Item List";
    viewer_shop_cards::button_body(c,r.x,r.y,r.w);
    const int x=r.x+(r.w-16-viewer_shop_cards::advance(d,label))/2;
    // The source tab can be anchored to the wide field's edge, moving its
    // glyph within the original viewport. Its level top rim locates the cap.
    int cap=140;
    while(cap<242 && !(px(lower,cap,177)==0x652c0c && px(lower,cap,178)==0xffcf55))++cap;
    if(cap<242 && viewer_fitting_room::x_tab_at_bottom(lower)){
        viewer_shop_cards::ink(lower,c,{cap+1,177,12,13},x,r.y+1,[](uint32_t v){
            return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96;
        });
    }else{
        viewer_clan::rounded(c,x,r.y+2,12,12,5,0x241914);
        viewer_clan::rounded(c,x+1,r.y+3,10,10,4,0xffffef);
        viewer_clan::label(c,d,x+2,r.y,"X",0xffffef,0x998d68,0x201810);
    }
    viewer_clan::label(c,d,x+16,r.y,label,0xe7a634,0xcf8e3c,0x382818);
}

// The same message box carries both the selected job's description and the
// game's command-specific Help. Keep the actual glyphs, punctuation and spaces.
inline bool message_ink(uint32_t v){return v==0xcfe7df || v==0x1c243c;}
struct Word {Rect source;int space;};
// The two native text windows have different anchors. Game state already
// owns the Unit Menu; these intact interior rows locate its rendered text.
inline Rect message_area(const uint32_t* lower){
    constexpr Rect interiors[]={{5,7,246,51},{3,19,249,51}};
    for(const Rect r:interiors){
        bool flat=true;
        for(int x=r.x;flat && x<r.x+r.w;x+=4)flat=px(lower,x,r.y)==0x247d86;
        if(flat && px(lower,r.x,r.y+r.h-1)==0x247d86)return r;
    }
    return {};
}
inline std::vector<Word> message_words(const uint32_t* lower){
    std::vector<Word> words;
    const auto area=message_area(lower);
    if(!area.w)return words;
    const int end=area.x+area.w-2;
    for(int y=area.y+4;y<=area.y+36;y+=16){
        int first=-1,last=-1,gap=0;
        for(int x=area.x+3;x<=end;++x){
            bool ink=false;
            if(x<end)for(int j=0;j<12;++j)ink|=message_ink(px(lower,x,y+j));
            if(!ink && first>=0 && (x-last>=2 || x==end)){
                words.push_back({{first,y,last-first+1,12},gap});
                first=-1;
            }
            if(ink){
                if(first<0){first=x;gap=last<0?3:x-last-1;}
                last=x;
            }
        }
    }
    return words;
}
struct WordPosition {Rect source;int x,y;};
constexpr Rect description_well{8,89,136,36},help_banner{3,2,376,31},help_tail{6,28,140,14};

// The original tutorial accepts a stylus tap inside its full text box. Map
// the visible wording and the spaces between words onto that same interior.
// The banner is wider than the DS, so its right end maps into the box again.
inline void map_help(Layout& hits,const State& page,bool banner,bool third){
    if(!page.passive_help || !page.description_ready)return;
    auto map_box=[&](Rect box){
        constexpr int interior_width=242;
        for(int x=0;x<box.w;x+=interior_width)
            hits.map({7,23,std::min(interior_width,box.w-x),box.h},box.x+x,box.y);
    };
    map_box(banner?help_banner:description_well);
    if(banner && third)map_box(help_tail);
}
inline bool place_words(const std::vector<Word>& words,bool banner,std::vector<WordPosition>& result){
    result.clear();
    int row=0,used=0;
    for(const auto& word:words){
        const auto width=[&](){return banner && row<2?364:133;};
        int gap=used?word.space:0;
        if(used+gap+word.source.w>width()){++row;used=gap=0;}
        if(row>=3 || word.source.w>width())return false;
        result.push_back({word.source,(banner?9:11)+used+gap,(banner?5:89)+12*row});
        used+=gap+word.source.w;
    }
    return true;
}

// The upper page has four native-width ability names and up to two visible
// lines of equipment effects below P. Grow the two lanes to the left when
// both names are long; the footer always has its own row below the card.
inline int abilities(Canvas& c,const DrawData& d,const Tracker& t,const uint32_t* upper){
    const auto& art=d.assets->page_art;
    auto sprite=[&](const viewer_shop::PageSprite& s,int x,int y){viewer_fitting_cards::page_sprite(c,art,s,x,y);};
    const viewer_shop::PageSprite* tags[]={&viewer_shop::sprite_tag_a,&viewer_shop::sprite_tag_a,
                                           &viewer_shop::sprite_tag_r,&viewer_shop::sprite_tag_p};
    const auto letter=[](uint32_t p){return p==0xcbe3db || p==0x182038;};
    int name_width[4]{};
    for(int i=0;i<4;++i){
        if(!t.ability_line[i][0])continue;
        for(int x=0;x<100;++x)for(int j=0;j<12;++j)
            if(letter(px(upper,154+x,105+16*i+j)))name_width[i]=x+1;
    }
    int left=std::min({155,374-38-name_width[0]-name_width[2],374-38-name_width[1]-name_width[3]});
    if(t.effect_lines)left=std::min(left,138);
    box(c,left,137,375-left,56,0x00656d,0x53cecb,0x08b2b2);
    sprite(viewer_shop::sprite_abilities_1,left+4,139);sprite(viewer_shop::sprite_abilities_2,left+36,139);
    for(int i=0;i<4;++i){
        const int line=i%2,first=left+4;
        const int split=std::clamp(271,first+17+name_width[line],374-17-name_width[line+2]);
        const int x=i<2?first:split,y=(t.effect_lines?147:152)+(t.effect_lines?16:17)*line;
        sprite(*tags[i],x,y);
        viewer_jobs_cards::page_name(c,d,upper,{154,105+16*i,100,12},x+17,y-1,i<2?split:374,t.ability_line[i].data());
    }
    if(t.effect_lines){
        const auto effect=[](uint32_t v){return v!=0x08b2b2;};
        viewer_shop_cards::ink(upper,c,{137,169,117,11},left+2,181,effect);
        viewer_shop_cards::ink(upper,c,{137,180,117,11},left+120,181,effect);
    }
    viewer_shop_cards::ink(upper,c,{98,176,26,8},159,197,[&](uint32_t v){return v!=px(upper,94,175);});
    return std::min(146,left-3);
}

// Work exclusively from the active game's menu entries, including disabled
// commands. Multiple touch strips span the wider visual row and all land
// inside the same original 100-pixel-wide controller.
inline void commands(Canvas& c,const DrawData& d,Layout& hits,const State& page,
                     const std::array<std::string,5>& names,int top,bool input){
    for(int i=0;i<page.commands;++i){
        int y=top+i*13;
        if(i==page.row){
            viewer_clan::rounded(c,8,y,136,13,3,0x34dfbc);
            viewer_clan::rounded(c,11,y+3,8,8,4,0xff940e);
            viewer_clan::band(c,14,y+4,2,1,0xffe8a3);
        }else viewer_clan::rounded(c,12,y+4,5,5,1,0x103e52);
        text(c,d,22,y-1,names[i],!page.enabled[i]?0x88a4a5:i==page.row?0xffe882:0xf2e8d7,
             i==page.row?0x5d491b:0x133047);
        if(input && page.enabled[i]){
            for(int offset:{0,68})hits.map({page.x+7,page.y+16+16*i,68,13},8+offset,y);
        }
    }
}
// The roster before a command opens: the formation takes the UNIT MENU's place
// beside the same details, abilities, vitals and portrait. The field is copied
// whole from the 16:9 frame (no rectangle of our own): DS x 105, the top bar's
// left end, meets the screen's left edge and the details card covers its right
// end. The game's own 2D pieces are not part of the field; they are drawn whole
// by the card instead (portrait, name/HP plate, Select/Item List, B).
constexpr int roster_dx=-105,roster_right=151;
// The formation stands on four bars of six slots, filled in unit-number order
// (unit 7 opens bar 2). Bar b's first slot is at DS x 148-32b (each slot 16
// right and 8 down; main-PC build 22 frame 10760). With DS x 105 at the
// card's edge, bars 3 and 4 (units 13-24) start off the card. While such a
// unit is selected, pan the field so its bar's first slot sits where bar 2's
// does (11 px in); every other unit keeps the approved view.
inline int roster_left(int unit_number){
    if(unit_number<13 || unit_number>24)return -roster_dx;
    const int bar=(unit_number-1)/6;          // 2 = bar 3, 3 = bar 4 (counting from 0)
    return 148-32*bar-11;                     // DS x 73 for bar 3, 41 for bar 4
}
inline bool roster_overlay(int x,int y){
    return (x<126 && y>=140) || (x<52 && y>=170) || (x>=150 && y>=150) || (x>=216 && y<24);
}
inline void roster_field(Canvas& c,Layout& hits,const uint32_t* wide,int stride,
                         const viewer_jobs_portrait::Portrait& face,int left=-roster_dx){
    const int margin=(stride-256)/2;
    for(int y=0;y<192;++y){
        const uint32_t* row=wide+y*stride;
        for(int x=left;x<256 && x-left<roster_right;++x){
            if(roster_overlay(x,y))continue;
            const int fx=x-int(face.left),fy=y-int(face.top);
            if(fx>=0 && fy>=0 && fx<int(face.width) && fy<int(face.height) &&
               face.pixels[size_t(fy)*face.width+fx])continue;
            // The floor repeats every 32 pixels along a scanline; the margin
            // left of the DS area is pure floor at the same phase.
            const auto p=row[margin+x]&0xffffffu;
            if(p==(row[(margin+x)%32]&0xffffffu))continue;
            c[size_t(y)*viewer_clan::width+x-left]=p;
        }
    }
    // Taps on the formation reach the same point of the game's screen; the
    // corner where the native B tab sat is not a tap target here.
    hits.map({left,24,std::min(roster_right,256-left),126},0,24);
    hits.map({left,0,216-left,24},0,0);
}
// The game fades the roster in and out by scaling every colour alike. Undo it
// on copies of its screens, draw the card as if settled, then apply the same
// level to the whole card: the card fades with the game instead of waiting.
inline void unfade(const uint32_t* source,size_t count,int level,std::vector<uint32_t>& out){
    out.resize(count);
    for(size_t i=0;i<count;++i){
        uint32_t v=0;
        for(int s=0;s<24;s+=8)v|=uint32_t(std::min(255,int((source[i]>>s)&255u)*256/level))<<s;
        out[i]=v;
    }
}
inline void apply_fade(Canvas& c,int level){
    for(auto& p:c){
        uint32_t v=0;
        for(int s=0;s<24;s+=8)v|=uint32_t(int((p>>s)&255u)*level/256)<<s;
        p=v;
    }
}
inline bool draw_roster(Canvas& c,Layout& hits,const Tracker& t,const viewer_law::Assets& assets,
                        const viewer_shop::IconMemory& icons,const uint32_t* upper,const uint32_t* lower,
                        const uint32_t* wide,int stride,const viewer_jobs_portrait::Portrait& face,
                        bool settled=true){
    hits.pieces.clear();
    if(!upper || !lower || !wide || stride<256+64 || face.pixels.empty() ||
       !assets.font.ok() || !assets.page_art.ok() || !t.unit.ok ||
       (settled && !viewer_fitting_room::x_tab_at_bottom(lower)))return false;
    viewer_jobs::draw_backdrop(c,wide,stride);
    roster_field(c,hits,wide,stride,face,roster_left(t.unit.unit_number));
    const DrawData d{&assets};
    viewer_jobs_cards::details(c,d,t,upper,icons,false);
    viewer_jobs_cards::vitals(c,d,t.unit,abilities(c,d,t,upper));
    // The selected unit's portrait stands in front, whole, as on the Unit Menu
    // card; it may slightly overlap the formation (owner, 2026-12-10).
    viewer_shop::Canvas painter{c.data(),viewer_clan::width,viewer_clan::height};
    viewer_jobs_portrait::Catalog::draw(face,painter,0,viewer_clan::height);
    viewer_shop_cards::action(c,d,select_pill.x,select_pill.y,"Select");
    items_legend(c,d,lower);
    viewer_jobs_cards::back_pill(c,d,return_pill);
    return true;
}
inline bool draw(Canvas& c,Layout& hits,const Tracker& t,const viewer_law::Assets& assets,
                 const viewer_shop::IconMemory& icons,const uint32_t* upper,const uint32_t* lower,
                 const uint32_t* wide,int stride,const viewer_jobs::RosterBackdrop& backdrop,
                 const viewer_jobs_portrait::Portrait& face,const State& page,const uint8_t* ram,bool input){
    hits.pieces.clear();
    if(!page.visible || !upper || !lower || !ram || face.pixels.empty() ||
       !assets.font.ok() || !assets.page_art.ok() || !t.unit.ok || !t.text.charset)return false;
    viewer_shop::Ram mem{ram};
    std::array<std::string,5> names;
    if(page.commands<1 || page.commands>5)return false;
    for(int i=0;i<page.commands;++i){
        const auto ptr=page.label[i];
        if(!mem.ok(ptr,1))return false;
        const size_t cap=std::min<size_t>(64,viewer_shop::ram_base+viewer_shop::ram_size-ptr);
        const auto* bytes=mem.at(ptr);
        const auto* end=std::find(bytes,bytes+cap,uint8_t{0});
        if(end==bytes || end==bytes+cap)return false;
        char label[64]{};
        viewer_law::decode(mem,t.text.charset,bytes,static_cast<size_t>(end-bytes),label,sizeof(label));
        if(!label[0])return false;
        names[i]=label;
    }
    const auto words=page.description_ready?message_words(lower):std::vector<Word>{};
    if(page.description_ready && words.empty())return false;
    std::vector<WordPosition> positions;
    const bool banner=!place_words(words,false,positions);
    if(banner && !place_words(words,true,positions))return false;

    backdrop.draw(c,wide,stride);
    const DrawData d{&assets};
    viewer_jobs_cards::details(c,d,t,upper,icons,false);
    viewer_jobs_cards::vitals(c,d,t.unit,abilities(c,d,t,upper));
    viewer_shop::Canvas painter{c.data(),viewer_clan::width,viewer_clan::height};
    viewer_jobs_portrait::Catalog::draw(face,painter,0,viewer_clan::height);
    box(c,3,4,146,words.empty()?86:123,0x172535,0x7bb4b2,0x217281);
    if(!banner){
        viewer_clan::band(c,8,9,136,13,0x145568);
        text(c,d,12,8,"UNIT MENU",0x92f1dd,0x123b52);
        commands(c,d,hits,page,names,23,input);
        if(!words.empty()){
            viewer_clan::band(c,8,88,136,1,0x77b8ab);
            viewer_clan::band(c,description_well.x,description_well.y,description_well.w,description_well.h,0x124d61);
        }
    }else{
        // Long Help or job text can use the whole width. Move the identity
        // header into the freed left description well and keep the portrait.
        box(c,help_banner.x,help_banner.y,help_banner.w,help_banner.h,0x172535,0x7bb4b2,0x124d61);
        bool third=!positions.empty() && positions.back().y==29;
        if(third)viewer_clan::band(c,help_tail.x,help_tail.y,help_tail.w,help_tail.h,0x124d61);
        const int top=third?43:35;
        commands(c,d,hits,page,names,top,input);
        std::string numbered=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
        text(c,d,8,top+63,numbered);
        text(c,d,8,top+74,t.job_name);
        viewer_clan::rounded(c,71,128,63,24,2,0x003051);
        text(c,d,73,127,"Lv. "+std::to_string(t.unit.level),0xf3c773);
        viewer_jobs_cards::right(c,d,132,138,"EXP. "+std::to_string(t.unit.exp),0xf3c773);
        viewer_jobs_cards::meter(c,74,144,19,t.unit.exp,100,0xf3aa32);
        text(c,d,75,203,"UNIT MENU",0x92f1dd,0x123b52);
    }
    map_help(hits,page,banner,banner && !positions.empty() && positions.back().y==29);
    for(const auto& word:positions)viewer_shop_cards::ink(lower,c,word.source,word.x,word.y,message_ink);
    viewer_shop_cards::action(c,d,select_pill.x,select_pill.y,"Select");
    items_legend(c,d,lower);
    viewer_jobs_cards::back_pill(c,d,return_pill);
    return true;
}
}
