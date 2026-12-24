#pragma once
// The game's main memory, for reading only.
// Every page of the window that asks the game what it has open reads through this view. A read outside of the memory
// gives 0 instead of a crash, so a wrong pointer never harms more than one answer.
#include <cstdint>

namespace viewer_shop {
constexpr uint32_t ram_base=0x02000000u,ram_size=0x400000u;
struct Ram {
    const uint8_t* p=nullptr;
    bool ok(uint32_t a,uint32_t n) const{return p && a>=ram_base && a-ram_base<=ram_size && n<=ram_size-(a-ram_base);}
    uint8_t u8(uint32_t a) const{return ok(a,1)?p[a-ram_base]:0;}
    uint16_t u16(uint32_t a) const{return ok(a,2)?static_cast<uint16_t>(p[a-ram_base]|p[a-ram_base+1]<<8):0;}
    uint32_t u32(uint32_t a) const{return ok(a,4)?static_cast<uint32_t>(u16(a)|static_cast<uint32_t>(u16(a+2))<<16):0;}
    const uint8_t* at(uint32_t a) const{return p+(a-ram_base);}
};
} // namespace viewer_shop
