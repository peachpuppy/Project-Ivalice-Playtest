#pragma once
// Which width the lower screen is shown at: 4:3 (the DS picture between bars)
// or 16:9 (with the widened 3D layer at both sides). Decided once per picture
// from measurements only, so tests/dev_wide_gate_test.cpp can replay recorded
// frames. No game memory, frame numbers or timers from a scene list.
// Presentation only: nothing the game sees or computes changes.

namespace wide_gate_rule {
// The 3D engine shows nothing: display mode 0 (DISPCNT bits 16-17) or forced blank (bit 7).
// The DS screen is white then, but the 3D layer still holds the last picture. The game does
// this for 82 pictures while a soft reset (L+R+Start+Select) loads it again.
constexpr bool display_off(unsigned long dispcnt){return !(dispcnt&0x30000ul) || (dispcnt&0x80ul);}
// A screen of one light colour: nothing is on it. For one picture of the soft reset the other 2D
// engine draws the lower screen, still switched off; it has no 3D layer and so no 16:9 of its own.
// Black is left alone: black pictures are the scene boundaries below.
inline bool empty_light(const unsigned* px){
    if((px[0]&0xe0e0e0u)!=0xe0e0e0u)return false;
    for(unsigned i=1;i<256u*192u;++i)if((px[i]^px[0])&0xffffffu)return false;
    return true;
}
// Fills a picture `width` wide with that colour. `native` is always the DS's own 256-wide picture: the
// 2D engine's wide copy of it already has black bars, so testing that copy never found a light screen.
inline bool fill_empty_light(const unsigned* native,unsigned* wide,unsigned width){
    if(!empty_light(native))return false;
    for(unsigned i=0;i<width*192u;++i)wide[i]=native[0];
    return true;
}
constexpr unsigned hold=30,cover_pct=85;
// The last dim pictures of a fade-out are dark enough for a boundary but not black yet. 16:9 stays
// for at most this many of them. Every recorded fade out of a 16:9 scene has one or two.
constexpr unsigned dim_hold=4;
// Still black, a terrain scene may open 16:9 with a little less drawn at the sides. Story 51's
// last battle map has a hole at its left (77 % of that strip drawn), so it faded in with 4:3
// bars and, 213 pictures later, a drifting cloud covered enough of the strip and the picture
// jumped to 16:9 with the mission title on screen (5819-6032). Among the width changes logged
// for 58 story and 17 menu routes no other one has a strip between 53 % and 85 % drawn.
constexpr unsigned black_cover_pct=66;

// One picture, as measured in dev_video.cpp.
struct Frame {
    unsigned world=0;          // battle terrain polygons
    unsigned cards=0;          // screen cards >= 64 px (a dialogue box or banner)
    unsigned left=0,right=0;   // side strips covered by drawn 3D, percent
    bool dark60=false;         // the DS lower screen is mostly black (60 %)
    bool boundary=false;       // ... or (nearly) black everywhere (97 %): a scene boundary
    bool black=false;          // ... or black in every pixel
    bool full=false;           // the runtime drew this whole picture for 16:9 (dev_full_picture.hpp)
    bool empty=false;          // the DS lower screen has one light colour everywhere
};

struct Gate {
    int wide=-1;               // -1 unknown, 0 = 4:3, 1 = 16:9
    unsigned streak=0;         // covered pictures in a row while still 4:3
    unsigned dim=0;            // dim pictures that kept 16:9 since the last lit one; dim_hold+1 = decided
    bool stage_on=false;       // the last picture was a black stage
    bool stage_opened=false;   // 16:9 only because of the black stage
    bool full_on=false;        // the last picture was a whole 16:9 one
    bool after_scene=false;    // nothing has been on the screen since a summon over both DS screens

