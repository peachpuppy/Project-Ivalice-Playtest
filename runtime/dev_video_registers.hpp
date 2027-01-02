#pragma once
// The DS's video registers that dev_video.cpp reads or imitates. The names in capitals are those of the hardware
// manuals (GBATEK).
#include <cstdint>

namespace video_registers {
// Two 2D engines draw the two screens. The sub engine has a copy of the main engine's registers 0x1000 further on.
constexpr uint32_t main_engine = 0x04000000;
constexpr uint32_t sub_engine = 0x04001000;
constexpr uint32_t sub_engine_bit = 0x1000;
constexpr uint32_t offset_bits = 0xfff; // of an address: the place inside its engine
constexpr uint32_t engine_size = 0x70;

// Places inside an engine.
constexpr uint32_t raster_status = 0x04;  // DISPSTAT and VCOUNT
constexpr uint32_t line_counter = 0x06;   // VCOUNT
constexpr uint32_t layer_control = 0x08;  // BG0CNT to BG3CNT, two bytes each
constexpr uint32_t affine_layer_3 = 0x30; // BG3PA to BG3Y: where and how the turned layer 3 lies
constexpr uint32_t affine_layer_3_end = 0x40;
constexpr uint32_t blend_control = 0x50; // BLDCNT, and BLDALPHA in the upper half
constexpr uint32_t blend_fade = 0x54;    // BLDY, how far a fade has come; it can only be written
constexpr uint32_t fade_bits = 31;
constexpr uint32_t after_blend = 0x58;
constexpr uint32_t control_3d = 0x60; // DISP3DCNT
constexpr uint32_t control_3d_end = 0x64;
constexpr uint32_t capture_control = 0x64; // DISPCAPCNT
constexpr uint32_t capture_control_end = 0x68;
constexpr uint32_t display_fifo = 0x68; // DISP_MMEM_FIFO
constexpr uint32_t display_fifo_end = 0x6c;
constexpr uint32_t master_bright = 0x6c; // MASTER_BRIGHT

// Bits of DISPCNT, the first register of an engine.
constexpr uint32_t shows_3d_mask = 0x30108; // display mode, layer 0 switched on, and layer 0 comes from the 3D engine
constexpr uint32_t shows_3d = 0x10108;      // all three as a 3D picture needs them
constexpr uint32_t display_mode_shift = 16;
constexpr uint32_t display_from_memory = 3; // a display mode

// DISPCAPCNT: a capture is running, and it takes the 3D picture alone.
constexpr uint32_t captures_3d = 0x81000000;

// Which bank of the video memory serves what: VRAMCNT_A to VRAMCNT_I. WRAMCNT lies between them.
constexpr uint32_t bank_control = 0x04000240;
constexpr uint32_t bank_control_end = 0x0400024c;
constexpr uint32_t shared_ram_control = 0x04000247; // WRAMCNT
constexpr uint32_t arm7_bank_status = 0x04000240;   // VRAMSTAT, what the ARM7 reads at the same address

// POWCNT1: which parts of the video hardware are on.
constexpr uint32_t power_control = 0x04000304;
constexpr uint32_t power_control_end = 0x04000308;
constexpr uint32_t power_bits = 0x820f; // the bits that exist
constexpr uint32_t main_engine_power = 2;
constexpr uint32_t main_engine_above = 0x8000; // the main engine draws the upper screen

// Palettes, video memory and sprite tables.
constexpr uint32_t video_memory = 0x05000000;
constexpr uint32_t video_memory_end = 0x08000000;
} // namespace video_registers
