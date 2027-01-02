#pragma once
#include "dev_ability_cards.hpp"
#include "dev_ability_pages.hpp"
#include "dev_card_numbers.hpp"
#include "dev_message_text.hpp"

namespace viewer_ability_cards {
// Choosing for the R or P slot the game shows no set above: its unit page stands there on every row, EQUIPMENT over
// ABILITIES (spare, 2026-12-22, frames 3120-3538). Choosing for an A slot it always shows the marked set. Two places between the rows and one left of them, clear of every name.
inline bool unit_page_above(const uint32_t* upper){
    using viewer_shop::px;
    return px(upper,250,50)==0x3071db && px(upper,250,149)==0x08b2b2 && px(upper,136,130)==0x08b2b2;
}

// The first visit's tutorial is a passive native text window, not Help: mode 6
// across the top of the lower screen (y 16, 56 high; the Set Abilities pages sit
// at x 4, 247 wide), with no Help dialog. Spare memory, 2026-12-10 (p10, frames
// 3100-3410): page 1 "You can assign a set of action abilities..." settled
// (phase 2), A at 3170 reveals page 2 "Choosing a set of abilities..." (phase 0,
// settled again from 3186), A at 3400 closes it (phase 4, gone by 3410). The game
// waits for A or a tap inside its box; B does nothing and nothing behind it takes input.
// French and Spanish say it in two lines per page (246 and 242 x 40): there the message itself decides,
// 52/96 (A), 52/97 (R) or 52/98 (P), or 52/95 for the lesson of the page before. In English the R slot's box is 40
// high too, and A is the only way on: without this message its words were missing on the card.
// `was` is the window found in the last picture. A takes the words out of memory one picture before anything moves
// (phase 3, line 0xffff; the box is still whole on the screen), then comes the next page (phase 0) or the box gets
// smaller (phase 4). In both it stays the lesson (spare memory, 2026-12-22, Spanish: 3001-3005 and 3751-3755).
struct Tutorial {bool open=false,settled=false;uint32_t node=0;int width=0;}; // width: the window's own, full size
inline Tutorial tutorial(const viewer_shop::Ram& r,uint32_t was=0){
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(manager%4 || !r.ok(manager,4))return {};
    Tutorial found;
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x28c) && r.u32(node+0x274)==node && r.u32(node+0x270)==6 &&
           r.u16(node+0x12)==16 &&
           ((node==was && (r.u32(node+0x288)==3 || r.u32(node+0x288)==4)) || (r.u16(node+0x10)<=8 && r.u16(node+0x14)>=240 && r.u16(node+0x14)<=256 && r.u16(node+0x16)==56) ||
            viewer_message::shows(r,node,52,96) || viewer_message::shows(r,node,52,97) || viewer_message::shows(r,node,52,98) ||
            viewer_message::shows(r,node,52,95))){
            found.open=true;found.node=node;found.width=r.u16(node+0x14);found.settled=r.u32(node+0x288)==2 && !active;
        }
        previous=node;node=r.u32(node+4);
    }
    return found;
}

// The top of the Help box over the ability list of Set Abilities and of the choice pages. Every ability there
// has two lines, its name and below it its mark or meter; the box begins where one of them begins.
inline int help_top_over_list(int lowest_top) {
    constexpr int first_name_top = 88;
    constexpr int first_mark_top = 102;
    constexpr int ability_height = 24;
    const int name_start = pages::row_start_above(lowest_top, first_name_top, ability_height);
    const int mark_start = pages::row_start_above(lowest_top, first_mark_top, ability_height);
    return lowest_top < first_mark_top ? name_start : std::max(name_start, mark_start);
}

// Returns where the native box's top-left lettering pixel lands on the card.
inline viewer_layout::Point draw_help(Canvas& c,const uint32_t* lower,Rect area,bool chooser,const Buttons& b={},
                                      const ListColumns& at=english_list,int columns_left=0){
    constexpr int bottom = 185;
    const int x=375-words_w;
    const int lowest_top = bottom - (area.h + 4);
    const int y = help_top_over_list(lowest_top);
    const int text_y = (y + lowest_top) / 2 + 2; // what the box is higher than its words goes above and below them
    box(c,x,y,words_w,bottom-y,0x123449,0x75dfd7,0x247d86);
    draw_box_content(c, lower, area, x + 3, text_y);
    if(landed(lower,chooser,at,columns_left)){
        if(chooser)pill(c,lower,b.info,b.info_from,84,177);
        else pill(c,lower,b.clear,b.clear_from,251,161);
    }
    return {x+3,text_y};
}

