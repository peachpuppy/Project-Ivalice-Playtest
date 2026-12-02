#ifndef IVALICE_DEV_WINDOW_TOUCH_HPP
#define IVALICE_DEV_WINDOW_TOUCH_HPP
#include "dev_input.h"

struct ViewerTouch {
    DevTouch position{};
    bool held=false;
    uint64_t release_frame=0;

    // Only a press on the physical lower LCD starts a stylus gesture.
    void press(int x,int y,uint64_t frame){
        held=true;
        move(x,y);
        if(held)release_frame=frame+3;
    }
    void move(int x,int y){
        if(!held)return;
        if(x<0 || x>=256 || y<192 || y>=384){cancel();return;}
        position={1,static_cast<uint8_t>(x),static_cast<uint8_t>(y-192)};
    }
    void release(){held=false;}
    void cancel(){held=false;release_frame=0;}
    // The frame number went back (a save state was loaded): a short-click latch
    // set at a later frame would keep the stylus down until the count caught up.
    void rewind(){release_frame=0;}
    DevTouch sample(uint64_t frame) const {
        // Like a short keypress, preserve a quick click long enough for polling.
        return held || frame<release_frame?position:DevTouch{};
    }
};
#endif