    void reset(){*this=Gate{};}
    // Such a summon starts from black, where the width of a battle is decided, and ends in white. The battle comes back
    // out of the white, so its first picture that shows anything decides, as after black.
    void scene_shown(){after_scene=true;}
    // Returns whether the width changed (a first decision is not a change).
    bool update(const Frame& f){
        const int before=wide;
        // Finished for 16:9 on its own: wide at once. The picture after it is decided like the first one of a run.
        if(f.full){const Gate was=*this;reset();wide=1;full_on=true;return was.wide==0;}
        if(full_on)reset();
        if(after_scene){
            if(f.empty)return false;
            reset();
            if(!f.boundary){wide=f.world>0 && f.left>=black_cover_pct && f.right>=black_cover_pct;return before>=0 && before!=wide;}
        }
        // A dim picture between a lit one and black is still the old scene, faded: it says nothing
        // about the next scene's width. Deciding there gave the last two pictures of a fade 4:3 bars
        // (the area map, story 54, 45818-45819; colour flashes, story 34, 12862-12863 and story 1,
        // 12432-12433). Keep 16:9 and decide at the first black picture. A dark screen that stays is
        // decided after dim_hold pictures, as black is; 4:3 never opens or waits here.
        if(f.boundary && !f.black && wide==1 && dim<dim_hold){++dim;return false;}
        const bool undecided=!f.boundary && dim>0 && dim<=dim_hold;
        dim=f.boundary?dim_hold+1:0;
        // v0.4 "black stage": a dialogue box or banner on a mostly black screen
        // (New Game opening, "There's the bell.", 966-75 frames 4287-4809). Its
        // sides are black in 16:9 as in 4:3, so it may show 16:9 with the box at
        // the new edge (no jump when the classroom appears). It never decides at
        // a scene boundary (a fade frame with a card would keep the next, possibly
        // 4:3-composed, scene wide: the title on 966-77); once the scene is
        // visible it opens 16:9 at once (no hold), so the box does not jump after
        // half a second. (Hidden terrain may already be loaded behind the black,
        // 966-76 dump 4700, so what is visible decides: nothing drawn in the strips.)
        // Once shown 16:9 the dialogue box sits in a strip (966-77: right strip
        // 12-29% drawn), so a black stage that is already wide stays while it is
        // still black with a card.
        const bool stage=f.cards>0 && f.dark60 && (f.left+f.right<=10u || (stage_on && wide==1));
        stage_on=stage;
        // ws6: only a scene with battle terrain widens (the area map is made of screen
        // cards that cover the strips too, but its 4:3 frame is part of the picture).
        const int verdict=f.world>0 && f.left>=cover_pct && f.right>=cover_pct;
        // A black stage's 16:9 is not sticky: when the screen stops being one (the title
        // brightening after its fade, 966-78 frames 857-1229) it is 4:3 again at once.
        const int opens=f.world>0 && f.left>=black_cover_pct && f.right>=black_cover_pct;
        if(wide<0 || f.boundary){wide=f.boundary?opens:verdict;streak=0;stage_opened=false;}
        // The next scene lit up without a black picture between: it is decided now, as at a boundary.
        else if(undecided && wide==1 && !stage && !opens){wide=0;streak=0;stage_opened=false;}
        else if(stage && !wide){wide=1;streak=0;stage_opened=true;}
        else if(stage_opened && wide==1 && !stage && !verdict){wide=0;streak=0;stage_opened=false;}
        // Sticky (integration, pass 4): between scene boundaries the picture only
        // widens (once the strips have been covered for `hold` frames) and
        // never narrows again, so a battle does not flip between 4:3 and 16:9 (and
        // the HUD between layouts) when the camera nears a map edge.
        else if(verdict && !wide){if(++streak>=hold){wide=1;streak=0;stage_opened=false;}}
        else if(verdict && stage_opened)stage_opened=false; // terrain now justifies 16:9 on its own
        else streak=0;
        return before>=0 && before!=wide;
    }
};
} // namespace wide_gate_rule
