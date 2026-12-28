#pragma once
#include "dev_party_equipment_state.hpp"
#include "dev_fitting_slots.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_item_cards.hpp"
#include "dev_box_content.hpp"
#include "dev_scroll_bar.hpp"
#include "dev_element_sign.hpp"
#include "dev_picture_limits.hpp"

namespace viewer_party_equipment {
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_fitting_room::Tracker;
using viewer_jobs_cards::box;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_shop_cards::Canvas;
using viewer_shop_cards::ink;

inline bool lettering(uint32_t p){return p==0xcfe7df || p==0x1c243c;}
inline void pixels(const uint32_t* source,Canvas& c,Rect r,int x,int y){
    ink(source,c,r,x,y,[](uint32_t){return true;});
}
// Expand touch targets using pieces of the original widget. Every touch still
// goes through the game's normal input path, including the shoulder pair.
inline void target(Layout& hits,Rect source,Rect dest){
    for(int y=0;y<dest.h;y+=source.h)for(int x=0;x<dest.w;x+=source.w)
        hits.map({source.x,source.y,std::min(source.w,dest.w-x),std::min(source.h,dest.h-y)},dest.x+x,dest.y+y);
}
inline void control(Canvas& c,Layout& hits,const uint32_t* lower,Rect glyphs,Rect dest,int key_width){
    viewer_shop_cards::button_body(c,dest.x,dest.y,dest.w);
    const int x=dest.x+(dest.w-glyphs.w)/2,y=dest.y+(16-glyphs.h)/2;
    ink(lower,c,glyphs,x,y,lettering);
    ink(lower,c,{glyphs.x,glyphs.y,key_width,glyphs.h},x,y,[](uint32_t p){
        return p==0 || p==0xffffef || p==0x6d6d5d || p==0xaeae96;
    });
    target(hits,glyphs,dest);
}

// The last lettered column of a word that starts right of column `from`; no gap inside a label is wider than 6.
inline int word_end(const uint32_t* lower,int from,int y){
    int last=from;
    for(int x=from+1;x<256 && x-last<=6;++x)for(int j=0;j<13 && last!=x;++j)if(lettering(px(lower,x,y+j)))last=x;
    return last;
}
// A button's key and word in the player's language, from one column before the key to one column after the word.
// `english` is where they stand in English: another word is longer or shorter, and as the DS button always runs to the
// screen's edge, its key stands elsewhere too (Remove Equipment 157, "Retirer" 167).
inline Rect round_label(const uint32_t* lower,Rect english){
    const int y=english.y;
    for(int x=140;x<200;++x){
        if(px(lower,x+5,y)!=0 || px(lower,x+6,y+1)!=0xffffef || px(lower,x,y+5)!=0 || px(lower,x+2,y+5)!=0xffffef ||
           px(lower,x+9,y+5)!=0xffffef || px(lower,x+11,y+5)!=0)continue;
        const int last=word_end(lower,x+11,y);
        if(last>x+11)return {x-1,english.y,std::min(256,last+2)-(x-1),english.h};
    }
    return english;
}
inline Rect shoulder_label(const uint32_t* lower,Rect english){
    if(px(lower,4,179)!=0xffffef || px(lower,20,179)!=0xffffef)return english;
    const int last=word_end(lower,33,english.y);
    return last>33?Rect{english.x,english.y,last+2-english.x,english.h}:english;
}
// The button's body with the same margins around another word; the side at `right` or the left side stays in place.
inline Rect fitted(Rect body,Rect english,Rect label,bool right){
    const int w=body.w+label.w-english.w;
    return {right?body.x+body.w-w:body.x,body.y,w,body.h};
}
inline void item_info_control(Canvas& c,Layout& hits,const uint32_t* lower){
    constexpr Rect english{0,177,78,13};
    const auto label=shoulder_label(lower,english);
    control(c,hits,lower,label,fitted({3,199,94,16},english,label,false),34);
}

constexpr Rect status_panel{250,3,131,148};
inline void status(Canvas& c,const DrawData& d,const Tracker& t,const uint32_t* upper,Rect panel=status_panel){
    box(c,panel.x,panel.y,panel.w,panel.h,0x123851,0x74bfd2,0x064a75);
    viewer_clan::rounded(c,panel.x+3,6,panel.w-6,15,2,0x063451);
    std::string name=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
    // Some race/job names are wider than the single line in the proposal.
    // The upper screen already has complete compact identity lettering.
    const bool one_line=viewer_shop_cards::advance(d,name)+viewer_shop_cards::advance(d,t.job_name)<=113;
    if(one_line){
        viewer_jobs_cards::text(c,d,256,5,name);
        viewer_jobs_cards::right(c,d,376,5,t.job_name,0xcfe7df);
    }else{
        pixels(upper,c,{0,0,123,13},255,5);
        pixels(upper,c,{23,16,99,13},255,18);
    }
    const int offset=one_line?0:8;
    pixels(upper,c,{0,44,121,29},255,23+offset);
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::race_silhouette(t.unit.race),254,58+offset);
    constexpr int source_y[]={78,91,104,117,134,147,160,173};
    for(int i=0;i<8;++i){
        const int y=54+11*i+offset;
        ink(upper,c,{3,source_y[i],91,12},255,y,[](uint32_t p){
            return p==0x20b2cb || p==0x1079a2 || p==0x61fbfb || p==0x003059 ||
                   ((p>>16)>180 && ((p>>8)&255)>150 && (p&255)<90);
        });
        ink(upper,c,{97,source_y[i],26,12},351,y,[](uint32_t p){
            return p==0x081828 || p==0x28d3e3 || p==0xeb8271;
        });
    }
    // Native comparison arrows can be drawn across MVP. Its two remaining
    // edge colours distinguish the badge even under a signed change.
    int badge=0,covered=0;
    for(int y=176;y<184;++y)for(int x=98;x<124;++x){
        const auto p=px(upper,x,y);
        badge+=p==0x00a2aa || p==0x006992 || p==0x008aa2;
        covered+=p==0x081828 || p==0x28d3e3 || p==0xeb8271;
    }
    if(badge>=24){
        const int by=92+offset;
        if(!covered)pixels(upper,c,{98,176,26,8},254,by);
        else{
            viewer_clan::rounded(c,254,by-1,25,10,1,0x008aa2);
            const char* badge_word=d.word(viewer_words::mvp); // in the middle of the badge, where "MVP" fills it
            const int room=viewer_shop_cards::advance(d,"MVP")-viewer_shop_cards::advance(d,badge_word);
            viewer_jobs_cards::text(c,d,256+std::max(0,room/2),by-3,badge_word,0x00b5bd,0x005c78);
        }
    }
}
inline void gear_heading(Canvas& c,const DrawData& d,int x,int y){
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_equipment_1,x,y);
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_equipment_2,x+32,y);
}
// v0.4.3 B + rework (owner, Dec 12): the card stands on the game's own roster picture at the one placement every Unit
// Info card uses (viewer_jobs::roster_scene, frame 1:1 at (0,+24); the game's portrait and HP card at the left edge are
// part of it), no painted floor. Slots page in the approved mock-up's arrangement, clear of the units (canvas x 0-209
// from y 118 on this screen), the portrait and the HP card: ABILITIES of the highlighted item in a column at the top left,
// the slot list beside it, the status panel at the right with Remove / Help under it.
constexpr Rect remove_pill{271,155,110,16},help_pill{318,174,63,16},close_help_pill{305,174,76,16};
constexpr Rect remove_label{156,161,96,14},help_key{166,177,36,13};
constexpr int slot_row_y=19;  // canvas row of slot 0 (16 apart); Optimize at slot_row_y+80

