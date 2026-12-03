#include "dev_auction_bidding_controls.hpp"
#include <cstdio>

using namespace viewer_auction_bidding;
using namespace viewer_pad;
#define CHECK(expr) do { if(!(expr)){std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#expr);return 1;} } while(false)

int main(){
    const PadMap map;
    const TokenPositions legend=controller_positions(map);
    const TokenPositions expected{DEV_BUTTON_X,DEV_BUTTON_Y,DEV_BUTTON_B,DEV_BUTTON_A};
    CHECK(legend==expected);
    const uint16_t xbox[]{XI_Y,XI_X,XI_B,XI_A};
    const uint8_t dualsense[]{0x80,0x10,0x40,0x20};
    for(size_t i=0;i<legend.size();++i){
        uint32_t stick=0;
        CHECK(xinput_to_ds(xbox[i],0,0,stick,map)==legend[i]);
        std::array<uint8_t,64> report{};
        report[0]=1;report[1]=128;report[2]=128;report[3]=128;report[4]=128;
        report[8]=dualsense[i]|8;
        CHECK(dualsense_to_ds(decode_dualsense(report.data(),report.size()),stick,map)==legend[i]);
    }
    PadMap swapped=map;
    std::swap(swapped.pad[0],swapped.pad[1]);
    const TokenPositions original{DEV_BUTTON_X,DEV_BUTTON_Y,DEV_BUTTON_A,DEV_BUTTON_B};
    CHECK(controller_positions(swapped)==original);
    swapped.pad[0]=PAD_L2;
    CHECK(controller_positions(swapped)[2]==0);
    swapped.pad[0]=PAD_CROSS;
    CHECK(controller_positions(swapped)[3]==0);
    CHECK(map.apply(PAD_R3)==VIEWER_HOST_INFO);
    std::puts("Auction token positions match Xbox and DualSense input");
}