struct State {
    viewer_shop_cards::Canvas canvas,base,next;
    viewer_clan::Layout hits;
    viewer_message_layer::ShownByPage messages; // the help and the lesson this page draws itself
    std::vector<uint32_t> scratch;
    uint32_t record=0,lesson_node=0;
    Buttons places,next_places;
    bool visible=false,holding_parent=false,chooser=false,interactive=false,help_open=false,tutorial_open=false;
    Kept kept;
    // While a first-visit hint is open the game takes the crystal off the unit, and gives it back a few pictures after.
    // Nothing on the page can change meanwhile, so the picture from before the hint stays, with the crystal.
    int after_hint=0,shown_row=-1,shown_first=-1;
    int hint_width=0,hint_gap=0; // of the hint's box in the last picture, and pictures without one since
    static constexpr int hint_pictures=15;
    // Which page `base` shows: the slots and the choices for the A slots, or one of the two with the unit page above
    // (dev_ability_pages.hpp).
    enum class Kind {sets,info,reaction} kind=Kind::sets;
    pages::Places at_places{};
    viewer_monument::Layouts monument; // the game's own table; reset() keeps it
    // A page this card cannot read: the window shows both DS screens, so nothing of it is missing, and no other card of
    // the Unit Menu takes it over. Kept until this card can draw again. unread: pictures such a page has been waited for;
    // the game's own way in takes up to 20.
    bool native_page=false;
    int unread=0;
    static constexpr int max_unread=45;
    // Once the page's list has the cursor the buttons of the controller work, so the wait is short then.
    int blind=0;
    static constexpr int max_blind=10;
    // The page's own number for the window's change from one card to the next (viewer_unit_info::Presenter).
    uint64_t layout_id()const{return kind==Kind::info?viewer_card_number::ability_info:kind==Kind::reaction?viewer_card_number::ability_choices:
                                          chooser?viewer_card_number::ability_lists:viewer_card_number::ability_sets;}
    const viewer_shop_cards::Canvas& picture() const{return help_open?canvas:base;}