// Where the three cards at the top stand. `row_x` and `ability_x` are where the rows in them begin.
struct SlotsPlaces {
    Rect list, abilities, status;
    int row_x, ability_x;
};
constexpr SlotsPlaces usual_slots{{129, 2, 118, 116}, {3, 3, 123, 107}, status_panel, 136, 6};
// For a unit with a very long item name the cards stand closer together, one column apart, and the list is as wide as the
// longest name needs: 94 columns in English, French and Spanish.
constexpr SlotsPlaces long_name_slots{{126, 2, 125, 116}, {3, 3, 122, 107}, {252, 3, 129, 148}, 129, 5};

// Chosen by all the unit's names and not by the highlighted one, so nothing moves while the cursor does.
inline const SlotsPlaces& slots_places(const DrawData& data, const Tracker& unit) {
    constexpr int longest_usual_name = 80;
    for (const viewer_shop::Item& item : unit.equipment) {
        if (item.ok && viewer_shop_cards::advance(data, item.name) > longest_usual_name) {
            return long_name_slots;
        }
    }
    return usual_slots;
}

// The DS column of the list's lit left edge. The game moves it to the left when an item's name is longer than 88 columns.
inline int slot_panel_edge(const uint32_t* lower) {
    constexpr int below_rows = 150;
    constexpr int usual_edge = 132;
    constexpr uint32_t dark = 0x0c0c24, lit = 0x34beff, ground = 0x3c6dd7;
    for (int x = 110; x < usual_edge; ++x) {
        if (px(lower, x - 1, below_rows) == dark && px(lower, x, below_rows) == lit &&
            px(lower, x + 1, below_rows) == ground) {
            return x;
        }
    }
    return usual_edge;
}

