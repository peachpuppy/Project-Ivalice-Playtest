#pragma once
// v0.4.7 (owner, Dec 22: Sort Units layout B, "all units stay in sight"): room for a taller panel over the Unit Info roster.
// While SORT BY stands in the Unit Menu's place that panel is `full` DS rows taller. In the 16:9 picture only, the
// benches, the units on them, their shadows and the floor's pattern then stand a little further right (clear of the
// portrait) and lower (clear of the panel); the portrait, its plate and the game's own render stay where they are.
// The floor is a screen-wide backdrop with a repeating pattern, so it has no edge that could come into view.
// Manual Sort (owner, Dec 22) has the same pieces stand `side` columns further right while the unit in the hand is on a
// place behind the stats panel.
#include <algorithm>
#include <cstdint>

namespace scene_room {
// A presentation request or answer: the mode in the low byte, then how far the panel has grown, how far it will, and side.
struct Room {
    int grown=0,full=0,side=0;
    constexpr bool any()const{return grown>0 || side>0;}
    bool operator==(const Room&)const=default;
};
constexpr int pack(int mode,Room r){return (mode&255)|std::clamp(r.grown,0,255)<<8|std::clamp(r.full,0,255)<<16|std::clamp(r.side,0,127)<<24;}
constexpr int mode_of(int packed){return packed&255;}
constexpr Room room_of(int packed){return {(packed>>8)&255,(packed>>16)&255,(packed>>24)&127};}

constexpr int32_t backdrop_depth=16774000; // the floor: bands at 16776704, pattern at 16774656; shadows end at 16772608
constexpr int menu_bottom=75;       // first free DS row under the Unit Menu's panel and its shadow (canvas row 99)
constexpr int head_room=14;         // empty rows at the top of a unit's 32x32 picture
constexpr int crystal_top=88;       // DS row of the crystal over the chosen unit, which always stands at one place
constexpr int first_rows=20;        // the panel grows this much in every language, before the length of its names is known
constexpr int right=32,most_down=48;// most_down: the chosen unit's bench stays whole at the bottom
struct Shift {int x=0,y=0;};
// top: the first row of the highest piece on the benches.
constexpr Shift shift(Room r,int top){
    if(r.full<=0 || r.grown<=0)return {std::max(r.side,0),0};
    const auto down=[top](int full){
        const int free_row=menu_bottom+full;
        return std::clamp(std::max(free_row-(top+head_room),free_row-crystal_top)+1,0,most_down);
    };
    // The same way for the first rows whatever comes after them, so more rows never send the units back.
    const int first=std::min(first_rows,r.full),grown=std::min(r.grown,r.full);
    if(grown<=first)return {std::max(r.side,right*grown/first),down(first)*grown/first};
    return {std::max(r.side,right),down(first)+(down(r.full)-down(first))*(grown-first)/(r.full-first)};
}
// The pattern repeats every 32 columns and 16 rows of its 128x128 picture (coordinates in 1/16).
constexpr int pattern_s(int s,int x){return s+((32-x%32)%32)*16;}
constexpr int pattern_t(int t,int y){return t+((16-y%16)%16)*16;}
} // namespace scene_room
