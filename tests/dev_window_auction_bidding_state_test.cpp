#include "dev_auction_bidding_state.hpp"
#include "open_parts_fixture.hpp"
#include <algorithm>
#include <cstdio>
#include <vector>

namespace bid=viewer_auction_bidding;
#define CHECK(condition) do{if(!(condition)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#condition);return 1;}}while(false)
using Plane=std::vector<uint32_t>;
template<std::size_t N>
static void paint(Plane& page,const std::array<bid::Sample,N>& layout,int brightness){
    std::fill(page.begin(),page.end(),0);
    for(const auto& p:layout)page[p.y*256+p.x]=bid::faded_color(p.color,brightness);
}
int main(){
    using Page=bid::Presentation;
    Plane upper(256*192),lower(256*192);
    bid::State state;
    auto update=[&](){return state.update(upper.data(),lower.data());};
    CHECK(update()==Page::native);
    // The preview uses the inventory on the upper screen. A skipped round puts it
    // below the other clans: both screens are shown, without the bid controls.
    paint(upper,bid::ledger_samples,16);CHECK(update()==Page::native);
    std::fill(upper.begin(),upper.end(),0x114488);paint(lower,bid::ledger_samples,16);
    CHECK(update()==Page::watch && !state.input_ready && state.light==16);
    for(int k=1;k<16;++k){ // the game fades both screens together
        paint(lower,bid::ledger_samples,k);
        CHECK(update()==Page::watch && state.light==k);
    }
    // A question or a hint on the board has no place in the card: both DS screens.
    paint(lower,bid::ledger_samples,16);
    for(int y=60;y<100;++y)for(int x=20;x<120;++x)lower[y*256+x]=y%2?0x963c2c:0xef6545;
    CHECK(update()==Page::both);
    for(int k=1;k<16;++k){
        paint(upper,bid::board_samples,k);paint(lower,bid::ledger_samples,k);
        CHECK(update()==Page::hold && state.light==k && !state.input_ready);
    }
    paint(upper,bid::board_samples,16);paint(lower,bid::ledger_samples,16);
    upper[91*256+252]=upper[96*256+252]=upper[101*256+252]=0x494d38;
    CHECK(update()==Page::live && !state.input_ready && bid::announcement_blocks_buttons(upper.data()));
    upper[96*256+252]=0x927d61; // A traveling gold lettering shadow crosses the margin.
    CHECK(update()==Page::live && !bid::announcement_blocks_buttons(upper.data()));
    upper[96*256+252]=0xebe79e;CHECK(!bid::announcement_blocks_buttons(upper.data()));
    upper[96*256+252]=0xc7cf9e;CHECK(!bid::announcement_blocks_buttons(upper.data()));
    paint(upper,bid::board_samples,7);paint(lower,bid::ledger_samples,12);
    CHECK(update()==Page::hold && state.upper_light==7 && state.lower_light==12 && !state.input_ready);
    std::fill(upper.begin(),upper.end(),0);
    CHECK(update()==Page::hold && state.light==12 && state.upper_light==0 && state.lower_light==12);
    std::fill(lower.begin(),lower.end(),0);
    lower[70*256+75]=lower[70*256+180]=0xef6545;
    lower[71*256+75]=lower[120*256+180]=0x963c2c;
    CHECK(update()==Page::modal && !state.input_ready && state.upper_light==0 && state.lower_light==16);
    const Plane dialog=lower;
    std::swap(upper,lower);
    CHECK(update()==Page::closing_modal && !state.input_ready && state.upper_light==16 && state.lower_light==0);
    CHECK(update()==Page::closing_modal); // Redrawing the same frame.
    std::fill(upper.begin(),upper.end(),0);
    CHECK(update()==Page::black && state.light==0 && state.upper_light==0 && state.lower_light==0);
    upper[300]=1;CHECK(update()==Page::native && !state.input_ready);
    paint(upper,bid::board_samples,16);paint(lower,bid::ledger_samples,16);
    CHECK(update()==Page::live);state.reset();CHECK(!state.input_ready && !state.light);
    CHECK(state.update(nullptr,lower.data())==Page::native);
    // A matching moving/surviving native picture doesn't open the bidding;
    // the actual live object can occupy a different slot or be freed.
    std::vector<uint8_t> ram(4*1024*1024);
    const auto put=[&](uint32_t a,uint32_t value){
        for(unsigned b=0;b<4;++b)ram[a-0x02000000+b]=static_cast<uint8_t>(value>>(b*8));
    };
    const auto with_ram=[&](){return state.update(upper.data(),lower.data(),ram.data());};
    CHECK(with_ram()==Page::watch && !state.input_ready); // both pictures, no bid controls
    set_open_part_count(put,3);put(0x02130fd0,0x02020000);put(0x02020000,0x02135ca4);
    CHECK(bid::guest_owner(ram.data()) && with_ram()==Page::live && !state.input_ready);
    // The bidding page is found wherever it stands in the game's list.
    move_open_part(put, 0x02020000, 2, 9);
    CHECK(bid::guest_owner(ram.data()));
    move_open_part(put, 0x02020000, 9, 2);
    constexpr uint32_t task=0x02040000,main_sp=task+0x1ffc;
    put(0x02125a28,0x02032000);put(0x02032014,task);
    put(task+0xc,0x0201de9c);put(task+0x48,0x0213659c);put(task+0x50,0x2000);
    const auto gate=[&](uint32_t sp,uint32_t pc,uint32_t caller,bool expected){
        put(task+0x3c,sp);put(task+0x40,pc);put(main_sp-4,caller);
        state.reset(); // Directly restoring at this point must give the same answer.
        return with_ram()==Page::live && state.input_ready==expected;
    };
    upper[96*256+252]=0xc7cf9e; // Bright before, during and after the round.
    CHECK(gate(main_sp-48,0x021356d4,0x0213d490,false)); // Intro.
    CHECK(gate(main_sp,0x0213d87c,0x0213d490,true));     // Four-clan poll.
    CHECK(gate(main_sp,0x0213d784,0x0213d770,true));     // Six-clan animation.
    CHECK(gate(main_sp-32,0x0201e848,0x0213d6cc,true));  // Inside the live loop's helper.
    CHECK(gate(main_sp-32,0x0201e848,0x0213da44,false)); // Winner.
    CHECK(gate(main_sp,0x0213db20,0x0213d87c,false));    // No reuse of an old bid PC.
    CHECK(gate(0xfffffff0,0x0213d87c,0x0213d87c,false));
    CHECK(gate(task+0x20,0x0213d87c,0x0213d87c,false));
    CHECK(gate(main_sp-1,0x0213d87c,0x0213d87c,false));
    CHECK(gate(main_sp,0x0213d87d,0x0213d6cc,false));
    put(0x02032014,0x02032000);CHECK(!bid::bidding_loop(ram.data()));
    put(0x02032014,0xffffffff);CHECK(!bid::bidding_loop(ram.data()));
    set_open_part_count(put,2);CHECK(!bid::guest_owner(ram.data()));
    CHECK(with_ram()==Page::live && !state.input_ready);
    std::fill(upper.begin(),upper.end(),0x114488);
    CHECK(with_ram()==Page::watch);
    // Passing in the middle of a round: the controller stays, the graph gives way to the
    // other clans. One partial redraw is bridged, then the upper screen is live.
    set_open_part_count(put,3);put(0x02130fd0,0x02020000);
    paint(upper,bid::board_samples,16);CHECK(with_ram()==Page::live);
    std::fill(upper.begin(),upper.end(),0x114488);
    CHECK(with_ram()==Page::hold);
    CHECK(with_ram()==Page::watch && !state.input_ready && with_ram()==Page::watch);
    paint(upper,bid::board_samples,16);CHECK(with_ram()==Page::live);
    put(0x021310a8,40);CHECK(!bid::guest_owner(ram.data()));
    set_open_part_count(put,3);put(0x02130fd0,0xffffffff);CHECK(!bid::guest_owner(ram.data()));
    upper=dialog;std::fill(lower.begin(),lower.end(),0);
    put(0x02032014,task);put(task+0x3c,main_sp-32);put(main_sp-4,0x0213d860);
    state.reset();CHECK(with_ram()==Page::native); // Similar original dialog in another menu.
    put(0x02130fd0,0x02020000);
    state.reset();CHECK(with_ram()==Page::closing_modal && !state.input_ready);
    CHECK(state.retire_area.x==72 && state.retire_area.w==112);
    {   // The question in another language: the same rows, as wide as its words, only inside the game's own Retire call.
        const auto ask=[&](Plane& p,int x,int w,int y=70,int h=52){
            std::fill(p.begin(),p.end(),0);
            for(int j=0;j<h;++j)for(int i=0;i<w;++i)p[static_cast<size_t>((y+j)*256+x+i)]=!j || j==h-1 || !i || i==w-1?0xef6545:0x963c2c;
        };
        for(int w:{129,133}){
            const int x=(256-w-4)/2+2;
            std::fill(upper.begin(),upper.end(),0);ask(lower,x,w);
            state.reset();CHECK(with_ram()==Page::modal && !state.input_ready && state.retire_area.x==x && state.retire_area.w==w);
            std::swap(upper,lower);CHECK(with_ram()==Page::closing_modal && !state.input_ready);
            state.reset();CHECK(with_ram()==Page::closing_modal);
            std::swap(upper,lower);
            put(main_sp-4,0x0213d6cc);state.reset();CHECK(with_ram()==Page::native); // Another box of the bidding.
            CHECK(update()==Page::native);                                            // No memory: only the English one.
            put(main_sp-4,0x0213d860);
        }
        ask(lower,40,133);state.reset();CHECK(with_ram()==Page::native);               // Not in the middle.
        ask(lower,61,133,54,68);state.reset();CHECK(with_ram()==Page::native);         // Other rows: another question.
        ask(lower,61,133);lower[300]=0x114488;state.reset();CHECK(with_ram()==Page::native);
        upper=dialog;std::fill(lower.begin(),lower.end(),0);
    }
    put(main_sp-4,0x0213d6cc);state.reset();CHECK(with_ram()==Page::native);
    put(main_sp-4,0x0213d860);lower[200]=0x114488;state.reset();CHECK(with_ram()==Page::native);
}
