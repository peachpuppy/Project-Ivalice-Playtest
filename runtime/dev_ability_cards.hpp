#pragma once
#include "dev_ability_list.hpp"
#include "dev_game_language.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_picture_limits.hpp"
#include "dev_scroll_bar.hpp"

namespace viewer_ability_cards {
// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The 3D-drawn lists, pills and glyphs right of
// the screen centre arrive one column further right than in the old picture these cards were first
// measured on (slot list left edge 130 -> 131, Help pill lettering 166 -> 167); left of the centre
// nothing moved. A copy that spans the centre (chooser names, set header) now shows the DS columns
// the old picture had squeezed out.
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_jobs_cards::box;

// The caller identifies the active widget in game state. Its left edge and
// bottom edge must also have arrived before borrowing any moving glyphs.
// The list of abilities to choose from stands further left in French and Spanish, and its AP bars have places of their
// own (recorded Dec 22: the panel's edge at 38, 36 and 31, the bars at 178, 173 and 175). The slot list is the same.
// The Spanish mark of a mastered set is a star alone, left of the bars (156-170): `star`, where such a row's mark begins.
// `bar`: the whole place of the scroll bar.
//
// All three are written out as constants, without default values: Microsoft's compiler 19.52 crashed on the two tests
// that call list_columns() while the function built its answer from default values and braces.
struct ListColumns {
    int left;
    int name;
    int name_w;
    int progress;
    int progress_w;
    int star;
    Rect bar;
};
constexpr int list_bar_height = 80;
constexpr Rect english_list_bar{244, 89, viewer_scroll_bar::arrow_columns, list_bar_height};
constexpr Rect french_list_bar{242, 88, viewer_scroll_bar::arrow_columns, list_bar_height};
constexpr Rect spanish_list_bar{243, 88, viewer_scroll_bar::arrow_columns, list_bar_height};
constexpr ListColumns english_list{38, 42, 132, 176, 67, 0, english_list_bar};
constexpr ListColumns french_list{36, 40, 131, 172, 69, 0, french_list_bar};
constexpr ListColumns spanish_list{31, 35, 137, 173, 68, 155, spanish_list_bar};

inline const ListColumns& list_columns(dev_game_language::Language language) {
    using dev_game_language::Language;
    if (language == Language::french) {
        return french_list;
    }
    if (language == Language::spanish) {
        return spanish_list;
    }
    return english_list;
}
// `columns_left`: how much farther to the left the slots stand (viewer_parts::slots_panel_columns_left).
inline bool landed(const uint32_t* lower,bool chooser,const ListColumns& at=english_list,int columns_left=0){
    if(!lower)return false;
    int x=chooser?at.left:131-columns_left,y=chooser?172:154;
    return px(lower,x,145)==0x0c1424 && px(lower,x+1,145)==0x1ce7e7 &&
           px(lower,245,y)==0x146d86 && px(lower,245,y+1)==0x0c1424;
}
inline bool row_ink(uint32_t v){return v!=0x1c969e && v!=0x2cefb6 && v!=0x0cc7b6;}
inline Rect trim_row(const uint32_t* src,Rect r){
    int left=r.x+r.w,right=r.x;
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)if(row_ink(px(src,x,y))){
        left=std::min(left,x);right=std::max(right,x+1);
    }
    return {left,r.y,std::max(0,right-left),r.h};
}
// One row of the ability list: its name, and its AP bar or mastered mark.
struct ListRow {Rect name,progress;};
inline ListRow list_row(const uint32_t* lower,int y,const ListColumns& at){
    int mark=at.progress,name_w=at.name_w;
    if(at.star)for(int j=y;j<y+14;++j)for(int x=at.star;x<at.progress;++x)
        if(px(lower,x,j)==0xef9e14){mark=at.star;name_w=at.star-at.name;} // the gold only the mark has
    return {trim_row(lower,{at.name,y,name_w,14}),trim_row(lower,{mark,y,at.progress+at.progress_w-mark,14})};
}
constexpr Rect clear{188,190,100,16},slots_help{296,190,75,16};
constexpr Rect info{154,190,94,16},choices_help{252,190,61,16},back{317,190,54,16};
// Where the buttons' keys and words stand on the DS screen in English.
constexpr Rect clear_word{167,161,69,14},help_word{167,177,37,14},info_word{2,177,71,14};
// The buttons in the player's language: each is as wide as its word needs. `*_from` is the key and word on the DS screen.
struct Buttons {
    Rect clear=viewer_ability_cards::clear,help=slots_help,info=viewer_ability_cards::info,back=viewer_ability_cards::back;
    Rect clear_from=clear_word,help_from=help_word,info_from=info_word;
};
// The game's button is one gold on each row, enabled or not: everything else right of the key is the word.
// `english_last` is the English word's last column; the button is as much wider or narrower as the word is.
inline Rect word_place(const uint32_t* lower,Rect english,int english_last,int sample_x,int key){
    int last=key;
    for(int x=key+1;x<256 && x-last<=6;++x)for(int j=2;j<12 && last!=x;++j)
        if(px(lower,x,english.y+j)!=px(lower,sample_x,english.y+j))last=x;
    if(last==key || last>=254)return english;
    return {english.x,english.y,english.w+last-english_last,english.h};
}
// Whether the DS button at `word` still slides in or out: its round key is found, but not at its place yet. Its word is
// then partly off the screen.
inline bool sliding(const uint32_t* lower,Rect word){
    const int y=word.y;
    for(int x=word.x;x<=word.x+40 && x+11<256;++x){
        const uint32_t face=px(lower,x+2,y+5);
        if(px(lower,x,y+5)==0 && px(lower,x+11,y+5)==0 && px(lower,x+5,y)==0 && face!=0 &&
           px(lower,x+9,y+5)==face && px(lower,x+6,y+1)==face)return x!=word.x;
    }
    return false;
}
// Whether the DS button "R Ability Info" still slides in or out at the left edge: its gold (or its dark gold while it is
// not enabled) is there, its key not yet at its place. The Back button at the right moves with it, picture by picture.
inline bool info_sliding(const uint32_t* lower){
    const int y=info_word.y+5;
    if(px(lower,2,y)==0 && px(lower,16,y)==0 && px(lower,4,y)!=0)return false;
    for(int x=0;x<80;++x)if(px(lower,x,y)==0xe7a634 || px(lower,x,y)==0x715118)return true;
    return false;
}
// The DS Back button in full: its round key and its arrow (the DS help box covers both).
inline bool back_whole(const uint32_t* lower){
    return px(lower,235,4)==0 && px(lower,235,7)==0xffffef && px(lower,235,15)==0 && px(lower,248,13)==0x7d2c14;
}
inline Buttons buttons(const uint32_t* lower,bool chooser){
    Buttons b;
    b.help_from=word_place(lower,help_word,200,251,178);
    if(!chooser){
        b.clear_from=word_place(lower,clear_word,233,251,178);
        b.help.w+=b.help_from.w-help_word.w;b.help.x=slots_help.x+slots_help.w-b.help.w;
        b.clear.w+=b.clear_from.w-clear_word.w;b.clear.x=b.help.x-8-b.clear.w;
        return b;
    }
    b.info_from=word_place(lower,info_word,67,84,14);
    b.help=choices_help;
    b.help.w+=b.help_from.w-help_word.w;b.info.w+=b.info_from.w-info_word.w;
    // Three buttons share the card's width: longer words first take the room beside the Back arrow, then the margins.
    int over=b.info.w+b.help.w+b.back.w+8-(back.x+back.w-info.x);
    if(over>0){const int part=std::min(over,16);b.back.w-=part;over-=part;}
    if(over>0){b.info.w-=over/2;b.help.w-=over-over/2;}
    b.back.x=back.x+back.w-b.back.w;b.help.x=b.back.x-4-b.help.w;b.info.x=b.help.x-4-b.info.w;
    return b;
}
inline uint32_t key_at(int x,int y,bool chooser,const Buttons& b){
    if(b.help.contains(x,y))return DEV_BUTTON_Y;
    if(!chooser && b.clear.contains(x,y))return DEV_BUTTON_X;
    if(chooser && b.info.contains(x,y))return DEV_BUTTON_R;
    if(chooser && b.back.contains(x,y))return DEV_BUTTON_B;
    return 0;
}
inline void pill(Canvas& c,const uint32_t* lower,Rect dest,Rect glyph,int sample_x,int sample_y){
    // Sample the game's enabled/disabled gold on each line and transplant
    // its medallion and lettering without carrying over the cut screen edge.
    constexpr int inset[]={5,3,2,1,1,0,0,0,0,1,1,2,3,5};
    int text_x=dest.x+(dest.w-glyph.w)/2;
    for(int j=0;j<14;++j){
        uint32_t fill=px(lower,sample_x,sample_y+j);
        viewer_clan::band(c,dest.x+inset[j],dest.y+j,dest.w-2*inset[j],1,0x652c0c);
        viewer_clan::band(c,dest.x+inset[j]+1,dest.y+j,dest.w-2*inset[j]-2,1,fill);
        for(int i=0;i<glyph.w;++i){
            uint32_t v=px(lower,glyph.x+i,glyph.y+j);
            if(v!=fill)picture_limits::set_page_pixel(c,text_x+i,dest.y+j,v);
        }
    }
}
// Preserve every occupied column in the current learned list at native scale.
// Its large empty gutter can usually be narrowed to fit the Jobs-style card.
struct LearnedArea {int cut=0,skip=0;};
inline LearnedArea learned_area(const uint32_t* page){
    uint32_t bg=px(page,15,96);
    int start=15,longest=0,cut=15;
    for(int x=15;x<=255;++x){
        bool blank=x<255;
        for(int y=96;blank && y<192;++y)blank=px(page,x,y)==bg;
        if(blank)continue;
        int len=x-start;
        if(len>longest){longest=len;cut=start;}
        start=x+1;
    }
    // Keep at least four separating pixels when two text runs bound the gap.
    return {cut,std::min(30,std::max(0,longest-4))};
}
inline bool is_not_list_ground(uint32_t pixel) { return pixel != 0x1882cb; }

