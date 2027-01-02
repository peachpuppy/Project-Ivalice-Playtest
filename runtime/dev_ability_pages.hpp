#pragma once
// Ability Info and the choices for the R and P slots (owner, Dec 22: MOCK-ability-info, MOCK-choose-ability-2). On both
// the DS shows the unit page above and a list below, so the card does too: the unit's stats with the MVP monument, HP and
// MP, EQUIPMENT and ABILITIES side by side, and the list in one wide box under them. The rows of the list are the game's
// own lettering, whole; the frames, marks and buttons are drawn.
#include "dev_ability_cards.hpp"
#include "dev_ability_info.hpp"
#include "dev_box_content.hpp"
#include "dev_unit_monument.hpp"
#include <optional>

namespace viewer_ability_cards {
// The description box has one width from its first picture to its last. It holds every text in every language: the game's
// own box is at most 248 columns wide and has its words inside. As wide as the words it jumped (French, 26 columns).
constexpr int words_w=255;
// The text of the game's box `from` with its signs. `x`, `y`: where the box's first column and row land on our page.
inline void draw_box_content(Canvas& canvas, const uint32_t* lower, Rect from, int x, int y) {
    using namespace viewer_box_content;
    viewer_shop_cards::ink(lower, canvas, inside(from), x + edge, y + edge, is_in_blue_box);
}
namespace pages {
namespace up=viewer_jobs_cards::unit_page;
constexpr Rect header{3,2,261,up::header_h};
constexpr int panel_right=382,panels_y=27,panels_h=86,skills_x=253,pitch=14;
// Leave both rows of each panel's shadow between the stats, the race emblem and the stacked buttons.
constexpr int vitals_y=up::stats_y+up::stats_h+2,vitals_h=37,buttons_upper=vitals_y+vitals_h+2;
constexpr int list_x=111,list_y=114,list_h=100,buttons_y=195;

// Where everything stands. A longer word for a value makes the stats panel wider (up::stats_box); the boxes right of it
// then start later and end where they did.
// `keep`: a column of its own between the numbers and the monument, for what an item would change (Change Equipment). The
// boxes right of it then share what is left: the longest name of an item takes 94 columns in English, French and Spanish.
constexpr int gear_least=118;
struct Places {Rect stats,vitals,gear,skills,list,help,back;int keep=0;};
inline Places places(const DrawData& d,const viewer_jobs_cards::StatWords& words,int keep=0){
    Places p;
    p.stats=up::stats_box(d,words,up::stats_x,up::stats_y);
    p.keep=keep;p.stats.w+=keep;
    const int more=p.stats.w-up::stats_w,gear_x=std::max(119,p.stats.x+p.stats.w+2);
    const int skills_left=keep?std::max(gear_x+gear_least+1,skills_x):skills_x;
    p.vitals={p.stats.x,vitals_y,p.stats.w,vitals_h};
    p.gear={gear_x,panels_y,skills_left-1-gear_x,panels_h};
    p.skills={skills_left,panels_y,panel_right-skills_left,panels_h};
    p.list={list_x+more,list_y,panel_right-list_x-more,list_h};
    p.help={5,buttons_y,24+viewer_shop_cards::advance(d,d.word(viewer_words::help)),16};
    p.back={p.help.x+p.help.w+4,buttons_y,std::max(49,24+viewer_shop_cards::advance(d,d.word(viewer_words::back))),16};
    // The two stand side by side left of the list. Where the words are too long for that (French: "Informations" and
    // "Retour" end 26 columns inside it), Help goes above Back, under the HP and MP box.
    if(p.back.x+p.back.w>p.list.x-2){
        p.help.y=buttons_upper;
        p.back.x=p.help.x;
        p.back.y=p.help.y+p.help.h+1;
    }
    return p;
}
inline uint32_t key_at(int x,int y,const Places& p){
    return p.help.contains(x,y)?DEV_BUTTON_Y:p.back.contains(x,y)?DEV_BUTTON_B:0;
}
// The unit's half of the page. False: a number does not fit, nothing is drawn.
inline bool unit(Canvas& c,const DrawData& d,const viewer_fitting_room::Tracker& t,const uint32_t* upper,
                 const viewer_shop::IconMemory& icons,const viewer_monument::Layouts& monument,
                 dev_game_language::Language language,const viewer_jobs_cards::StatWords& words,const Places& p){
    const auto s=viewer_jobs_cards::accept::from_tracker(t,upper);
    if(!up::header_fits(d,s,up::header_meter_end))return false;
    up::header(c,d,s,upper,header);
    up::stats(c,d,s,words,p.stats,p.keep);
    viewer_monument::draw(c,*d.assets,monument,t.unit.mvp,language,p.stats.x+p.stats.w-viewer_monument::from_right,
                          p.stats.y+viewer_monument::from_top);
    const Rect v=p.vitals;
    const int x=v.x+31,end=v.x+v.w-5;
    viewer_jobs_cards::box(c,v.x,v.y,v.w,v.h,0x112738,0x32698a,0x144d7d);
    if(viewer_jobs_cards::decor::on(d))viewer_jobs_cards::decor::emblem(c,d,s.race,v.x+2,v.y+2);
    else viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::race_silhouette(s.race),v.x+2,v.y+2);
    const auto line=[&](int y,viewer_words::Word word,int value,int most,uint32_t ink,uint32_t bar){
        viewer_jobs_cards::text(c,d,x,y,d.word(word),ink);
        viewer_jobs_cards::right(c,d,end,y,viewer_fitting_cards::health(value,most),0xffffef);
        viewer_jobs_cards::meter(c,x,y+13,end+1-x,value,most,bar);
    };
    line(v.y-1,viewer_words::hp,s.hp,s.max_hp,0x96cdf3,0x3ccad9);
    line(v.y+14,viewer_words::mp,s.mp,s.max_mp,0xf39c8d,0xef8445);
    up::gear(c,d,s,upper,icons,p.gear,1,true,nullptr,pitch);
    up::skills(c,d,s,p.skills,1,true,pitch);
    return true;
}
inline void footer(Canvas& c,const DrawData& d,const Places& p){
    viewer_shop_cards::button_body(c,p.help.x,p.help.y,p.help.w);
    viewer_clan::draw_badge(c,d,p.help.x+5,p.help.y+2,"Y");
    viewer_clan::label(c,d,p.help.x+20,p.help.y,d.word(viewer_words::help),0xe7a634,0xcf8e3c,0x382818);
    viewer_jobs_cards::back_pill(c,d,p.back);
}
// The marked entry of what is in view, as the screen has it: the cursor in memory can be a picture ahead of the words.
// rect(k): where the game's own mark of entry k has only its colour. None found: the cursor in memory.
template<class Rect_of>
inline int marked(const uint32_t* lower,int entries,uint32_t colour,int memory,Rect_of rect){
    for(int k=0;k<entries;++k){
        const Rect r=rect(k);
        int n=0;
        for(int x=r.x;x<r.x+r.w;++x)n+=px(lower,x,r.y)==colour;
        if(n>=8)return k;
    }
    return memory;
}
// The game's scroll arrow, tip at (x, y), seven rows.
inline void arrow(Canvas& c,int x,int y,bool down){
    for(int j=0;j<7;++j)viewer_clan::band(c,x-j-1,down?y-j:y+j,2*j+2-(j>5),1,0xf7961c);
}

// ---- Ability Info ------------------------------------------------------------------------------------------------------
// The DS list: two columns, three rows in view, each cell with its cursor mark, the name, and MASTER or the AP.
// `h` rows of ink from y on; the cursor's colour begins `mark_x` columns and `mark_y` rows in and is mark_w x mark_h.
struct Grid {int x=11,y=79,column=118,row=27,h=22,mark_x=10,mark_y=0,mark_w=105,mark_h=22;};
constexpr int grid_rows=3,grid_columns=2,row_step=23;
// Where the page stands on the DS screen in the player's language, measured from recordings (Dec 22): the panel's left
// and lower edge, its heading, the line under it, the list's heading, the cells, and the arrows' tips. The Spanish
// and French panels start further left and end three rows lower; at the English places they were never found.
struct InfoPlaces {
    int left=3,bottom=167,inside=13; // inside: a column of the list's own ground on row 125
    Rect heading{10,38,58,8},line{8,49,0,15},list{13,68,100,7};
    Grid cells;
    int arrow_x=244,arrow_up=76,arrow_down=149;
};
// Nothing for a language the game has no text in: then the page shows both DS screens, never another language's places.
inline std::optional<InfoPlaces> info_places(const uint8_t* ram){
    const uint8_t language=ram?ram[dev_game_language::language_addr-dev_game_language::main_ram]:255;
    if(language==0)return InfoPlaces{};
    if(language==2)return InfoPlaces{2,170,13,{8,40,60,10},{8,52,0,15},{11,71,100,7},{8,82,120,27,24,10,0,108,22},245,79,152};
    if(language==3)return InfoPlaces{0,170,8,{2,40,60,10},{8,52,0,15},{9,70,100,9},{8,83,120,27,24,2,1,112,24},243,81,154};
    return {};
}
inline bool teal(uint32_t v){return v!=0x1c969e;}
inline bool plain_blue(uint32_t v){return v!=0x006da6 && v!=0x0cb6ff && v!=0x2c8ef7;}
// The panel has arrived and the unit page stands above it.
inline bool info_landed(const uint32_t* lower,const InfoPlaces& at){
    const int x=at.left,y=at.bottom;
    return px(lower,x,125)==0x0c1424 && px(lower,x+1,125)==0x1ce7e7 && px(lower,x+3,125)==0x1c969e && px(lower,at.inside,125)==0x006da6 &&
           px(lower,245,y)==0x146d86 && px(lower,245,y+1)==0x0c1424;
}
inline void info(Canvas& c,Layout& hits,const uint32_t* lower,const viewer_ability_info::Page& page,const Places& p,
                 const InfoPlaces& at,bool input,const Canvas* heading){
    const Rect b=p.list;
    const Grid& g=at.cells;
    const int inset=b.y+18,first=inset+9,step=(b.w-29)/2;
    box(c,b.x,b.y,b.w,b.h,0x123449,0x53cecb,0x1c969e);
    if(heading)for(int y=b.y+2;y<inset;++y)          // the game's Help lies on it: ours from before
        std::copy_n(heading->data()+y*viewer_clan::width+b.x+2,b.w-4,c.data()+y*viewer_clan::width+b.x+2);
    else{
        viewer_shop_cards::ink(lower,c,at.heading,b.x+6,b.y+14-at.heading.h,[](uint32_t v){return v==0xfff79e || v==0x004575;});
        viewer_shop_cards::ink(lower,c,{at.line.x,at.line.y,b.w-76,at.line.h},b.x+68,b.y+2,teal);
    }
    box(c,b.x+4,inset,b.w-8,b.h-21,0x0c3469,0x1859a6,0x006da6);
    viewer_shop_cards::ink(lower,c,at.list,b.x+9,inset+9-at.list.h,[](uint32_t v){return v==0x002c4d;});
    const int mark=marked(lower,grid_rows*grid_columns,0x0cb6ff,page.row*grid_columns+page.column,[&](int k){
        return Rect{g.x+k%grid_columns*g.column+g.mark_x,g.y+k/grid_columns*g.row+g.mark_y+21,g.mark_w,1};});
    if(mark>=0){ // Before all lettering: Spanish and French cells are 24 rows tall, one of them under the next cell.
        const int x=b.x+9+mark%grid_columns*step+g.mark_x,y=first+mark/grid_columns*row_step;
        viewer_clan::rounded(c,x-1,y,g.mark_w+2,row_step,3,0x2c8ef7);
        viewer_clan::rounded(c,x,y+1,g.mark_w,row_step-2,3,0x0cb6ff);
    }
    for(int k=0;k<grid_rows*grid_columns;++k){
        // A cell without an entry is empty on the screen too. Never judged by memory, which scrolls a picture ahead.
        const int column=k%grid_columns,row=k/grid_columns,index=(page.first+row)*grid_columns+column;
        const int x=b.x+9+column*step,y=first+row*row_step,sx=g.x+column*g.column,sy=g.y+row*g.row;
        viewer_shop_cards::ink(lower,c,{sx,sy,std::min(g.column-1,at.arrow_x-sx),g.h},x,y,plain_blue); // its mark, name and MASTER or AP
        if(input && index<page.count)hits.map({sx,sy,g.column-1,row_step},x,y);
    }
    if(page.rows>grid_rows){
        const int x=b.x+b.w-13,y=first+6,h=grid_rows*row_step-14;
        arrow(c,x,y-8,false);arrow(c,x,y+h+7,true);
        viewer_clan::band(c,x-4,y,8,h,0x143c55);
        viewer_clan::band(c,x-4,y+h*page.first/page.rows,8,h*grid_rows/page.rows,0x00ffff);
        if(input){hits.map({at.arrow_x,at.arrow_up,11,10},x-6,y-10);hits.map({at.arrow_x,at.arrow_down,11,10},x-6,y+h-1);}
    }
}

// ---- the choices for the R and P slots ---------------------------------------------------------------------------------
constexpr int choice_first=4,choice_step=15; // a row less than on the DS: its five rows end inside the box
// The slot's mark and the ability the unit has on now stand over the list as on the DS, drawn from what they are, because
// the first-visit lesson and Help lie on them there.
// Where the slot's R or P stands in its line: three columns clear of the heading, whose word is longer in French.
inline int tag_place(const viewer_shop::PageArt& art){
    const auto& s=viewer_shop::sprite_abilities_2;
    int last=0;
    for(int j=0;j<s.h;++j)for(int i=last+1;i<s.w;++i)if(art.at(s.tile,s.w,i,j))last=i;
    return std::max(66,38+last+4);
}
// The column between a row's name and its mark. A name that reaches over the usual one is not cut there: the last letter
// of the French "Intensification magique" ends one column behind it.
inline int end_of_name(const uint32_t* lower, const ListColumns& at, int row_y) {
    constexpr int row_height = 14;
    const auto is_empty = [&](int x) {
        for (int y = row_y; y < row_y + row_height; ++y) {
            if (row_ink(px(lower, x, y))) {
                return false;
            }
        }
        return true;
    };
    int x = at.progress - 22;
    if (!is_empty(x - 1)) {
        while (x < at.progress && !is_empty(x)) {
            ++x;
        }
    }
    return x;
}
inline void choices(Canvas& c,Layout& hits,const DrawData& d,const viewer_fitting_room::Tracker& t,const uint32_t* lower,
                    const viewer_ability_info::Page& page,const ListColumns& at,const Places& p,bool input){
    const bool passive=page.kind==viewer_ability_info::Page::passive;
    const Rect b=p.list;
    const int top=b.y+19;
    const auto& art=d.assets->page_art;
    box(c,b.x,b.y,b.w,b.h,0x123449,0x53cecb,0x1c969e);
    const int tag=tag_place(art);
    viewer_fitting_cards::page_sprite(c,art,viewer_shop::sprite_abilities_1,b.x+6,b.y+6);
    viewer_fitting_cards::page_sprite(c,art,viewer_shop::sprite_abilities_2,b.x+38,b.y+6);
    viewer_fitting_cards::page_sprite(c,art,passive?viewer_shop::sprite_tag_p:viewer_shop::sprite_tag_r,b.x+tag,b.y+2);
    viewer_jobs_cards::text(c,d,b.x+tag+16,b.y+1,t.ability_line[passive?3u:2u].data(),0xcfe7df,0x1c243c);
    viewer_clan::band(c,b.x+3,top-1,b.w-6,1,0x146d86);viewer_clan::band(c,b.x+3,top,b.w-6,1,0x1ce7e7);
    const bool has_bar=page.count>page.visible;
    const int rows_w=has_bar?b.w-columns_for_bar:b.w;
    const int mark=marked(lower,page.visible,0x2cefb6,page.row,[](int i){return Rect{52,97+16*i,192,1};});
    for(int i=0;i<page.visible;++i){ // empty rows from the screen, as in info()
        const int y=top+choice_first+choice_step*i,sy=90+16*i;
        if(i==mark){
            viewer_clan::rounded(c,b.x+15,y-1,rows_w-24,14,4,0x0cc7b6);
            viewer_clan::rounded(c,b.x+16,y,rows_w-26,12,4,0x2cefb6);
        }
        viewer_shop_cards::ink(lower,c,{at.name,sy,10,13},b.x+5,y,row_ink);
        const int name_x=at.name+12,usual_end=at.progress-22,name_end=end_of_name(lower,at,sy);
        viewer_shop_cards::ink(lower,c,{name_x,sy,name_end-name_x,14},b.x+18,y,row_ink);
        const Rect mark_from{name_end,sy,usual_end+90-name_end,13};
        viewer_shop_cards::ink(lower,c,mark_from,b.x+rows_w-102+name_end-usual_end,y,row_ink);
        if(input && page.first+i<page.count){
            constexpr int ds_columns=256-50;
            for(int x=0;x<rows_w-10;x+=ds_columns)hits.map({50,sy-1,std::min(ds_columns,rows_w-10-x),15},b.x+5+x,y-1);
        }
    }
    if(has_bar)draw_scroll_bar(c,lower,at,b.x+b.w-15,top+choice_first-1,choice_step*page.visible-2,input?&hits:nullptr);
}

// Where a row of a list begins, at `top` or the nearest place above it. A Help box that starts there covers
// rows completely or not at all; otherwise the tips of letters look out above it.
inline int row_start_above(int top, int first_row_top, int row_height) {
    if (top < first_row_top) {
        return top;
    }
    return top - (top - first_row_top) % row_height;
}

// The icons of EQUIPMENT and ABILITIES are higher than a row: each begins beside the foot of the one above it.
constexpr int icon_height = 16;
constexpr int icon_overlap = icon_height - pitch;

// What is needed to draw the two lists once more, where the page has them.
struct UnitLists {
    const DrawData& data;
    const viewer_jobs_cards::accept::Sheet& unit;
    const uint32_t* upper;
    const viewer_shop::IconMemory& icons;
    Rect gear;
    Rect skills;
};

// A Help box that covers a row begins below the top of that row's icons and tall letters. This takes the tops away and
// leaves all else in those rows as it is: the feet of the icons above them, and the mark at a slot. A pixel belongs to
// a covered row when the lists drawn with and without the covered rows differ there.
inline void remove_covered_row_tops(Canvas& c, const UnitLists& lists, int box_top) {
    const int first_row_top = lists.gear.y + up::heading_h + icon_overlap;
    const int rows_above = (box_top - first_row_top) / pitch;
    if (box_top < first_row_top || rows_above >= 4) {
        return;
    }
    const auto draw_lists = [&](int gear_rows, int skill_rows) {
        Canvas canvas = c;
        up::gear(canvas, lists.data, lists.unit, lists.upper, lists.icons, lists.gear, 1, true, nullptr, pitch, false,
                 gear_rows);
        up::skills(canvas, lists.data, lists.unit, lists.skills, 1, true, pitch, false, skill_rows);
        return canvas;
    };
    const Canvas with_covered_rows =
        draw_lists(viewer_fitting_room::equipment_slots, up::most_abilities);
    const Canvas without_covered_rows = draw_lists(rows_above, rows_above);
    for (int y = box_top - icon_overlap; y < box_top; ++y) {
        for (int x = lists.gear.x; x < panel_right; ++x) {
            const auto i = static_cast<size_t>(y * viewer_clan::width + x);
            if (with_covered_rows[i] != without_covered_rows[i]) {
                c[i] = without_covered_rows[i];
            }
        }
    }
}

// The first row of a Help box over the unit's two lists. What is visible of a list's row begins below the foot of the
// icon above it.
inline int help_top(const Rect& gear, int words_height, int foot) {
    return row_start_above(foot - 2 - (words_height + 4), gear.y + up::heading_h + icon_overlap, pitch);
}

// Help and the lessons, over EQUIPMENT and ABILITIES: the list and its cursor stay in sight, as on the DS.
// `over_rows`: false where the box lies on something else than these two lists. `lists`: what the page shows in them.
inline viewer_layout::Point help(Canvas& c,const uint32_t* lower,Rect area,const Places& p,int foot=list_y,
                                 bool over_rows=true,const UnitLists* lists=nullptr){
    const int w=std::max(words_w,panel_right-p.gear.x),x=panel_right-w,bottom=foot-2;
    const int lowest_top = bottom - (area.h + 4);
    const int y = over_rows ? help_top(p.gear, area.h, foot) : lowest_top;
    const int text_y = (y + lowest_top) / 2 + 2; // what the box is higher than its words goes above and below them
    if (over_rows && lists) {
        remove_covered_row_tops(c, *lists, y);
    }
    box(c,x,y,w,bottom-y,0x123449,0x75dfd7,0x247d86);
    draw_box_content(c, lower, area, x + 3, text_y);
    return {x+3,text_y};
}
} // namespace pages
} // namespace viewer_ability_cards
