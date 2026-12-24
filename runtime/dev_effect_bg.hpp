// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gpu2d.h"
#include "vram.h"
#include "dev_picture_width.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

namespace dev_wide_effect {

// Only the verified cast requests these samples. BG3's affine registers are
// write-only on the DS. Keep a read-only presentation copy of the halfword
// writes, including a new reference point written midway through a frame.
struct SpellLight {
    std::array<uint16_t,8> regs{};
    int32_t x=0,y=0;

    int32_t reference(int index) const {
        const uint32_t packed=regs[index] | ((uint32_t{regs[index+1]} & 0xfffu)<<16);
        return static_cast<int32_t>(packed & 0x07ffffffu) -
               static_cast<int32_t>(packed & 0x08000000u);
    }
    void write(uint32_t address,uint32_t value,unsigned bytes){
        if(bytes<2 || address<0x04000030u || address>0x0400003eu)return;
        for(unsigned offset=0;offset<bytes;offset+=2){
            const unsigned i=(address+offset-0x04000030u)/2;
            if(i>=regs.size())break;
            regs[i]=static_cast<uint16_t>(value>>(offset*8));
            if(i==4 || i==5)x=reference(4);
            if(i==6 || i==7)y=reference(6);
        }
    }
    void frame(){x=reference(4);y=reference(6);}
    void advance(){x+=static_cast<int16_t>(regs[1]);y+=static_cast<int16_t>(regs[3]);}

    // Gravity Flux uses a non-wrapping, 128 x 128 palette-indexed BG3
    // bitmap. The original 24.8 transform continues into negative screen x;
    // outside the source bitmap the layer is genuinely transparent.
    uint16_t sample(int column,uint32_t base,const uint8_t* palette) const {
        const int sx=(x+column*static_cast<int16_t>(regs[0]))>>8;
        const int sy=(y+column*static_cast<int16_t>(regs[2]))>>8;
        if(sx<0 || sx>=128 || sy<0 || sy>=128)return 0;
        const unsigned index=nds_vram_read_bg(0,base+static_cast<unsigned>(sy*128+sx),1);
        if(!index)return 0;
        return static_cast<uint16_t>(0x8000u | palette[index*2] | uint16_t(palette[index*2+1])<<8);
    }

};

struct LightRow {
    uint16_t color[picture_width::widest]{};
    uint32_t display=0;
    uint16_t blend=0,alpha=0,master=0,bg=0;
    int32_t ref_x=0,ref_y=0;
    int16_t pa=0,pc=0;
    bool valid=false;
    static bool layout(uint32_t display,uint16_t blend,uint16_t alpha,uint16_t master,uint16_t bg){
        // Engine A mode 5 with 3D BG0 and an extended BG3 blended over it.
        // Windowed, mosaiced, ext-palette and master-bright scenes need their
        // own validation. They are outside this specific cast.
        constexpr unsigned layout_bits=0x4003e98f, extended_bg3_over_3d=0x0001090d;
        constexpr unsigned bitmap_bits=0xe0c4, indexed_128=0x0080;
        return (display&layout_bits)==extended_bg3_over_3d && blend==0x0148u &&
               (bg&bitmap_bits)==indexed_128 && master==0 && ((alpha>>8)&31u)==16u;
    }
    // In a summon over both screens the picture is kept while the screen shows the kept one (display mode 2). The light
    // is mixed in before that, exactly as in display mode 1.
    static uint32_t as_composed(uint32_t display_register) {
        constexpr uint32_t mode_bits = 3u << 16, mode_composed = 1u << 16;
        return (display_register & ~mode_bits) | mode_composed;
    }
    bool supported() const { return layout(display,blend,alpha,master,bg); }
    // v0.4: the same light layout without the Gravity Flux quads (Sleep's tint, Veis
    // record 18900-19110: BG3 over 3D, BLDCNT 0x0148, EVA 0..16, EVB 16).
    static bool layout_now(bool in_scene=false){
        const uint32_t display_register=nds_gpu2d_read(0x04000000,4);
        return layout(in_scene?as_composed(display_register):display_register,static_cast<uint16_t>(nds_gpu2d_read(0x04000050,2)),
                      static_cast<uint16_t>(nds_gpu2d_read(0x04000052,2)),static_cast<uint16_t>(nds_gpu2d_read(0x0400006c,2)),
                      static_cast<uint16_t>(nds_gpu2d_read(0x0400000e,2)));
    }
    void capture(SpellLight& transform,unsigned width,bool trace,bool in_scene=false){
        display=nds_gpu2d_read(0x04000000,4);
        if(in_scene)display=as_composed(display);
        blend=static_cast<uint16_t>(nds_gpu2d_read(0x04000050,2));
        alpha=static_cast<uint16_t>(nds_gpu2d_read(0x04000052,2));
        master=static_cast<uint16_t>(nds_gpu2d_read(0x0400006c,2));
        bg=static_cast<uint16_t>(nds_gpu2d_read(0x0400000e,2));
        ref_x=transform.x;ref_y=transform.y;pa=static_cast<int16_t>(transform.regs[0]);pc=static_cast<int16_t>(transform.regs[2]);
        const auto* palette=nds_vram_renderer_palette(0);
        const int margin=(static_cast<int>(width)-256)/2;
        valid=palette && supported();
        if(valid){
            const uint32_t base=((bg>>8)&31u)*0x4000u;
            for(int col=-margin;col<256+margin;++col){
                if(!trace && col==0)col=256;
                color[col+margin]=transform.sample(col,base,palette);
            }
        }
        if(display&0x800u)transform.advance();
    }
    uint32_t combine(uint32_t raw,unsigned col) const {
        if(!valid || !(color[col]&0x8000u))return raw;
        const unsigned a=std::min(16u,alpha&31u);
        uint32_t result=0;
        for(unsigned channel=0;channel<3;++channel){
            const unsigned v=(raw>>(channel*8))&63u;
            const unsigned light=((color[col]>>(channel*5))&31u)*2u;
            const unsigned out=std::min(63u,v+((light*a+8u)>>4));
            result|=out<<(channel*8);
        }
        return result;
    }
};

} // namespace dev_wide_effect