// The abilities of the marked set, from DS row 96 down, without the empty columns of `gap`.
inline void draw_learned_list(Canvas& canvas, const uint32_t* list, const LearnedArea& gap, int wide_x, bool is_in_one_column) {
    constexpr int wide_y = 88, first_column = 15, end_column = 255;
    // A list in one column has the accents of its first name in the row above; the game's own list has the heading there.
    const int rows_above = is_in_one_column ? 1 : 0;
    const int first_row = viewer_ability_list::top - rows_above;
    const int row_count = viewer_ability_list::height - first_row;
    const Rect left_part{first_column, first_row, gap.cut - first_column, row_count};
    const int next = gap.cut + gap.skip;
    const Rect right_part{next, first_row, end_column - next, row_count};
    viewer_shop_cards::ink(list, canvas, left_part, wide_x, wide_y - rows_above, is_not_list_ground);
    viewer_shop_cards::ink(list, canvas, right_part, wide_x + left_part.w, wide_y - rows_above, is_not_list_ground);
}

inline void back_ink(const uint32_t* lower,Canvas& c,Rect pill){
    viewer_shop_cards::ink(lower,c,{230,3,23,14},pill.x+(pill.w-23)/2,pill.y+1,[](uint32_t v){
        return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96 ||
               v==0x7d2c14 || v==0xc75d24 || v==0xdf7d14 || v==0xbe6514;
    });
}
// What the DS box over the top of the choices covers, whenever it was already open before them: the name of the slot they
// are for, and the Back button's face. The marked slot's name also stands under CATEGORY on the upper screen, in the same
// letters with the same icon (one column further left); Back has the same place on every page of the Unit Menu.
struct Kept {
    static constexpr int screen=256;
    std::vector<uint32_t> name,back; // whole DS screens for the drawing code, only their own part filled in
    void see_name(const uint32_t* upper){
        name.assign(screen*192,0x08b2b2);
        for(int y=73;y<88;++y)std::copy_n(upper+y*screen+8,130,name.begin()+y*screen+8);
    }
    void see_back(const uint32_t* lower){
        if(!back_whole(lower))return;
        back.resize(screen*192);
        for(int y=3;y<17;++y)std::copy_n(lower+y*screen+230,23,back.begin()+y*screen+230);
    }
    void draw_name(Canvas& c) const{
        if(!name.empty())viewer_shop_cards::ink(name.data(),c,{8,73,129,15},12,24,[](uint32_t v){return v!=0x08b2b2;});
    }
    void draw_back(Canvas& c,Rect pill) const{back_ink(back.data(),c,pill);}
};
// The bar beside a list of more than five entries. The names keep their place, and the AP and MASTER marks move to the
// left for it. The game's bar becomes `rows` long: as long as our list, which has rows of two lines.
constexpr int columns_for_bar = 11;
inline void draw_scroll_bar(Canvas& canvas, const uint32_t* lower, const ListColumns& at, int x, int y, int rows,
                            Layout* hits) {
    const auto pixel_at = [&](int column, int row) { return px(lower, column, row); };
    viewer_scroll_bar::draw(pixel_at, at.bar, canvas, x, y, rows, viewer_scroll_bar::blue);
    if (hits) {
        constexpr int touch_rows = 10; // an arrow and a little more, as beside Ability Info
        hits->map({at.bar.x, at.bar.y, at.bar.w, touch_rows}, x, y);
        hits->map({at.bar.x, at.bar.y + at.bar.h - touch_rows, at.bar.w, touch_rows}, x, y + rows - touch_rows);
    }
}
// Everything the unit has learned of the marked set, as the DS shows it on its upper screen: the right card of the page.
struct LearnedCard {
    const uint32_t* list = nullptr;
    LearnedArea gap{};
    bool is_in_one_column = false; // our own arrangement of a list with very long names
    int x = 0;