inline void slots(Canvas& c,Layout& hits,const DrawData& d,const State& s,const uint32_t* lower,
                  const SlotsPlaces& places=usual_slots){
    const Rect list = places.list;
    box(c,list.x,list.y,list.w,list.h,0x103850,0x76a5f4,0x3973c9);
    gear_heading(c,d,list.x+6,list.y+6);
    const int panel_edge = slot_panel_edge(lower);
    const int row_right = list.x + list.w - 2;
    for(int i=0;i<6;++i){
        const int sy=i<5?53+i*16:135,dy=slot_row_y+(i<5?i*16:80),h=i<5?16:14;
        if (i == s.row) {
            const int margin = places.row_x > list.x + 3 ? 4 : 2; // the closer list has no more room beside its rows
            viewer_clan::rounded(c, list.x + margin, dy, list.w - 2 * margin, h, 3, 0x31ace0);
        }
        const Rect content{panel_edge + 3, sy, row_right - places.row_x, h}; // cursor, icon and name
        ink(lower, c, content, places.row_x, dy, viewer_fitting_slots::is_letter);
        target(hits, content, {places.row_x, dy, content.w, h});
    }
    // X is absent on empty slots and Optimize. Read the current control
    // instead of drawing an available-looking Remove command on every row.
    bool remove=false;
    for(int y=162;y<174;++y)for(int x=172;x<248;++x)remove|=px(lower,x,y)==0xcfe7df;
    if(remove){
        const auto label=round_label(lower,remove_label);
        control(c,hits,lower,label,fitted(remove_pill,remove_label,label,true),13);
    }
    const auto label=round_label(lower,help_key);
    control(c,hits,lower,label,fitted(help_pill,help_key,label,true),13);
}
constexpr int left_w=246; // the boxes at x 3: their ground holds the longest line about an item, 241 columns with its outline
inline void inventory_header(Canvas& c,Layout& hits,const uint32_t* lower,bool wide_header){
    const int left=wide_header?64:5,top=wide_header?4:2;
    box(c,wide_header?2:3,wide_header?1:0,wide_header?380:left_w,wide_header?25:24,0x112f42,0x739092,0x395c6c);
    // The narrow card leaves some of the free columns between the kind's name and its icons out. Three stay between the
    // longest name and the first icon, and three between the arrow and the edge of the box.
    constexpr int name_end=119,columns_left_out=15;
    const int icons=wide_header?256:std::clamp(viewer_kind_bar::KindBar(lower).first_icon(),name_end,136);
    const int icons_shift=left-columns_left_out,split=wide_header?256:name_end;
    pixels(lower,c,{0,4,split,16},left,top+4);
    if(!wide_header)pixels(lower,c,{icons,4,256-icons,16},icons+icons_shift,top+4);
    // The selected category rises above the DS title bar. Its first rows
    // share the scanline with the room and the old top rule. Subtract that
    // backing using the empty part of the very same row.
    for(const int y:{0,1,2,3,20}){
        std::array<uint32_t,32> backing{};
        for(int i=0;i<32;++i)backing[i]=px(lower,64+i,y);
        for(int x=0;x<256;++x){
            if(!wide_header && x>=split && x<icons)continue;
            const auto colour=px(lower,x,y);
            if(std::find(backing.begin(),backing.end(),colour)==backing.end())
                picture_limits::set_page_pixel(c,x+(!wide_header && x>=icons?icons_shift:left),top+y,colour);
        }
    }
    hits.map({0,0,split,21},left,top);
    if(!wide_header)hits.map({icons,0,256-icons,21},icons+icons_shift,top);
}
// The words under the list, line by line as the game sets them: its kind and element, an effect, up to three lines about
// it. The most of any item is four lines, in 134 of 411 items in English (three about the item, or an effect and two).
// `base` is the row the letters stand on. Letters reach 8 rows over it, brackets and accents up to 10, a "g" 2 below.
struct ItemWords {
    struct Line {int first=0,base=0,last=0;};
    std::array<Line,4> line{};
    int count=0;
    bool known=true; // false: more lines than any item has
    explicit ItemWords(const uint32_t* lower){
        int above=0,drop=0;bool in=false;
        for(int y=113;y<=174;++y){
            int now=0;
            if(y<174)for(int x=4;x<=251;++x)now+=px(lower,x,y)==0xcfe7df;
            if(now && !in && count && line[count-1].last-line[count-1].first<3 && y-line[count-1].last<=3){
                --count;above=now;drop=0;in=true;continue; // only dots or accents so far: the letters under them belong to them
            }
            if(now && !in){
                if(count==4){known=false;return;}
                line[count]={y,y,y};above=now;drop=0;in=true;continue;
            }
            if(!in)continue;
            if(above-now>drop){drop=above-now;line[count].base=y-1;} // most letters end here
            above=now;
            if(now)line[count].last=y;
            else{++count;in=false;}
        }
    }
};
inline bool item_words(Canvas& c,const uint32_t* lower,int top,int end){
    const ItemWords words(lower);
    if(!words.known)return false;
    if(!words.count)return true;
    // 13 rows a line where there is room, as on the DS; four lines share what there is.
    int first=top+13,room=end-6-first;
    if(13*(words.count-1)>room){first=top+2+words.line[0].base-words.line[0].first;room=end-6-first;}
    const int steps=std::max(1,words.count-1),way=std::min(13*(words.count-1),room);
    if(way<11*(words.count-1))return false; // closer, a letter's tail would touch an accent under it
    // Outlines first: where two lines are close no letter loses a row to the outline of its neighbour.
    for(const uint32_t colour:{0x1c243cu,0xcfe7dfu})for(int i=0;i<words.count;++i){
        const auto& l=words.line[i];
        const Rect from{4,l.first-1,246,l.last-l.first+3};
        const int y=first+way*i/steps-(l.base-from.y);
        // The longest lines reach column 249 with their outline. Beyond that a letter would be lost.
        int left=256;
        for(int yy=0;yy<from.h;++yy)for(int x=4;x<=251;++x)if(lettering(px(lower,x,from.y+yy))){
            if(x>=250)return false;
            left=std::min(left,x);
        }
        // Lines about the item stand 3 columns further right than its kind on the DS; here all begin at the same column.
        const int to=from.x-(left>=9?3:0);
        ink(lower,c,from,to,y,[&](uint32_t p){return p==colour;});
        if(i>1 || colour!=0xcfe7df)continue;
        for(int x=from.x,last=-1;x<from.x+from.w;++x){
            bool letter=false;
            for(int yy=0;yy<from.h && !letter;++yy)letter=lettering(px(lower,x,from.y+yy));
            if(!letter)continue;
            if(last>=0 && x-last-1>viewer_element_sign::widest_word_space)
                ink(lower,c,{last+1,l.base-11,x-last-1,15},to+last+1-from.x,y+l.base-11-from.y,viewer_element_sign::is_sign);
            last=x;
        }
    }
    return true;
}
constexpr int details_end=154,strip_y=155;
// The game's list has a row every 18 pixels, and an item's picture is 16 pixels high. The first picture begins one row
// higher in French and Spanish than in English. The dark heading over the list tells which: only the English one still
// covers row 35. Compared with the heading itself, so that a dimmed screen gives the same answer.
inline int first_picture_y(const uint32_t* lower_screen) {
    constexpr int heading_y = 31, last_english_heading_y = 35;
    for (const int x : {20, 30, 90}) {
        if (px(lower_screen, x, last_english_heading_y) != px(lower_screen, x, heading_y)) {
            return 38;
        }
    }
    return 39;
}
// The list's box begins on canvas row 24. Its heading ends right over the first row of the list.
constexpr int list_box_y = 24, list_rows_y = 37;

