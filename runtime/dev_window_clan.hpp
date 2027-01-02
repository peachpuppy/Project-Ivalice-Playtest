#pragma once
#include "dev_clan_name.hpp"
#include "dev_clan_emblem.hpp"
#include "dev_clan_law_list.hpp"
#include "dev_picture_limits.hpp"
#include "dev_quest_numbers.hpp"
#include "dev_quest_signs.hpp"
#include "dev_scroll_bar.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_law.hpp"
#include <algorithm>
#include <string>
#include <vector>

// One native-sized pixel grid for all the text and icons. Only the surrounding
// parchment is extended. Both paint and stylus mapping use the same lower crop.
namespace viewer_clan {
using viewer_layout::Rect;
constexpr int width=384,height=216;

// The pages draw with these, so a place that lies outside of the picture in the middle of a page change is left out.
using picture_limits::ds_pixel;
inline void paint(std::vector<uint32_t>& canvas,int x,int y,uint32_t color){
    picture_limits::set_pixel(canvas,width,height,x,y,color);
}
// False for a page that was announced and has nothing to show yet: its canvas has no pixels.
inline bool is_drawn(const std::vector<uint32_t>& canvas){
    return canvas.size()>=static_cast<size_t>(width)*height;
}
enum class Page {home,quest_list,quest_report,other,ledger};
struct QuestCatalog;
struct DrawData {
    const viewer_law::Assets* assets=nullptr;
    const QuestCatalog* catalog=nullptr;
    int home_row=-1;
    dev_quest_numbers::ListInView list{}; // what the Quest List or the Clan Primer has in view
    std::string clan_name{};              // for the texts that name the clan
    viewer_law_list::LawList laws{}; // Laws or Clan Privileges, when one of them is open
    // A fixed word of our pages in the player's language (dev_game_words.hpp).
    const char* word(viewer_words::Word w)const{return assets?assets->words[w]:viewer_words::places[w].english;}
    const char* word(viewer_words::Word w,const char* english)const{return assets?assets->words.say(w,english):english;}
    dev_game_language::Language language()const{return assets?assets->words.language:dev_game_language::Language::english;}
};
struct Piece {Rect source;int x,y;int touch_zoom=1;};
struct Layout {
    std::vector<Piece> pieces;
    void map(Rect src,int x,int y,int zoom=1){pieces.push_back({src,x,y,zoom});}
};
inline viewer_layout::Point touch(const Layout& layout,int w,int h,int x,int y){
    if(x<0 || y<0 || x>=w || y>=h)return {};
    const int cx=static_cast<int>(int64_t(x)*width/w),cy=static_cast<int>(int64_t(y)*height/h);
    for(auto i=layout.pieces.rbegin();i!=layout.pieces.rend();++i){
        const int dx=cx-i->x,dy=cy-i->y;
        const int z=i->touch_zoom;
        if(z>0 && dx>=0 && dy>=0 && dx/z<i->source.w && dy/z<i->source.h)
            return {i->source.x+dx/z,192+i->source.y+dy/z};
    }
    return {};
}
inline void copy(const uint32_t* src,Piece piece,std::vector<uint32_t>& canvas){
    const Rect r=piece.source;
    for(int y=0;y<r.h;++y)
        picture_limits::copy_ds_row(src,r.x,r.y+y,canvas,width,height,piece.x,piece.y+y,r.w);
}
// The right rim of the command list, as wide as its words are: column 83 in English, 107 in Spanish, 109 in French.
inline int home_edge(const uint32_t* lower){
    const auto rim=[&](int x,int y){
        return viewer_hud::close_to(lower[y*256+x],0xd38e45,8) && viewer_hud::close_to(lower[y*256+x+1],0x382814,8);
    };
    for(int x=80;x<116;++x)if(rim(x,54) && rim(x,172))return x;
    return -1;
}
inline int home_edge(dev_game_language::Language language){
    return language==dev_game_language::Language::spanish?107:language==dev_game_language::Language::french?109:83;
}
constexpr int narrow_list_edge = 83; // English
// Keep the same crop as the old view after the list had come to rest. The wider lists in French and
// Spanish shared a crop, even when an early save had fewer commands. Setup supplies the sheet without the list.
inline void paper(const uint32_t* wood, std::vector<uint32_t>& canvas, int edge) {
    constexpr int widest_list_edge = 110;
    constexpr int list_margin = 5;
    constexpr int header_rows = 28;
    constexpr int rim = 12;
    constexpr int source_width = 256;
    constexpr int source_height = 192;
    const int first = (edge > narrow_list_edge ? widest_list_edge : narrow_list_edge) + list_margin;
    const int last = source_width - rim;
    canvas.resize(width * height);
    for (int y = 0; y < height; ++y) {
        const int source_y = y * (source_height - 1) / (height - 1);
        for (int x = 0; x < width; ++x) {
            int source_x;
            if (y < header_rows) {
                source_x = x * (source_width - 1) / (width - 1);
            } else if (x < rim) {
                source_x = source_width - 1 - x;
            } else if (x >= width - rim) {
                source_x = source_width - (width - x);
            } else {
                source_x = first + (x - rim) * (last - first) / (width - 2 * rim - 1);
            }
            canvas[y * width + x] = wood[source_y * source_width + source_x];
        }
    }
}
inline void band(std::vector<uint32_t>& canvas,int x,int y,int w,int h,uint32_t color){
    for(int row=0;row<h;++row)picture_limits::fill_row(canvas,width,height,x,y+row,w,color);
}
// Stepped corners and quiet, continuous edges on the game's native pixel grid.
inline int rounded_inset(int row,int h,int radius){
    if(radius<=0)return 0; // square corners
    const int d=std::min(row,h-1-row);
    return d>=radius?0:(radius-d)*(radius-d)/radius;
}
inline void rounded(std::vector<uint32_t>& c,int x,int y,int w,int h,int radius,uint32_t color){
    for(int r=0;r<h;++r){
        const int inset=rounded_inset(r,h,radius);
        band(c,x+inset,y+r,w-2*inset,1,color);
    }
}
constexpr int card_outer_radius = 6;
constexpr int card_inner_radius=4;
inline void card(std::vector<uint32_t>& c,int x,int y,int w,int h){
    rounded(c,x,y,w,h,card_outer_radius,0x91623e);
    rounded(c,x+1,y+1,w-2,h-2,5,0xf2d394);
    rounded(c,x+2,y+2,w-4,h-4,card_inner_radius,0xe8cc90);
}
// A missing or older asset file keeps the plain backing for the entire visit, including fades.
inline void system_paper(const uint32_t* wood, std::vector<uint32_t>& canvas,
                         dev_game_language::Language language = dev_game_language::Language::english) {
    if (wood) {
        paper(wood, canvas, home_edge(language));
        return;
    }
    canvas.assign(width * height, 0x6d3c14);
    rounded(canvas, 4, 0, width - 8, height, 4, 0x965d2c);
    rounded(canvas, 8, 2, width - 16, height - 4, 4, 0xae7d3c);
}
// The layers of the font's letters, in the order they are drawn. Texts that stand close together are drawn layer by layer:
// first all their outlines, last all their strokes. Then no outline covers a stroke of a neighbour.
enum LetterLayer { outline_layer = 1, shadow_layer, ink_layer };
// One layer of a text. `steps`: the columns from each letter to the next one, where they are not the font's own.
inline int letters(std::vector<uint32_t>& canvas, const DrawData& data, int x, int y, const std::string& text, int layer,
                   uint32_t colour, const std::vector<int>* steps = nullptr) {
    if (!data.assets || !data.assets->font.ok()) {
        return x;
    }
    constexpr int cell = 16;
    const auto& font = data.assets->font;
    for (size_t i = 0; i < text.size(); ++i) {
        const int glyph = font.index(viewer_law::codepoint(static_cast<unsigned char>(text[i])));
        for (int dy = 0; dy < cell && y + dy < height; ++dy) {
            for (int dx = 0; dx < cell && x + dx < width; ++dx) {
                if (y + dy >= 0 && x + dx >= 0 && font.level(glyph, dx, dy) == layer) {
                    paint(canvas, x + dx, y + dy, colour);
                }
            }
        }
        x += steps ? (*steps)[i] : font.advance(glyph);
    }
    return x;
}
inline int label(std::vector<uint32_t>& c,const DrawData& data,int x,int y,const std::string& text,
                 uint32_t outline,uint32_t shadow,uint32_t ink){
    letters(c, data, x, y, text, outline_layer, outline);
    letters(c, data, x, y, text, shadow_layer, shadow);
    return letters(c, data, x, y, text, ink_layer, ink);
}
// The dark strokes of a text in its cells, without the outline and shadow the font also has.
inline viewer_layout::Rect text_ink(const DrawData& data,const char* text){
    int x0=99,y0=99,x1=-1,y1=-1,pen=0;
    if(data.assets && data.assets->font.ok())for(;*text;++text){
        const auto& f=data.assets->font;
        const int glyph=f.index(viewer_law::codepoint(*text));
        for(int y=0;y<16;++y)for(int x=0;x<16;++x)if(f.level(glyph,x,y)==3){
            x0=std::min(x0,pen+x);x1=std::max(x1,pen+x);y0=std::min(y0,y);y1=std::max(y1,y);
        }
        pen+=f.advance(glyph);
    }
    return x1<0?viewer_layout::Rect{}:viewer_layout::Rect{x0,y0,x1-x0+1,y1-y0+1};
}
// A key's white badge: round for one letter, longer for two, always three clear pixels on both sides of the strokes.
constexpr int badge_h=12;
inline int badge_width(const DrawData& data,const char* key){
    const int ink=text_ink(data,key).w,w=std::max(badge_h,ink+8);
    return w+((w-ink)&1);
}
inline void draw_badge(std::vector<uint32_t>& c,const DrawData& data,int x,int y,const char* key){
    const int w=badge_width(data,key);
    rounded(c,x,y,w,badge_h,3,0x201c18);rounded(c,x+1,y+1,w-2,badge_h-2,2,0xffffef);
    if(!data.assets || !data.assets->font.ok())return;
    // Only the strokes, centred by their own pixels: an outline or a shadow would run over the ring.
    const viewer_layout::Rect ink=text_ink(data,key);
    const auto& f=data.assets->font;
    int pen=x+(w-ink.w)/2-ink.x;const int top=y+(badge_h-ink.h)/2-ink.y;
    for(;*key;++key){
        const int glyph=f.index(static_cast<unsigned char>(*key));
        for(int j=0;j<16;++j)for(int i=0;i<16;++i)
            if(f.level(glyph,i,j)==3)paint(c,pen+i,top+j,0x201c18);
        pen+=f.advance(glyph);
    }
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
// Where the DS top screen writes the date and the auction countdown. The last row of each holds the outline under
// tails and brackets, as in "rojibril", "pourpraire" and "jour(s)".
constexpr Rect calendar_date_area{36, 163, 114, 13};
constexpr Rect calendar_countdown_area{36, 177, 204, 11};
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
// dark: the countdown's green words in the ink of its figures and of the date.
inline void calendar_line(const uint32_t* upper,std::vector<uint32_t>& canvas,Rect ink,int left,int top,bool countdown,bool dark=false){
    for(int y=ink.y;y<ink.y+ink.h;++y){
        int first=ink.x+ink.w,last=ink.x-1;
        for(int x=ink.x;x<ink.x+ink.w;++x)if(calendar_outline(upper[y*256+x]&0xffffffu,countdown)){
            first=std::min(first,x);last=x;
        }
        for(int x=first;x<=last;++x){
            const uint32_t pix=upper[y*256+x],rgb=pix&0xffffffu;
            if(calendar_outline(rgb,countdown) || rgb==0xdbd3cb || (countdown && rgb==0xb2cb82))
                paint(canvas,left+x-ink.x,top+y-ink.y,!dark?pix:calendar_outline(rgb,countdown)?0x381818:0xdbd3cb);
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
    if(!data.assets || !data.assets->font.ok() || !line.w || data.language()!=dev_game_language::Language::english)
        return {}; // French and Spanish: the game's own line is copied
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
// The clan sheet of the DS top screen, drawn on paper: name, statistics, talents, CP and Gil. One drawing for
// Clan Home (offset 0,0) and for the clan page on the area map (dev_window_clan_page.hpp).
// aside: how far the name and the statistics stand to the right, beside a wider command list.
inline void clan_block(const uint32_t* upper,std::vector<uint32_t>& canvas,int ox=0,int oy=0,int aside=0){
    for(int y=7;y<24;++y)for(int x=41;x<148;++x){
        const uint32_t pix=upper[y*256+x],rgb=pix&0xffffffu;
        if(rgb==0x381818 || rgb==0xdbd3cb)paint(canvas,x+105+ox+aside,y+15+oy,pix);
    }
    // Exclude the green backing of the old stats panel, leaving its native
    // ink, dimmed labels, coloured bullets and variable totals on the ledger.
    for(int y=47;y<153;++y)for(int x=11;x<145;++x){
        if(y<61 && x<36)continue;
        const uint32_t pix=upper[y*256+x],rgb=pix&0xffffffu;
        const int r=(rgb>>16)&255,g=(rgb>>8)&255,b=rgb&255;
        if(r>=119 && g>=r && g>b)continue;
        paint(canvas,104+x+ox+aside,y+16+oy,pix);
    }
    // Animated stat bullets pass through green hues also used by the backing.
    // Copy their original eight-pixel silhouettes, independent of their hue.
    for(const int sy:{68,108,124,140}){
        const int sx=sy==68?12:11;
        constexpr int inset[]={2,1,0,0,0,0,1,2};
        for(int row=0;row<8;++row)
            copy(upper,{{sx+inset[row],sy+row,8-2*inset[row],1},104+sx+inset[row]+ox+aside,16+sy+row+oy},canvas);
    }
    // Keep all four talent rows and every digit. Their original base paper
    // matches the common ledger, including the gold space between bars.
    for(int y=20;y<34;++y)for(int x=155;x<256;++x)
        if((upper[y*256+x]&0xffffffu)==0x9a4130)
            paint(canvas,266+x-155+ox,25+y-20+oy,0xffdda2);
    copy(upper,{{155,36,101,100},266+ox,49+oy},canvas);
    for(int y=140;y<168;++y)for(int x=155;x<256;++x){
        const uint32_t v=upper[y*256+x]&0xffffffu;
        if(v!=0xd3c379 && v!=0xb2a269)paint(canvas,266+x-155+ox,153+y-140+oy,v);
    }
}
// The date and the auction countdown on a card's bottom line (`bottom`: the card's lower edge). When both do not
// fit between `left` and `right`, the date moves to its own line above the footer rule (true).
inline bool clan_dates(const uint32_t* upper,std::vector<uint32_t>& canvas,const DrawData& data,int left,int right,int bottom){
    const Rect date=calendar_ink(upper,calendar_date_area,false);
    const Rect countdown=calendar_ink(upper,calendar_countdown_area,true);
    const std::string notice=auction_text(upper,data,countdown);
    int pixels=0;
    for(unsigned char ch:notice)pixels+=data.assets->font.advance(data.assets->font.index(viewer_law::codepoint(static_cast<char>(ch))));
    const int days=notice.empty()?countdown.w:pixels;
    const bool together=!days || date.w+8+days<=right-left;
    calendar_line(upper,canvas,date,left,together?bottom-16:bottom-35,false);
    if(notice.empty())calendar_line(upper,canvas,countdown,right-countdown.w,bottom-15,true,
                                       data.language()!=dev_game_language::Language::english);
    else label(canvas,data,right-pixels,bottom-19,notice,0x381818,0x381818,0xdbd3cb);
    return !together;
}
// The panel the commands stand on. Longer words need a wider one.
constexpr uint32_t home_list_ground = 0xa85b3d;
// The first row of the list's heading. Only the outline of an accent reaches it (the U of the Spanish heading);
// the rest is the DS frame.
constexpr int home_heading_top = 42;
constexpr uint32_t home_heading_outline = 0x551c1c;
constexpr Rect home_list_panel(int edge) {
    return edge > narrow_list_edge ? Rect{8, 47, 103, 134} : Rect{12, 47, 89, 134};
}
// lower: null while the game shows no list yet; then there is no panel either.
// known_edge: the list's rim, when it is known better than from the picture.
inline void home_ledger(const uint32_t* upper,const uint32_t* lower,std::vector<uint32_t>& canvas,
                        const DrawData& data,Layout& hits,int known_edge=-1){
    // Draw the live command ink and selection on the same copper panel as the other lists.
    int edge=known_edge>=0?known_edge:lower?home_edge(lower):-1;
    if(edge<0)edge=home_edge(data.language());
    const bool wide=edge>narrow_list_edge; // longer words: the list reaches to both sides, and the statistics make room for it
    const int list_x=wide?5:12,aside=wide?4:0;
    const Rect panel=home_list_panel(edge);
    if(lower)rounded(canvas,panel.x,panel.y,panel.w,panel.h,4,home_list_ground);
    // Close four blank scanlines between the command groups. This leaves
    // the native Laws lettering and its selector above the footer rule.
    for(const Piece& group:{Piece{{0,40,edge+1,92},list_x,44},Piece{{0,136,edge+1,45},list_x,136}}){
        if(!lower)break; // cold Clan entry: stats are ready; the command list is still sliding
        for(int row=0;row<group.source.h;++row){
            const int y=group.source.y+row;
            if(y<home_heading_top || y>180)continue;
            for(int x=4;x<edge-(wide?3:0);++x){
                const uint32_t pix=lower[y*256+x],r=(pix>>16)&255,g=(pix>>8)&255;
                if(y==home_heading_top && (pix&0xffffffu)!=home_heading_outline)continue;
                if(r<120 || r>222 || g>r)paint(canvas,group.x+x,group.y+row,pix);
            }
        }
        hits.map(group.source,group.x,group.y);
    }
    band(canvas,wide?113:104,48,1,130,0xb98e53);
    band(canvas,259,48,1,130,0xb98e53);
    crest(upper,canvas,104+aside,15);
    clan_block(upper,canvas,0,0,aside);
    // The totals sit in their own footer column so both date fields can use the entire bottom line.
    clan_dates(upper,canvas,data,17,367,202);
}

#include "dev_window_clan_pills.hpp"
#include "dev_window_clan_ledger.hpp"
#include "dev_window_clan_report.hpp"
#include "dev_window_clan_quests.hpp"
#include "dev_window_clan_territory.hpp"

inline Page page(const uint32_t* upper,const uint32_t* lower,const DrawData& data={}){
    const auto matches=[&](int x,int y,uint32_t rgb){return viewer_hud::close_to(lower[y*256+x],rgb,6);};
    if(viewer_hud::clan_menu(upper,lower) && matches(6,45,0x551c1c) && matches(2,54,0xaa5134))return Page::home;
    if(report_page(lower))return Page::quest_report;
    if(quests_page(lower,data.language()))return Page::quest_list;
    if(loot_ledger(lower) || data.laws.open)return Page::ledger;
    return Page::other;
}
inline void compose(const uint32_t* upper,const uint32_t* lower,std::vector<uint32_t>& canvas,
                    const uint32_t* wood=nullptr,const DrawData& data={},Layout* mapped=nullptr){
    Layout local;
    Layout& hits=mapped?*mapped:local;
    hits.pieces.clear();
    const Page p=page(upper,lower,data);
    const bool is_territory = p == Page::other && territory_page(lower);
    system_paper(wood, canvas, data.language());
    if(p!=Page::other)shell(canvas);
    switch(p){
        case Page::home:home_ledger(upper,lower,canvas,data,hits);break;
        case Page::quest_report:draw_report(upper,lower,canvas,hits,data);break;
        case Page::quest_list:draw_quests(upper,lower,canvas,hits,data);break;
        case Page::ledger:draw_ledger(upper,lower,canvas,hits,data);break;
        case Page::other:
            if (is_territory) {
                draw_territory(upper, lower, canvas, hits, data);
            }
            break;
    }
}
} // namespace viewer_clan