    int end_of_left_card() const { return x - 4; }
};

inline LearnedCard learned_card(const uint32_t* upper, std::vector<uint32_t>& scratch) {
    LearnedCard card;
    card.list = viewer_ability_list::compose(upper, scratch);
    card.gap = learned_area(card.list);
    card.is_in_one_column = card.list == scratch.data();
    const int columns = 240 - card.gap.skip;
    card.x = std::min(151, 371 - columns - 10);
    return card;
}

// The unit's number, name, job, level and experience over the card.
inline void draw_learned_head(Canvas& canvas, const DrawData& data, const viewer_fitting_room::Tracker& unit,
                              int card_x) {
    constexpr int names_end = 272;
    constexpr uint32_t gold = 0xf3c773;
    const auto width_of = [&](const std::string& words) { return viewer_shop_cards::advance(data, words); };
    viewer_clan::rounded(canvas, card_x + 4, 9, 371 - card_x, 24, 2, 0x003051);
    const int number = unit.unit.unit_number;
    const std::string name = (number < 10 ? "0" : "") + std::to_string(number) + " " + unit.name;
    const std::string job = unit.job_name;
    const int name_x = card_x + 8;
    int job_x = std::max(name_x + 57, name_x + 4 + width_of(name));
    const bool has_two_lines = job_x + width_of(job) > 270;
    if (has_two_lines) {
        job_x = name_x;
    }
    constexpr int job_bar_y = 25, lower_job_bar_y = 30;
    viewer_job_bar::draw(canvas, job_x, has_two_lines ? lower_job_bar_y : job_bar_y,
                         std::min(names_end - job_x, width_of(job)), unit.job_bar);
    viewer_jobs_cards::accept::whole_name(canvas, data, name_x, has_two_lines ? 6 : 9, names_end - name_x, name);
    viewer_jobs_cards::accept::whole_name(canvas, data, job_x, has_two_lines ? 18 : 9, names_end - job_x, job);
    const auto level = std::string(data.word(viewer_words::level)) + " " + std::to_string(unit.unit.level);
    const auto exp = std::string(data.word(viewer_words::exp)) + " " + std::to_string(unit.unit.exp);
    viewer_jobs_cards::text(canvas, data, 275, 9, level, gold);
    viewer_jobs_cards::right(canvas, data, 370, 9, exp, gold);
    viewer_jobs_cards::meter(canvas, 324, 25, 44, unit.unit.exp, 100, 0xf3aa32);
}