// The words over the list, on their dark band. In French the band is low, and an accent reaches the box's upper edge.
inline void inventory_heading(Canvas& canvas, const uint32_t* lower_screen) {
    constexpr int edge_y = 23;
    const int end_y = first_picture_y(lower_screen) - 3;
    const int down = list_rows_y - end_y;
    const int first_y = std::max(edge_y + 1, list_box_y + 2 - down); // under the two rows of our box's own edge
    // The edge's light line shines through a little differently in every column. Only an accent on it is dark.
    const auto is_accent = [](uint32_t pixel) { return (pixel >> 8 & 255) < 0x40; };
    for (const auto [from_x, columns, to_x] : {std::array{17, 129, 6}, std::array{146, 90, 154}}) {
        ink(lower_screen, canvas, {from_x, edge_y, columns, 1}, to_x, edge_y + down, is_accent);
        pixels(lower_screen, canvas, {from_x, first_y, columns, end_y - first_y}, to_x, first_y + down);
    }
    for (int y = first_y; y < end_y; ++y) {
        viewer_clan::band(canvas, 135, y + down, 19, 1, px(lower_screen, 141, y));
    }
}

// The bar's column on the DS's lower screen.
inline int inventory_bar_column(const uint32_t* lower_screen) {
    constexpr int english_column = 229;
    const int wide_row = first_picture_y(lower_screen) - 1 + viewer_scroll_bar::arrow_rows - 1;
    return viewer_scroll_bar::left_column(lower_screen, wide_row, english_column);
}

