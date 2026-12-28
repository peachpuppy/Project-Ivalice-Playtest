#pragma once
#include "dev_window_clan.hpp"
#include "dev_video_resume.hpp"
#include <cstdlib>

// The clan page on the area map (owner, Dec 21: "Yes, build it"). The DS shows the clan sheet on its top screen
// while the player is on the map; the 16:9 picture shows the date and Gil on a strip that stands on the location
// panel, a clan button at the right edge, and on J / L3 / a click the whole sheet, sliding in from the right.
// Presentation only: it reads the finished DS top screen and never touches the game.
//
// When it shows: the renderer reports the row of the area map's location panel for the picture on screen
// (dev_geometry_area_panel_top), game memory holds the area map (viewer_page_memory::area_map) and the top screen is
// the clan sheet. One of them missing: nothing is drawn. The game takes the panel away for the Main Menu, the System
// menu and story lines on the map, so the strip leaves with it; under the town menu (Pub / Shop) the panel stays.
//
// On the big world map (owner, Dec 22: "Yes on big map") there is no panel at the right edge: the same strip
// hangs under the game's X Main Menu tag there, and the button stands at the bottom right. Proof is that tag on the DS
// lower screen and the game's world map in memory (viewer_page_memory::world_map). While the one map turns into the other they slide out at the one place and in at the
// other: the panel leaves for a walk on the area map in the same way, so its first pictures do not tell which it will be.
namespace viewer_clan_page {
using viewer_clan::width;using viewer_clan::height;using viewer_clan::DrawData;
using viewer_layout::Rect;
using viewer_clan::text_ink;using viewer_clan::badge_width;using viewer_clan::draw_badge;using viewer_clan::badge_h;
using Canvas=std::vector<uint32_t>;
constexpr uint32_t clear=0xffffffffu;               // see-through pixels of the overlay
constexpr unsigned slide_frames=viewer_hud::law_slide_frames;
constexpr int light_full=16;                         // 0 black .. 16 the game's own colours .. 32 white

constexpr Rect page_rect{104,21,272,190};            // below the game's X Main Menu tag (it ends at y 19)
constexpr int button_w=46,button_h=55,edge_right=372; // the strip and the button share the page's inner edge
constexpr int button_home_y=40,button_min_y=21,strip_h=17;

using viewer_clan::crest;using viewer_clan::crest_ink;using viewer_clan::in_disc;
using viewer_clan::disc_x;using viewer_clan::disc_y;using viewer_clan::disc_r;using viewer_clan::disc_blue;

// ---- layout ---------------------------------------------------------------
// The panel's top edge in card rows, rounded down the screen so no map shows between the panel and the strip.
inline int panel_row(int ds_top){return (ds_top*height+191)/192;}
inline int strip_y(int ds_top){return panel_row(ds_top)-strip_h;}
// The button keeps its place; a tall location text pushes it up. No room under the Main Menu tag: no button (y -1).
inline int button_y(int ds_top){
    const int y=std::min(button_home_y,strip_y(ds_top)-2-button_h);
    return y<button_min_y?-1:y;
}
// Where the strip and the button stand: the top rows of the two (-1: none). two_lines: the date over the Gil.
struct Place {
    int strip = -1;
    int button = -1;
    bool two_lines = false;
    int button_right = edge_right; // the first column to the right of the button
};
inline Rect button_at(const Place& place) {
    return place.button < 0 ? Rect{} : Rect{place.button_right - button_w, place.button, button_w, button_h};
}
inline Place area_place(int ds_top){return {strip_y(ds_top),button_y(ds_top),false};}
// The X Main Menu tag at the DS lower screen's top right corner: the bare row over the label, the one under it, its lower
// edge and the black line below, whole at its right end. Every row between can hold letters: the Spanish label ends in an
// l from row 1 down, the French one in a p down to row 13. light: the game's fade.
inline uint32_t lit(uint32_t v,int light);
inline bool menu_tag(const uint32_t* lower,int light){
    if(!lower)return false;
    for(const auto& [y,colour]:{std::pair<int,uint32_t>{0,0xff961c},{14,0xff961c},{15,0xae5d14},{16,0x000000}})
        for(int x=240;x<256;++x)if(!viewer_hud::close_to(lower[y*256+x],lit(colour,light),12))return false;
    return true;
}
// On the big world map the strip hangs under the Main Menu tag. In one line a long date with 9,999,999 Gil reached column
// 187 and hid the player's hand there; in two lines it stops at 272.
constexpr int strip_two_h=31;
// The button stands at the bottom right, one column beside the box with the region's description (columns 51 to 332; owner,
// 2026-12-24: "B: bottom right"). It keeps that place without the box and under the Main Menu. Under the date it covered
// the land in the far east. Its lower rim ends two rows above the edge of the picture.
constexpr int world_button = 157;
constexpr int world_button_right = 380;
constexpr Place world_place{20, world_button, true, world_button_right};
constexpr Place world_menu_place{-1, world_button, false, world_button_right};
// The other pages with the clan sheet on the DS upper screen (owner, Dec 22: "Yes, build it"). The page is the same; the
// button stands at the bottom right, over the Pub's Gil bar (its first row is 201). `key`: no free room for a button,
// J and L3 only. dev_window_clan_spots.hpp tells which page is on screen. `world_menu`: the Main Menu over the big world map.
enum class Spot {none,area,world,menu,key,world_menu};
constexpr bool is_map(Spot spot) { return spot == Spot::area || spot == Spot::world; }
constexpr Place menu_place{-1,142,false};
inline Place place_of(Spot s,int panel_top){
    switch(s){
        case Spot::area:return area_place(panel_top);
        case Spot::world:return world_place;
        case Spot::menu:return menu_place;
        case Spot::world_menu:return world_menu_place;
        default:return {};
    }
}

struct Gil {int x0=256,x1=-1;};
inline bool gil_ink(uint32_t v){v&=0xffffffu;return v==0x491810u || v==0x188259u;} // the digits and the "Gil" mark
constexpr int gil_top=156,gil_rows=11;
inline Gil gil_bounds(const uint32_t* upper){
    Gil g;
    for(int y=gil_top;y<gil_top+gil_rows;++y)for(int x=160;x<256;++x)
        if(gil_ink(upper[y*256+x])){g.x0=std::min(g.x0,x);g.x1=std::max(g.x1,x);}
    return g;
}
struct Strip {Rect box{},date{};Gil gil;bool two_lines=false;};
inline Strip strip_layout(const uint32_t* upper,Place at){
    Strip s;
    if(at.strip<0)return s;
    s.date=viewer_clan::calendar_ink(upper,{36,163,114,12},false);
    s.gil=gil_bounds(upper);
    if(!s.date.w || s.gil.x1<s.gil.x0)return s; // not readable for sure: no strip
    const int gil=s.gil.x1-s.gil.x0+1,w=8+(at.two_lines?std::max(s.date.w,gil):s.date.w+12+gil)+8;
    s.box={edge_right-w,at.strip,w,at.two_lines?strip_two_h:strip_h};s.two_lines=at.two_lines;
    return s;
}
inline void paper_plate(Canvas& c,Rect r,int radius){
    viewer_clan::rounded(c,r.x,r.y,r.w,r.h,radius,0x91623e);
    viewer_clan::rounded(c,r.x+1,r.y+1,r.w-2,r.h-2,radius-1,0xf2d394);
    viewer_clan::rounded(c,r.x+2,r.y+2,r.w-4,r.h-4,radius-1,0xe8cc90);
}
// shade_end: the first row that shows no lower rim (the button's kind); on the area map that is the panel it stands on.
inline void draw_strip(const uint32_t* upper,Canvas& c,const Strip& s,int shade_end=0){
    for(int y=2;y>0;--y)if(s.box.y+s.box.h+y<=shade_end)viewer_clan::rounded(c,s.box.x,s.box.y+y,s.box.w,s.box.h,4,0x795637);
    paper_plate(c,s.box,4);
    int left=s.box.x+8+s.date.w+12,top=s.box.y+3;
    if(s.two_lines){ // both lines end at the same column
        const int right=s.box.x+s.box.w-8;
        viewer_clan::calendar_line(upper,c,s.date,right-s.date.w,s.box.y+4,false);
        left=right-(s.gil.x1-s.gil.x0+1);top=s.box.y+17;
    }else{
        viewer_clan::calendar_line(upper,c,s.date,s.box.x+8,s.box.y+3,false);
        viewer_clan::band(c,left-7,s.box.y+7,2,2,0xb98e53);
    }
    for(int y=0;y<gil_rows;++y)for(int x=s.gil.x0;x<=s.gil.x1;++x){
        const uint32_t v=upper[(gil_top+y)*256+x]&0xffffffu;
        if(gil_ink(v) || v==0xc3d392u)c[static_cast<size_t>(top+y)*width+left+x-s.gil.x0]=v;
    }
}
inline void draw_button(const uint32_t* upper,Canvas& c,const Rect& r){
    if(!r.w)return;
    viewer_clan::rounded(c,r.x,r.y+2,r.w,r.h,5,0x795637);
    paper_plate(c,r,5);
    crest(upper,c,r.x+5,r.y+4);
}
// How to close the page, on the page itself (B closes it too): "J Close", or "L3 Close" when
// the player last used a pad, as the cards' orange pill with the key on a white cap (dev_shop_cards.hpp, action). It
// stands at the foot of the statistics, left of the column rule.
constexpr int hint_right=page_rect.x+158,hint_y=page_rect.y+153,hint_h=16;
inline int text_width(const DrawData& data,const char* text){
    int w=0;
    if(data.assets && data.assets->font.ok())
        for(;*text;++text)w+=data.assets->font.advance(data.assets->font.index(viewer_law::codepoint(*text)));
    return w;
}
inline Rect hint_rect(const DrawData& data,bool pad,int left){
    const char* const key=pad?"L3":"J";
    const int word=text_width(data,data.word(viewer_words::back,"Close"));
    if(!text_ink(data,key).w)return {};
    // A date moved up here (clan_dates) needs its room: then the key alone.
    const int alone=badge_width(data,key)+10,full=alone+word+2;
    const int w=hint_right-full>=left?full:alone;
    return {hint_right-w,hint_y,w,hint_h};
}
inline void draw_hint(Canvas& c,const DrawData& data,bool pad,int left){
    using viewer_clan::rounded;
    const Rect r=hint_rect(data,pad,left);
    if(!r.w)return;
    const char* const name=pad?"L3":"J";
    const int cap=badge_width(data,name);
    rounded(c,r.x,r.y,r.w,16,6,0x652c0c);rounded(c,r.x+1,r.y+1,r.w-2,14,5,0xffcf55);
    rounded(c,r.x+2,r.y+2,r.w-4,12,4,0xe7a634);
    draw_badge(c,data,r.x+5,r.y+2,name);
    if(r.w>cap+10)viewer_clan::label(c,data,r.x+5+cap+3,r.y,data.word(viewer_words::back,"Close"),0xe7a634,0xcf8e3c,0x382818);
}
inline void draw_page(const uint32_t* upper,Canvas& c,const DrawData& data,bool pad=false){
    using namespace viewer_clan;
    const Rect r=page_rect;
    const int bottom=r.y+r.h,ox=r.x-98,oy=r.y-17; // Clan Home's sheet starts at x 98 of a card with its top at y 17
    rounded(c,r.x,r.y+2,r.w,r.h,7,0x795637);
    card(c,r.x,r.y,r.w,r.h);
    rounded(c,r.x+4,r.y+4,r.w-8,24,5,0x813e2c);
    band(c,r.x+9,r.y+26,r.w-18,1,0xb77b48);
    band(c,r.x+10,bottom-21,r.w-20,1,0xc39f66);
    band(c,r.x+10,bottom-20,r.w-20,1,0xf2dca1);
    band(c,259+ox,r.y+31,1,130,0xb98e53);
    clan_block(upper,c,ox,oy);
    crest(upper,c,104+ox,15+oy);
    const Rect date=calendar_ink(upper,{36,163,114,12},false);
    draw_hint(c,data,pad,clan_dates(upper,c,data,r.x+10,r.x+r.w-10,bottom)?r.x+10+date.w+3:r.x+10);
}

// ---- movement -------------------------------------------------------------
// How far right of its place a card is, with the law card's easing: step 0 = fully outside the right edge,
// slide_frames = in place.
inline int slide_offset(int home_x,unsigned step){return -viewer_hud::law_slide_y(0,width-home_x,0,step);}
// The game's own fades (master brightness), so the strip and the page darken with the map.
inline uint32_t lit(uint32_t v,int light){
    if(light==light_full)return v;
    uint32_t out=0;
    for(int s=0;s<24;s+=8){
        const int c=static_cast<int>((v>>s)&255u);
        const int n=light<light_full?c-c*(light_full-std::max(0,light))/light_full:c+(255-c)*std::min(16,light-light_full)/light_full;
        out|=static_cast<uint32_t>(n)<<s;
    }
    return out;
}
// How what we draw from the upper screen fades. `upper` and `lower` are the two screens' lights (0 black, 16 own colours,
// 32 white). While both fade the same way our panels take the same colour change as the map they stand on. A fade the map
// does not take part in makes them see-through instead: the DS turns its upper screen black when Unit Info closes, and on
// a bright map that black would stand there as solid shapes.
struct PanelFade {int light=light_full,opacity=255;};
// `own`: how much of them is there without any fade of the game (Tracker::own_opacity).
inline PanelFade panel_fade(int upper,int lower,int own=255){
    const auto off=[](int v){return std::min(light_full,std::abs(v-light_full));};
    const int u=off(upper),l=off(lower);
    const bool together=l>0 && (upper<light_full)==(lower<light_full);
    if(u==0 || (together && u<=l))return {upper,own};
    return {together?lower:light_full,(light_full-u)*own/(light_full-(together?l:0))};
}
// Which card J / L3 belongs to. In a battle it is always the law card; on the area map the clan page; nowhere else
// does the key flip a switch that nobody sees.
enum class Key {none,law,clan};
inline Key key_target(bool battle_page,bool clan_shown){return battle_page?Key::law:clan_shown?Key::clan:Key::none;}
enum class Hit {none,toggle,block};
// While the page is open it is the top layer (owner: Back peels one layer at a time): B closes it, and no button and no
// click reaches the game under it. `blocks` is asked for the picture on screen, so a page that is not drawn, for any
// reason, blocks nothing. A button that was held meanwhile, the closing B and a direction alike, stays with the page
// until it has been released once. The soft reset (L, R, Start and Select) always passes.
struct KeyGuard {
    static constexpr uint32_t button_b=2,soft_reset=0x30c;
    uint32_t held=0,kept=0;
    uint32_t pass(uint32_t now,bool blocks,bool& close){
        const uint32_t pressed=now&~held;held=now;kept&=now;
        close=false;
        if((now&soft_reset)==soft_reset){kept=0;return now;}
        if(!blocks)return now&~kept;
        close=(pressed&button_b)!=0;kept|=now;
        return 0;
    }
};
// QA only (IVALICE_DEV_CARD_KEYS=frame,frame,...): J at exactly those game frames, so two runs can be compared picture
// by picture. Off without the setting.
struct KeyFrames {
    std::vector<uint64_t> at;
    explicit KeyFrames(const char* text){
        for(uint64_t n=0;text && *text;++text){
            if(*text>='0' && *text<='9'){n=n*10+static_cast<uint64_t>(*text-'0');if(text[1]>='0' && text[1]<='9')continue;at.push_back(n);}
            n=0;
        }
    }
    bool has(uint64_t frame)const{return std::find(at.begin(),at.end(),frame)!=at.end();}
};

struct Input {
    bool allowed=false;          // widescreen HUD view, no other card or menu owns the picture
    int panel_top=-1;            // DS row of the location panel in this picture (-1: none)
    int light=light_full;        // the lower screen's brightness in this picture
    const uint32_t* upper=nullptr;
    DrawData data{};
    bool pad=false;              // the player last used a controller: the page names L3 instead of J
    Spot spot=Spot::none;        // the page in this picture, where it is not the area map with its panel
};
class State {
public:
    bool open=false;             // the player's switch, its own flag (never the law card's)
    unsigned shown=0,page=0;     // slide steps of the strip with its button, and of the page
    Canvas canvas;               // 384x216, `clear` = see-through
    static constexpr unsigned hold_frames=3;
    static constexpr unsigned leave_step=2; // out of the way twice as fast: the game's menu or speaker comes in there

