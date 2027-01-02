#pragma once
// The parts of the game's pages, from game memory: which are open, whether they stand or move, and where.
//
// Every page is built from parts (panels, lists, button lines) that the game keeps in one list: 28 places from 0x02130FC8,
// and at 0x021310A8 how many of them are in use. The first word of an object names its kind.
// Look at all 28 places, never only at the first "count": the game puts a new part into the first empty place (0x020B1950,
// it refuses the 29th) and empties the place of one that closes (0x020B199C), so there are gaps, and parts stand behind the
// count: in 464 of 1570 memory pictures. The 28 words from 0x02131038 are the same parts once more, in drawing order.
// The list does not depend on the language, on colours or on what lies behind the page, and a part is in it before its
// first pixel is on the screen. In each object
//   +0x78  its state: 7 at rest, bit 0x100 on its way in or out, bit 4 while it is there at all (3: left behind, idle)
//          and bit 0x20 from the moment the game closes it for good: the player leaves the page it belongs to
//   +0x60  its way, 0 (away) to 4096 (in place), on a sine; the same values in and out
//   +0x62  its direction: 2 on its way in, 3 standing, 4 on its way out, 1 away. It agreed with the change of the way in
//          all 595 steps of 14 kinds of parts (1043 memory pictures). Take the direction from here, never from which other
//          part is missing: the parts of a page leave the list one after the other, in an order of their own.
//   +0x28  its pieces (frame, lines of text): a table with their addresses, and at +0x2C how many. Each has a bit that
//          says whether it is drawn. A part can stand "at rest" in its place and draw nothing: so does a quest's text from
//          the moment the player chooses Dispatch. Whoever wants to know what is on the screen asks draws_anything() too.
// How far that way is on the screen depends on the part, and is measured once per part (rows_to_go).
// Never ask for "the eighth part": what stands where in the list follows the order of the player's visits. A page's own
// record, when it has one, says which part is whose (dev_unit_pages.hpp for the Unit Menu, quest_page() for the Pub).
//
// Memory is one picture ahead of the DS screens: a page that is drawn from both takes the reading of the picture before.
// Seen keeps the two apart.
#include "dev_guest_ram.hpp"
#include <algorithm>
#include <array>

namespace viewer_parts {
using Ram=viewer_shop::Ram;
constexpr uint32_t list=0x02130fc8u,list_count=0x021310a8u,places=28;
constexpr int in_place=4096;

// About `closing`: in the Shop's Buy the bit is there two pictures before the list begins to move out. With R to Item Info
// the list moves out without it. In 4574 memory pictures no part with the bit ever came back (153 of 153 went on closing
// or left the list), so it is a sure sign that the player leaves.
// Its absence says nothing. The Shop and the Bazaar close their parts with it, but the Clan Menu, the Unit Menu and the
// Pub's lists send theirs away without it.
struct Part {
    uint32_t object=0;  // 0: not open
    bool up=false;      // on the screen or on its way
    bool rest=false;    // up, and standing
    bool closing=false; // the player leaves this page (see above)
    bool leaving=false; // up, and on its way out
    int way=0;          // 0 to in_place
};
inline Part part(const Ram& r,uint32_t object){
    Part p;
    if(!object || object%4 || !r.ok(object,0x7c))return p;
    const uint32_t state=r.u32(object+0x78);
    p.object=object;p.up=(state&4)!=0;p.rest=p.up && !(state&0x100);
    constexpr uint32_t closing_bit = 0x20;
    p.closing = (state & closing_bit) != 0;
    constexpr uint8_t on_its_way_out = 4;
    p.leaving = p.up && !p.rest && r.u8(object + 0x62) == on_its_way_out;
    p.way=p.rest?in_place:p.up?std::clamp<int>(static_cast<int16_t>(r.u16(object+0x60)),0,in_place):0;
    return p;
}
// Calls take(object, kind) for each open part, in the order of their places. False: the list cannot be read, and nothing may
// be decided from it.
template<class Take>
inline bool each(const Ram& r,Take take){
    if(!r.p)return false;
    if(r.u32(list_count)>places)return false;
    for(uint32_t i=0;i<places;++i){
        const uint32_t object=r.u32(list+4*i);
        if(!object)continue;
        if(object%4 || !r.ok(object,4))return false;
        take(object,r.u32(object));
    }
    return true;
}

struct OpenPart {
    uint32_t object = 0; // where it is in game memory
    uint32_t kind = 0;   // its first word, the same for all parts of one kind
};

// All parts the game has in its list, as something a loop can walk through.
struct OpenParts {
    std::array<OpenPart, places> parts{};
    unsigned count = 0;
    bool readable = false; // false: nothing may be decided from the list, and it is empty here

