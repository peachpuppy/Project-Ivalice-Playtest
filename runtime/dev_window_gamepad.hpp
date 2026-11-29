#pragma once
/* Original, portable gamepad decoding for the development viewers.
 * Pure functions only: raw report bytes or XInput fields in, DS button bits
 * out. The Win32 device layer lives in dev_window_gamepad_win32.hpp.
 *
 * Default mapping (DS <- pad), the same on DualSense and Xbox-style pads by
 * face-button position:
 *   D-pad and left stick -> D-pad
 *   Cross / Xbox A       -> A (confirm)    Circle / Xbox B  -> B (back)
 *   Square / Xbox X      -> Y              Triangle / Xbox Y -> X
 *   L1 / LB              -> L              R1 / RB          -> R
 *   Options / Start      -> Start          Create / Back    -> Select
 *   L3 (left stick click)   -> viewer law panel toggle (host only)
 *   R3 (right stick click)  -> viewer info toggle (host only, never sent
 *                              to the game; see VIEWER_HOST_INFO)
 *
 * Sony DualSense input reports (VID 054C, PID 0CE6; Edge 0DF2). Byte offsets
 * below include the report ID at byte 0, as Windows ReadFile returns it.
 *
 *   field        USB 0x01 (64 B)   Bluetooth 0x31 (78 B)   Bluetooth simple 0x01
 *   left X/Y        1 / 2              2 / 3                    1 / 2
 *   right X/Y       3 / 4              4 / 5                    3 / 4
 *   buttons 0       8                  9                        5
 *   buttons 1       9                  10                       6
 *   buttons 2       10                 11                       7
 *   CRC-32          -                  74..77 (little endian)   -
 *
 * Bluetooth 0x31 is the USB layout shifted by one byte (byte 1 is a sequence
 * tag). A DualSense that has not been switched to full mode by other software
 * sends the short "simple" 0x01 report over Bluetooth instead; it is
 * recognized by not being the 64-byte USB report.
 * buttons 0: bits 0-3 hat (0 up, clockwise to 7 up-left, 8 released),
 *            bit 4 Square, 5 Cross, 6 Circle, 7 Triangle
 * buttons 1: bit 0 L1, 1 R1, 2 L2, 3 R2, 4 Create, 5 Options, 6 L3, 7 R3
 * buttons 2: bit 0 PS, 1 touchpad click, 2 mute
 * The Bluetooth CRC-32 covers the byte 0xA1 followed by bytes 0..73. */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include "dev_input.h"

namespace viewer_pad {

enum : uint32_t {
    PAD_UP=1u<<0,PAD_DOWN=1u<<1,PAD_LEFT=1u<<2,PAD_RIGHT=1u<<3,
    PAD_SQUARE=1u<<4,PAD_CROSS=1u<<5,PAD_CIRCLE=1u<<6,PAD_TRIANGLE=1u<<7,
    PAD_L1=1u<<8,PAD_R1=1u<<9,PAD_L2=1u<<10,PAD_R2=1u<<11,
    PAD_CREATE=1u<<12,PAD_OPTIONS=1u<<13,PAD_L3=1u<<14,PAD_R3=1u<<15,
    PAD_PS=1u<<16,PAD_TOUCHPAD=1u<<17,PAD_MUTE=1u<<18,
};
// Host-only viewer buttons live above the 12 DS bits. The viewer removes
// them (DS_BUTTON_MASK) before anything reaches the game.
enum : uint32_t {DS_BUTTON_MASK=0x0FFFu,VIEWER_HOST_INFO=1u<<16,VIEWER_HOST_LAW=1u<<17};
enum class Layout : uint8_t {none,usb,bluetooth,bluetooth_simple};
struct DualSenseState {
    Layout layout=Layout::none;
    bool crc_ok=false;          // only meaningful for Layout::bluetooth
    uint8_t lx=128,ly=128,rx=128,ry=128;
    uint32_t buttons=0;         // PAD_* bits
};

inline uint32_t crc32(const uint8_t* data,size_t length,uint32_t crc=0xffffffffu){
    for(size_t i=0;i<length;++i){
        crc^=data[i];
        for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));
    }
    return crc;
}
inline uint32_t dualsense_bt_crc(const uint8_t* report){
    const uint8_t seed=0xa1;
    return ~crc32(report,74,crc32(&seed,1));
}

inline uint32_t hat_buttons(unsigned hat){
    static constexpr uint32_t table[8]={PAD_UP,PAD_UP|PAD_RIGHT,PAD_RIGHT,PAD_DOWN|PAD_RIGHT,
                                        PAD_DOWN,PAD_DOWN|PAD_LEFT,PAD_LEFT,PAD_UP|PAD_LEFT};
    return hat<8?table[hat]:0;
}
inline uint32_t dualsense_buttons(uint8_t b0,uint8_t b1,uint8_t b2){
    uint32_t out=hat_buttons(b0&15u);
    out|=static_cast<uint32_t>(b0>>4)<<4;   // Square, Cross, Circle, Triangle
    out|=static_cast<uint32_t>(b1)<<8;      // L1 .. R3
    out|=static_cast<uint32_t>(b2&7u)<<16;  // PS, touchpad, mute
    return out;
}

