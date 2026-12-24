#pragma once
#include <algorithm>
#include <cstdint>

namespace story_edge {
// The two dialogue tracks on a black stage. The rounded nose of a bubble
// can be the only column left. A portrait may rise above the lower track.
// No colour key, guessed duration or state carried into a later scene.
inline int side(const uint32_t* image,unsigned width){
    auto lit=[&](unsigned x,unsigned y){return (image[y*width+x]&0xffffffu)!=0;};
    for(unsigned edge:{0u,width-1u}){
        const int dir=edge?1:-1;
        for(unsigned top:{22u,132u}){
            const unsigned mid=top+28;
            if(!lit(edge,mid) && !lit(edge?edge-1:1,mid))continue;
            const unsigned first=top==22u?0u:90u,last=top+56u;
            // Only one edge of the frame may contain content. Reject terrain,
            // title fades, centred banners and other panels on the same frame.
            const unsigned reach=152;
            unsigned span=0;
            for(unsigned y=0;y<192;++y){
                for(unsigned x=0;x<width;++x){
                    if(!lit(x,y))continue;
                    const unsigned inset=edge?width-1-x:x;
                    if(y<first || y>=last || inset>=reach)return 0;
                    span=std::max(span,inset+1);
                }
            }
            // Test the borders 12 columns in only once that column is
            // past the 24-column rounded end. At span 25 it is still curved.
            constexpr unsigned inset=12,cap=24;
            if(span>=inset+cap){
                const unsigned x=edge?edge-inset:inset;
                if(!lit(x,top+3) || !lit(x,last-4))return 0;
            }
            // Even a one-column tip crosses the centre of the track.
            for(unsigned i=0;i<2;++i){
                const unsigned x=edge?edge-i:i;
                if(lit(x,mid-4) && lit(x,mid) && lit(x,mid+4))return dir;
            }
        }
    }
    return 0;
}

// Until geometry has moved the group, its original pixels belong at the
// outside edge: the DS's edge column on the picture's, as the moved group lands.
// (Before v0.4.7 a right-hand box ended one column short in the native picture and
// was drawn one further out, dev_wide_clip.hpp.)
inline void place(uint32_t* out,unsigned width,const uint32_t* src,int dir){
    const unsigned offset=dir>0?width-256:0;
    for(unsigned y=0;y<192;++y,out+=width,src+=256){
        std::fill_n(out,width,0u);
        std::copy_n(src,256,out+offset);
    }
}
}