    bool visible()const{return shown>0;}
    Spot spot()const{return spot_;}
    void reset(){open=false;shown=page=0;at_={};strip_={};spot_=Spot::none;panel_=height;light_=light_full;missing_=0;sheet_.clear();canvas.clear();}
    // Only while the map's strip is there. The page slides from wherever it is, also in the middle of a slide.
    bool toggle(){if(!visible() || leaving_)return false;open=!open;return true;}
    // The page stands open in this picture, in the game's own colours: it takes the buttons and the clicks (KeyGuard).
    // On its way out, during a fade and before its first picture the game has them.
    bool blocks()const{return open && page && !leaving_ && light_==light_full;}

    void update(const Input& in, uint64_t frame = 0) {
        const uint32_t restored = video_resume::map_strip.take(frame);
        const Spot spot=in.panel_top>=0?Spot::area:in.spot;  // the location panel is there only on the area map
        const bool map=in.allowed && spot!=Spot::none && (!shown || spot==spot_); // another page: out here first, then in there
        const bool sheet=in.upper && viewer_hud::clan_upper(in.upper);
        if(map && sheet && in.light==light_full){
            sheet_.assign(in.upper,in.upper+256*192);missing_=0;
        }else ++missing_;
        const bool have=!sheet_.empty();
        // During the game's fade the last full-colour sheet stays and darkens with the map. A sheet that is gone at
        // full brightness is not repeated: it leaves.
        const bool want=map && have && (in.light!=light_full || missing_<=hold_frames);
        // A scene that goes dark right after the panel has left: the page finishes its way out and darkens with it.
        const bool dimming=!map && in.light>0 && in.light<=light_ && in.light<light_full;
        if(!want && (!have || !in.allowed || (!dimming && (in.light!=light_full || (!map && !sheet))))){
            // Another scene, menu or card: nothing of the map's may stay over it.
            if(visible() || have)reset();
            return;
        }
        leaving_=!want;
        if(map){
            spot_=spot;
            at_=place_of(spot,in.panel_top);
            panel_=spot==Spot::area?panel_row(in.panel_top):height;
        }
        light_=in.light;
        const uint32_t strip = spot == Spot::area ? video_resume::area_strip :
                               spot == Spot::world ? video_resume::world_strip : 0;
        if (want && !shown && strip && restored == strip) shown = slide_frames;
        if(want){if(shown<slide_frames)++shown;}
        else{open=false;shown-=std::min(shown,leave_step);page-=std::min(page,leave_step);}
        if(open && page<slide_frames)++page;
        else if(want && !open && page)--page;
        if(!shown){reset();return;}
        if (frame && strip && want && shown == slide_frames && !open && !page && in.light == light_full) {
            video_resume::map_strip.remember(strip, frame);
        }
        draw(in.data,in.pad);
    }
    // Where the button is in this picture. The open page hides it on most pages; on the big world map it stands a little
    // further out than the page, so there it slides away while the page comes in, and back again after it.
    Rect button_place() const {
        Rect button = button_at(at_);
        const bool under_page = button.x + button.w <= page_rect.x + page_rect.w &&
                                button.y + button.h <= page_rect.y + page_rect.h;
        button.x += slide_offset(button.x, under_page ? shown : shown - std::min(shown, page));
        return button;
    }
    Rect page_place()const{Rect r=page_rect;r.x+=slide_offset(r.x,page);return r;}
    // A click in card pixels. The page and the button take it; the strip leaves it to the area map under it, but not to the
    // world map, where the sea under it would take it for a region.
    Hit hit(int w,int h,int x,int y)const{
        if(!visible() || w<=0 || h<=0 || x<0 || y<0 || x>=w || y>=h)return Hit::none;
        const int cx=static_cast<int>(int64_t(x)*width/w),cy=static_cast<int>(int64_t(y)*height/h);
        if(page && page_place().contains(cx,cy))return Hit::toggle;
        if(blocks())return Hit::block;
        Rect s=strip_;s.x+=slide_offset(s.x,shown);
        if(spot_==Spot::world && s.w && s.contains(cx,cy))return Hit::block;
        const Rect b=button_place();
        if(!b.w)return Hit::none;
        return b.contains(cx,cy)?leaving_?Hit::block:Hit::toggle:Hit::none;
    }

private:
    Place at_;
    Rect strip_{};               // as drawn, without the slide
    Spot spot_=Spot::none;
    int panel_=height,light_=light_full;
    unsigned missing_=0;
    bool leaving_=false;
    std::vector<uint32_t> sheet_;
    Canvas layer_;
    void lay(int dx){
        for(int y=0;y<height;++y){
            const uint32_t* from=layer_.data()+static_cast<size_t>(y)*width;
            uint32_t* to=canvas.data()+static_cast<size_t>(y)*width;
            for(int x=std::max(0,-dx);x<width && x+dx<width;++x)if(from[x]!=clear)to[x+dx]=lit(from[x]&0xffffffu,light_);
        }
    }
    void draw(const DrawData& data,bool pad){
        const uint32_t* s=sheet_.data();
        const size_t size=static_cast<size_t>(width)*height;
        canvas.assign(size,clear);
        if(page<slide_frames){ // in place, the page has taken the button's room; the strip stays under its lower part
            layer_.assign(size,clear);
            const Rect home=button_at(at_);
            draw_button(s,layer_,home);
            lay(button_place().x-home.x);
        }
        const Strip strip=strip_layout(s,at_);strip_=strip.box;
        if(strip.box.w){
            layer_.assign(size,clear);
            draw_strip(s,layer_,strip,panel_);
            lay(slide_offset(strip.box.x,shown));
        }
        if(page){
            layer_.assign(size,clear);
            draw_page(s,layer_,data,pad);
            lay(slide_offset(page_rect.x,page));
        }
    }
};
} // namespace viewer_clan_page
