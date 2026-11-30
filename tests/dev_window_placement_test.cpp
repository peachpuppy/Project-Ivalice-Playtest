// Authored numbers and text only; no window, monitor or game input.
// Checks the game window's first size and place, the DPI change rule and
// the remembered place (window.ini) in dev_window_placement.hpp.
#include "dev_window_placement.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"placement check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_place;

static void check_first_size(){
    int w=0,h=0;
    // The owner's spare laptop: 1920x1200 at 150% (work area 1920x1128),
    // frame + caption + menu bar about 24x92 physical pixels: a 16:9 picture
    // whose window fits 85% of the work area.
    largest_client(1920,1128,24,92,wide_shape(),85,w,h);
    CHECK(w==1536 && h==864 && w*9==h*16);
    CHECK(w+24<=1920*85/100 && h+92<=1128*85/100);
    // 1920x1080 at 100% (work area 1920x1040).
    largest_client(1920,1040,16,59,wide_shape(),85,w,h);CHECK(w==1456 && h==819 && w*9==h*16);
    // The single-screen 16:10 view and the stacked window keep their shapes.
    largest_client(1920,1040,16,59,single_shape(),85,w,h);CHECK(w==1312 && h==820);
    largest_client(1920,1040,16,59,stacked_shape(stacked_band(96)),85,w,h);
    CHECK(w==520 && h==824 && (h-44)*256/384==w);
    // Small screens: smaller, never below the minimum.
    largest_client(640,480,16,59,wide_shape(),85,w,h);CHECK(w==528 && h==297);
    largest_client(300,200,16,59,wide_shape(),85,w,h);CHECK(w==320 && h==180);
    // Help band of the stacked window grows with scaling.
    CHECK(stacked_band(96)==44 && stacked_band(120)==55 && stacked_band(144)==66 && stacked_band(72)==44);
    // Centred on the work area (which need not start at 0,0).
    CHECK((centred({0,0,1920,1040},1472,878)==Box{224,81,1472,878}));
    CHECK((centred({1920,-200,1920,1080},800,600)==Box{2480,40,800,600}));
    CHECK((centred({0,0,800,600},1000,700)==Box{0,0,1000,700})); // too big: top-left stays reachable
}

static void check_dpi_change(){
    int w=0,h=0;
    // 100% -> 150% -> 100%: an exact 16:9 picture stays exact and comes back the same.
    scale_client(1280,720,96,144,wide_shape(),wide_shape(),w,h);CHECK(w==1920 && h==1080);
    scale_client(1920,1080,144,96,wide_shape(),wide_shape(),w,h);CHECK(w==1280 && h==720);
    scale_client(1536,864,144,120,wide_shape(),wide_shape(),w,h);CHECK(w==1280 && h==720);
    // Stacked: two 4:3 screens under the help band, whose height also scales.
    scale_client(520,824,96,144,stacked_shape(44),stacked_shape(66),w,h);CHECK(w==780 && h==1236 && (h-66)*256/384==w);
    // A size the player chose freely scales as it is (rounded).
    scale_client(1000,600,96,144,wide_shape(),wide_shape(),w,h);CHECK(w==1500 && h==900);
    scale_client(1001,601,96,120,wide_shape(),wide_shape(),w,h);CHECK(w==1251 && h==751);
    // No change, or nonsense DPI: unchanged.
    scale_client(1001,601,96,96,wide_shape(),wide_shape(),w,h);CHECK(w==1001 && h==601);
    scale_client(1001,601,0,144,wide_shape(),wide_shape(),w,h);CHECK(w==1001 && h==601);
}

static void check_saved_place(){
    const std::vector<Box> two={{0,0,1920,1040},{1920,0,1920,1080}};
    CHECK(pick_work({100,100,800,500},two)==0);
    CHECK(pick_work({2000,50,800,500},two)==1);
    CHECK(pick_work({1800,100,800,500},two)==1); // across both: the one holding most of it
    CHECK(pick_work({-3000,100,800,500},two)==-1); // a monitor that is gone
    CHECK(pick_work({-750,100,800,500},two)==-1);  // only 50 pixels of title bar left to grab
    CHECK(pick_work({100,-20,800,500},two)==-1);   // title bar above the screen
    CHECK(pick_work({100,100,800,500},{})==-1);
    CHECK(pick_work({100,100,0,0},two)==-1);
    CHECK(pick_work({1850,100,60,40},two)==0);      // a narrow window needs only its own width
    CHECK((keep_inside({1500,900,800,500},two[0])==Box{1120,540,800,500}));
    CHECK((keep_inside({-30,-10,800,500},two[0])==Box{0,0,800,500}));
    CHECK((keep_inside({100,100,800,500},two[0])==Box{100,100,800,500}));
}

static void check_file(){
    Saved a;a.ok=true;a.x=10;a.y=20;a.w=1280;a.h=720;a.dpi=96;
    const std::string one=write("","widescreen",a);
    CHECK(one==std::string(header())+"\n[widescreen]\nx = 10\ny = 20\nwidth = 1280\nheight = 720\ndpi = 96\nmaximized = 0\n");
    Saved r=read(one,"widescreen");
    CHECK(r.ok && r.x==10 && r.y==20 && r.w==1280 && r.h==720 && r.dpi==96 && !r.maximized);
    CHECK(!read(one,"standard").ok); // each presentation has its own section
    // A second section is added; the first and the comments stay.
    Saved b;b.ok=true;b.x=-1900;b.y=-8;b.w=780;b.h=1236;b.dpi=144;b.maximized=true;
    const std::string two=write(one,"standard",b);
    CHECK(two.find(header())==0 && read(two,"widescreen").x==10);
    r=read(two,"standard");CHECK(r.ok && r.x==-1900 && r.y==-8 && r.dpi==144 && r.maximized);
    // Rewriting is stable: same values, same text.
    CHECK(write(two,"standard",b)==two);
    // Updating one section keeps the other.
    a.x=300;const std::string three=write(two,"widescreen",a);
    CHECK(read(three,"widescreen").x==300 && read(three,"standard").x==-1900);
    CHECK(write(three,"widescreen",a)==three);
    // Hand edits: CRLF, spaces, case, comments; own comments before the first section are kept.
    const std::string hand="; mine\r\n[WideScreen]\r\n  X = 5 \r\n# note\r\ny=6\r\nWIDTH = 640\r\nheight = 360\r\n";
    r=read(hand,"widescreen");CHECK(r.ok && r.x==5 && r.y==6 && r.w==640 && r.h==360 && r.dpi==96);
    CHECK(write(hand,"widescreen",a).find("; mine\n\n[widescreen]\n")==0);
    // Anything incomplete or odd: not used (the default place is chosen instead).
    CHECK(!read("[widescreen]\nx = 1\ny = 2\nwidth = 640\n","widescreen").ok);        // no height
    CHECK(!read("[widescreen]\nx = 1\ny = 2\nwidth = 640\nheight = big\n","widescreen").ok);
    CHECK(!read("[widescreen]\nx = 1\ny = 2\nwidth = 10\nheight = 10\n","widescreen").ok); // too small
    CHECK(!read("[widescreen]\nx = 1\ny = 2\nwidth = 640\nheight = 360\ndpi = 5\n","widescreen").ok);
    CHECK(!read("x = 1\ny = 2\nwidth = 640\nheight = 360\n","widescreen").ok); // outside any section
    CHECK(!read("","widescreen").ok);
}

int main(){
    check_first_size();
    check_dpi_change();
    check_saved_place();
    check_file();
    std::puts("dev_window_placement: PASS");
    return 0;
}
