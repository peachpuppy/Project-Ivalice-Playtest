#include "dev_scaled_composite.hpp"
#include "dev_render_workers.hpp"
#include "dev_sprite_texture.hpp"
#include "dev_menu_sprite.hpp"
#include <array>
#include <cstdio>
#include <vector>

// A synthetic patterned sprite tests left-facing frames, owner/enemy palette
// separation and drawing the supplied 2x art on a differently sized window.
static bool menu_match() {
    struct Slot {
        int w=32,h=40;
        std::array<uint32_t,1280> px{};
        uint32_t get(int x,int y)const{return px[y*w+x];}
        bool empty()const{return false;}
    } slot;
    menu_sprite::Pack pack;
    pack.scale=2;
    pack.frames.resize(1);
    auto& frame=pack.frames[0];
    frame.art.assign(64*80,0);
    for(int y=8;y<27;++y)for(int x=3;x<17;++x){
        auto v=static_cast<uint16_t>(0x8000u|((y*32+x)*37u&0x7fffu));
        frame.original[y*32+x]=v;
        slot.px[y*32+31-x]=menu_sprite::rgb(v);
    }
    frame.art[32*64+14]=0x801f;
    if(!frame.prepare(2))return false;
    const auto match=pack.match(slot);
    if(match.frame!=0 || !match.mirror || match.factor!=1 || match.x || match.y)return false;
    // At 3 display pixels per source pixel, (74,48) samples flipped artwork texel (14,32).
    if(pack.sample(match,74,48,3)!=menu_sprite::rgb(0x801f) || pack.sample(match,75,48,3))return false;
    for(auto& c:slot.px)if(c)c=0xff336699;
    return pack.match(slot).frame<0;
}

static bool roster_center() {
    std::array<uint32_t,256> native{};
    native.fill(0x123456u);
    std::array<uint32_t,342> wide{},out{};
    wide.fill(0x1f000010u);
    wide[120]=0; // uncovered 2D content
    const auto shade=[](uint32_t c,unsigned col){return (c&0xffffffu)+col;};
    for(bool roster : {true,false}) {
        out.fill(0xabcdefu);
        scaled_composite::write_center(out.data(),native.data(),wide.data(),43,roster,shade);
        for(unsigned x=0;x<out.size();++x) {
            const uint32_t expected=x<43 || x>=299 ? 0xabcdefu :
                (roster && x!=120 ? 16u+x : 0x123456u);
            if(out[x]!=expected)return false;
        }
    }
    return true;
}

// The faster split applies only to the measured size. The diagnostic overrides still win.
using dev_render_scale::drawing_workers;
using dev_render_scale::column_width;
using dev_render_scale::field_workers;
using dev_render_scale::row_count;
static_assert(field_workers(0, "") == 1 && field_workers(8, "") == 2 && field_workers(16, "") == 3);
static_assert(field_workers(16, "1") == 1 && field_workers(16, "2") == 2);
static_assert(row_count(190, 192, 1) == 190); // one thread draws the picture in one go, as before
static_assert(row_count(190, 192, 3) == 32 && row_count(190, 192, 2) == 48);
static_assert(row_count(190, 384, 4) == 190); // the sharper picture keeps its tiles
static_assert(drawing_workers(1, 342, 16, true, "4") == 1);
static_assert(drawing_workers(2, 342, 16, true, "") == 4);
static_assert(drawing_workers(2, 342, 16, true, "3") == 3);
static_assert(drawing_workers(2, 342, 16, false, "") == 3);
static_assert(drawing_workers(2, 342, 8, true, "") == 3);
static_assert(drawing_workers(2, 342, 0, true, "") == 2);
static_assert(drawing_workers(2, 256, 16, true, "") == 3);
static_assert(drawing_workers(3, 342, 16, true, "") == 3);
static_assert(column_width(446, false, 684, 384, 4) == 342);
static_assert(column_width(446, false, 684, 384, 3) == 446);
static_assert(column_width(50, true, 684, 384, 4) == 50);
static_assert(column_width(446, false, 1026, 576, 4) == 446);

int main() {
    if(!roster_center())return 5;
    if(!menu_match())return 4;
    for (unsigned scale : {1u, 2u, 3u, 4u}) {
        const unsigned w=32*scale,h=16*scale;
        std::vector<uint16_t> art(w*h);
        for(unsigned i=0;i<art.size();++i)art[i]=static_cast<uint16_t>(i+1);
        std::vector<uint16_t> padded(sprite_texture::bytes(w,h)/2+2,0xffff);
        sprite_texture::store(reinterpret_cast<uint8_t*>(padded.data()+1),w,h,art.data());
        for(unsigned y=0;y<sprite_texture::extent(h);++y)
            for(unsigned x=0;x<sprite_texture::extent(w);++x)
                if(padded[1+y*sprite_texture::extent(w)+x]!=(x<w && y<h?art[y*w+x]:0))return 2;
        if(padded.front()!=0xffff || padded.back()!=0xffff)return 3;
        // A narrow view inside a wider geometry buffer, drawn beside an
        // opaque native-resolution overlay. Guard pixels catch wrong strides.
        constexpr unsigned src_stride = 13, dst_stride = 11;
        constexpr uint32_t guard = 0x00ffeeff, overlay = 0x00554433;
        std::array<uint32_t, src_stride * 4> source{};
        std::array<uint32_t, dst_stride * 4> destination{};
        destination.fill(guard);
        for (unsigned i = 0; i < source.size(); ++i) source[i] = i + 1;
        const auto shade = [](uint32_t color) { return color + 0x1100u; };
        scaled_composite::write_block(destination.data() + 1, dst_stride, scale,
                                      overlay, source.data() + 3, src_stride, shade);
        scaled_composite::write_block(destination.data() + 1 + scale, dst_stride, scale,
                                      overlay, nullptr, 0, shade);
        for (unsigned y = 0; y < 4; ++y) {
            for (unsigned x = 0; x < dst_stride; ++x) {
                uint32_t expected = guard;
                if (y < scale && x >= 1 && x <= scale)
                    expected = shade(source[y * src_stride + 3 + x - 1]);
                if (y < scale && x > scale && x <= 2 * scale) expected = overlay;
                if (destination[y * dst_stride + x] != expected) {
                    std::fprintf(stderr, "scale %u at (%u,%u)\n", scale, x, y);
                    return 1;
                }
            }
        }
    }
    return 0;
}
