// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The credits in 16:9 (owner: option A, 21 Dec 2026): the page's own brown continues to both sides; the book,
// the names and the timing stay as they are.
//
// The page is one full-screen picture whose outer columns are one plain colour. A strip at each side repeats the
// page's own edge column with the page's own piece settings, so it has the live colour at every step of a fade.
// The right strip starts where the page ends, which on some builds is one column before the DS screen does.
#include "dev_full_picture.hpp"

namespace credits_wide {
using namespace full_picture;
constexpr uint64_t texels=0xdc410fb0b1e0934full;   // the page with the book

template<class Polygon,class Vertex> class Pictures {
    Piece<Polygon,Vertex> left_{},right_{};
public:
    // Fills `out` with the window's list and returns its length; 0 = leave the frame as it is.
    template<class List> unsigned build(const List& list,unsigned count,unsigned page,int width,List& out){
        const int left=(width-picture_w)/2;
        Quad q;
        if(page>=count || count+2u>out.size() || !covers_screen(*list[page],left,q))return 0;
        left_.set(*list[page],q,0,q.x0,0,picture_h,8,8,q.t0,q.t1);
        right_.set(*list[page],q,q.x1,width,0,picture_h,16*picture_w-8,16*picture_w-8,q.t0,q.t1);
        unsigned n=0;
        for(unsigned i=0;i<count;++i){
            out[n++]=list[i];
            if(i==page){out[n++]=&left_.polygon;out[n++]=&right_.polygon;}   // under everything the page is under
        }
        return n;
    }
};
} // namespace credits_wide
