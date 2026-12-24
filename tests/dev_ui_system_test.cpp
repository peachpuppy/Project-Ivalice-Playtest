// Widescreen System menu > Config page (runtime/dev_ui_system.hpp). Boxes and
// text positions are from IVALICE_DEV_POLY_DUMP on 966-47, System Menu > Config,
// frame 2700 (middle-256 DS px): help box 2..253 x 128..167, CONFIG MENU box
// 31..223 x 24..104; help text "Pressing [+] moves the map cursor up and to the"
// / "right." in 16x16 cells, rows 132 and 148.
#include "dev_ui_system.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using dev_ui_system::Box;
using dev_ui_system::Item;

// Lay a string out as the DS does: `adv` px per letter, `space` px per blank, '+' = a
// 16-px icon. Returns the items; `end` = x after the last item.
static std::vector<Item> line(const std::string& s,int x,int y,int adv,int space,int* end=nullptr){
    std::vector<Item> v;
    for(char c:s){
        if(c==' '){v.push_back({x,y,0,true});x+=space;}
        else if(c=='+'){v.push_back({x,y,16,false});x+=16;}
        else{v.push_back({x,y,adv,false});x+=adv;}
    }
    if(end)*end=x;
    return v;
}

int main(){
    const Box help{2,128,253,167},dialog{31,24,223,104};
    // Detection: the real page; not the Save/Load/Config list (top right), not a help box
    // that leaves the DS width, not a dialog below the help box.
    CHECK(dev_ui_system::help_box(help));
    CHECK(dev_ui_system::config_page(help,dialog));
    CHECK(!dev_ui_system::help_box({204,8,255,60}));
    CHECK(dev_ui_system::help_piece(help,{10,132,25,147}) && dev_ui_system::help_piece(help,{243,132,258,147})); // a full line's last letter
    CHECK(!dev_ui_system::help_piece(help,{243,132,266,147}) && !dev_ui_system::help_piece(help,{256,132,271,147}) &&
          !dev_ui_system::help_piece(help,{243,100,258,115}));
    CHECK(!dev_ui_system::help_box({20,128,231,167}));
    CHECK(!dev_ui_system::config_page(help,{31,170,223,190}));
    CHECK(!dev_ui_system::help_box({2,10,253,50}));
    std::puts("dev_ui_system: Config page found by its two boxes PASS");

    // 16:9 box: the DS inset (2 px) kept from both widened frame edges.
    const Box wide=dev_ui_system::wide_help_box(help,43);
    CHECK(wide.x0==-41 && wide.x1==296 && wide.y0==128 && wide.y1==167);
    CHECK(dev_ui_system::text_origin(wide,8)==-33 && dev_ui_system::text_right(wide,8)==289);
    CHECK(dev_ui_system::capacity(help,4,16)==2);
    std::puts("dev_ui_system: help box spans the 16:9 frame PASS");

    // The real help text: two DS rows become one row, centred in the box's two rows.
    {
        int end=0;
        std::vector<Item> t=line("Pressing + moves the map cursor up and to the",10,132,5,4,&end);
        CHECK(end<=246);
        const std::vector<Item> t2=line("right.",10,148,5,4);
        t.insert(t.end(),t2.begin(),t2.end());
        std::array<std::array<int,2>,192> at{};
        const auto f=dev_ui_system::flow_help(t.data(),static_cast<int>(t.size()),-33,289,132,16,2,at);
        CHECK(f.ok && f.rows==1);
        for(size_t i=0;i<t.size();++i)CHECK(at[i][1]==140);            // centred: 132 + 16/2
        CHECK(at[0][0]==-33);                                           // origin
        for(size_t i=1;i+6<t.size();++i)CHECK(at[i][0]-at[0][0]==t[i].x-t[0].x); // the first DS row keeps every offset
        const size_t r=t.size()-6;                                      // "right." follows "the" after one typical gap
        CHECK(at[r][0]==at[r-1][0]+5+4);
        for(size_t i=r;i<t.size();++i)CHECK(at[i][0]-at[r][0]==t[i].x-t[r].x);
    }
    std::puts("dev_ui_system: help text rewraps at the game's spacing PASS");

    // A line break the game made while the next word still had room stays.
    {
        std::vector<Item> t=line("Message speed.",10,132,5,4);
        const std::vector<Item> t2=line("Set the speed at which messages appear.",10,148,5,4);
        t.insert(t.end(),t2.begin(),t2.end());
        std::array<std::array<int,2>,192> at{};
        const auto f=dev_ui_system::flow_help(t.data(),static_cast<int>(t.size()),-33,289,132,16,2,at);
        CHECK(f.ok && f.rows==2);
        CHECK(at[0][1]==132 && at[t.size()-1][1]==148);
        CHECK(at[14][0]==-33);                                          // "Set" starts the second row
    }
    // A long word sequence wraps at the new right edge; ink stays inside.
    {
        // 9 words of 40 px + 4-px gaps: 392 px, more than the 322-px row.
        std::vector<Item> t=line("aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa",10,132,4,4);
        std::array<std::array<int,2>,192> at{};
        const auto f=dev_ui_system::flow_help(t.data(),static_cast<int>(t.size()),-33,289,132,16,2,at);
        CHECK(f.ok && f.rows==2);
        for(size_t i=0;i<t.size();++i)if(!t[i].blank)CHECK(at[i][0]+4<=289);
        // More text than the box holds: nothing is moved (the page stays as drawn).
        std::array<std::array<int,2>,192> none{};
        CHECK(!dev_ui_system::flow_help(t.data(),static_cast<int>(t.size()),-33,100,132,16,2,none).ok);
        CHECK(none[0][0]==0 && none[0][1]==0);
    }
    // One DS row stays one row, centred.
    {
        const std::vector<Item> t=line("Set the cursor type.",10,132,5,4);
        std::array<std::array<int,2>,192> at{};
        const auto f=dev_ui_system::flow_help(t.data(),static_cast<int>(t.size()),-33,289,132,16,2,at);
        CHECK(f.ok && f.rows==1 && at[0][0]==-33 && at[0][1]==140);
    }
    std::puts("dev_ui_system: kept breaks, wrap, overflow, one row PASS");

    // Save / Load header bar (966-22 dump, frame 2450): DS 4..252 x 5..24.
    {
        const Box bar{4,5,252,24};
        CHECK(dev_ui_system::header_bar(bar));
        const Box w=dev_ui_system::wide_help_box(bar,43);
        CHECK(w.x0==-39 && w.x1==294);                         // wide 4..337: the DS inset kept at both 16:9 edges
        CHECK(!dev_ui_system::header_bar({13,36,242,95}));       // a slot card
        CHECK(!dev_ui_system::header_bar({4,104,252,167}));      // lower on the page
        CHECK(!dev_ui_system::header_bar({60,5,201,24}));        // a short bar (a dialog title)
        CHECK(!dev_ui_system::header_bar({4,5,252,60}));         // too tall
    }
    std::puts("dev_ui_system: Save/Load header bar PASS");
    return 0;
}