    void reset(){
        visible=holding_parent=interactive=help_open=tutorial_open=native_page=false;record=lesson_node=0;unread=blind=0;kind=Kind::sets;after_hint=hint_width=hint_gap=0;kept.name.clear();shown_row=shown_first=-1;
        base.clear();hits.pieces.clear();
    }
    uint32_t key_at(int x,int y) const{
        if(!interactive || tutorial_open)return 0; // Only a tap on the tutorial box reaches the game.
        const auto button=kind==Kind::sets?viewer_ability_cards::key_at(x,y,chooser,places):pages::key_at(x,y,at_places);
        return help_open && button!=DEV_BUTTON_Y && button!=DEV_BUTTON_B?0:button;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const viewer_fitting_room::Tracker& t,const viewer_law::Assets& assets,
                const viewer_shop::IconMemory& icons,const uint8_t* ram){
        using Page=viewer_jobs::UnitMenuPage;
        visible=holding_parent=interactive=help_open=tutorial_open=false;
        messages.clear();
        if(lower)kept.see_back(lower);
        hits.pieces.clear();
        if(!ram || !upper || !lower || !t.active || !t.unit_menu || !t.unit.ok ||
           !t.unit.roster || t.unit.is_recruit || !assets.font.ok() || !assets.page_art.ok()){
            reset();return;
        }
        if(record!=t.unit.record){reset();record=t.unit.record;}
        auto page=t.menu_state;
        if(!page.shows_abilities()){
            if(t.step==viewer_fitting_room::Step::choose_unit)
                page=viewer_jobs::read_unit_menu({ram},0,true);
            if(!page.shows_abilities()){base.clear();native_page=false;unread=blind=0;return;}
        }
        const auto detail=viewer_ability_info::read({ram});
        const auto where=pages::info_places(ram);
        if(!where){base.clear();native_page=true;return;} // A language whose pages were never measured: both DS screens.
        // The slots stand and are marked, only their buttons wait for the camera: drawn now, touched later.
        const bool waiting=page.page==Page::ability_transition && page.waiting_slot>=0;
        if(waiting)page={Page::ability_slots,page.waiting_slot,-1,0,page.length,-1,page.panel_columns_left};
        const bool slots=page.page==Page::ability_slots;
        const bool choices=page.page==Page::ability_choices;
        const auto columns=list_columns(dev_game_language::read(ram));
        const bool ready=(slots || choices) && landed(lower,choices,columns,page.panel_columns_left) &&
                         !sliding(lower,help_word) && !(slots && sliding(lower,clear_word)) && !(choices && info_sliding(lower)) &&
                         px(upper,13,96)==0x08b2b2 && px(upper,15,96)==0x1882cb;
        // The marked set stands at the right of the first card; a reaction or passive ability has none, the DS shows the
        // unit page for it.
        const bool reaction=detail.choices();
        const auto msg=viewer_jobs_cards::dialog({ram});
        const auto lesson=tutorial({ram},lesson_node);lesson_node=lesson.node;
        // A question or a message that this page does not know: the layer over all pages shows it, and the page stays as it
        // was, because the DS has the message over the rows this page reads. Without a picture to keep: both DS screens.
        const bool is_covered=msg.kind==viewer_jobs_cards::Overlay::confirm ||
                              (msg.kind==viewer_jobs_cards::Overlay::other && !lesson.open);
        if(is_covered && !base.empty()){visible=true;return;}
        if(is_covered){native_page=true;return;}
        after_hint=lesson.open?hint_pictures:std::max(0,after_hint-1);
        const auto area=msg.kind==viewer_jobs_cards::Overlay::help || lesson.open?
                        viewer_item_cards::message_box(lower):viewer_layout::Rect{};
        if(!wide || stride<256){wide=lower;stride=256;}
        bool drawn=false;
        if(detail.open){
            const Kind now=reaction?Kind::reaction:Kind::info;
            const bool known=kind==now && !base.empty(),covered=area.w && area.y+area.h>38;
            if(unit_page_above(upper) && (reaction?landed(lower,true,columns):pages::info_landed(lower,*where) && (known || !covered)) &&
               !sliding(lower,help_word) && !(reaction && info_sliding(lower)) && (!area.w || area.y+area.h<=(reaction?89:66))){
                const DrawData d{&assets};
                const auto words=viewer_jobs_cards::stat_words(d);
                const auto to=pages::places(d,words);
                monument.read({ram});
                viewer_jobs::roster_scene(next,wide,stride);
                if(detail.ok && pages::unit(next,d,t,upper,icons,monument,dev_game_language::read(ram),words,to)){
                    const bool input=!area.w && detail.focused;
                    if(reaction)pages::choices(next,hits,d,t,lower,detail,columns,to,input);
                    else pages::info(next,hits,lower,detail,to,*where,input,covered?&base:nullptr);
                    pages::footer(next,d,to);
                    const int row=detail.row*8+detail.column;
                    if(!(known && after_hint && shown_row==row && shown_first==detail.first)){
                        base.swap(next);at_places=to;kind=now;shown_row=row;shown_first=detail.first;
                    }
                    chooser=false;
                    drawn=true;interactive=detail.focused;native_page=false;
                }else if(detail.ok)unread=max_unread; // a name that does not fit will not fit later either
            }
        }else if(ready && (!area.w || area.y+area.h<=(choices?89:70))){
            // v0.4.3 B + rework: the game's own roster picture at the one Unit Info placement (its portrait and HP card
            // included; the game's windows are left out of it while this card is up), no painted floor.
            viewer_jobs::roster_scene(next,wide,stride);
            const bool covered_header=choices && area.w && area.y+area.h>57;
            if(slots)kept.see_name(upper);
            if(render(next,hits,scratch,upper,lower,t,assets,page,!area.w,!covered_header,&next_places,columns,&kept)){
                const bool same=!base.empty() && kind==Kind::sets && chooser==choices && shown_row==page.row && shown_first==page.first;
                if(!(same && after_hint)){base.swap(next);places=next_places;chooser=choices;kind=Kind::sets;shown_row=page.row;shown_first=page.first;}
                drawn=true;interactive=!waiting;native_page=false;
            }else{hits.pieces.clear();base.clear();return;} // Unknown settled page: keep all original information.
        }
        if(drawn)unread=blind=0;
        else if((detail.open || (unit_page_above(upper) && pages::info_landed(lower,*where))) && !area.w &&
                (blind=detail.focused?blind+1:0,++unread>max_unread || blind>max_blind)){
            base.clear();hits.pieces.clear();native_page=true;
        }
        if(base.empty()){
            if(native_page)return;
            // Never hold the roster over a tutorial: the original pair shows its text.
            holding_parent=!lesson.open;return;
        }
        visible=true;
        messages.add(msg.window);
        messages.add(lesson.node);
        // Between two pages of a hint the game has no box for one picture: ours stays. A box that closes gets smaller first.
        const bool between=lesson.open && !area.w && hint_width && hint_width+8>=lesson.width && hint_gap<3 && canvas.size()==base.size();
        hint_gap=between?hint_gap+1:0;
        if(!between)hint_width=lesson.open?area.w:0;
        if(between){hits.pieces.clear();tutorial_open=help_open=true;interactive=false;}
        else if(area.w){
            hits.pieces.clear();
            canvas=base;
            const DrawData data{&assets};
            const auto unit = viewer_jobs_cards::accept::from_tracker(t, upper);
            const pages::UnitLists lists{data, unit, upper, icons, at_places.gear, at_places.skills};
            const auto at = kind == Kind::sets
                                ? draw_help(canvas, lower, area, chooser, places, columns,
                                            page.panel_columns_left)
                                : pages::help(canvas, lower, area, at_places, pages::list_y, true, &lists);
            help_open=true;
            if(lesson.open && msg.kind!=viewer_jobs_cards::Overlay::help){
                // The original accepts a stylus tap anywhere in the box.
                tutorial_open=true;interactive=lesson.settled;
                if(interactive)hits.map({area.x,area.y,std::min(area.w,viewer_clan::width-at.x),area.h},at.x,at.y);
            }else interactive=msg.ready;
        }else if(lesson.open){
            // The box is still growing or already gone from the screen while the
            // window remains: keep the card, accept nothing until it settles.
            tutorial_open=true;interactive=false;hits.pieces.clear();
        }
    }
};
}
