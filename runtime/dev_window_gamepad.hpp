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
 *   L2 / LT              -> nothing (a controls file can map it)
 *   R2 / RT              -> hold to fast-forward (host only, like Tab), unless
 *                           a controls file maps R2 to a DS button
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
#include <iterator>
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
enum : uint32_t {DS_BUTTON_MASK=0x0FFFu,VIEWER_HOST_INFO=1u<<16,VIEWER_HOST_LAW=1u<<17,VIEWER_HOST_FAST=1u<<18};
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

// Physical pad buttons (PAD_* bits, by position) -> DS buttons. The default
// is the mapping above; a controls file (dev_window_controls.hpp) may change
// any DS button's pad buttons. L3/R3 stay host-only viewer buttons, and the
// left stick always also moves the D-pad.
struct PadMap {
    // pad[i] = PAD_* bits that press DS button bit i (DEV_BUTTON_* = 1u<<i).
    uint32_t pad[12]={PAD_CROSS,PAD_CIRCLE,PAD_CREATE,PAD_OPTIONS,PAD_RIGHT,PAD_LEFT,PAD_UP,PAD_DOWN,
                      PAD_R1,PAD_L1,PAD_TRIANGLE,PAD_SQUARE};
    uint32_t apply(uint32_t physical) const {
        uint32_t output = 0;
        uint32_t assigned_buttons = 0;
        for (size_t bit = 0; bit < std::size(pad); ++bit) {
            assigned_buttons |= pad[bit];
            if (physical & pad[bit]) {
                output |= 1u << bit;
            }
        }
        if (physical & PAD_R3) output |= VIEWER_HOST_INFO;
        if (physical & PAD_L3) output |= VIEWER_HOST_LAW;

        // A custom DS binding takes priority over the default R2 shortcut.
        if ((physical & PAD_R2) && !(assigned_buttons & PAD_R2)) {
            output |= VIEWER_HOST_FAST;
        }
        return output;
    }
};

// Update hysteresis for every accepted report, even when several arrive between polls.
inline uint32_t dualsense_stick(const DualSenseState& state, uint32_t previous) {
    constexpr int center = 128;
    return stick_dpad(state.lx - center, state.ly - center, previous);
}

// `stick` keeps the previous stick-derived D-pad bits for hysteresis.
inline uint32_t dualsense_to_ds(const DualSenseState& state,uint32_t& stick,const PadMap& map=PadMap{}){
    if(state.layout==Layout::none){stick=0;return 0;}
    const uint32_t out=map.apply(state.buttons);
    stick = dualsense_stick(state, stick);
    return out|stick;
}

// XInput wButtons values (same numbers as <xinput.h>; kept here so this
// header stays portable and testable without Windows).
enum : uint16_t {
    XI_DPAD_UP=0x0001,XI_DPAD_DOWN=0x0002,XI_DPAD_LEFT=0x0004,XI_DPAD_RIGHT=0x0008,
    XI_START=0x0010,XI_BACK=0x0020,XI_LEFT_THUMB=0x0040,XI_RIGHT_THUMB=0x0080,XI_LEFT_SHOULDER=0x0100,XI_RIGHT_SHOULDER=0x0200,
    XI_A=0x1000,XI_B=0x2000,XI_X=0x4000,XI_Y=0x8000,
};
// An analog trigger (0..255) as a button. Two things must not switch fast-forward, and with it the sound, on and off by
// themselves: a finger that rests right at the threshold, and a worn trigger that never comes back to zero.
class Trigger {
public:
    // The pad has just been plugged in. Whatever it says now counts as let go until it gives less.
    void connect(int value) {
        rest = value;
        held = false;
    }
    bool update(int value) {
        constexpr int press = 30; // XInput's own threshold
        constexpr int release = 20;
        rest = std::min(rest, value);
        held = value - rest > (held ? release : press);
        return held;
    }

private:
    int rest = 0;
    bool held = false;
};
// XInput face buttons by position -> PAD_* bits. Triggers are analog
// (0..255); they count as L2/R2 beyond XInput's own threshold (30).
inline uint32_t xinput_physical(uint16_t buttons,uint8_t left_trigger=0,uint8_t right_trigger=0){
    uint32_t out=0;
    if(buttons&XI_DPAD_UP)out|=PAD_UP;
    if(buttons&XI_DPAD_DOWN)out|=PAD_DOWN;
    if(buttons&XI_DPAD_LEFT)out|=PAD_LEFT;
    if(buttons&XI_DPAD_RIGHT)out|=PAD_RIGHT;
    if(buttons&XI_A)out|=PAD_CROSS;
    if(buttons&XI_B)out|=PAD_CIRCLE;
    if(buttons&XI_X)out|=PAD_SQUARE;
    if(buttons&XI_Y)out|=PAD_TRIANGLE;
    if(buttons&XI_LEFT_SHOULDER)out|=PAD_L1;
    if(buttons&XI_RIGHT_SHOULDER)out|=PAD_R1;
    if(buttons&XI_START)out|=PAD_OPTIONS;
    if(buttons&XI_BACK)out|=PAD_CREATE;
    if(buttons&XI_RIGHT_THUMB)out|=PAD_R3;
    if(buttons&XI_LEFT_THUMB)out|=PAD_L3;
    if(left_trigger>30)out|=PAD_L2;
    if(right_trigger>30)out|=PAD_R2;
    return out;
}
// XInput thumb Y is positive up; stick_dpad expects positive down.
inline uint32_t xinput_to_ds(uint16_t buttons,int16_t thumb_lx,int16_t thumb_ly,uint32_t& stick,
                             const PadMap& map=PadMap{},uint8_t left_trigger=0,uint8_t right_trigger=0){
    const uint32_t out=map.apply(xinput_physical(buttons,left_trigger,right_trigger));
    const int x=thumb_lx/256,y=-(thumb_ly/256);
    stick=stick_dpad(std::max(-128,std::min(127,x)),std::max(-128,std::min(127,y)),stick);
    return out|stick;
}

} // namespace viewer_pad
