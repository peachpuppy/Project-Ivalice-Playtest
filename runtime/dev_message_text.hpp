#pragma once
#include "dev_window_shop.hpp"
#include "dev_game_language.hpp"
#include <cstdint>
#include <cstring>

// Which of the game's messages does an open text window show? The game sizes a window to its words, so its
// width and often its number of lines differ between English, French and Spanish. The message itself has the
// same group and number in all of them: compare the window's text with the group the game has loaded.
// Checked on 2,094 memory pictures of the English game (Dec 22): the text is a copy, letter by letter.
namespace viewer_message {
using Ram=viewer_shop::Ram;

// The text of the line a window names by `slot`: one doubly-linked list for all windows (previous, next, slot +8,
// text +0x11c). 0: no such line, or a list that is just being changed.
inline uint32_t line_text(Ram r,unsigned slot){
    uint32_t line=r.u32(0x021299d0),before=0,found=0;
    for(unsigned count=0;line;++count){
        if(count>=256 || line%4 || !r.ok(line,0x120) || r.u32(line)!=before)return 0;
        if(r.u16(line+8)==slot){if(found)return 0;found=r.u32(line+0x11c);}
        before=line;line=r.u32(line+4);
    }
    return found;
}
// A loaded group: 47 places of 32 bytes; its first message number (group*1000) at +4, its data at +0x10. The data:
// the count, then 10 bytes for each message: its length, its offset and 2 bytes more.
inline uint32_t group_data(Ram r,int group){
    for(uint32_t i=0;i<47;++i){
        const uint32_t place=0x0212e4e8u+32*i,data=r.u32(place+0x10);
        if(r.u16(place+4)!=group*1000 || !data || !r.ok(data,12))continue;
        const uint32_t count=r.u16(data);
        if(count && count<=4000 && r.u32(data+6)==2+10*count && r.ok(data,2+10*count))return data;
    }
    return 0;
}
// Does the window's first line begin like one of the lines of message `number`? (A longer message is shown page by page.)
inline bool shows(Ram r,uint32_t node,int group,int number){
    const uint32_t text=line_text(r,r.u16(node+0x354)),data=text?group_data(r,group):0;
    if(!data || number<0 || number>=r.u16(data))return false;
    const uint32_t entry=data+2+10u*static_cast<uint32_t>(number),length=r.u32(entry),at=data+r.u32(entry+4);
    if(length>4096 || !r.ok(at,length))return false;
    uint32_t start=0;
    for(uint32_t i=0;i<=length;){
        const uint8_t b=i<length?r.u8(at+i):uint8_t{0};
        if(b && b<0xc0){++i;continue;}
        const uint32_t size=i-start;                       // letters between two control codes
        if(size>=4 && r.ok(text,size) && std::memcmp(r.at(text),r.at(at+start),size)==0)return true;
        if(!b)break;
        i+=2;start=i;                                      // a control code has one byte more
    }
    return false;
}
// Do all lines of the window belong to message `number`? For messages that begin with a line others have too: three
// French warnings begin with "AVERTISSEMENT !". The window names its lines one after the other from +0x354 on.
inline bool shows_every_line(Ram r, uint32_t node, int group, int number) {
    const uint32_t data = group_data(r, group);
    if (!data || number < 0 || number >= r.u16(data)) return false;
    const uint32_t entry = data + 2 + 10u * static_cast<uint32_t>(number);
    const uint32_t length = r.u32(entry);
    const uint32_t message = data + r.u32(entry + 4);
    if (!length || length > 4096 || !r.ok(message, length)) return false;

    constexpr uint8_t first_control = 0xc0; // a control code: this byte and one more. 0xc0 itself is a new line.
    uint32_t start = 0;
    for (uint32_t line = 0; line < 8; ++line) {
        uint32_t end = start;
        while (end < length && r.u8(message + end) && r.u8(message + end) < first_control) ++end;
        if (end == start) return line > 0; // the answers follow, or the message is over
        const uint32_t text = line_text(r, r.u16(node + 0x354 + 2 * line));
        if (!text || !r.ok(text, end - start)) return false;
        if (std::memcmp(r.at(text), r.at(message + start), end - start) != 0) return false;
        if (end >= length || r.u8(message + end) != first_control) return true;
        start = end + 2;
    }
    return false;
}
} // namespace viewer_message
