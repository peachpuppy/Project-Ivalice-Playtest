#include "dev_auction_bidding.hpp"
#include <cstdio>
#include <cstdlib>

using namespace viewer_auction_bidding;
static void check(bool good,int line){
    if(!good){std::fprintf(stderr,"Auction bidding card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

int main(){
    constexpr int native_w=256,wide_w=viewer_clan::width;
    Canvas upper(native_w*192,0x204060),lower(native_w*192,0x493879);
    // Authored markers near all corners of the full animated plane (including
    // a marker at the furthest right of the timer and a cleared roster lane).
    upper[0]=0x245786;upper[255]=0x171934;upper[191*256]=0x1000ef;
    upper.back()=0xff0030;
    for(int i=0;i<4;++i){
        const auto coin=drawing::tokens[i],key=drawing::faces[i];
        lower[(coin.y+2)*256+coin.x+3]=0x55aaff+i;
        lower[(key.y+3)*256+key.x+1]=0x665533+i;
    }
    for(int row=0;row<4;++row){
        const int sy=81+row*16;
        lower[(sy+3)*256+17]=drawing::cream;
        lower[(sy+4)*256+144]=drawing::orange;
    }
    Card card;
    CHECK(card.canvas.empty() && card.key_at(319,8)==0);
    card.draw(upper.data(),lower.data());
    CHECK(card.canvas.size()==wide_w*viewer_clan::height && card.hits.pieces.empty());
    for(int y=0;y<192;++y)for(int x=0;x<256;++x)
        CHECK(card.canvas[(19+y)*wide_w+4+x]==upper[y*256+x]);
    CHECK(card.canvas[(32-1+3)*wide_w+271]==drawing::cream);
    CHECK(card.canvas[(32+11+2)*wide_w+274]==0xffdc9a);
    CHECK(card.canvas[(32+4*26+11+2)*wide_w+274]!=0xffdc9a);
    for(unsigned i=0;i<4;++i){
        const auto s=face_slots[i];
        CHECK(card.key_at(s.x+s.w/2,s.y+s.h/2)==native_positions[i]);
    }
    CHECK(card.key_at(284,201)==DEV_BUTTON_R && card.key_at(340,199)==DEV_BUTTON_START);
    CHECK(card.key_at(85,100)==0 && card.key_at(377,191)==0);
    FaceKeys pad{DEV_BUTTON_X,0,DEV_BUTTON_B,DEV_BUTTON_A};
    card.draw(upper.data(),lower.data(),pad,true);
    for(unsigned i=0;i<4;++i){
        const auto s=face_slots[i];
        CHECK(card.key_at(s.x+11,s.y+6)==pad[i]);
        if(!pad[i])continue;
        const int k=drawing::token_index(pad[i]);
        const auto coin=drawing::tokens[k];
        const int x=s.x+(s.w-coin.w)/2+3,y=s.y+(s.h-coin.h)/2+2;
        CHECK(card.canvas[y*wide_w+x]==static_cast<uint32_t>(0x55aaff+k));
    }
    FaceKeys duplicate{DEV_BUTTON_X,DEV_BUTTON_Y,DEV_BUTTON_Y,0};
    card.draw(upper.data(),lower.data(),duplicate,true);
    CHECK(card.key_at(285,14)==DEV_BUTTON_Y && card.key_at(350,14)==DEV_BUTTON_Y && card.key_at(319,26)==0);
    // The game has already darkened the source. Only the reconstructed chrome
    // and the redrawn numeric ink should receive the lower screen's fade.
    for(auto& p:lower)p=drawing::shade(p,8);
    for(auto& p:upper)p=drawing::shade(p,3);
    card.draw_transition(upper.data(),lower.data(),3,8,pad,true);
    CHECK(card.canvas[19*wide_w+4]==upper.front());
    CHECK(card.canvas[(32+11+2)*wide_w+274]==drawing::shade(0xffdc9a,8));
    CHECK(card.key_at(319,8)==0 && card.key_at(284,201)==0);
    card.draw_transition(upper.data(),lower.data(),3,0);
    CHECK(card.canvas[19*wide_w+4]==upper.front() && card.canvas[7*wide_w+200]==0);
    card.draw_transition(upper.data(),lower.data(),-1,8);
    CHECK(card.canvas.empty() && card.key_at(319,8)==0);
    card.draw(upper.data(),lower.data());
    std::fill(lower.begin(),lower.end(),0);
    lower[112*256+85]=0xffe169;
    card.draw_modal(lower.data());
    CHECK(card.canvas[(12+112)*wide_w+64+85]==0xffe169);
    CHECK(std::count(card.canvas.begin(),card.canvas.end(),0xffe169u)==1);
    CHECK(card.canvas.front()==0 && card.canvas.back()==0);
    CHECK(card.key_at(319,8)==0 && card.key_at(284,201)==0 && card.hits.pieces.empty());
}