// The bar beside the list, with a free row over it and one between it and the lower edge of the list's box.
inline void inventory_scroll_bar(Canvas& canvas, Layout& hits, const uint32_t* lower_screen, int rows_end) {
    constexpr int ds_rows = 72, wide_x = 234, wide_y = list_rows_y + 1;
    const int ds_y = first_picture_y(lower_screen) - 1;
    const int ds_x = inventory_bar_column(lower_screen);
    const int rows = rows_end - 1 - wide_y;
    for (int row = 0; row < rows; ++row) {
        const Rect source{ds_x, ds_y + viewer_scroll_bar::source_row(row, ds_rows, rows), viewer_scroll_bar::arrow_columns, 1};
        ink(lower_screen, canvas, source, wide_x, wide_y + row, viewer_scroll_bar::is_bar_pixel);
        hits.map(source, wide_x, wide_y + row);
    }
}
inline bool inventory(Canvas& c,Layout& hits,const State& s,const uint32_t* lower){
    const int count=std::min(4,s.length-s.first);
    if(count<=0 || s.row<s.first || s.row>=s.first+count)return false;
    inventory_header(c,hits,lower,false);
    const int details_y=std::max(77,39+16*count);
    box(c,3,list_box_y,left_w,details_y-list_box_y,0x15384e,0x759cea,0x3861ba);
    const bool has_scroll_bar=s.length>4;
    const int numbers_w=has_scroll_bar?inventory_bar_column(lower)-146:90;
    inventory_heading(c,lower);
    for(int i=0;i<count;++i){
        const int sy=first_picture_y(lower)+18*i,dy=list_rows_y+16*i,h=16;
        pixels(lower,c,{17,sy,129,h},6,dy);
        for(int y=0;y<h;++y)viewer_clan::band(c,135,dy+y,19,1,px(lower,141,sy+y));
        pixels(lower,c,{146,sy,numbers_w,h},154,dy);
        target(hits,{19,sy,206,h},{6,dy,225,h});
    }
    if(has_scroll_bar)inventory_scroll_bar(c,hits,lower,list_rows_y+16*count);
    box(c,3,details_y,left_w,details_end-details_y,0x173543,0x77a2a2,0x385c6b);
    if(!item_words(c,lower,details_y,details_end))return false;
    item_info_control(c,hits,lower);
    viewer_shop_cards::back(lower,c,hits,341,198);
    return true;
}