inline void draw_learned_card(Canvas& canvas, const DrawData& data, const viewer_fitting_room::Tracker& unit,
                              const uint32_t* upper, const LearnedCard& card) {
    using viewer_shop_cards::ink;
    box(canvas, card.x, 5, 379 - card.x, 204, 0x073455, 0x55bfdb, 0x004979);
    draw_learned_head(canvas, data, unit, card.x);

    const int x = card.x + 4;
    const int width = 375 - x;
    box(canvas, x, 37, width, 33, 0x00656d, 0x53cecb, 0x08b2b2);
    const auto is_category_ink = [](uint32_t pixel) { return pixel != 0x08b2b2; };
    ink(upper, canvas, {14, 63, 65, 8}, x + 7, 41, is_category_ink);
    // French has a wider word, which begins on the round mark, and accents one row above both headings.
    const auto is_heading = [](uint32_t pixel) {
        return pixel == 0xfbf39a || pixel == 0x004982 || pixel == 0x008aaa;
    };
    ink(upper, canvas, {10, 62, 4, 9}, x + 3, 40, is_heading);
    ink(upper, canvas, {14, 62, 65, 1}, x + 7, 40, is_heading);
    ink(upper, canvas, {8, 73, 180, 15}, x + 7, 52, is_category_ink);
    // Two control pads: left and right turn to the set's other abilities.
    ink(upper, canvas, {216, 53, 39, 18}, 333, 44, [](uint32_t pixel) {
        return pixel != 0x00598a && pixel != 0x08b2b2 && pixel != 0x000830 && pixel != 0x38f3fb;
    });

    box(canvas, x, 74, width, 113, 0x0c3469, 0x549acf, 0x1882cb);
    ink(upper, canvas, {17, 89, 61, 7}, x + 7, 78, is_not_list_ground);
    ink(upper, canvas, {17, 88, 61, 1}, x + 7, 77, [](uint32_t pixel) { return pixel == 0x083079; });
    draw_learned_list(canvas, card.list, card.gap, x + 6, card.is_in_one_column);
}