    const OpenPart* begin() const { return parts.data(); }
    const OpenPart* end() const { return parts.data() + count; }
};

inline OpenParts open_parts(const Ram& ram) {
    OpenParts open;
    open.readable = each(ram, [&](uint32_t object, uint32_t kind) {
        open.parts[open.count++] = {object, kind};
    });
    return open.readable ? open : OpenParts{};
}

// Also true for a part that a page left behind when the player closed it.
inline bool has_part(const Ram& ram, uint32_t kind) {
    for (const OpenPart& part : open_parts(ram)) {
        if (part.kind == kind) return true;
    }
    return false;
}

// The part of this kind that is up; if none is, one that was left behind; if there is none at all, object 0. A part that
// is not there is away: its way is 0, never in_place.
inline Part find(const Ram& r,uint32_t kind){
    Part found;
    const bool read=each(r,[&](uint32_t object,uint32_t type){
        if(type!=kind || found.up)return;
        const Part p=part(r,object);
        if(p.up || !found.object)found=p;
    });
    return read?found:Part{};
}
// How many columns farther to the left than usual a panel with slots stands (Fitting Room, Change Equipment, Set
// Abilities). It has room for a name of 88 columns. For a longer one the game makes the panel that much wider. `part`
// knows the resting place from the picture on in which the game fills the list; 0 before that.
inline int slots_panel_columns_left(const Ram& ram, uint32_t part) {
    constexpr uint32_t left_offset = 0x1c;
    constexpr int usual_left = 128;
    constexpr int most_columns = 16;
    if (!part || !ram.ok(part, left_offset + 2)) {
        return 0;
    }
    const int columns = usual_left - ram.u16(part + left_offset);
    return columns > 0 && columns <= most_columns ? columns : 0;
}

// Is any of this part drawn? The game can take all its pieces off in one picture (see +0x28 above).
// In 60 memory pictures every part with a table of pieces had the shape below. Some kinds have no table: false.
inline bool draws_anything(const Ram& ram, uint32_t object) {
    constexpr uint32_t table_offset = 0x28;       // points to the addresses of the pieces
    constexpr uint32_t count_offset = 0x2c;
    constexpr uint32_t piece_state_offset = 0x08; // in each piece
    constexpr uint32_t piece_is_drawn = 0x400000;
    constexpr uint32_t most_pieces = 1024;        // a quest's text has 144

    if (!object || !ram.ok(object, count_offset + 4)) return false;
    const uint32_t table = ram.u32(object + table_offset);
    const uint32_t count = ram.u32(object + count_offset);
    if (count > most_pieces || !ram.ok(table, 4 * count)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t piece = ram.u32(table + 4 * i);
        if (!ram.ok(piece, piece_state_offset + 4)) continue;
        if (ram.u32(piece + piece_state_offset) & piece_is_drawn) return true;
    }
    return false;
}

// A part that goes in from `rows` away: the rows it still has to go, rounded away from its place as the game does it.
constexpr int rows_to_go(int way,int rows){return (rows*(in_place-way)+in_place-1)/in_place;}

// A reading of game memory, as it was when the DS screens of this picture were drawn.
template<class T>
struct Seen {
    T now{},next{};bool started=false;
    void step(const T& read){if(!started)next=read;started=true;now=next;next=read;} // the first picture has none before it
    void reset(){*this={};}
};
} // namespace viewer_parts