// One taught ability as the DS top screen shows it, up to the last column a name reaches: French has names of 99
// columns that end on 253 (the panel goes on to the screen's edge there).
constexpr Rect skill_row(int i){return {137,88+i*32,117,31};}

// The teal ground of the DS's ABILITIES panel. Its green and blue stay alike when the game dims the page; the room behind
// the panel is clearly blue.
inline bool is_abilities_ground(uint32_t pixel) {
    const unsigned red = (pixel >> 16) & 255;
    const unsigned green = (pixel >> 8) & 255;
    const unsigned blue = pixel & 255;
    return green > red && 4 * blue <= 5 * green && 4 * green <= 5 * blue;
}

// The panel of the DS's upper screen comes in from the right, and goes out there. How many columns it is still away from
// its place; as many as an ability row is wide when nothing of it can be seen.
inline int item_panel_distance(const uint32_t* upper_screen) {
    const Rect first_row = skill_row(0);
    constexpr int looked_at_rows = 62; // two abilities, with free ground around their names
    for (int column = 0; column < first_row.w; ++column) {
        int ground_rows = 0;
        for (int y = first_row.y; y < first_row.y + looked_at_rows; ++y) {
            if (is_abilities_ground(px(upper_screen, first_row.x + column, y))) {
                ++ground_rows;
            }
        }
        if (2 * ground_rows >= looked_at_rows) {
            return column;
        }
    }
    return first_row.w;
}

// Our card is in its place at once: what the game's panel has not uncovered yet stays empty, and never shows the room.
inline Rect part_on_item_panel(Rect source, int distance) {
    const int hidden = std::min(distance, source.w);
    return {source.x + hidden, source.y, source.w - hidden, source.h};
}

inline void draw_ability_row(Canvas& canvas, const uint32_t* upper_screen, int ability, int wide_x, int wide_y) {
    const Rect row = skill_row(ability);
    const Rect visible = part_on_item_panel(row, item_panel_distance(upper_screen));
    ink(upper_screen, canvas, visible, wide_x + visible.x - row.x, wide_y, [](uint32_t pixel) {
        const bool is_panel = pixel == 0x08b2b2 || pixel == 0x2092aa || pixel == 0x18eba2; // ground and its two edges
        return !is_panel;
    });
}

// The slots page: the DS top screen always shows the ABILITIES panel, empty or not; here it is a column of up to
// three complete rows (the game's exact AP meter, digits or MASTER stamp, A/R/P art, job badge and spelling).
inline void slot_ability_column(Canvas& c,const DrawData& d,const uint32_t* upper,int count,const SlotsPlaces& places){
    const Rect r=places.abilities;
    box(c,r.x,r.y,r.w,r.h,0x07576b,0x62cfcc,0x08b2b2);
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_1,r.x+7,r.y+3);
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_2,r.x+39,r.y+3);
    for(int i=0;i<count;++i){
        const int y=r.y+12+i*31;
        if(i)viewer_clan::band(c,r.x+5,y-1,r.w-10,1,0x148b9c);
        draw_ability_row(c,upper,i,places.ability_x,y);
    }
}
inline void item_details(Canvas& c,const DrawData& d,const Tracker& t,const uint32_t* upper,
                         bool slot,int count,const State& s,const SlotsPlaces& places=usual_slots){
    if(slot){slot_ability_column(c,d,upper,count,places);return;}
    const int y=strip_y;
    if(count){
        box(c,3,y,count==1?184:377,43,0x07576b,0x62cfcc,0x08b2b2);
        viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_1,10,y+3);
        viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_2,42,y+3);
        for(int i=0;i<count;++i){
            const int x=10+i*(count==2?187:124);
            if(i)viewer_clan::band(c,x-5,y+12,1,28,0x148b9c);
            // Copy the same complete row for mastered and unmastered skills.
            // This keeps the game's exact AP meter, digits or MASTER stamp,
            // A/R/P art, any job badge, and its full spelling together.
            draw_ability_row(c,upper,i,x,y+10);
        }
    }
    if(count>=2 && s.slot>=0 && s.slot<5){
        // A full-width strip leaves no room for the equipment box; keep its
        // "was" reminder in the strip's empty header row instead, clear of the ability's name under it.
        const auto& was=t.equipment[s.slot];
        if(was.ok && t.shown.id!=was.id && was.name[0]){
            const auto label=std::string(d.word(viewer_words::was))+was.name;
            viewer_jobs_cards::text(c,d,374-viewer_shop_cards::advance(d,label),y-2,label,0x87b9bf,0x1a4055);
        }
    }
    if(count<=1){
        const int x=count?191:3;
        box(c,x,y,381-x,43,0x15384e,0x759cea,0x3672d3);
        gear_heading(c,d,x+8,y+3);
        constexpr Rect item_name{139,56,115,17};
        const Rect visible=part_on_item_panel(item_name,item_panel_distance(upper));
        ink(upper,c,visible,x+8+visible.x-item_name.x,y+14,[](uint32_t p){return p!=0x3071db && p!=0x1859ba;});
        if(s.slot>=0 && s.slot<5){
            const auto& was=t.equipment[s.slot];
            if(was.ok && t.shown.id!=was.id && was.name[0]){
                const auto label=std::string(d.word(viewer_words::was))+was.name;
                viewer_jobs_cards::text(c,d,x+8,y+28,label,0x87b9bf,0x1a4055);
            }
        }
    }
}

