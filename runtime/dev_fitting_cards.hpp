#pragma once

#include "dev_fitting_purchase.hpp"
#include "dev_fitting_slots.hpp"
#include "dev_input.h"
#include "dev_item_ability_panel.hpp"
#include "dev_item_cards.hpp"
#include "dev_item_description.hpp"
#include "dev_item_text_wait.hpp"
#include "dev_list_with_jobs.hpp"
#include "dev_money_line.hpp"
#include "dev_page_dissolve.hpp"
#include "dev_page_under_message.hpp"
#include "dev_picture_limits.hpp"
#include "dev_shop_cards.hpp"
#include "dev_text_flow.hpp"
#include "dev_window_fitting.hpp"
#include <cctype>
#include <unordered_map>

// The shop's Fitting Room has a dedicated owner flag. Several unrelated menus
// share the same unit tracker, so the caller also checks that owner explicitly.
namespace viewer_fitting_cards {
// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The room's 3D-drawn panels, text and sprites right
// of the screen centre arrive one column further right than in the old picture these cards were first
// measured on (TOTAL bar edge 239 -> 240, slot names 158 -> 159); everything left of the centre stays.
// A copy that spans the centre now shows the DS columns the old picture had squeezed out.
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
    word(c,d,19,y,d.word(viewer_words::fitting_room),false);
    std::string name=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
    const std::string level=std::string(d.word(viewer_words::level))+" "+std::to_string(t.unit.level);
    const int level_right=302,level_left=level_right-viewer_shop_cards::advance(d,level);
    const int pair_width=viewer_shop_cards::advance(d,name)+7+viewer_shop_cards::advance(d,t.job_name);
    const int start=std::clamp(level_left-pair_width-5,19+viewer_shop_cards::advance(d,d.word(viewer_words::fitting_room))+5,106);
    word(c,d,start,y,name,false);
    word(c,d,start+viewer_shop_cards::advance(d,name)+7,y,t.job_name,false);
    right(c,d,level_right,y,level,false);
    right(c,d,364,y,std::string(d.word(viewer_words::exp))+" "+std::to_string(t.unit.exp),false);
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
        picture_limits::set_page_pixel(c,edge-121+x,y+3+j,ink);
    }
}
inline void stats(Canvas& c,const DrawData& d,const Tracker& t,int x,int y,int dy,int edge,bool changes,
                  const uint32_t* upper=nullptr,const viewer_shop::Item* equipped=nullptr){
    for(int i=0;i<viewer_shop::stat_count;i++){
        auto stat=viewer_fitting_room::page_stats[i];
        word(c,d,x,y+i*dy,viewer_shop_cards::stat_word(d,stat));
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
using viewer_money::Money;
// limit: the first column of the buttons. Beside the list the DS shows only TOTAL, so there the party's money goes when
// the row is too short for both; the page with the slots has room for every sum.
inline void draw_money(Canvas& canvas, const DrawData& draw, Money money, int y, int limit) {
    constexpr int first_x = 17;
    constexpr int tight_first_x = 11;
    constexpr int before_buttons = 3;
    if (money.has_total() && !viewer_money::has_room_for_both(draw, money, limit - before_buttons - tight_first_x)) {
        money.party = {};
    }
    const auto line = viewer_money::line_that_fits(draw, money, true, limit - before_buttons - first_x);
    viewer_money::draw_line(canvas, draw, money, line, line.is_tight ? tight_first_x : first_x, y);
}
inline bool slots(const uint32_t* l){
    // Panel edge at its DS columns 131/132 (130/131 in the 16:9 picture before the
    // centre-column fix); the interior samples are clear of the edge.
    return px(l,131,81)==0x0c0c24 && px(l,132,81)==0x34beff &&
           px(l,133,28)==0x3c6dd7 && px(l,235,10)==0x3c6dd7 &&
           !viewer_fitting_slots::is_letter(px(l,252,97)); // in the row of the last slot: the cursor's bar may lie there
}
inline bool item_sheet(const uint32_t* upper){
    return px(upper,220,46)==0x000830 && px(upper,132,137)==0x69bafb && px(upper,135,137)==0x41389a;
}
// The inventory chooser and roster have identical blue header colours. These
// are the two stationary panel rims on the roster, plus its settled Back pill.
inline bool roster_ready(const uint32_t* upper,const uint32_t* lower){
    return px(upper,220,6)==0x000830 && px(upper,135,46)==0x69bafb &&
           px(upper,220,94)==0x000830 && px(upper,220,95)==0x38f3fb &&
           px(lower,250,0)==0x652c0c && px(lower,250,1)==0xffcf55 &&
           px(lower,230,8)==0;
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
    const auto u=px(upper,135,46),l=px(lower,250,1);
    for(int n=1;n<=16;++n){
        if(u==native_fade(0x69bafb,n) && px(upper,220,6)==native_fade(0x000830,n) &&
           px(upper,220,94)==native_fade(0x000830,n) && px(upper,220,95)==native_fade(0x38f3fb,n))light.upper=n;
        if(l==native_fade(0xffcf55,n) && px(lower,250,0)==native_fade(0x652c0c,n) &&
           px(lower,230,8)==0)light.lower=n;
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
// The French list stands two rows lower than the English and the Spanish one. Told by the small square before an item: its
// first row is 25+16*i, or two more. The row under the cursor has the cursor there instead and tells nothing.
inline int slot_drop(const uint32_t* l){
    constexpr uint32_t blue=0x3c6dd7;
    for(int i=0;i<5;++i)for(const int drop:{0,2})
        if(px(l,138,25+16*i+drop)!=blue && px(l,138,24+16*i+drop)==blue)return drop;
    return 0;
}
inline int slot_cursor(const uint32_t* l){
    const int drop=slot_drop(l);
    for(int i=0;i<6;i++){
        const int y=17+16*i+drop;
        for(int j=0;j<17;j++)for(int x=132;x<145;x++){
            auto p=px(l,x,y+j);if(p==0xffcf55 || p==0xffdb71)return i;
        }
    }
    return -1;
}
inline void stat_item(Canvas& c,const DrawData& d,const Tracker& t,int& y){
    std::string line;
    for(auto s:viewer_fitting_room::page_stats){
        int value=t.shown.stat[s];if(!value)continue;
        std::string entry=std::string(viewer_shop_cards::stat_word(d,s))+" +"+std::to_string(value);
        if(!line.empty() && viewer_shop_cards::advance(d,line+"   "+entry)>163){
            word(c,d,190,y,line);y+=13;line.clear();
        }
        line+=(line.empty()?"":"   ")+entry;
    }
    if(!line.empty()){word(c,d,190,y,line);y+=13;}
}
// The upper sheet with the item's abilities is still on its way: their icons and AP gauges come from it.
inline bool item_sheet_coming(const uint32_t* upper,const uint32_t* lower,const Tracker& t){
    return t.shown.ok && t.shown.ability_count && !item_sheet(upper) &&
           viewer_fitting_slots::has_item(t.unit,slot_cursor(lower));
}
template<class F>inline int wrapped_lines(const DrawData& d,const std::string& value,int w,int limit,F line){
    size_t start=0;
    int count=0;
    while(start<value.size() && count<limit){
        size_t pos=start,space=start;
        int used=0;
        while(pos<value.size()){
            char ch=value[pos];int glyph=d.assets->font.index(viewer_law::codepoint(ch));
            const int dx=viewer_law::is_icon(ch)?viewer_shop_cards::icon_advance:d.assets->font.advance(glyph);if(used+dx>w)break;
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
// The end of the last sentence of `text` that is over before `end`; 0: none is. A quotation mark may follow its full stop.
inline size_t sentence_end_before(const std::string& text, size_t end) {
    const auto is_space_or_end = [&](size_t i) { return i >= text.size() || text[i] == ' '; };
    for (size_t i = end; i-- > 0;) {
        if (text[i] != '.' && text[i] != '!' && text[i] != '?') {
            continue;
        }
        if (is_space_or_end(i + 1)) {
            return i + 1;
        }
        const bool is_letter_next = std::isalnum(static_cast<unsigned char>(text[i + 1])) != 0;
        if (!is_letter_next && i + 2 <= end && is_space_or_end(i + 2)) {
            return i + 2;
        }
    }
    return 0;
}
// The sentences of `text` that have room as a whole in `most_lines` lines of `text_width`.
inline std::string whole_sentences(const DrawData& draw, std::string text, int text_width, int most_lines) {
    const auto line_count = [&] {
        return wrapped_lines(draw, text, text_width, most_lines + 1, [](int, size_t, size_t) {});
    };
    while (!text.empty() && line_count() > most_lines) {
        text.resize(sentence_end_before(text, text.size() - 1));
    }
    return text;
}
// The game draws an AP gauge (frame and fill) on rows 14..16 under an ability it is teaching this job;
// otherwise those rows are the sheet's plain teal (measured on Luso's Bronze Shield, frame 4410).
inline bool ap_gauge(const uint32_t* upper,int sy){
    int ink=0;
    for(int y=sy+14;y<sy+17;++y)for(int x=150;x<220;++x){const uint32_t v=px(upper,x,y);ink+=v!=0x08b2b2 && v!=0x30c39a;}
    return ink>=40;
}
// The unit has mastered the ability: "* MASTER" stands under the name, in the place of the gauge but ten rows high.
inline bool has_master_mark(const uint32_t* upper, int name_y) {
    constexpr uint32_t gold = 0xfbaa28; // no gauge has it
    constexpr int fewest_pixels = 20;
    int count = 0;
    for (int y = name_y + 14; y < name_y + 24; ++y) {
        for (int x = 150; x < 220; ++x) {
            count += px(upper, x, y) == gold;
        }
    }
    return count >= fewest_pixels;
}
// The item's abilities on the page with the slots: where each stands, and what stands under its name. Below a name the
// mark of a master is as far away as on the DS, which takes more room than the gauge.
class AbilityRows {
public:
    enum class Below { nothing, gauge, mark };

    AbilityRows(const uint32_t* upper, int ability_count) : count(ability_count) {
        for (int i = 0; i < count && item_sheet(upper); ++i) {
            if (has_master_mark(upper, ds_name_y(i))) {
                below[static_cast<size_t>(i)] = Below::mark;
            } else if (ap_gauge(upper, ds_name_y(i))) {
                below[static_cast<size_t>(i)] = Below::gauge;
            }
        }
    }
    static int ds_name_y(int ability) { return 89 + 32 * ability; }
    Below below_name(int ability) const { return below[static_cast<size_t>(ability)]; }

    // The heading "ABILITIES" can begin at `y` or farther down. Below many values and an effect, an ability with
    // nothing under its name does not get the empty rows.
    void fit_below(int y) { is_tight = has_mark() && y + rows_needed() > end_y; }
    // Where the heading has to stand at the latest.
    int last_heading_y() const { return has_mark() ? end_y - rows_needed() : 176 - 21 * count; }
    int step(int ability) const {
        switch (below_name(ability)) {
        case Below::mark: return mark_y + 11;
        case Below::gauge: return usual_step;
        default: return is_tight ? name_rows : usual_step;
        }
    }
    static constexpr int mark_y = 13, gauge_y = 12; // from the picture before the name
    static constexpr int name_rows = 15;

private:
    static constexpr int heading_rows = 14, usual_step = 20;
    static constexpr int end_y = 183; // the buttons begin at 184

    bool has_mark() const { return std::count(below.begin(), below.end(), Below::mark) > 0; }
    int rows_needed() const {
        int rows = heading_rows;
        for (int i = 0; i < count; ++i) {
            rows += step(i);
        }
        const bool ends_with_mark = below_name(count - 1) == Below::mark;
        return ends_with_mark ? rows - 1 : rows; // the last row of its step is empty
    }

    int count;
    bool is_tight = false;
    std::array<Below, 3> below{};
};
inline void slot_page(Canvas& c,Layout& h,const DrawData& d,const Tracker& t,
                      const uint32_t* lower,const uint32_t* upper,const std::string& description){
    metadata(c,d,t);
    panel(c,12,48,166,130);word(c,d,18,50,d.word(viewer_words::equipment),false);
    const int selected=slot_cursor(lower),drop=slot_drop(lower);
    if(selected>=0)viewer_clan::rounded(c,18,67+16*selected,154,16,3,0xcd7446);
    for(int i=0;i<6;i++){
        const int y=68+16*i;
        if(i==selected){
            viewer_shop_cards::ink(lower,c,{134,18+16*i+drop,10,14},17,y,viewer_item_cards::pointer);
        }
        if(i<5){
            const bool full=viewer_fitting_slots::has_item(t.unit,i);
            if(full){
                viewer_shop_cards::ink(lower,c,{144,19+16*i+drop,16,16},27,y-1,[&](uint32_t v){return viewer_shop_cards::palette_pixel(*d.assets,v);});
                // One row higher the tails of the name above end.
                viewer_shop_cards::ink(lower, c, {159, 19 + 16 * i + drop, 96, 16}, 47, y, viewer_fitting_slots::is_letter);
            }else viewer_clan::rounded(c,31,y+2,9,9,4,0x794b35);
        } else if (viewer_fitting_slots::is_original_row_dark(lower, drop)) {
            constexpr uint32_t outline = viewer_fitting_slots::dark_letter_outline;
            viewer_clan::label(c, d, 27, y - 1, d.word(viewer_words::original), outline, outline,
                               viewer_fitting_slots::dark_letter);
        } else {
            word(c, d, 27, y - 1, d.word(viewer_words::original), false);
        }
        h.map({135,17+i*16+drop,121,15},18,y);
    }
    const bool shown=viewer_fitting_slots::has_item(t.unit,selected) && t.shown.ok;
    if(shown){
        word(c,d,188,48,t.shown.name);rule(c,188,64,178);
        int y=66;stat_item(c,d,t,y);
        if(t.shown_effect_line[0])y=wrap(c,d,t.shown_effect_line.data(),188,y,177,130);
        AbilityRows rows(upper,t.shown.ability_count);
        rows.fit_below(y);
        if(t.shown.ability_count){
            // Abilities need room for their AP and job in this view. The
            // original full item description is always available in Y Help.
            const int end=rows.last_heading_y();
            y=wrap(c,d,whole_sentences(d,description,177,std::max(0,(end-y)/13)),188,y,177,end);
        }else y=wrap(c,d,whole_sentences(d,description,177,std::max(0,(147-y)/13)),188,y,177,147);
        if(t.shown.ability_count){
            word(c,d,189,y,d.word(viewer_words::abilities));y+=14;
            for(int i=0;i<t.shown.ability_count && y+AbilityRows::name_rows<184;i++){
                const int sy=AbilityRows::ds_name_y(i);
                if(item_sheet(upper))viewer_shop_cards::ink(upper,c,{137,sy,16,14},188,y,
                    [](uint32_t v){return v!=0x08b2b2 && v!=0x2092aa && v!=0x30c39a;});
                word(c,d,204,y-1,t.shown.ability_name[i].data());
                const int both=viewer_shop_cards::advance(d,t.shown.ability_name[i].data())+
                               viewer_shop_cards::advance(d,t.shown.job_name[i].data())+4;
                right(c,d,369,both<=165?y-1:y+9,t.shown.job_name[i].data());
                // For a job that the unit is not learning, the DS has the job's badge there instead.
                using Below=AbilityRows::Below;
                const auto is_ink=[](uint32_t v){return v!=0x08b2b2 && v!=0x30c39a;};
                if(rows.below_name(i)==Below::mark)
                    viewer_shop_cards::ink(upper,c,{144,sy+14,85,10},200,y+AbilityRows::mark_y,is_ink);
                if(rows.below_name(i)==Below::gauge)
                    viewer_shop_cards::ink(upper,c,{144,sy+13,85,8},200,y+AbilityRows::gauge_y,is_ink);
                y+=rows.step(i);
            }
        }else word(c,d,189,y,viewer_shop_cards::teaches_none(d,false));
    }
    if(!shown || t.shown.ability_count==0){
        word(c,d,188,159,std::string(d.word(viewer_words::hp))+" "+health(t.unit.hp,t.unit.max_hp));
        word(c,d,281,159,std::string(d.word(viewer_words::mp))+" "+health(t.unit.mp,t.unit.max_mp));
    }
}
inline void page_sprite(Canvas& c,const viewer_shop::PageArt& art,const viewer_shop::PageSprite& s,int x,int y){
    if(c.size()<static_cast<size_t>(width)*height)return;
    for(int j=0;j<s.h;j++)for(int i=0;i<s.w;i++){
        if(x+i<0 || x+i>=width || y+j<0 || y+j>=height)continue;
        const int index=art.at(s.tile,s.w,i,j);
        if(index)picture_limits::set_page_pixel(c,x+i,y+j,art.rgb[s.pal*16+index]);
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
            // Behind the B pill (from DS column 223) is a regular, 64-pixel-wide repeat of the floor.
            c[(roster_scene_y+j)*width+roster_scene_x+i]=px(lower,sx>=223 && sy<20?sx-192:sx,sy);
        }
        if(hits){
            // Painted floor replacing the native Back pill is decorative.
            const int touch_end=j<20?std::min(end,223-scene.x):end;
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
    word(c,d,15,173,std::string(d.word(viewer_words::hp))+" "+health(t.unit.hp,t.unit.max_hp));
    word(c,d,88,173,std::string(d.word(viewer_words::mp))+" "+health(t.unit.mp,t.unit.max_mp));
    viewer_shop_cards::ink(upper,c,{98,176,26,8},139,178,[&](uint32_t v){return v!=px(upper,94,175);});
    stats(c,d,t,176,34,13,253,false,upper);
    word(c,d,263,34,d.word(viewer_words::equipment));rule(c,263,49,104);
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
            if(v==0xcbe3db || v==0x182038)picture_limits::set_page_pixel(c,277+x,y+j,v==0xcbe3db?0x492923:0xe8cc90);
        }

    }
    constexpr int ability_x=175;
    word(c,d,ability_x,141,d.word(viewer_words::abilities));rule(c,ability_x,156,368-ability_x);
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
// The first column of a native button's round key at row y, from column `from` on; -1: none there.
inline int button_key(const uint32_t* lower,int from,int to,int y){
    for(int x=from;x<=to && x+16<256;++x){
        const uint32_t face=px(lower,x+2,y+5);
        if(px(lower,x,y+5)==0 && px(lower,x+11,y+5)==0 && px(lower,x+5,y)==0 && face &&
           px(lower,x+9,y+5)==face && px(lower,x+6,y+1)==face)return x;
    }
    return -1;
}
// A native button's picture: from its round key to its word's last letter. `english`: the fixed place the English page
// is copied from. Other words begin elsewhere and have other lengths.
inline Rect button_picture(const uint32_t* lower,Rect english,bool measure){
    if(!measure)return english;
    const int x=button_key(lower,english.x,english.x+40,english.y);
    if(x<0)return english;
    const int w=viewer_shop_cards::word_width(lower,x+12,english.y,english.h,[](uint32_t v){return fit_letters(v) || dim_letters(v);});
    return w>3?Rect{x,english.y,12+w,english.h}:english;
}
// The two buttons over the unit's items slide in from the right, on entry and after the help text. The upper one's key
// comes to rest at column 157 in English and 167 in French and Spanish (recorded Dec 22).
inline bool slot_buttons_sliding(const uint32_t* lower,bool english){
    const int rest=english?157:167;
    return button_key(lower,rest,239,129)>rest;
}
// The original Y Help badge slides in independently of the blue Item Info
// page. Resolve its live coordinates only once the full native label fits.
inline bool info_help(const uint32_t* lower,Canvas& c,Layout& hits,Rect* place=nullptr){
    for(int sx=150;sx+36<=256;++sx){
        if(px(lower,sx+5,178)!=0xaeae96 || px(lower,sx+6,178)!=0xffffef ||
           px(lower,sx+7,178)!=0xffffef || px(lower,sx+8,178)!=0xaeae96 ||
           px(lower,sx+4,177)!=0 || px(lower,sx+2,182)!=0xffffef ||
           px(lower,sx+10,181)!=0xffffef)continue;
        if(place){ // French and Spanish: the button is as long as its word
            const int word_w=viewer_shop_cards::word_width(lower,sx+13,177,13,fit_letters),w=std::max(65,word_w+27);
            if(sx+13+word_w>=255)return false;
            *place={369-w,184,w,16};
            viewer_shop_cards::button_body(c,place->x,184,w);
            viewer_shop_cards::ink(lower,c,{sx,177,13,13},place->x+7,185,[](uint32_t v){
                return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96;
            });
            viewer_shop_cards::ink(lower,c,{sx+13,177,word_w,13},place->x+20,185,fit_letters);
            viewer_item_cards::Painter{c,hits,nullptr}.map({sx,177,13+word_w,13},place->x,184,w,16);
            return true;
        }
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
        scrollable=px(l,237+i,37+j)==0xf7961c;
    if(!scrollable)return;
    // The arrows keep their original pixel sizes; compress only the track.
    constexpr int cap=8;
    for(int j=0;j<dest_h;++j){
        if(arrows_only && j>=cap && j<dest_h-cap)continue;
        const int sy=37+(j<cap?j:j>=dest_h-cap?native_h-dest_h+j:cap+(j-cap)*(native_h-2*cap)/(dest_h-2*cap));
        viewer_shop_cards::ink(l,c,{237,sy,14,1},x,y+j,colored);
        h.map({237,sy,14,1},x,y+j);
    }
}
inline int total_top(const uint32_t* lower){
    for(int y=90;y<156;++y)
        if(px(lower,240,y)==0xc75d24 && viewer_shop_cards::currency_at(lower,y+2,y+7))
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
    return total>=0 && px(lower,60,24)!=0x4d1c1c && px(lower,60,25)==0x4d1c1c && px(lower,201,25)==0x4d1c1c &&
           px(lower,4,total+6)==0x24241c && px(lower,4,total+8)==0x000000 && px(lower,4,total+9)==0x965134;
}
// The description of the chosen item, as the DS shows it under the list, in lines of another width.
constexpr int description_step = 13;
inline std::vector<viewer_text_flow::Piece> description_pieces(const uint32_t* list, int total_y, int text_width,
                                                               bool has_effect_line) {
    constexpr int panel_end_y = 178;
    std::vector<Rect> lines;
    for (int y = total_y + 28; y + description_step <= panel_end_y; y += description_step) {
        lines.push_back({4, y, 246, description_step});
    }
    const int text_line = viewer_text_flow::first_text_line(has_effect_line) - 1; // the item's kind is not in `lines`
    constexpr int most_lines = 4; // more leave no room for the purchase window above them
    return viewer_text_flow::flow_within(list, lines, text_width, text_line, most_lines, fit_letters);
}
inline void stock_labels(const uint32_t* lower, Canvas& canvas, const DrawData& draw) {
    constexpr int top = viewer_fitting_purchase::heading_top;
    viewer_clan::band(canvas, 16, top, 204, 10, 0x75412f);
    if (draw.language() != dev_game_language::Language::english) {
        viewer_shop_cards::stock_words(lower, canvas, 26, top, 168, 187, 214);
        return;
    }
    const auto is_label = [](uint32_t pixel) { return pixel == 0xc78665; };
    viewer_shop_cards::ink(lower, canvas, {15, 25, 25, 10}, 26, top, is_label);
    viewer_shop_cards::ink(lower, canvas, {146, 25, 26, 10}, 121, top, is_label);
    viewer_shop_cards::ink(lower, canvas, {174, 25, 40, 10}, 148, top, is_label);
    viewer_shop_cards::ink(lower, canvas, {216, 25, 24, 10}, 190, top, is_label);
}
// The panel of the list, and in it the line with the item worn. A capital with an accent is 15 rows high with its tail
// and its outline: just the room between the panel's border and the band with the headings.
constexpr Rect list_panel{12, 46, 213, 132};
constexpr int item_worn_y = 48;
// covered_list: the lower screen from before the purchase window lay over the list; null while that window is closed.
inline void compare_page(Canvas& c,Layout& h,const DrawData& d,const Tracker& t,bool ready,int slot,
                         const uint32_t* upper,const uint32_t* lower,int total,
                         const uint32_t* covered_list=nullptr){
    word(c,d,19,23,d.word(viewer_words::fitting_room),false);
    viewer_shop_cards::category(lower,c,h,112,23);
    panel(c,list_panel.x,list_panel.y,list_panel.w,list_panel.h);
    const auto* equipped=ready?equipped_at(t,slot):nullptr;
    if(equipped && equipped->ok && equipped->name[0]){
        // The item in the slot now. It may be one that is only tried on, so it is not the unit's original equipment.
        const bool is_in_spanish = d.language() == dev_game_language::Language::spanish;
        const auto heading = is_in_spanish ? viewer_words::worn : viewer_words::equipment;
        word(c, d, 18, item_worn_y, d.word(heading), false);
        right(c, d, 218, item_worn_y, equipped->name, false);
    }
    const auto description=description_pieces(lower, total, 200, t.shown.effect != 0);
    const int lines=viewer_text_flow::line_count(description);
    const auto purchase=viewer_fitting_purchase::places(lines);
    if(!covered_list || purchase.rows)stock_labels(lower,c,d);
    // Each extra 13-pixel description line borrows room from the stock pane.
    // The smaller viewport continues to follow the same native selection.
    const int row_capacity=covered_list?purchase.rows:std::clamp((179-74-13-lines*13)/16,1,4);
    const uint32_t* list=covered_list?covered_list:lower;
    const StockWindow rows(list,total,row_capacity);
    int last=-1;
    for(int j=0;j<rows.count;++j){
        const int sy=rows.source(j),dy=74+j*16;
        if(!has_stock_name(list,sy))continue;
        last=j;
        if(rows.selected==j+rows.first)viewer_clan::rounded(c,15,dy,203,16,3,0xcd7446);
        viewer_shop_cards::stock_icon(list,c,*d.assets,sy,22,dy);
        viewer_shop_cards::NewItemSign::draw(list,c,sy,22,dy);
        stock_name(list,c,sy,39,dy,107);
        numeric_column(list,c,137,40,sy,168,dy);
        numeric_column(list,c,180,32,sy,185,dy);
        numeric_column(list,c,212,25,sy,207,dy);
        h.map({13,sy,201,16},15,dy);
    }
    int line_y=std::min(137,74+16*(last+1));
    if(covered_list){
        h.pieces.clear(); // the list and the kinds of items do not answer behind the window
        const viewer_shop_cards::PurchaseCard card{lower, list, d, viewer_fitting_purchase::card_shift, fit_letters};
        card.draw_at(c, h, purchase.card_top);
        line_y=purchase.rule_top;
    }else stock_scroll(lower,c,h,rows,209,74,rows.count*16);
    rule(c,16,line_y,201);
    // Preserve the native type line (including colour and the affinity icon)
    // and wrap the player's own description in the remaining width.
    const int sy=total+11;
    auto original_ink=[](uint32_t v){return fit_letters(v)||viewer_shop_cards::affinity_ink(v);};
    viewer_shop_cards::ink(lower,c,{4,sy,190,15},18,line_y+1,original_ink);
    const int flavor_y=line_y+13;
    for(const auto& piece:description){
        const int y=flavor_y+description_step*piece.line;
        if(y+description_step>178)break;
        viewer_shop_cards::ink(lower,c,piece.source,18+piece.x,y,fit_letters);
    }
    if(ready){
        std::string name=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
        const std::string level=std::string(d.word(viewer_words::level))+" "+std::to_string(t.unit.level),exp=std::string(d.word(viewer_words::exp))+" "+std::to_string(t.unit.exp);
        if(viewer_shop_cards::advance(d,name)+viewer_shop_cards::advance(d,t.job_name)+4>132){
            word(c,d,233,46,name);right(c,d,370,46,level);
            word(c,d,233,58,t.job_name);right(c,d,370,58,exp);
        }else{
            word(c,d,234,46,name);right(c,d,366,46,t.job_name);
            word(c,d,234,58,level);right(c,d,366,58,exp);
        }
        word(c,d,234,70,std::string(d.word(viewer_words::hp))+" "+health(t.unit.hp,t.unit.max_hp));right(c,d,366,70,std::string(d.word(viewer_words::mp))+" "+health(t.unit.mp,t.unit.max_mp));
        rule(c,233,84,134);
        stats(c,d,t,234,85,11,328,true,item_sheet(upper)?upper:nullptr,equipped);
    }
}
// The abilities on the page Item Info, as the game's panel shows them: the chosen one is marked, and each has the AP it
// takes with its meter. Rows are 26 high, the panel is 175 wide.
inline void info_abilities(const uint32_t* lower, Canvas& canvas, Layout& hits) {
    namespace shown = viewer_item_ability_panel;
    constexpr int first_y = 83;
    constexpr int row_step = 29;
    constexpr int text_x = 19;
    constexpr int job_end_x = 182;
    constexpr Rect mark{16, -1, 169, 28};
    int y = first_y;
    for (const shown::Ability& ability : shown::read_abilities(lower, shown::on_tall_card)) {
        if (ability.is_marked) {
            viewer_clan::rounded(canvas, mark.x, y + mark.y, mark.w, mark.h, 3, shown::marked_brown);
        }
        const shown::Columns whole_name{ability.name.front().x, ability.name.back().end() - ability.name.front().x};
        shown::copy_name(canvas, lower, ability, whole_name, text_x, y);
        shown::copy_points(canvas, lower, ability, text_x, y + 16);
        shown::copy_job(canvas, lower, ability, job_end_x - ability.job.width, y + 12);
        hits.map(shown::moved_down(shown::ds::touch, ability.ds_y), mark.x, y + mark.y);
        y += row_step;
    }
}
// The rows of the stock list for the page with the jobs table beside it (dev_list_with_jobs.hpp). It is the shop's list;
// only the page without the table has other places, and names and numbers can be dimmed here.
class FittingRows : public viewer_shop_cards::StockRows {
public:
    FittingRows(const uint32_t* list, const DrawData& draw_data, const viewer_list_with_jobs::Motion& card_motion)
        : StockRows(list, list, draw_data, card_motion), rows_motion(card_motion) {
        const bool is_in_english = draw_data.language() == dev_game_language::Language::english;
        open_number_x = {68, is_in_english ? 91 : 85, 109};
        if (is_in_english) {
            ds_headings = {{{15, 25, 25, 10}, {146, 25, 26, 10}, {174, 25, 40, 10}, {216, 25, 24, 10}}};
            closed_heading_x = {26, 121, 148, 190};
            open_heading_x = {9, 33, 58, 98};
            closed_heading_y = closed_places.heading_band.y;
            return;
        }
        constexpr int accents_above = 3;
        const viewer_shop_cards::StockWords found(list);
        if (found.ok()) {
            closed_heading_x = viewer_shop_cards::stock_word_places(found, 26, 168, 187, 214, 5);
            closed_heading_y = closed_places.heading_band.y - accents_above;
        }
    }

    // rows_shown: how many rows stand over the description without the table. first: the first of them.
    void set_closed_page(int first, int rows_shown) {
        first_row = first;
        places = closed_places;
        places.scroll_bar.h = closed_places.row_step * rows_shown;
        places.rows_end_y = closed_places.row_y + places.scroll_bar.h;
    }

    bool has_row(int row) const { return row < row_count && has_stock_name(screen, ds_row_y(row)); }
    void draw_name(Canvas& canvas, int row, int x, int y) const {
        constexpr int closed_width = 107;
        constexpr int open_width = 108; // all columns before the price
        stock_name(screen, canvas, ds_row_y(row), x, y, rows_motion.late(closed_width, open_width));
    }
    // x: the first column behind the number.
    void draw_number(Canvas& canvas, int row, int column, int x, int y) const {
        struct Columns {
            int first;
            int count;
        };
        constexpr std::array<Columns, 3> ds_numbers{{{137, 40}, {180, 32}, {212, 25}}};
        const Columns& ds = ds_numbers[static_cast<size_t>(column)];
        numeric_column(screen, canvas, ds.first, ds.count, ds_row_y(row), x, y);
    }

    static constexpr viewer_list_with_jobs::Places closed_places{
        .card = {7, 17, 370, 185},
        .title_bar = {11, 21, 362, 24},
        .panel = list_panel,
        .rows_end_y = 138,
        .heading_band = {16, viewer_fitting_purchase::heading_top, 204, 10},
        .row_y = viewer_fitting_purchase::first_row_top,
        .row_step = viewer_fitting_purchase::row_height,
        .mark_x = 15,
        .mark_width = 203,
        .mark_above = 0,
        .mark_height = 16,
        .name_x = 39,
        .picture_x = 22,
        .picture_y = 0,
        .number_y = 0,
        .scroll_bar = {210, viewer_fitting_purchase::first_row_top, 12, 64},
        .arrow_height = 8,
    };
    static constexpr viewer_list_with_jobs::Colours colours{
        .panel = 0xa55d3f,
        .heading_band = 0x75412f,
        .mark = 0xcd7446,
        .scroll_thumb = 0xffef6d,
        .scroll_track = 0x552424,
    };
    static constexpr std::array<int, 3> closed_number_x{168, 185, 207};

private:
    const viewer_list_with_jobs::Motion& rows_motion;
};
enum class Page{none,opening,roster,slots,compare,jobs,info,help};
struct State{
    static constexpr unsigned settle_frames=12; // v0.4.3: longest hold of a stock list that has not landed
    static constexpr unsigned page_frames=24;   // the same for the page of the unit's items (12 needed in the recordings)
    bool visible=false;
    viewer_message_layer::ShownByPage messages; // the ones this page draws itself
    Page page=Page::none;
    Canvas canvas;
    Layout hits;
    void reset(){
        visible=false;page=Page::none;canvas.clear();previous.clear();last_dialog.clear();stock.clear();base.clear();roster_base.clear();paper_known=false;
        hits.pieces.clear();money={};reader.reset();buttons.clear();lr={};back_art={};has_unit=false;
        original_unit=0;original_slot=-1;settle=button_wait=cursor_wait=0;wait={};under_message.reset();messages.clear();change.reset();list_motion={};paper.clear();
    }
    uint32_t key_at(int x,int y)const{
        for(const auto& b:buttons)if(b.area.contains(x,y))return b.key;
        return 0;
    }
    bool confirm_at(int x,int y)const{return key_at(x,y)==DEV_BUTTON_A;}
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const Tracker& live,const viewer_law::Assets& a,const viewer_shop::IconMemory& icons,bool owned,
                const uint8_t* ram,const uint32_t* parchment=nullptr){
        change.begin_picture(canvas);
        messages.clear();
        update_page(upper,lower,wide,stride,live,a,icons,owned,ram,parchment);
        messages.add(under_message.names());
        if(change.end_picture(kind_of_page(),canvas)){hits.pieces.clear();buttons.clear();}
        const auto& message=under_message.message();
        if(!visible || !message.size)return;
        // "Only one of these items is available for purchase." Nothing behind it can be touched.
        viewer_item_cards::Painter{canvas,hits,&a}.dialog(lower,viewer_page_under_message::inside_of(message),
                                                          viewer_item_cards::Page::help,-1,message.size,false,false);
        hits.pieces.clear();buttons.clear();page=Page::help;
    }
private:
    viewer_page_under_message::PageUnderMessage under_message;
    // On the DS the panels of one page slide out and those of the next slide in. Ours stays until the next page is
    // complete and then dissolves into it. Only the way into the room and out of it is the game's own fade.
    viewer_pages::SoftPageChange change;
    int kind_of_page()const{
        enum Kind { has_own_motion = viewer_pages::SoftPageChange::own_motion, units, unit_slots, list, item_info };
        switch (page) {
        case Page::help: return change.current_kind(); // a message stands over the page
        case Page::roster: return units;
        case Page::slots: return unit_slots;
        case Page::compare:
        case Page::jobs: return list;
        case Page::info: return item_info;
        default: return has_own_motion;
        }
    }
    void update_page(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                     const Tracker& live,const viewer_law::Assets& a,const viewer_shop::IconMemory& icons,bool owned,
                     const uint8_t* ram,const uint32_t* parchment){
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
        const auto guest_step=guest.u32(viewer_fitting_room::fitting_room_step_addr);
        const int total=total_top(lower);
        const bool list=total>=0 && px(lower,60,30)==0x4d1c1c && px(lower,128,30)==0x4d1c1c;
        const bool is_choosing=ram?viewer_fitting_room::is_choosing_an_item(guest):true;
        // B with the jobs table open: the game's list goes, and the page of the unit's items is loaded. Our card goes back
        // to its size first, with the list and the unit as they were.
        const bool has_left=!is_choosing || !list || !list_landed(lower,total);
        const bool leaves_list=ram && guest_step!=1 && has_left && !stock.empty() &&
                               (page==Page::compare || page==Page::jobs) && !list_motion.is_at_rest_without_table();
        const bool compare=is_choosing && !leaves_list;
        if(compare)list_item=hovered;
        const bool current=(ram?matches(live):live.active) && (!leaves_list || hovered==list_item);
        if(current && (!has_unit || last_unit.version!=live.version)){
            last_unit=live;has_unit=true;
        }
        const bool child=ram && !current_unit && compare;
        const bool retained=ram && has_unit && (matches(last_unit) ||
            (child && hovered==static_cast<unsigned>(last_unit.shown.id)));
        const bool shows_list_unit=leaves_list && has_unit && list_item==static_cast<unsigned>(last_unit.shown.id);
        const bool ready=current || retained || shows_list_unit;
        const Tracker& t=!current && (retained || shows_list_unit)?last_unit:live;
        const bool choose_slot=ram?guest_step==2:t.step==Step::choose_slot;
        const bool choose_unit=ram?guest_step==0 && !compare:t.step==Step::choose_unit;
        const DrawData draw{&a};
        english=draw.language()==dev_game_language::Language::english;
        first_button=width;
        if(base.empty() || (parchment && !paper_known)){
            viewer_clan::system_paper(parchment,base);paper=base;
            roster_base=base;viewer_clan::shell(roster_base,roster_top,roster_bottom);
            viewer_clan::shell(base);paper_known=parchment!=nullptr;
        }
        if(!visible){
            visible=true;canvas=choose_unit?roster_base:base;
            word(canvas,draw,19,choose_unit?roster_top+6:23,draw.word(viewer_words::fitting_room),false);
            page=Page::opening;previous=canvas;
        }
        hits.pieces.clear();buttons.clear();
        money.observe(lower);capture_buttons(lower);
        if(list && compare)lower=under_message.follow(lower,guest);
        else under_message.reset();
        if (!list) {
            text_wait.forget();
        }
        if(compare || leaves_list)list_motion.follow(upper,viewer_fitting_room::info_light(upper));
        else list_motion={};
        const bool with_jobs=!list_motion.is_at_rest_without_table();
        const Rect dialog=viewer_item_cards::message_box(lower);
        const int info=viewer_shop_cards::info_left(lower);
        // The page before stays until the game's own panel is in its place, and ours until that one has gone.
        const bool has_info=info>0 && info<=viewer_shop_cards::settled_info_left && !slots(lower) && !list;
        const bool words=dialog.w && dialog.h && viewer_item_cards::message_text(lower,dialog);
        const auto prompt=viewer_prompt::find(guest);
        if(wait.box(prompt,words)){
            // Opening or closing: the box and the dimming at the game's own size. "Select a unit to
            // enter the fitting room." used to appear complete, seven pictures after the game had
            // begun to open it (4165-4172).
            canvas=previous;
            viewer_item_cards::Painter{canvas,hits,&a}.dialog(lower,prompt.box,viewer_item_cards::Page::help,-1,prompt.scale,true);
            hits.pieces.clear();last_dialog=canvas;page=Page::help;messages.add(prompt.window);return;
        }
        if(words){
            // A tooltip overlays the previous verified page. No old slot, row,
            // or try-on action remains active under the modal.
            if(has_info && compare){
                // L opens and closes the jobs table under it, and Up and Down choose another ability.
                draw_info_page(upper,lower,ram,t,ready,draw);finish(draw);
                hits.pieces.clear();buttons.clear();
            }
            canvas=previous;
            viewer_item_cards::Painter{canvas,hits,&a}.dialog(lower,dialog,viewer_item_cards::Page::help);
            last_dialog=canvas;
            messages.add(prompt.window);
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
        // The purchase window comes in and goes out over the list: the last page stays until it stands or is gone.
        if(list && compare && viewer_shop_cards::quantity_sliding(lower) && !viewer_shop_cards::quantity(lower)){
            hold(upper,lower);
            return;
        }
        // The screen writes the text of the next item after it has moved the cursor.
        if (list && compare && !viewer_shop_cards::quantity(lower)) {
            constexpr int from_total_to_text = 11;
            const int text_top = total + from_total_to_text;
            const uint32_t text = viewer_item_text::letters_key(lower, text_top, viewer_item_text::fitting_room_letter);
            if (text_wait.is_text_behind(t.shown.id, text)) {
                hold(upper, lower);
                return;
            }
        }
        // The purchase window covers a part of the list: then the list from before it stays.
        if(list && compare && !viewer_shop_cards::quantity(lower))stock.assign(lower,lower+256*192);
        if(has_info && compare){
            draw_info_page(upper,lower,ram,t,ready,draw);
        }else if(list && compare && with_jobs){
            draw_list_with_jobs(upper,lower,ram,t,ready,total,draw);
        }else if(list && compare){
            const int slot=compared_slot(t,ready,current_unit);
            const bool buying=viewer_shop_cards::quantity(lower);
            const uint32_t* covered_list=!buying?nullptr:stock.empty()?lower:stock.data();
            shell();compare_page(canvas,hits,draw,t,ready,slot,upper,lower,total,covered_list);
            draw_list_buttons(draw,!buying);page=Page::compare;
        }else if(leaves_list){
            draw_list_with_jobs(upper,stock.data(),ram,t,ready,total_top(stock.data()),draw);
            hits.pieces.clear();buttons.clear();
        }else if(ready && choose_slot && slots(lower)){
            // The page comes in one piece: the last one stays until the buttons stand and the abilities' icons are there.
            const bool coming=slot_buttons_sliding(lower,english) || item_sheet_coming(upper,lower,t);
            if(coming && button_wait<page_frames){++button_wait;hold(upper,lower);return;}
            if(!coming)button_wait=0;
            constexpr unsigned most_cursor_pictures = 3;
            if (viewer_fitting_slots::is_cursor_behind(t.unit, slot_cursor(lower), t.shown.id) &&
                cursor_wait < most_cursor_pictures) {
                ++cursor_wait;
                hold(upper, lower);
                return;
            }
            cursor_wait = 0;
            shell();slot_page(canvas,hits,draw,t,lower,upper,reader.get(ram,t.text.charset,t.shown.id));
            const Rect remove_from=button_picture(lower,{157,129,96,13},!english),help_from=button_picture(lower,{167,145,35,13},!english);
            const Rect help=english?Rect{276,184,46,16}:Rect{322-help_from.w-9,184,help_from.w+9,16};
            const Rect remove=english?Rect{168,184,105,16}:Rect{help.x-3-remove_from.w-9,184,remove_from.w+9,16};
            fitting_pill(lower,canvas,hits,remove_from,remove.x,remove.w);
            fitting_pill(lower,canvas,hits,help_from,help.x,help.w);
            first_button=remove.x;
            const int sel=slot_cursor(lower);
            if(sel>=0){original_unit=current_unit;original_slot=sel<viewer_fitting_room::equipment_slots?sel:-1;}
            if(viewer_fitting_slots::has_item(t.unit,sel))buttons.push_back({remove,DEV_BUTTON_X});
            buttons.push_back({help,DEV_BUTTON_Y});
            back_button(draw);page=Page::slots;
        }else if(ready && choose_unit && (!ram || viewer_fitting_room::has_unit_page(guest))){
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
                draw_money(canvas,draw,money,page==Page::roster?roster_footer:184,first_button);previous=canvas;
                for(int y=0;y<height;++y)for(int x=0;x<width;++x){
                    const int n=(x>=174 && y>=34 && y<192)?light.upper:light.lower;
                    if(n<16)canvas[y*width+x]=native_fade(canvas[y*width+x],n);
                }
                // The actual scene is already at precisely the intended brightness.
                roster_picture(canvas,lower);
                hits.pieces.clear();buttons.clear();return;
            }
        }else{hold(upper,lower);return;}
        finish(draw);
    }
private:
    struct Button{Rect area;uint32_t key;};
    std::vector<Button> buttons;
    Money money;viewer_item_description::Reader reader;Canvas previous,last_dialog,base,roster_base,roster_lower,roster_upper;bool paper_known=false;
    Tracker last_unit;bool has_unit=false;
    uint32_t list_item=0; // the item chosen in the shop's list
    viewer_prompt::Waiting wait;
    unsigned settle=0; // frames a sliding stock list was held (settle_frames at most)
    viewer_item_text::TextWait text_wait;
    unsigned cursor_wait = 0; // pictures the cursor of the slot list was behind the memory
    unsigned button_wait=0; // the same for the page of the unit's items (page_frames at most)
    uint32_t original_unit=0;int original_slot=-1;
    Canvas stock; // the stock list as it was last seen: it has the picture of the chosen item
    viewer_list_with_jobs::Motion list_motion;
    Canvas paper; // the page's ground without the card
    void shell(){canvas=base;}
    void finish(const DrawData& draw) {
        const int money_y = page == Page::roster ? roster_footer : 184 + button_rows_down();
        draw_money(canvas, draw, money, money_y, first_button);
        previous = canvas;
    }
    // The slot of the unit that the chosen item would go into; -1: not known.
    int compared_slot(const Tracker& unit, bool ready, uint32_t current_unit) const {
        const int slot = original_unit == current_unit ? original_slot : -1;
        if (!ready || slot >= 0 || unit.was_id <= 0) {
            return slot;
        }
        const auto& gear = unit.unit.equipment;
        const auto found = std::find(gear.begin(), gear.end(), unit.was_id);
        return found == gear.end() ? -1 : static_cast<int>(found - gear.begin());
    }
    // The card reaches farther down while the jobs table is open.
    int button_rows_down() const { return list_motion.early(0, viewer_item_cards::buttons_rows_down); }
    template <class Draw>
    void draw_buttons_farther_down(Draw draw_buttons) {
        const size_t first = buttons.size();
        viewer_list_with_jobs::draw_moved_down(canvas, hits, button_rows_down(), draw_buttons);
        for (size_t i = first; i < buttons.size(); ++i) {
            buttons[i].area.y += button_rows_down();
        }
    }
    int left_of_buy(const DrawData& draw) const {
        return english ? 252 : 322 - 23 - viewer_shop_cards::advance(draw, draw.word(viewer_words::buy));
    }
    int left_of_item_info(const DrawData& draw) const {
        constexpr int gap = 5;
        constexpr int beside_word = 9;
        return english ? 161 : left_of_buy(draw) - gap - (lr_w + beside_word);
    }
    // The money line has the same room with the purchase window and with Item Info as beside the list. Otherwise the
    // party's money would come and go with every window.
    void draw_list_buttons(const DrawData& draw, bool has_item_info) {
        const int buy_x = left_of_buy(draw);
        if (has_item_info) {
            shoulders(draw, english ? 161 : buy_x - 5 - 85, 85);
        }
        first_button = left_of_item_info(draw);
        viewer_shop_cards::action(canvas, draw, buy_x, 184, draw.word(viewer_words::buy));
        buttons.push_back({{buy_x, 184, english ? 51 : 322 - buy_x, 16}, DEV_BUTTON_A});
        back_button(draw);
    }
    static viewer_item_cards::Painter::DescriptionPlace description_place(const uint32_t* list) {
        const int total = total_top(list);
        return {{4, total + 11, 190, 15}, {4, total + 28, 246, 39}, 13, false};
    }
    void draw_info_buttons(const uint32_t* lower, const DrawData& draw) {
        Rect help{304, 184, 65, 16};
        const bool has_help = info_help(lower, canvas, hits, english ? nullptr : &help);
        shoulders(draw, std::min(164, help.x - 51 - 89), 89);
        first_button = std::min(first_button, left_of_item_info(draw));
        if (has_help) {
            buttons.push_back({help, DEV_BUTTON_Y});
        }
    }
    // While the jobs table is open the game has no unit, but it goes on choosing items.
    static std::string name_of_chosen(const uint8_t* ram, const Tracker& unit, bool ready) {
        if (ready) {
            return unit.shown.name;
        }
        const viewer_shop::Ram guest{ram};
        const int item = static_cast<int>(guest.u32(viewer_shop::selected_item_addr));
        char name[viewer_shop::name_cap]{};
        viewer_shop::decode(guest, unit.text.charset, unit.text.item_names, item, name, viewer_shop::name_cap);
        return name;
    }

    // Item Info (R), with the jobs table (L) beside it or without. The card grows as in the shop: the page without the
    // table goes up with it and is gone before the table comes.
    void draw_info_page(const uint32_t* upper, const uint32_t* lower, const uint8_t* ram, const Tracker& tracker,
                        bool ready, const DrawData& draw) {
        namespace jobs_page = viewer_list_with_jobs;
        const Tracker& unit = !ready && has_unit ? last_unit : tracker;
        const jobs_page::Places now = jobs_page::between(FittingRows::closed_places, list_motion);
        viewer_item_cards::Painter painter{canvas, hits, draw.assets};
        if (list_motion.is_closed()) {
            shell();
        } else {
            canvas = paper;
            painter.draw_card_with_jobs(nullptr, now, list_motion, false);
        }
        if (ready || !list_motion.is_closed()) {
            metadata(canvas, draw, unit, now.title_bar.y + 2);
        } else {
            word(canvas, draw, 19, 23, draw.word(viewer_words::fitting_room), false);
        }
        jobs_page::draw_with_light(canvas, list_motion.light_of_page_without_table(), list_motion.full_page_light, [&] {
            jobs_page::draw_moved_down(canvas, hits, now.panel.y - FittingRows::closed_places.panel.y,
                                       [&] { draw_info_without_jobs(lower, tracker, ready, draw); });
        });
        if (!list_motion.is_closed()) {
            hits.pieces.clear();
            jobs_page::draw_table(canvas, upper, list_motion);
            if (list_motion.has_full_height()) {
                const std::string item_name = name_of_chosen(ram, unit, ready);
                jobs_page::draw_with_table_light(canvas, upper, [&] { draw_info_beside_jobs(lower, draw, item_name); });
            }
            if (!list_motion.is_open()) {
                hits.pieces.clear();
            }
            const uint32_t* list = stock.empty() ? nullptr : stock.data();
            painter.draw_description_under_jobs(upper, list, list_motion, description_place(list ? list : lower));
        }
        draw_buttons_farther_down([&] { draw_info_buttons(lower, draw); });
        page = Page::info;
    }
    void draw_info_without_jobs(const uint32_t* lower, const Tracker& unit, bool ready, const DrawData& draw) {
        word(canvas, draw, 19, 48, draw.word(viewer_words::item_info));
        panel(canvas, 13, 67, 175, 109);
        word(canvas, draw, 20, 68, draw.word(viewer_words::abilities), false);
        info_abilities(lower, canvas, hits);
        if (!ready) {
            return;
        }
        if (!unit.shown.ability_count) {
            word(canvas, draw, 19, 88, viewer_shop_cards::teaches_none(draw, true), false);
        }
        int y = 68;
        word(canvas, draw, 195, 48, unit.shown.name);
        stat_item(canvas, draw, unit, y);
        draw_description_of_list(190, y, 175, 176, unit.shown.effect != 0);
    }
    // The words of the list's description. The game's memory has them too, but only while it has loaded them.
    void draw_description_of_list(int x, int y, int text_width, int end_y, bool has_effect_line) {
        if (stock.empty()) {
            return;
        }
        viewer_item_cards::Painter painter{canvas, hits, nullptr};
        const int total_y = total_top(stock.data());
        for (const auto& piece : description_pieces(stock.data(), total_y, text_width, has_effect_line)) {
            const int line_y = y + description_step * piece.line;
            if (line_y + description_step <= end_y) {
                painter.letters(stock.data(), piece.source, x + piece.x, line_y, false);
            }
        }
    }
    void draw_info_beside_jobs(const uint32_t* lower, const DrawData& draw, const std::string& item_name) {
        const auto draw_icon = [&](int to_x, int to_y) {
            viewer_shop_cards::copy_chosen_icon(stock, canvas, draw, to_x, to_y);
        };
        viewer_item_ability_panel::Panel panel(canvas, hits, draw.assets, viewer_item_ability_panel::on_tall_card);
        panel.draw(item_name, lower, draw_icon, viewer_shop_cards::teaches_none(draw, true));
    }

    // The stock list with everything it says, the jobs table (L) beside it and the description under both: the page the
    // owner approved for the shop on 2026-12-23.
    void draw_list_with_jobs(const uint32_t* upper, const uint32_t* lower, const uint8_t* ram, const Tracker& tracker,
                             bool ready, int total, const DrawData& draw) {
        namespace jobs_page = viewer_list_with_jobs;
        constexpr const jobs_page::Places& closed_places = FittingRows::closed_places;
        const viewer_shop::Ram guest{ram};
        const int slot = compared_slot(tracker, ready, guest.u32(viewer_fitting_room::unit_ptr_addr));
        // The purchase window covers a part of the list: then the list from before it stays.
        const bool is_buying = viewer_shop_cards::quantity(lower);
        const uint32_t* list = is_buying && !stock.empty() ? stock.data() : lower;

        // The page without the table. What only that page has is copied from it: the item worn, the unit and the
        // description in the panel.
        Canvas closed = base;
        Layout closed_hits;
        compare_page(closed, closed_hits, draw, tracker, ready, slot, upper, list, total);
        const int description_y = find_description_line(closed);
        // The line may cover the last row's lowest, empty line.
        const int rows_shown = (description_y + 1 - closed_places.row_y) / closed_places.row_step;
        FittingRows rows(list, draw, list_motion);
        const StockWindow closed_rows(list, total, rows_shown);
        rows.set_rows(closed_rows.native, closed_rows.selected);
        rows.set_closed_page(closed_rows.first, rows_shown);
        if (is_buying) {
            rows.keep_chosen_row_above_quantity(closed_rows.native, closed_rows.selected);
        }
        const jobs_page::Places now = jobs_page::between(rows.places, list_motion);

        canvas = paper;
        viewer_item_cards::Painter painter{canvas, hits, draw.assets};
        painter.draw_card_with_jobs(nullptr, now, list_motion, false);
        const int title_y = now.title_bar.y + 2;
        word(canvas, draw, 19, title_y, draw.word(viewer_words::fitting_room), false);
        viewer_shop_cards::category(lower, canvas, hits, 112, title_y);

        constexpr Rect unit_area{228, 45, 143, 134};
        const int rows_down = now.panel.y - closed_places.panel.y;
        const auto is_paper = [&](size_t place) { return closed[place] == base[place]; };
        const auto is_panel = [&](size_t place) { return closed[place] == FittingRows::colours.panel; };
        copy_from_closed_page(closed, unit_area, rows_down, viewer_fitting_room::info_light(upper), is_paper);
        jobs_page::draw_table(canvas, upper, list_motion);
        jobs_page::ListPanel(canvas, hits, rows, list_motion).draw();

        // The words in the panel are gone before the rows need their place.
        constexpr int words_x = closed_places.panel.x + 4;
        constexpr int words_width = closed_places.panel.w - 8;
        const int words_light = list_motion.early(full_light, -2 * full_light);
        copy_from_closed_page(closed, {words_x, item_worn_y, words_width, closed_places.heading_band.y - item_worn_y},
                              rows_down, words_light, is_panel);
        const int description_down = now.rows_end_y - rows.places.rows_end_y;
        const int description_end = std::min(closed_places.panel.y + closed_places.panel.h - 3,
                                             now.panel.y + now.panel.h - 3 - description_down);
        copy_from_closed_page(closed, {words_x, description_y, words_width, description_end - description_y},
                              description_down, words_light, is_panel);
        painter.draw_description_under_jobs(upper, lower, list_motion, description_place(lower));
        if (is_buying) {
            viewer_shop_cards::quantity_beside_jobs(lower, canvas, hits, draw);
        }
        draw_buttons_farther_down([&] { draw_list_buttons(draw, !is_buying); });
        page = Page::jobs;
    }
    // The line between the rows and the description on the page without the table.
    static int find_description_line(const Canvas& closed) {
        constexpr uint32_t line_colour = 0xc39f66;
        constexpr int line_x = 16;
        constexpr const viewer_list_with_jobs::Places& places = FittingRows::closed_places;
        for (int y = places.row_y; y < places.rows_end_y; ++y) {
            if (closed[static_cast<size_t>(y * width + line_x)] == line_colour) {
                return y;
            }
        }
        return places.rows_end_y;
    }
    // The letters, numbers and lines of a part of the page without the table, but not its ground.
    template <class IsGround>
    void copy_from_closed_page(const Canvas& closed, Rect area, int rows_down, int light, IsGround is_ground) {
        viewer_list_with_jobs::draw_with_light(canvas, light, full_light, [&] {
            for (int y = area.y; y < area.y + area.h; ++y) {
                for (int x = area.x; x < area.x + area.w; ++x) {
                    const size_t from = static_cast<size_t>(y * width + x);
                    if (!is_ground(from)) {
                        canvas[static_cast<size_t>((y + rows_down) * width + x)] = closed[from];
                    }
                }
            }
        });
    }
    static constexpr int full_light = 256;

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
    // The L and R keys with their word: 76 columns in English, up to 110 in French and Spanish.
    static constexpr int lr_wide=110;
    std::array<uint32_t,lr_wide*12> lr{};
    int lr_w=76,first_button=width;
    bool english=true;
    std::array<uint32_t,25*13> back_art{};
    void capture_buttons(const uint32_t* lower){
        int white=0;
        for(int y=179;y<=187;++y)for(int x=3;x<34;++x)white+=px(lower,x,y)==0xffffef;
        if(white>120 && (px(lower,6,178)==0 || px(lower,24,178)==0)){
            lr_w=english?76:std::clamp(32+viewer_shop_cards::word_width(lower,34,178,12,fit_letters),32,lr_wide);
            for(int j=0;j<12;++j)for(int i=0;i<lr_w;++i){
                auto v=px(lower,i+2,j+178);
                lr[j*lr_wide+i]=(v==0 || v==0xffffef || v==0x6d6d5d || fit_letters(v))?0x1000000|v:0;
            }
        }
        for(int y=0;y<179;++y){
            if(y>3 && y<170)continue;
            if(px(lower,250,y)!=0x652c0c || px(lower,251,y)!=0x652c0c || px(lower,250,y+1)!=0xffcf55)continue;
            int bright=0;
            for(int j=3;j<14;++j)for(int i=230;i<246;++i)bright+=px(lower,i,y+j)==0xffffef;
            if(bright<20)continue;
            // The key's disc begins at column 230. Further right the button still slides in, and its own rim would be taken along.
            if(px(lower,230,y+9)!=0 || px(lower,229,y+9)!=0xe7a634)continue;
            for(int j=0;j<13;++j)for(int i=0;i<25;++i){
                auto v=px(lower,230+i,y+3+j);
                const bool ink=v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96 || v==0xae5d14 ||
                   v==0x7d2c14 || v==0xc75d24 || v==0xdf7d14 || v==0xbe6514;
                back_art[j*25+i]=ink?0x1000000|v:0;
            }
            break;
        }
    }
    void shoulders(const DrawData& d,int left,int w){
        if(!english){const int right=left+w;w=lr_w+9;left=right-w;} // as long as its word, to the left
        first_button=left;
        viewer_shop_cards::button_body(canvas,left,184,w);
        if(std::any_of(lr.begin(),lr.end(),[](auto u){return u!=0;})){
            for(int j=0;j<12;++j)for(int i=0;i<lr_w;++i)if(lr[j*lr_wide+i])
                canvas[(186+j)*width+left+4+i]=lr[j*lr_wide+i]&0xffffffu;
        }else viewer_clan::label(canvas,d,left+5,184,std::string("L/R ")+d.word(viewer_words::item_info),0xe7a634,0xcd8e3c,0x392419);
        buttons.push_back({{left,184,w/2,16},DEV_BUTTON_L});
        buttons.push_back({{left+w/2,184,w-w/2,16},DEV_BUTTON_R});
    }
    void back_button(const DrawData& draw,int y=184){
        viewer_shop_cards::button_body(canvas,328,y,40);
        if(std::any_of(back_art.begin(),back_art.end(),[](auto u){return u!=0;})){
            for(int j=0;j<13;++j)for(int i=0;i<25;++i)if(back_art[j*25+i])
                canvas[(y+1+j)*width+334+i]=back_art[j*25+i]&0xffffffu;
        }else{
            viewer_clan::draw_badge(canvas,draw,334,y+2,"B");
            viewer_clan::label(canvas,draw,348,y,draw.word(viewer_words::back),0xe7a634,0xcd8e3c,0x392419);
        }
        buttons.push_back({{328,y,40,16},DEV_BUTTON_B});
    }
};
} // namespace viewer_fitting_cards