// The left card lists the unit's sets, or the choices for one place. Where that list stands on the DS's lower screen.
struct SetList {
    bool chooser = false;
    int first_y = 70; // the row in which its first entry begins; 16 rows each
    const ListColumns* columns = &english_list;
    int columns_left = 0; // the slots only: viewer_parts::slots_panel_columns_left

    static constexpr int slots_end = 253;
    int slots_x() const { return 134 - columns_left; }
};

// One entry of the list on our card.
struct SetRow {
    Rect name;
    Rect progress;
    int x = 0;
    int y = 0;
    int height = 16;
};

struct SetRows {
    static constexpr int names_x = 11;
    std::array<SetRow, 5> row{};
    int count = 0;
    int end = 0;      // the first free row under them
    int right = 0;    // the first column after them
    bool fits = true; // false: a name needs more room than the card has, or there are more rows than a card can have
    // A first-visit hint throws two black rows (70 and 71) over the top of the first slot: it is read from below them,
    // and the one row of its icon that lies under them comes from the second slot, which has the same icon.
    bool is_first_shaded = false;
};

inline SetRows place_set_rows(const uint32_t* lower, const SetList& list, int count, int right) {
    SetRows rows;
    rows.count = count;
    rows.right = right;
    rows.end = list.chooser ? 45 : 29;
    rows.is_first_shaded = !list.chooser && list.first_y == 70 && px(lower, 140, 70) == 0 && px(lower, 200, 70) == 0;
    if (count < 0 || count > static_cast<int>(rows.row.size())) { // read from a list that is just being changed
        rows.count = 0;
        rows.fits = false;
        return rows;
    }
    for (int i = 0; i < count; ++i) {
        SetRow& row = rows.row[static_cast<size_t>(i)];
        const int from_y = list.first_y + 16 * i;
        row.x = SetRows::names_x;
        if (list.chooser) {
            const ListRow found = list_row(lower, from_y, *list.columns);
            row.name = found.name;
            row.progress = found.progress;
            // The round mark of the chosen row begins a column further left than the others. The letters stay in place.
            if (row.name.x == list.columns->name + 1) {
                row.x = SetRows::names_x - 1;
            }
        } else if (rows.is_first_shaded && i == 0) {
            row.name = trim_row(lower, {list.slots_x(), from_y + 2, SetList::slots_end - list.slots_x(), 14});
        } else {
            row.name = trim_row(lower, {list.slots_x(), from_y, SetList::slots_end - list.slots_x(), 16});
        }
        const int name_columns = row.x + row.name.w - SetRows::names_x;
        const int room = right - 17;
        if (name_columns > room) {
            rows.fits = false;
            return rows;
        }
        const bool wraps = row.progress.w && name_columns + row.progress.w + 5 > room;
        row.height = wraps ? 29 : 16;
        row.y = rows.end;
        rows.end += row.height;
    }
    return rows;
}

// The entries with the marked one. With `hits` each takes touches in all of its place, also in a second line.
inline void draw_set_rows(Canvas& canvas, const uint32_t* lower, const SetList& list, const SetRows& rows, int marked,
                          Layout* hits) {
    using viewer_shop_cards::ink;
    const int width = rows.right - 13;
    for (int i = 0; i < rows.count; ++i) {
        const SetRow& row = rows.row[static_cast<size_t>(i)];
        if (i == marked) {
            viewer_clan::rounded(canvas, 8, row.y, width, row.height - 1, 4, 0x2cefb6);
        }
        const bool is_shaded = rows.is_first_shaded && i == 0;
        ink(lower, canvas, row.name, row.x, row.y + (is_shaded ? 2 : 0), row_ink);
        if (is_shaded) {
            ink(lower, canvas, {row.name.x, 87, std::min(28, row.name.w), 1}, SetRows::names_x, row.y + 1, row_ink);
        }
        const int second_line = row.height - 16;
        ink(lower, canvas, row.progress, rows.right - 6 - row.progress.w, row.y + second_line, row_ink);
        if (!hits) {
            continue;
        }
        const int from_x = list.chooser ? 50 : list.slots_x() + 3;
        const int from_y = list.first_y - (list.chooser ? 1 : 0) + 16 * i;
        for (int y = 0; y < row.height - 1; y += 15) {
            for (int x = 0; x < width; x += 256 - from_x) {
                const Rect piece{from_x, from_y, std::min(256 - from_x, width - x), std::min(15, row.height - 1 - y)};
                hits->map(piece, 8 + x, row.y + y);
            }
        }
    }
}

