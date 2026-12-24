// SPDX-License-Identifier: GPL-3.0-or-later
// The credits in 16:9 (runtime/dev_credits_wide.hpp): the page's edge columns continued to both sides.
#include "dev_full_picture_types.hpp"
#include "dev_credits_wide.hpp"

int main(){
    credits_wide::Pictures<Polygon,Vertex> pictures;
    for(int right:{298,299}){   // the page ends at DS column 254 or 255
        Made page(page_texture,43,0,right,192,0,0,right==298?4080:4096,3072),names(texture(6,5,5,0x20000),43,0,299,192,0,0,4096,3072);
        page.p.Attr=0x050b00c0u;page.p.Translucent=true;page.p.TexPalette=0x19b;   // half faded
        List game{&page.p,&names.p},out{};
        CHECK(pictures.build(game,2,0,342,out)==4);
        CHECK(out[0]==&page.p && out[3]==&names.p);   // the page and the names are the game's own pieces, names on top
        std::vector<int> seen(342*192);
        for(unsigned i=0;i<3;++i){
            CHECK(out[i]->Attr==page.p.Attr && out[i]->Translucent && out[i]->TexPalette==page.p.TexPalette && out[i]->TexParam==page_texture);
            draw(*out[i],[&](int x,int y,int s,int t){++seen[static_cast<size_t>(y*342+x)];
                CHECK(t==y);
                if(x<43)CHECK(s==0);else if(x>=right)CHECK(s==255);else CHECK(s>=x-44 && s<=x-43);});
        }
        for(int k:seen)CHECK(k==1);   // every pixel once: no gap at DS column 255, no overlap that would darken a fade
        CHECK(page.v[0].FinalPosition[0]==43 && page.v[2].FinalPosition[0]==right);
        CHECK(!pictures.build(game,2,1,342,out) && !pictures.build(game,2,2,342,out));
    }
    std::puts("dev_credits_wide_test ok");
}
