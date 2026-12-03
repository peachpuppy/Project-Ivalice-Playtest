#pragma once

#include "dev_window_gamepad.hpp"
#include <array>

namespace viewer_auction_bidding {

// The four cells are north, west, east and south on the controller.
using TokenPositions=std::array<uint32_t,4>;

inline TokenPositions controller_positions(const viewer_pad::PadMap& map){
    constexpr std::array<uint32_t,4> faces{viewer_pad::PAD_TRIANGLE,viewer_pad::PAD_SQUARE,
                                            viewer_pad::PAD_CIRCLE,viewer_pad::PAD_CROSS};
    constexpr uint32_t tokens=DEV_BUTTON_X|DEV_BUTTON_Y|DEV_BUTTON_A|DEV_BUTTON_B;
    TokenPositions positions{};
    for(size_t i=0;i<faces.size();++i){
        const uint32_t buttons=map.apply(faces[i])&viewer_pad::DS_BUTTON_MASK;
        // Custom controls may bind a face to Pass, to nothing, or to multiple
        // commands. Only label a single unambiguous token on that face.
        if((buttons&tokens) && !(buttons&(buttons-1)))positions[i]=buttons;
    }
    return positions;
}

} // namespace viewer_auction_bidding