// `length` is the number of bytes read. The 64-byte USB report and the
// 78-byte Bluetooth reports are told apart by report ID and length.
inline DualSenseState decode_dualsense(const uint8_t* report,size_t length){
    DualSenseState state;
    if(!report || length<10)return state;
    size_t base=0,buttons=0;
    if(report[0]==0x31 && length>=78){
        state.layout=Layout::bluetooth;base=2;buttons=9;
        const uint32_t stored=report[74]|report[75]<<8|report[76]<<16|static_cast<uint32_t>(report[77])<<24;
        state.crc_ok=dualsense_bt_crc(report)==stored;
    }else if(report[0]==0x01 && length==64){
        state.layout=Layout::usb;base=1;buttons=8;
    }else if(report[0]==0x01){
        state.layout=Layout::bluetooth_simple;base=1;buttons=5;
    }else{
        return state;
    }
    state.lx=report[base];state.ly=report[base+1];state.rx=report[base+2];state.ry=report[base+3];
    state.buttons=dualsense_buttons(report[buttons],report[buttons+1],report[buttons+2]);
    return state;
}

// Analog stick to D-pad with hysteresis. x/y are centred (-128..127),
// +x right and +y down. A direction engages beyond half deflection and
// releases below about a third, so a resting or slightly worn stick never
// produces input and a held direction does not flicker.
inline uint32_t stick_dpad(int x,int y,uint32_t previous){
    constexpr int press=64,release=44;
    uint32_t out=0;
    auto axis=[&](int value,uint32_t negative,uint32_t positive){
        const int on_neg=(previous&negative)?release:press,on_pos=(previous&positive)?release:press;
        if(value<=-on_neg)out|=negative;
        else if(value>=on_pos)out|=positive;
    };
    axis(x,DEV_BUTTON_LEFT,DEV_BUTTON_RIGHT);
    axis(y,DEV_BUTTON_UP,DEV_BUTTON_DOWN);
    return out;
}

// `stick` keeps the previous stick-derived D-pad bits for hysteresis.
inline uint32_t dualsense_to_ds(const DualSenseState& state,uint32_t& stick){
    if(state.layout==Layout::none){stick=0;return 0;}
    const uint32_t b=state.buttons;
    uint32_t out=0;
    if(b&PAD_UP)out|=DEV_BUTTON_UP;
    if(b&PAD_DOWN)out|=DEV_BUTTON_DOWN;
    if(b&PAD_LEFT)out|=DEV_BUTTON_LEFT;
    if(b&PAD_RIGHT)out|=DEV_BUTTON_RIGHT;
    if(b&PAD_CROSS)out|=DEV_BUTTON_A;
    if(b&PAD_CIRCLE)out|=DEV_BUTTON_B;
    if(b&PAD_SQUARE)out|=DEV_BUTTON_Y;
    if(b&PAD_TRIANGLE)out|=DEV_BUTTON_X;
    if(b&PAD_L1)out|=DEV_BUTTON_L;
    if(b&PAD_R1)out|=DEV_BUTTON_R;
    if(b&PAD_OPTIONS)out|=DEV_BUTTON_START;
    if(b&PAD_CREATE)out|=DEV_BUTTON_SELECT;
    if(b&PAD_R3)out|=VIEWER_HOST_INFO;
    if(b&PAD_L3)out|=VIEWER_HOST_LAW;
    stick=stick_dpad(static_cast<int>(state.lx)-128,static_cast<int>(state.ly)-128,stick);
    return out|stick;
}

// XInput wButtons values (same numbers as <xinput.h>; kept here so this
// header stays portable and testable without Windows).
enum : uint16_t {
    XI_DPAD_UP=0x0001,XI_DPAD_DOWN=0x0002,XI_DPAD_LEFT=0x0004,XI_DPAD_RIGHT=0x0008,
    XI_START=0x0010,XI_BACK=0x0020,XI_LEFT_THUMB=0x0040,XI_RIGHT_THUMB=0x0080,XI_LEFT_SHOULDER=0x0100,XI_RIGHT_SHOULDER=0x0200,
    XI_A=0x1000,XI_B=0x2000,XI_X=0x4000,XI_Y=0x8000,
};
// XInput thumb Y is positive up; stick_dpad expects positive down.
inline uint32_t xinput_to_ds(uint16_t buttons,int16_t thumb_lx,int16_t thumb_ly,uint32_t& stick){
    uint32_t out=0;
    if(buttons&XI_DPAD_UP)out|=DEV_BUTTON_UP;
    if(buttons&XI_DPAD_DOWN)out|=DEV_BUTTON_DOWN;
    if(buttons&XI_DPAD_LEFT)out|=DEV_BUTTON_LEFT;
    if(buttons&XI_DPAD_RIGHT)out|=DEV_BUTTON_RIGHT;
    if(buttons&XI_A)out|=DEV_BUTTON_A;
    if(buttons&XI_B)out|=DEV_BUTTON_B;
    if(buttons&XI_X)out|=DEV_BUTTON_Y;
    if(buttons&XI_Y)out|=DEV_BUTTON_X;
    if(buttons&XI_LEFT_SHOULDER)out|=DEV_BUTTON_L;
    if(buttons&XI_RIGHT_SHOULDER)out|=DEV_BUTTON_R;
    if(buttons&XI_START)out|=DEV_BUTTON_START;
    if(buttons&XI_BACK)out|=DEV_BUTTON_SELECT;
    if(buttons&XI_RIGHT_THUMB)out|=VIEWER_HOST_INFO;
    if(buttons&XI_LEFT_THUMB)out|=VIEWER_HOST_LAW;
    const int x=thumb_lx/256,y=-(thumb_ly/256);
    stick=stick_dpad(std::max(-128,std::min(127,x)),std::max(-128,std::min(127,y)),stick);
    return out|stick;
}

} // namespace viewer_pad