// Help (Y) on the slots page, in the Jobs card's Help style: the game's own box colours and its lettering at
// the original size (complete lines, as the inventory page repacks its description), in a box at the bottom
// left over the ABILITIES strip, so the slot list, every stat and the Remove/Help controls stay visible. A long
// Help grows the box upward over the units (owner, Dec 11: "temporary covering of units can work").
// The game's box covers DS rows 4-76 (252x72 at 2,4 plus its shadow), hiding slot rows 0-1 and the top of the
// units block; the view takes those rows from the same picture without the box (dev_equipment_under_help.hpp).
constexpr int help_cover=78;
constexpr int help_least=50; // the Help box's height for up to three lines
inline bool help_box(Canvas& c,Layout& hits,const DrawData& d,const uint32_t* lower,int* drawn_h=nullptr){
    const auto area=viewer_item_cards::message_box(lower);
    if(!area.w || area.x>4 || area.y>8 || area.w<240 || !viewer_item_cards::has_message_text(lower,area))return false;
    const int top=area.y+1,rows=std::min(area.h-2,72);
    std::array<bool,72> used{};
    for(int j=0;j<rows;++j)for(int x=area.x+2;x<area.x+area.w-2;++x)
        used[j]=used[j] || viewer_box_content::is_in_blue_box(px(lower,x,top+j));
    std::vector<std::pair<int,int>> lines;
    int text=0;
    for(int j=0;j<rows;){
        if(!used[j]){++j;continue;}
        int end=j+1;while(end<rows && used[end])++end;
        // The copy keeps DS x 8-248; a line reaching beyond would lose letters.
        for(int y=j;y<end;++y)for(int x=area.x+2;x<area.x+area.w-2;++x)
            if((x<8 || x>248) && viewer_box_content::is_in_blue_box(px(lower,x,top+y)))return false;
        lines.push_back({j,end});text+=end-j+1;j=end;
    }
    if(lines.empty())return false;
    const int h=std::max(help_least,text+7),y=211-h;
    if(drawn_h)*drawn_h=h;
    box(c,3,y,244,h,0x123449,0x75dfd7,0x247d86);
    int dest=y+5;  // top-aligned like the game's own box (text from row 11 in a box from row 4)
    for(const auto& [a,b]:lines){
        ink(lower,c,{8,top+a,241,b-a},5,dest,viewer_box_content::is_in_blue_box);
        dest+=b-a+1;
    }
    // Rows 0-1 lie under the game's box on the DS: a tap there would land on the Help box, not the slot.
    std::erase_if(hits.pieces,[](const viewer_clan::Piece& p){return p.source.y<help_cover && p.source.x>=129;});
    // A tap on the box closes Help, like Y (the game's own Y Help control).
    target(hits,help_key,{3,y,244,h});
    {
        // Over the whole Help control, however long its word: Y / this pill now closes Help.
        Rect pill=fitted(help_pill,help_key,round_label(lower,help_key),true);
        if(pill.w<close_help_pill.w)pill=close_help_pill;
        viewer_shop_cards::button_body(c,pill.x,pill.y,pill.w);
        const char* label=d.word(viewer_words::close_help);
        const int x=pill.x+(pill.w-16-viewer_shop_cards::advance(d,label))/2;
        ink(lower,c,{167,177,12,13},x,pill.y+1,[](uint32_t v){
            return v==0 || v==0x6d6d5d || v==0xaeae96 || v==0xffffef;
        });
        viewer_clan::label(c,d,x+16,pill.y,label,0xe7a634,0xcf8e3c,0x382818);
        target(hits,help_key,pill);
    }
    return true;
}
inline bool draw(Canvas& c,Layout& hits,const State& s,const Tracker& t,const viewer_law::Assets& assets,
                 const viewer_shop::IconMemory&,
                 const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,const uint8_t*,
                 const uint32_t* help_screen=nullptr,int* help_h=nullptr,Canvas* under_help=nullptr){
    hits.pieces.clear();
    if(!s.interactive || !upper || !lower || !assets.font.ok() || !assets.page_art.ok() ||
       !t.unit.ok || !t.name[0] || !t.job_name[0])return false;
    const bool slot=s.page==Page::slots;
    const int count=t.shown.ok?t.shown.ability_count:0;
    if(count<0 || count>3 || !wide || stride<256)return false;
    viewer_jobs::roster_scene(c,wide,stride);
    const DrawData d{&assets};
    const SlotsPlaces& places = slot ? slots_places(d, t) : usual_slots;
    status(c,d,t,upper,places.status);
    if(slot)slots(c,hits,d,s,lower,places);
    else if(s.page!=Page::inventory || !inventory(c,hits,s,lower)){hits.pieces.clear();return false;}
    item_details(c,d,t,upper,slot,count,s,places);
    if(slot && s.help==Help::open && under_help)*under_help=c;
    if(slot && s.help==Help::open && (!help_screen || !help_box(c,hits,d,help_screen,help_h))){hits.pieces.clear();return false;}
    return true;
}
// The Optimize question over the held slots card. The game halves everything
// behind its box; do the same to the card, then copy the box itself at its DS
// place (spare build 23 frame 3020: outline x 16-239 + shadow 240, y 17-86 +
// shadow 87 inside the window's 15,16 226x72). Pixels matching the window's
// outer ring on the same row are the background showing at the rounded
// corners. The box is copied only once its outline is complete (it is drawn
// a few frames after the window opens).
inline void dim(Canvas& c,int size=viewer_prompt::full){
    for(auto& p:c)p=viewer_prompt::toward(p&0xffffffu,(p>>1)&0x7f7f7fu,size);
}
// The empty box while the game opens or closes it: the question's outline is x+1,y+1 to 2,2 short of
// the window (16-239 x 17-86 of 15,16 226x72); Help stands where help_box puts it.
inline void moving_box(Canvas& c,Rect settled,int size){
    const Rect r=viewer_prompt::grown(settled,size);
    if(r.w>=8 && r.h>=5)box(c,r.x,r.y,r.w,r.h,0x123449,0x75dfd7,0x247d86);
}
inline Rect question_outline(const State& s){return {s.box_x+1,s.box_y+1,s.box_w-2,s.box_h-2};}
inline bool question_box(Canvas& c,Layout& hits,const uint32_t* lower,const State& s){
    hits.pieces.clear();
    const int x=s.box_x,y=s.box_y,w=s.box_w,h=s.box_h;
    if(!lower || w<64 || h<32 || x<0 || y<0 || x+w>255 || y+h>192)return false;
    auto at=[&](int px,int py){return picture_limits::ds_pixel(lower,px,py);};
    for(int py=y+3;py<y+h-4;++py)if(at(x+1,py) || at(x+w-2,py))return false;
    for(int px=x+3;px<x+w-4;++px)if(at(px,y+1) || at(px,y+h-2))return false;
    for(int py=y+1;py<y+h;++py){
        const auto left=at(x,py),right=at(x+w,py);
        for(int px=x+1;px<x+w;++px){
            const auto p=at(px,py);
            if(p!=left && p!=right)picture_limits::set_page_pixel(c,px,py,p);
        }
    }
    hits.map({x+1,y+1,w-2,h-2},x+1,y+1);
    return true;
}
#include "dev_party_equipment_jobs.hpp"
} // namespace viewer_party_equipment
