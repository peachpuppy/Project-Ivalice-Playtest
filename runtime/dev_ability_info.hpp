#pragma once
// The two lists of Set Abilities that stand under the unit page: Ability Info (R on a set of abilities: what the set
// holds) and the choices for the R and P slots. The game builds both from one kind of widget and tells them apart by a
// number. Read from that widget, never from its pictures.
#include "dev_window_shop.hpp"

namespace viewer_ability_info {
constexpr uint32_t list_widget=0x021385e8u;
// Spare memory, 2026-12-22, six-unit save, frames 3060-3720. Flags 7 while the page is up, also under its Help; 3 once it
// has given the controls back. The widget then stays in memory until Set Abilities is opened anew, beside the next one.
struct Page {
    enum Kind {none,reaction=99,passive=100,info=101} kind=none; // the game's own numbers
    bool open=false;    // the page is up
    bool focused=false; // its list has the cursor
    // `count` entries in `columns` columns and `rows` rows, `visible` rows in view from `first` on; the cursor stands on
    // (row, column) of what is in view. ok: these numbers make sense.
    bool ok=false;
    int count=0,rows=0,columns=1,visible=0,first=0,row=0,column=0;
    bool choices()const{return open && (kind==reaction || kind==passive);}
    bool detail()const{return open && kind==info;}
};
inline Page read(const viewer_shop::Ram& r){
    if(!r.p || r.u32(0x021326d4)!=0)return {}; // guest step 0, as Set Abilities
    Page found;
    for(const auto& [widget,type]:viewer_parts::open_parts(r)){
        if(type!=list_widget || r.u32(widget+0x78)!=7 || !r.ok(widget,0x20c))continue;
        const auto list=r.u32(widget+8),kind=r.u32(widget+0x208);
        if(found.open || kind<Page::reaction || kind>Page::info || list%4 || !r.ok(list,0xc8) || r.u32(list)!=0x020b31e8)return {};
        found.kind=static_cast<Page::Kind>(kind);
        found.open=true;found.focused=(r.u32(list+0xc4)&0x10)!=0;
        found.visible=r.u16(list+0x98);found.columns=r.u16(list+0x9e);
        found.rows=r.u16(list+0x9c);found.count=r.u16(list+0xa0);
        found.first=r.u16(list+0xa6);found.row=r.u16(list+0xa4);found.column=r.u16(list+0xa8);
        // A set the unit has learned nothing of yet has no rows and no cursor.
        const int columns=kind==Page::info?2:1,marked=(found.first+found.row)*columns+found.column;
        found.ok=found.columns==columns && found.visible==(kind==Page::info?3:5) && found.count<=128 &&
                 found.rows==(found.count+columns-1)/columns && found.column<columns && found.row<found.visible &&
                 (found.count?marked<found.count:marked==0);
    }
    return found;
}
} // namespace viewer_ability_info
