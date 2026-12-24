// SPDX-License-Identifier: GPL-3.0-or-later
// Recognising a full-screen picture and the pieces of the window's second list (runtime/dev_full_picture.hpp).
#include "dev_full_picture_types.hpp"
using namespace full_picture;

int main(){
    Quad q;
    {   // The picture quad exactly over the DS screen, at both widths; nothing else.
        Made page(page_texture,43,0,299,192,0,0,4096,3072);CHECK(covers_screen(page.p,43,q) && q.x1==299);
        Made last(page_texture,43,0,298,192,0,0,4080,3072);CHECK(covers_screen(last.p,43,q));
        Made ds(page_texture,0,0,256,192,0,0,4096,3072);CHECK(covers_screen(ds.p,0,q) && !covers_screen(ds.p,43,q));
        Made part(page_texture,43,0,299,191,0,0,4096,3056);CHECK(!covers_screen(part.p,43,q));
        Made zoomed(page_texture,43,0,299,192,512,0,3584,3072);CHECK(!covers_screen(zoomed.p,43,q));
        Made letters(texture(6,5,3,0),43,0,299,192,0,0,4096,3072);CHECK(!covers_screen(letters.p,43,q));
        Made turned(page_texture,43,0,299,192,0,0,4096,3072);turned.v[2].FinalPosition[0]=290;CHECK(!covers_screen(turned.p,43,q));
        Made leaning(page_texture,43,0,299,192,0,0,4096,3072);leaning.v[1].TexCoords[0]=64;CHECK(!covers_screen(leaning.p,43,q));
        Made gone(page_texture,43,0,299,192,0,0,4096,3072);gone.p.Degenerate=true;CHECK(!covers_screen(gone.p,43,q));
        Made outside(texture(4,5,5,0x78000),43,0,299,192,0,0,4096,3072);CHECK(!covers_screen(outside.p,43,q));
    }
    {   // One changed texel is another picture.
        std::vector<std::uint8_t> a(256*192);for(size_t i=0;i<a.size();++i)a[i]=static_cast<std::uint8_t>(i*7u);
        const auto print=fingerprint(a.data());a[a.size()-1]^=1u;CHECK(print!=fingerprint(a.data()));
    }
    {   // Two boxes that share an odd half-pixel edge leave no gap and no double row.
        for(int seam=-129;seam<=513;++seam){
            const int above=std::min(192,half_floor(seam)),below=std::max(0,half_floor(seam));
            CHECK(above==below || seam<0 || seam>384);
        }
        CHECK(half_floor(-129)==-65 && half_floor(-128)==-64 && half_floor(3)==1);
    }
    {   // Moving and cutting a piece keeps every texel at its place; the source is not touched.
        Made from(texture(6,4,4,0),100,10,228,138,0,0,2048,2048);CHECK(quad_of(from.p,q));
        Piece<Polygon,Vertex> piece;CHECK(piece.place(from.p,q,-101,411,-51,461,342)); // 128 texels over 256 pixels, from (-50.5,-25.5)
        unsigned drawn=0;
        draw(piece.polygon,[&](int x,int y,int s,int t){++drawn;
            const double want_s=(x+0.5+50.5)/2,want_t=(y+0.5+25.5)/2;
            CHECK(std::abs(s+0.5-want_s)<=0.6 && std::abs(t+0.5-want_t)<=0.6);});
        CHECK(drawn==205u*192u);
        CHECK(from.v[0].FinalPosition[0]==100 && from.v[2].TexCoords[1]==2048 && from.p.Vertices[0]==&from.v[0]);
        CHECK(piece.vertices[2].FinalColor[0]==511 && piece.vertices[2].HiresPosition[0]==205*16);
        CHECK(!piece.place(from.p,q,-300,-1,0,100,342) && !piece.place(from.p,q,0,100,384,500,342));
    }
    {   // Texture memory for the window's own picture: the highest block no piece reads.
        Made a(page_texture,0,0,256,192,0,0,4096,3072),b(texture(6,5,3,0x42000),0,0,9,9,0,0,9,9);
        List list{&a.p,&b.p};CHECK(free_block(list,2)==0x60000);
        Made c(texture(6,5,3,0x7f000),0,0,9,9,0,0,9,9);list[2]=&c.p;CHECK(free_block(list,3)==0x20000);
        Made d(texture(5,3,3,0x40000),0,0,9,9,0,0,9,9);list[3]=&d.p;CHECK(free_block(list,4)==-1);
    }
    std::puts("dev_full_picture_test ok");
}
