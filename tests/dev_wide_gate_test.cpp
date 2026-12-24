// The 4:3 / 16:9 decision (runtime/dev_wide_gate.hpp), replayed from measured
// frames (DEV_VIDEO_WIDE_GATE_SWITCH and DEV_WIDE_REGS lines of real runs).
#include "dev_wide_gate.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using wide_gate_rule::Frame;
using wide_gate_rule::Gate;
using wide_gate_rule::display_off;

static Frame lit(unsigned l,unsigned r,unsigned world=1){return {world,0,l,r,false,false};}
static Frame dim(unsigned l,unsigned r,unsigned world=1){return {world,0,l,r,true,true};}
static Frame black(unsigned l,unsigned r,unsigned world=1){return {world,0,l,r,true,true,true};}

int main(){
    {   // The soft reset's one picture from the other 2D engine: white all over.
        static unsigned px[256*192];
        for(unsigned& p:px)p=0xffffffffu;
        CHECK(wide_gate_rule::empty_light(px));
        static unsigned wide[342*192]; // black at both sides, as the 2D engine hands it over
        for(unsigned y=0;y<192;++y)for(unsigned x=0;x<342;++x)wide[y*342+x]=x<43 || x>=299?0xff000000u:0xffffffffu;
        CHECK(!wide_gate_rule::empty_light(wide) && wide_gate_rule::fill_empty_light(px,wide,342));
        for(unsigned p:wide)CHECK(p==0xffffffffu);
        px[256*191+255]=0xff000000u;CHECK(!wide_gate_rule::empty_light(px)); // something on it
        wide[0]=7u;CHECK(!wide_gate_rule::fill_empty_light(px,wide,342) && wide[0]==7u);
        for(unsigned& p:px)p=0xff000000u;
        CHECK(!wide_gate_rule::empty_light(px));                             // black is a scene boundary
    }
    {   // A first decision is not a switch. Terrain covered on both sides is wide at once.
        Gate g;CHECK(!g.update(black(100,99)));CHECK(g.wide==1);
        // Sticky between boundaries: a camera at the map edge does not narrow it.
        for(int i=0;i<100;++i)CHECK(!g.update(lit(53,93)));
        CHECK(g.wide==1);
        // A black frame with no 3D: 4:3 for whatever follows (menus, the title).
        CHECK(g.update(black(0,0,0)));CHECK(g.wide==0);
        // Screen cards without terrain never widen.
        for(int i=0;i<100;++i)CHECK(!g.update(lit(100,99,0)));
        CHECK(g.wide==0);
    }
    {   // 4:3 widens mid-scene only after `hold` covered pictures in a row.
        Gate g;g.update(black(53,93));CHECK(g.wide==0); // story 25, 34777
        for(unsigned i=1;i<wide_gate_rule::hold;++i)CHECK(!g.update(lit(85,100)));
        CHECK(!g.update(lit(84,100)) && g.streak==0);
        for(unsigned i=1;i<wide_gate_rule::hold;++i)CHECK(!g.update(lit(85,100)));
        CHECK(g.update(lit(85,100)) && g.wide==1);
    }
    {   // Black stage: opens at once, not at a boundary, and is not sticky.
        Gate g;g.update({0,1,0,0,true,true,true});CHECK(g.wide==0);
        CHECK(g.update({0,1,0,0,true,false}) && g.wide==1 && g.stage_opened);
        CHECK(!g.update({0,1,0,29,true,false}));           // the box itself lies in a strip
        CHECK(g.update({0,0,0,0,false,false}) && g.wide==0); // the title brightens
    }
    {   // Story 34, end of the red flash. 12859-12861: 0x200000 over the scene, 16:9. 12862-12863:
        // the whole DS screen is 0x100000 (dim, so a "boundary") and the 3D layer is empty. 12864: black.
        Gate g;g.update(black(100,99));
        for(int f=12859;f<=12861;++f)CHECK(!g.update({1,0,0,3,false,false}));
        for(int f=12862;f<=12863;++f)CHECK(!g.update(dim(0,0,0)) && g.wide==1);
        CHECK(g.update(black(0,0,0)) && g.wide==0);         // decided again, nothing carried over
        // The same after a 4:3 picture (a title or logo flash) stays 4:3.
        CHECK(!g.update(lit(0,0,0)));CHECK(!g.update(dim(0,0,0)) && g.wide==0);
        // Not at the start of a recording or after a load without a stored width.
        Gate n;CHECK(!n.update(dim(0,0,0)) && n.wide==0);
    }
    {   // Story 54, Save chosen on the area map: 45818-45819 are the map at 2/16 and 1/16, 45820 is black.
        Gate g;g.update(black(100,100));for(int i=0;i<40;++i)CHECK(!g.update(lit(100,44)));
        for(int f=45818;f<=45819;++f)CHECK(!g.update(dim(100,44)) && g.wide==1);
        CHECK(g.update(black(100,44)) && g.wide==0);
        // Fading in from black nothing waits: a 4:3 scene is 4:3 from its first dim picture.
        Gate n;n.update(black(100,100));CHECK(n.update(dim(0,0,0)) && n.wide==0);
    }
    {   // A dark screen that stays, then a 4:3 scene without a black picture between: 4:3.
        Gate g;g.update(black(100,99));g.update(lit(100,99));
        for(unsigned i=0;i<wide_gate_rule::dim_hold;++i)CHECK(!g.update(dim(0,0,0)) && g.wide==1);
        CHECK(g.update(dim(0,0,0)) && g.wide==0);
        for(int i=0;i<60;++i)CHECK(!g.update(dim(0,0,0)) && g.wide==0);
        for(int i=0;i<60;++i)CHECK(!g.update(lit(0,0,0)) && g.wide==0);
        // Fewer dim pictures than the limit: decided on the first lit one.
        Gate n;n.update(black(100,99));n.update(lit(100,99));
        for(int i=0;i<2;++i)CHECK(!n.update(dim(0,0,0)) && n.wide==1);
        CHECK(n.update(lit(0,0,0)) && n.wide==0);
        // A battle that only darkens for a moment stays 16:9, each time.
        Gate b;b.update(black(100,99));b.update(lit(100,99));
        for(int k=0;k<5;++k){for(int i=0;i<3;++i)CHECK(!b.update(dim(100,99)));CHECK(!b.update(lit(100,99)) && b.wide==1);}
        // And after black the sticky width is not questioned by the first lit picture.
        Gate s;s.update(black(100,99));CHECK(!s.update(lit(53,93)) && s.wide==1);
    }
    {   // Story 51, the last battle: 5767 is the first terrain, 5768-5818 black with 77/100 drawn, then
        // the fade-in. 16:9 from the first lit picture; no change when a cloud lifts the left strip to 85.
        Gate g;g.update(black(0,0,0));
        CHECK(g.update(black(100,100)) && g.wide==1);
        for(int f=5768;f<=5818;++f)CHECK(!g.update(black(77,100)));
        for(int f=5819;f<=6040;++f)CHECK(!g.update(lit(f<6003?77:85,100)));
        CHECK(g.wide==1);
        // Lit, the higher limit stays; and no terrain, no 16:9.
        Gate n;n.update(black(0,0,0));for(int i=0;i<100;++i)CHECK(!n.update(lit(77,100)));
        CHECK(!n.update(black(77,100,0)) && n.wide==0);
    }
    {   // A picture drawn whole for 16:9 (the title): wide from its first picture, black or lit, whatever the
        // strips measured; the picture after it is decided afresh, so nothing 4:3 inherits its width.
        Gate g;g.update(black(0,0,0));CHECK(g.wide==0);
        Frame full=black(0,0,0);full.full=true;CHECK(g.update(full) && g.wide==1);
        full=lit(20,20,0);full.full=true;for(int i=0;i<100;++i)CHECK(!g.update(full) && g.wide==1);
        full=dim(20,20,0);full.full=true;for(int i=0;i<20;++i)CHECK(!g.update(full) && g.wide==1);
        Gate next=g;CHECK(next.update(black(0,0,0)) && next.wide==0);
        next=g;CHECK(next.update(dim(0,0,0)) && next.wide==0);
        next=g;CHECK(next.update(lit(100,100,0)) && next.wide==0);
        next=g;CHECK(!next.update(black(100,99)) && next.wide==1);
    }
    {   // A summon over both screens: black before it, white after it, and then the battle is there at once.
        Frame white=lit(0,0,0);white.empty=true;
        Gate g;g.update(black(100,99));g.update(lit(100,99));
        CHECK(g.update(black(2,39)) && g.wide==0);
        for(int i=0;i<600;++i)g.scene_shown();
        for(int i=0;i<34;++i)CHECK(!g.update(white));
        Gate narrow=g,broken_off=g;
        CHECK(g.update(lit(100,100)) && g.wide==1);           // no half second between bars
        CHECK(!narrow.update(lit(53,93)) && narrow.wide==0);  // a map that has never filled 16:9
        for(int i=0;i<5;++i)CHECK(!broken_off.update(black(0,0,0)) && broken_off.wide==0); // a soft reset
        // Without a summon a white flash decides nothing.
        Gate flash;flash.update(black(2,39));CHECK(!flash.update(white));CHECK(!flash.update(lit(100,100)) && flash.wide==0);
    }
    // The DS display switched off (mode 0 or forced blank), as a soft reset leaves it.
    CHECK(display_off(0u) && display_off(0x80u) && display_off(0x10080u) && display_off(0x1f0fu));
    CHECK(!display_off(0x10000u) && !display_off(0x11f0fu) && !display_off(0x20000u) && !display_off(0x30000u));
    std::puts("dev_wide_gate_test ok");
}