inline void draw_set_list_box(Canvas& canvas, const viewer_shop::PageArt& art, const SetRows& rows, int end_x) {
    box(canvas, 4, 8, end_x - 4, std::max(99, rows.end - 5), 0x123449, 0x68c3ce, 0x1c969e);
    viewer_fitting_cards::page_sprite(canvas, art, viewer_shop::sprite_abilities_1, 11, 13);
    viewer_fitting_cards::page_sprite(canvas, art, viewer_shop::sprite_abilities_2, 43, 13);
}

inline bool render(Canvas& c,Layout& hits,std::vector<uint32_t>& scratch,const uint32_t* upper,
                   const uint32_t* lower,const viewer_fitting_room::Tracker& t,
                   const viewer_law::Assets& assets,const viewer_jobs::UnitMenuState& page,bool input,
                   bool show_chooser_header=true,Buttons* places=nullptr,const ListColumns& at=english_list,const Kept* kept=nullptr){
    using Page=viewer_jobs::UnitMenuPage;
    bool chooser=page.page==Page::ability_choices;
    if((!chooser && page.page!=Page::ability_slots) || !upper || !landed(lower,chooser,at,page.panel_columns_left) ||
       c.size()!=viewer_clan::width*viewer_clan::height || !assets.font.ok())return false;
    // Ability Info puts equipment here. Opening and closing this subpage is
    // owned by the game; this card only borrows the complete Category screen.
    if(px(upper,13,96)!=0x08b2b2 || px(upper,15,96)!=0x1882cb)return false;
    const DrawData d{&assets};
    const LearnedCard learned = learned_card(upper, scratch);
    const SetList list{chooser, chooser ? 89 : 70, &at, page.panel_columns_left};
    // Five choices, or the slots: four, and five for an Alchemist.
    const int count = std::clamp(page.length - page.first, 0, 5);
    const bool has_bar = chooser && page.length > 5;
    const int left_end = learned.end_of_left_card();
    // Some very long chooser labels need the complete native pane. Let the
    // caller retain native control in this case rather than cutting a name.
    const SetRows rows = place_set_rows(lower, list, count, has_bar ? left_end - columns_for_bar : left_end);
    if (!rows.fits) {
        return false;
    }
    draw_set_list_box(c, assets.page_art, rows, left_end);
    if(chooser && show_chooser_header)viewer_shop_cards::ink(lower,c,{at.name,57,130,15},11,24,row_ink);
    else if(chooser && kept)kept->draw_name(c);
    draw_set_rows(c, lower, list, rows, page.row - page.first, input ? &hits : nullptr);
    if (has_bar) {
        const int bar_y = rows.row[0].y;
        draw_scroll_bar(c, lower, at, left_end - 15, bar_y, rows.end - 1 - bar_y, input ? &hits : nullptr);
    }
    draw_learned_card(c, d, t, upper, learned);
    const auto b=buttons(lower,chooser);
    if(places)*places=b;
    if(chooser){
        pill(c,lower,b.info,b.info_from,84,177);
        pill(c,lower,b.help,b.help_from,251,177);
        // The original Back pill is taller than the two footer pills. Mask
        // just its medallion and arrow; copying the gold would leave a block
        // through the outline of the new pill.
        viewer_shop_cards::button_body(c,b.back.x,b.back.y,b.back.w);
        if(kept && !kept->back.empty())kept->draw_back(c,b.back);
        else if(back_whole(lower))back_ink(lower,c,b.back);
        else viewer_clan::draw_badge(c,d,b.back.x+(b.back.w-12)/2,b.back.y+2,"B"); // not seen yet: its key alone
    }else{
        pill(c,lower,b.clear,b.clear_from,251,161);
        pill(c,lower,b.help,b.help_from,251,177);
    }
    return true;
}
}
