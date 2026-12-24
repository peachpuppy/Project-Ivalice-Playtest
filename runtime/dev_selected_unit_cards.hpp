#pragma once
#include "dev_jobs_cards.hpp"
#include "dev_picture_limits.hpp"
#include "dev_unit_monument.hpp"
#include "dev_selected_unit_state.hpp"
#include "dev_selected_unit_layer.hpp"
#include <functional>
#include <array>

namespace viewer_selected_unit {
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_fitting_room::Tracker;
using viewer_jobs_cards::box;
using viewer_jobs_cards::text;
using viewer_shop::px;

// v0.4.3 B + rework (owner, Dec 12: "panels win"). Both cards stand on the game's own roster picture at the one
// placement every Unit Info card uses (viewer_jobs::roster_scene: the 16:9 frame 1:1 at (0,+24), black where the game
// draws nothing; the game's own portrait and HP card at the left edge are part of that picture). Panels have fixed places:
// - the Unit Menu card has the Change Jobs accept card's band, emblem with HP / MP, EQUIPMENT and ABILITIES at exactly the
//   accept card's places (going between them never moves a panel), with UNIT MENU, its description / Help and the pills
//   in the free left area. Its panels may cover units (the owner's rule): Back always leads to the roster card below.
// - the roster card (the Back target): the header strip above the formation, EQUIPMENT and ABILITIES right of it, the
//   pills below it, all clear of its units, plinths and selection crystal. The stats panel alone lies over the left end of
//   the formation and the portrait's top (owner, Dec 22: the MVP monument inside it, "to the right").
// The rest keeps clear of the game's portrait (x < 76 from y 116); all of it of the HP card (x < 132 from y 164). Owner (Dec 12): "now if we
// can easily avoid it [covering units], we should": the Unit Menu's pills sit in its UNIT MENU box's heading row, the
// roster card's below the formation.
struct Pills {Rect select,items,back;};
// "Select" with three free columns before the rim, in each language.
constexpr int select_w=51,select_w_french=53,select_w_spanish=49;
constexpr Pills roster_pills{{132,180,select_w,16},{186,180,74,16},{210,198,49,16}},
                menu_pills{{82,51,select_w,16},{136,51,74,16},{213,51,49,16}};
// The game's words for Item List and Back are wider in French and Spanish, and so is the French "Select". The roster's
// Select stands beside Back there, left of it: the three no longer fit in one row over the other two.
using dev_game_language::Language;
constexpr Pills roster_pills_of(Language l){
    return l==Language::french?Pills{{151,198,select_w_french,16},{186,180,74,16},{207,198,52,16}}:
           l==Language::spanish?Pills{{155,198,select_w_spanish,16},{164,180,96,16},{207,198,52,16}}:roster_pills;
}
constexpr Pills menu_pills_of(Language l){
    return l==Language::french?Pills{{77,51,select_w_french,16},{133,51,74,16},{210,51,52,16}}:
           l==Language::spanish?Pills{{59,51,select_w_spanish,16},{111,51,96,16},{210,51,52,16}}:menu_pills;
}
inline uint32_t key_at(int x,int y,const Pills& p){
    if(p.select.contains(x,y))return DEV_BUTTON_A;
    if(p.items.contains(x,y))return DEV_BUTTON_X;
    if(p.back.contains(x,y))return DEV_BUTTON_B;
    return 0;
}
// The game's (X) picture from its own Item List tab. It can be read only while the tab stands
// at full brightness, so the caller keeps the last one for the fades (story file 1, frames
// 2803-2804: the icon changed to the drawn one as the fade began). Ink colours only, 0x80000000
// = not ink.
struct KeyPicture {
    std::array<uint32_t,12*13> ink{};
    bool ok=false;
    void read(const uint32_t* lower,int x,int y){
        for(int j=0;j<13;++j)for(int i=0;i<12;++i){
            const uint32_t v=px(lower,x+i,y+j);
            ink[static_cast<size_t>(j*12+i)]=v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96?v:0x80000000u;
        }
        ok=true;
    }
    void draw(Canvas& c,int x,int y)const{
        for(int j=0;j<13;++j)for(int i=0;i<12;++i){
            const uint32_t v=ink[static_cast<size_t>(j*12+i)];
            if(v!=0x80000000u)picture_limits::set_page_pixel(c,x+i,y+j,v);
        }
    }
};
inline void items_legend(Canvas& c,const DrawData& d,const uint32_t* lower,Rect r,KeyPicture* kept=nullptr){
    const char* label=d.word(viewer_words::item_list);
    viewer_shop_cards::button_body(c,r.x,r.y,r.w);
    const int x=r.x+(r.w-16-viewer_shop_cards::advance(d,label))/2;
    // The source tab can be anchored to the wide field's edge, moving its
    // glyph within the original viewport. Its level top rim locates the cap.
    int cap=140;
    while(cap<243 && !(px(lower,cap,177)==0x652c0c && px(lower,cap,178)==0xffcf55))++cap;
    KeyPicture now;
    if(cap<243 && viewer_fitting_room::x_tab_at_bottom(lower)){
        now.read(lower,cap+1,177);
        if(kept)*kept=now;
    }else if(kept)now=*kept;
    if(now.ok)now.draw(c,x,r.y+1);
    else{
        viewer_clan::draw_badge(c,d,x,r.y+2,"X");
    }
    viewer_clan::label(c,d,x+16,r.y,label,0xe7a634,0xcf8e3c,0x382818);
}

// The same message box carries both the selected job's description and the
// game's command-specific Help. Keep the actual glyphs, punctuation and spaces.
inline bool message_ink(uint32_t v){return v==0xcfe7df || v==0x1c243c;}
struct Word {Rect source;int space;};
// The two native text windows have different anchors. Game state already
// owns the Unit Menu; these intact interior rows locate its rendered text.
inline Rect message_area(const uint32_t* lower,Rect help_box){
    constexpr int frame = 3;
    if (help_box.w) {
        return {help_box.x + frame, help_box.y + frame, help_box.w - 2 * frame + 1, help_box.h - 2 * frame + 1};
    }
    constexpr Rect interiors[]={{5,7,247,51},{3,19,250,51}};
    for(const Rect r:interiors){
        bool flat=true;
        for(int x=r.x;flat && x<r.x+r.w;x+=4)flat=px(lower,x,r.y)==0x247d86;
        if(flat && px(lower,r.x,r.y+r.h-1)==0x247d86)return r;
    }
    return {};
}
inline std::vector<Word> message_words(const uint32_t* lower,Rect help_box={}){
    constexpr int letter_rows = 12;
    std::vector<Word> words;
    const auto area=message_area(lower,help_box);
    if(!area.w)return words;
    const int end=area.x+area.w-2;
    for(int y=area.y+4;y+letter_rows<=area.y+area.h;y+=16){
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
// UNIT MENU (the heading, then the game's commands in columns of two rows: Change Equipment, Set Abilities | Change Jobs,
// Sort Units | Dismiss Unit) and below it the description / Help in up to five lines.
constexpr Rect menu_box{3,49,262,48},words_box{78,99,188,63};
constexpr int command_top=menu_box.y+20; // below the heading row with the pills
constexpr int command_rows=2,command_h=13,words_lines=5,words_width=180;
// What lies inside the rim of the words box. The first line of words begins on its first row.
constexpr int words_rim = 2;
constexpr Rect words_inside{words_box.x + words_rim, words_box.y + words_rim,
                            words_box.w - 2 * words_rim, words_box.h - 2 * words_rim};

// The original tutorial accepts a stylus tap inside its full text box. Map the
// description box onto that same interior (the words keep their order).
inline void map_help(Layout& hits,const State& page){
    if(!page.passive_help || !page.description_ready)return;
    constexpr int margin = 7;
    const Rect& on_ds = page.help_box;
    // Every place of ours answers, also where the game's box is lower than ours: half its size, doubled. Over that, as far as
    // the box goes, a click lands on the place it shows.
    hits.map({on_ds.x+margin,on_ds.y+margin,words_box.w/2,words_box.h/2},words_box.x,words_box.y,2);
    hits.map({on_ds.x+margin,on_ds.y+margin,std::min(on_ds.w-2*margin,words_box.w),std::min(on_ds.h-margin,words_box.h)},words_box.x,words_box.y);
}
// The game's words, its glyphs, punctuation and spaces, in lines of words_width; false when they need more lines.
inline bool place_words(const std::vector<Word>& words,std::vector<WordPosition>& result){
    result.clear();
    int row=0,used=0,over=0;
    for(const auto& word:words){
        int gap=used?word.space:0;
        // DS column 128 was missing from the old 16:9 picture (dev_wide_clip.hpp): the word or space that
        // holds it may use one column more, so every line breaks where it did.
        const int x=word.source.x,end=x+word.source.w,own=x<=128 && end>128;
        if(used+gap+word.source.w>words_width+over+(x-gap<=128 && end>128)){++row;used=gap=over=0;}
        if(row>=words_lines || word.source.w>words_width+own)return false;
        over+=x-gap<=128 && end>128;
        const int y = words_inside.y + 12 * row;
        Rect letters = word.source;
        // The dark edge below a "p" of the fifth line would lie on the rim.
        letters.h = std::min(letters.h, words_inside.y + words_inside.h - y);
        result.push_back({letters, words_box.x + 4 + used + gap, y});
        used+=gap+word.source.w;
    }
    return true;
}

// The command columns: each as wide as its longest name, the spare room shared out; ok=false when they cannot fit.
struct Cells {bool ok=false;int columns=0;std::array<int,3> x{},w{};};
inline Cells cells(const DrawData& d,const std::array<std::string,5>& names,int count){
    Cells c;
    c.columns=(count+command_rows-1)/command_rows;
    if(count<1 || c.columns>3)return c;
    int used=0;
    for(int k=0;k<c.columns;++k){
        int w=0;
        for(int r=0;r<command_rows;++r){
            const int i=k*command_rows+r;
            if(i<count)w=std::max(w,viewer_shop_cards::advance(d,names[static_cast<size_t>(i)]));
        }
        c.w[static_cast<size_t>(k)]=14+w+5;used+=c.w[static_cast<size_t>(k)];
    }
    const int room=menu_box.w-10-used;
    if(room<0)return c;
    int x=menu_box.x+5;
    for(int k=0;k<c.columns;++k){
        c.w[static_cast<size_t>(k)]+=room/c.columns;
        c.x[static_cast<size_t>(k)]=x;x+=c.w[static_cast<size_t>(k)];
    }
    c.ok=true;
    return c;
}
// Work exclusively from the active game's menu entries, including disabled commands. Touch strips span the wider cell
// and all land inside the same original 100-pixel-wide controller row.
inline void commands(Canvas& c,const DrawData& d,Layout& hits,const State& page,
                     const std::array<std::string,5>& names,const Cells& cell,bool input){
    for(int i=0;i<page.commands;++i){
        const int k=i/command_rows,x=cell.x[static_cast<size_t>(k)],w=cell.w[static_cast<size_t>(k)];
        const int y=command_top+command_h*(i%command_rows);
        if(i==page.row){
            viewer_clan::rounded(c,x,y,w,13,3,0x34dfbc);
            viewer_clan::rounded(c,x+3,y+3,8,8,4,0xff940e);
            viewer_clan::band(c,x+6,y+4,2,1,0xffe8a3);
        }else viewer_clan::rounded(c,x+4,y+4,5,5,1,0x103e52);
        text(c,d,x+14,y-1,names[static_cast<size_t>(i)],!page.enabled[i]?0x88a4a5:i==page.row?0xffe882:0xf2e8d7,
             i==page.row?0x5d491b:0x133047);
        if(input && page.enabled[i])
            for(int off=0;off<w;off+=68)hits.map({page.x+7,page.y+16+16*i,std::min(68,w-off),13},x+off,y);
    }
}

// The roster card's panels, around the formation (measured on the roster screen: units and plinths at canvas x 81-289,
// y 46-178, the crystal above the selected unit). The stats panel with the MVP monument lies over the left end of the
// formation (owner, Dec 22); its width follows its words (unit_page::stats_box).
constexpr Rect roster_header{3,2,261,viewer_jobs_cards::unit_page::header_h},
               roster_stats{3,25,viewer_jobs_cards::unit_page::stats_w,viewer_jobs_cards::unit_page::stats_h},
               roster_gear{292,7,91,94},roster_skills{270,134,113,78};
static_assert(roster_gear.y+viewer_jobs_cards::decor::ornament_dy>=0);
static_assert(roster_gear.y+roster_gear.h+viewer_fitting_room::equipment_slots*
              viewer_jobs_cards::unit_page::GearWrap::step+2<roster_skills.y);
// Taps on the formation reach the same point of the game's screen; the panels and the HUD are not tap targets.
// Beside the stats panel they start after its shadow, below it at the field's own edge. side: the formation stands so many
// columns further right than in the game's own picture (scene_room).
inline void map_roster(Layout& hits,int stride,Rect panel,int side=0){
    const int dx=(stride-256)/2+viewer_jobs::roster_x+side,dy=viewer_jobs::roster_y;
    constexpr int left=43,wide_bottom=134,bottom=164; // right end 292 beside EQUIPMENT, 268 beside ABILITIES
    const int x=std::max(left,panel.x+panel.w+1),y=std::clamp(panel.y+panel.h+2,wide_bottom,bottom);
    const int top_x=std::max(154,x);
    const Rect taps[]={{top_x,48,292-top_x,31},{x,79,292-x,wide_bottom-79},{x,wide_bottom,268-x,y-wide_bottom},
                       {left,y,268-left,bottom-y},{169,bottom,99,10}};
    for(const Rect r:taps)if(r.h>0)hits.map({r.x-dx,r.y-dy,r.w,r.h},r.x,r.y);
}
// Manual Sort (owner, Dec 22): the roster's page with Back as its only button. Buttons and units answer once the game has
// its (B) tab at the top right. The DS's upper screen shows the unit in the hand all the time, on empty places too.
constexpr Pills manual_pills(Language l){return {{0,0,0,0},{0,0,0,0},roster_pills_of(l).back};}
inline bool b_tab_at_top(const uint32_t* lower){return (px(lower,231,5)&0xffffffu)==0xe7a634;}
// The place of the unit in the hand, from the game's own list of the units on the benches (six places each; the list's
// order is not theirs): found only if the list names this unit and its coordinates are that place's. -1: not known.
inline int hand_place(const viewer_shop::Ram& r,uint32_t unit_record){
    if(!r.p || !unit_record)return -1;
    const auto party=r.u32(0x02130fc8+3*4);
    if(party%4 || !r.ok(party,0x80) || r.u32(party)!=0x02132fc0)return -1;
    const auto list=r.u32(party+0x7c);
    for(uint32_t i=1;i<=24+1;++i){ // the first of them stands there twice
        if(list%4 || !r.ok(list,4*i+4))return -1;
        const auto hand=r.u32(list+4*i);
        if(!hand || hand%4 || !r.ok(hand,0x70))return -1; // the end of the list
        if(r.u32(hand)!=unit_record)continue;
        const int slot=r.u8(hand+0x6e),bench=r.u8(hand+0x6f)/2-1;
        if(slot>=6 || bench<0 || bench>=4 || r.u8(hand+0x6f)%2 ||
           r.u16(hand+0x24)!=480-32*bench+16*slot || r.u16(hand+0x26)!=272+16*bench+8*slot)return -1;
        return 6*bench+slot;
    }
    return -1;
}
// The first two places of the fourth bench lie behind the stats panel (measured: the first one's tile starts at column 84,
// its crystal and unit within it). While the hand is there the formation stands further right, clear of panel and shadow.
constexpr int hidden_place=18,hidden_left=84;
constexpr bool behind_stats(int place){return place==hidden_place || place==hidden_place+1;}
inline Rect stats_panel(const DrawData& d){
    namespace up=viewer_jobs_cards::unit_page;
    return up::stats_box(d,up::stat_words(d),roster_stats.x,roster_stats.y);
}
constexpr int side_for(Rect panel){return panel.x+panel.w+2-hidden_left;}
// settled waits for the game's (X) tab, which Manual Sort does not have. recruit: a unit that asks to join, with no buttons
// and no other unit to choose.
enum class Roster{settled,fading,manual,recruit};
inline void select_pill(Canvas& c,const DrawData& d,int x,int y,int w){
    viewer_shop_cards::button_body(c,x,y,w);
    viewer_clan::draw_badge(c,d,x+5,y+2,"A");
    viewer_clan::label(c,d,x+20,y,d.word(viewer_words::select),0xe7a634,0xcf8e3c,0x382818);
}
inline void pills(Canvas& c,const DrawData& d,const uint32_t* lower,const Pills& p,KeyPicture* kept=nullptr){
    select_pill(c,d,p.select.x,p.select.y,p.select.w);
    items_legend(c,d,lower,p.items,kept);
    viewer_jobs_cards::back_pill(c,d,p.back);
}
// Item List does nothing while a window of the game lies on the Unit Menu page: its pill fades out as that window opens
// and then A Select moves along into its place; both come back the same way. shown: full = the menu itself, 0 = under a
// window.
constexpr Pills layer_pills(Language l){
    const Pills p=menu_pills_of(l);
    return {{p.items.x+p.items.w-p.select.w,51,p.select.w,16},{0,0,0,0},p.back};
}
constexpr int half_shown=viewer_prompt::full/2;
constexpr int select_way(int shown){return std::clamp(shown,0,half_shown);}          // 0 in Item List's place
constexpr int items_level(int shown){return std::clamp(shown-half_shown,0,half_shown);} // 0 gone
constexpr int select_x(Language l,int shown){
    const int from=layer_pills(l).select.x;
    return from-(from-menu_pills_of(l).select.x)*select_way(shown)/half_shown;
}
inline void pills_under(Canvas& c,const DrawData& d,const uint32_t* lower,int shown,KeyPicture* kept=nullptr){
    const Pills menu=menu_pills_of(d.language()),layer=layer_pills(d.language());
    if(shown>=viewer_prompt::full){pills(c,d,lower,menu,kept);return;}
    if(const int level=items_level(shown)){
        const Rect r=menu.items;
        Canvas with=c;
        items_legend(with,d,lower,r,kept);
        for(int y=r.y;y<r.y+r.h+2;++y)for(int x=r.x;x<r.x+r.w+2;++x){
            auto& to=c[static_cast<size_t>(y*viewer_clan::width+x)];
            const uint32_t from=with[static_cast<size_t>(y*viewer_clan::width+x)];
            uint32_t v=0;
            for(int s=0;s<24;s+=8){
                const int a=static_cast<int>((to>>s)&255u),b=static_cast<int>((from>>s)&255u);
                v|=static_cast<uint32_t>(a+(b-a)*level/half_shown)<<s;
            }
            to=v;
        }
    }
    select_pill(c,d,select_x(d.language(),shown),layer.select.y,layer.select.w);
    viewer_jobs_cards::back_pill(c,d,layer.back);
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
                        const uint32_t* wide,int stride,const viewer_monument::Layouts& monument,
                        dev_game_language::Language language,Roster state=Roster::settled,KeyPicture* kept=nullptr,int side=0){
    namespace up=viewer_jobs_cards::unit_page;
    hits.pieces.clear();
    if(!upper || !lower || !wide || stride<256+64 || !assets.font.ok() || !assets.page_art.ok() || !t.unit.ok ||
       (state==Roster::settled && !viewer_fitting_room::x_tab_at_bottom(lower)))return false;
    const DrawData d{&assets};
    const auto s=viewer_jobs_cards::accept::from_tracker(t,upper);
    const auto words=up::stat_words(d);
    const Rect panel=stats_panel(d);
    if(!up::header_fits(d,s,up::header_meter_end))return false;
    const auto wrap=up::wrap_names(d,s,roster_gear);
    viewer_jobs::roster_scene(c,wide,stride);
    if (state != Roster::recruit && (state != Roster::manual || b_tab_at_top(lower))) {
        map_roster(hits, stride, panel, side);
    }
    up::header(c,d,s,upper,roster_header);
    up::stats(c,d,s,words,panel);
    viewer_monument::draw(c,assets,monument,t.unit.mvp,language,panel.x+panel.w-viewer_monument::from_right,panel.y+viewer_monument::from_top);
    up::gear(c,d,s,upper,icons,roster_gear,1,true,&wrap);
    up::skills(c,d,s,roster_skills,1,true,up::row_h,true);
    if (state == Roster::manual) {
        viewer_jobs_cards::back_pill(c, d, manual_pills(d.language()).back);
    } else if (!t.unit.is_recruit) {
        pills(c, d, lower, roster_pills_of(d.language()), kept);
    }
    return true;
}
// The first `count` names of one of the game's lists, from its own encoded texts.
template<size_t N>inline bool list_names(const viewer_shop::Ram& mem,const Tracker& t,const std::array<uint32_t,N>& label,
                                         int count,std::array<std::string,N>& names){
    if(count<1 || count>static_cast<int>(N) || !t.text.charset)return false;
    for(size_t i=0;i<static_cast<size_t>(count);++i){
        const auto ptr=label[i];
        if(!mem.ok(ptr,1))return false;
        const size_t cap=std::min<size_t>(64,viewer_shop::ram_base+viewer_shop::ram_size-ptr);
        const auto* bytes=mem.at(ptr);
        const auto* end=std::find(bytes,bytes+cap,uint8_t{0});
        if(end==bytes || end==bytes+cap)return false;
        char text[64]{};
        viewer_law::decode(mem,t.text.charset,bytes,static_cast<size_t>(end-bytes),text,sizeof(text));
        if(!text[0])return false;
        names[i]=text;
    }
    return true;
}
// The description as last drawn whole. The DS closes its description before it opens a window of its own and
// opens it again after the command list is back; the page keeps the words until the game's are there.
struct Description {
    static constexpr Rect inside = words_inside; // all rows: the first and the last hold parts of letters
    std::vector<uint32_t> pixels;
    bool ok()const{return !pixels.empty();}
    void keep(const Canvas& c){
        pixels.clear();
        for(int y=inside.y;y<inside.y+inside.h;++y)
            pixels.insert(pixels.end(),c.begin()+y*viewer_clan::width+inside.x,c.begin()+y*viewer_clan::width+inside.x+inside.w);
    }
    void put(Canvas& c)const{
        for(int y=0;y<inside.h;++y)
            std::copy_n(pixels.begin()+y*inside.w,inside.w,c.begin()+(inside.y+y)*viewer_clan::width+inside.x);
    }
};
// The Unit Menu's panel while Sort Units is at work: its words slide out, the list or its question takes their place
// (content), and it is `grown` rows taller. What slides is cut at the panel's rim.
struct Panel {
    int grown=0,slide=0;       // slide: how far its words still stand to the right, panel_travel = out of sight
    bool menu=true;            // the Unit Menu's own words
    std::function<void(Canvas&)> content;
};
constexpr int panel_travel=menu_box.w;
inline void slide_words(Canvas& c,const Canvas& words,Rect box,int slide,int heading_end){
    const int right=box.x+box.w-3;
    std::vector<uint32_t> bare(static_cast<size_t>(box.w));
    for(int y=box.y+3;y<box.y+box.h-2;++y){
        uint32_t* row=c.data()+y*viewer_clan::width;
        std::copy_n(row+box.x,box.w,bare.begin());
        const int end=y<box.y+18?std::min(right,heading_end):right;
        for(int x=box.x+3+std::max(slide,0);x<end;++x){
            const uint32_t v=words[static_cast<size_t>(y*viewer_clan::width+x-slide)];
            if(v!=bare[static_cast<size_t>(x-slide-box.x)])row[x]=v;
        }
    }
}
// away: the words to show while the game's description is not there; words_size: how far open its box is (and Item List).
inline bool draw(Canvas& c,Layout& hits,const Tracker& t,const viewer_law::Assets& assets,
                 const viewer_shop::IconMemory& icons,const uint32_t* upper,const uint32_t* lower,
                 const uint32_t* wide,int stride,const State& page,const uint8_t* ram,bool input,KeyPicture* kept=nullptr,
                 const Description* away=nullptr,int words_size=viewer_prompt::full,const Panel& panel={}){
    hits.pieces.clear();
    if((!page.visible && !away) || !upper || !lower || !ram || !wide || stride<256 ||
       !assets.font.ok() || !assets.page_art.ok() || !t.unit.ok || !t.text.charset)return false;
    viewer_shop::Ram mem{ram};
    std::array<std::string,5> names;
    if(!list_names(mem,t,page.label,page.commands,names))return false;
    const bool words_open=words_size==viewer_prompt::full;
    const auto words=page.description_ready && words_open?message_words(lower,page.passive_help?page.help_box:Rect{}):std::vector<Word>{};
    if(page.description_ready && words_open && words.empty() && !page.changing_unit)return false;
    std::vector<WordPosition> positions;
    if(!place_words(words,positions))return false;
    const DrawData d{&assets};
    const Cells cell=cells(d,names,page.commands);
    const auto s=viewer_jobs_cards::accept::from_tracker(t,upper);
    if(!cell.ok || !viewer_jobs_cards::accept::fits_all(d,s,upper))return false;

    viewer_jobs::roster_scene(c,wide,stride);
    viewer_jobs_cards::accept::panels(c,d,s,upper,icons);
    moving_layer(c,words_box,words_size,0x172535,0x7bb4b2,0x124d61);
    if(!page.description_ready && away && away->ok() && words_open)away->put(c);
    map_help(hits,page);
    for(const auto& word:positions)viewer_shop_cards::ink(lower,c,word.source,word.x,word.y,message_ink);
    const Rect at{menu_box.x,menu_box.y,menu_box.w,menu_box.h+panel.grown};
    box(c,at.x,at.y,at.w,at.h,0x172535,0x7bb4b2,0x217281);
    viewer_clan::band(c,at.x+5,at.y+5,at.w-10,13,0x145568);
    if(panel.menu || panel.content){
        Canvas words_on=c;
        if(panel.menu){
            text(words_on,d,at.x+9,at.y+4,d.word(viewer_words::unit_menu),0x92f1dd,0x123b52);
            commands(words_on,d,hits,page,names,cell,input);
        }else panel.content(words_on);
        if(panel.slide || !panel.menu)slide_words(c,words_on,at,panel.slide,select_x(d.language(),words_size)-2);
        else c.swap(words_on);
    }
    if (!t.unit.is_recruit) { // the DS shows no button there either
        pills_under(c, d, lower, words_size, kept);
    }
    return true;
}
}
