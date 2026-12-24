// v0.4.3 gap 8: the auction lot preview is decided from game memory (dev_auction_preview.hpp).
// Authored memory and screens only (no game data): the layout of the game's widget list and its
// auction task as measured on the spare laptop (report v043-gaps-678).
#include "dev_auction_preview.hpp"
#include "open_parts_fixture.hpp"
#include <algorithm>
#include <cstdio>
#include <vector>

namespace pre=viewer_auction_preview;
namespace bid=viewer_auction_bidding;
#define CHECK(condition) do{if(!(condition)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#condition);return 1;}}while(false)
using Plane=std::vector<uint32_t>;
template<std::size_t N>
static void paint(Plane& page,const std::array<bid::Sample,N>& layout,int brightness){
    std::fill(page.begin(),page.end(),0);
    for(const auto& p:layout)page[p.y*256+p.x]=bid::faded_color(p.color,brightness);
}
int main(){
    std::vector<uint8_t> ram(4*1024*1024);
    const auto put=[&](uint32_t a,uint32_t value){
        for(unsigned b=0;b<4;++b)ram[a-0x02000000+b]=static_cast<uint8_t>(value>>(b*8));
    };
    Plane upper(256*192),lower(256*192,0x8a5030);
    paint(upper,bid::ledger_samples,16);
    // No game memory (SDL viewer) or an empty one: never the preview.
    CHECK(pre::decide(upper.data(),lower.data(),nullptr)==-1);
    CHECK(pre::decide(upper.data(),lower.data(),ram.data())==-1);
    // The lot preview as measured: four widgets (the preview's first) and the auction task inside
    // its lot-preview call (a nested helper has pushed its return address below the main depth).
    set_open_part_count(put,4);
    put(0x02130fc8,0x02021000);put(0x02021000,0x020def9c);
    put(0x02130fcc,0x02022000);put(0x02022000,pre::preview_widget);
    put(0x02130fd0,0x02023000);put(0x02023000,0x02138288);
    put(0x02130fd4,0x02024000);put(0x02024000,0x0213864c);
    constexpr uint32_t task=0x02040000,main_sp=task+0x1ffc;
    put(0x02125a28,0x02032000);put(0x02032014,task);
    put(task+0xc,0x0201de9c);put(task+0x48,0x0213659c);put(task+0x50,0x2000);
    put(task+0x3c,main_sp-168);put(main_sp-4,pre::preview_resume);
    CHECK(pre::guest_preview(ram.data()));
    CHECK(pre::decide(upper.data(),lower.data(),ram.data())==16);
    for(int k=1;k<16;++k){paint(upper,bid::ledger_samples,k);CHECK(pre::decide(upper.data(),lower.data(),ram.data())==k);}
    std::fill(upper.begin(),upper.end(),0);
    CHECK(pre::decide(upper.data(),lower.data(),ram.data())==0); // black between fades
    std::fill(upper.begin(),upper.end(),0x114488);
    CHECK(pre::decide(upper.data(),lower.data(),ram.data())==-1); // another picture: not the board
    paint(upper,bid::ledger_samples,16);
    CHECK(pre::decide(nullptr,lower.data(),ram.data())==-1 && pre::decide(upper.data(),nullptr,ram.data())==-1);
    // The board alone does not decide: other round phases keep the usual drawing.
    put(main_sp-4,0x0213d428);CHECK(!pre::guest_preview(ram.data()));  // after Take Part: the bidding begins
    put(main_sp-4,pre::preview_resume);CHECK(pre::guest_preview(ram.data()));
    put(0x02022000,0x02135ca4);CHECK(!pre::guest_preview(ram.data()));  // the bidding widget instead
    CHECK(pre::decide(upper.data(),lower.data(),ram.data())==-1);
    put(0x02022000,pre::preview_widget);CHECK(pre::guest_preview(ram.data()));
    // The preview is found wherever it stands in the game's list.
    move_open_part(put, 0x02022000, 1, 9);
    CHECK(pre::guest_preview(ram.data()));
    move_open_part(put, 0x02022000, 9, 1);
    put(task+0x48,0x02136000);CHECK(!pre::guest_preview(ram.data()));    // not the auction task
    put(task+0x48,0x0213659c);put(0x02032014,0xffffffff);CHECK(!pre::guest_preview(ram.data()));
    put(0x02032014,task);CHECK(pre::guest_preview(ram.data()));
    put(0x021310a8,40);CHECK(!pre::guest_preview(ram.data()));           // a broken widget count
    set_open_part_count(put,1);CHECK(!pre::guest_preview(ram.data()));            // the preview widget not listed
    set_open_part_count(put,4);put(0x02130fcc,0x02022001);CHECK(!pre::guest_preview(ram.data())); // misaligned pointer
    // The bidding state itself never reports the preview (it stays the viewer's decision).
    put(0x02130fcc,0x02022000);
    bid::State state;
    CHECK(state.update(upper.data(),lower.data(),ram.data())==bid::Presentation::native);
    std::puts("dev_window_auction_preview: PASS");
    return 0;
}
