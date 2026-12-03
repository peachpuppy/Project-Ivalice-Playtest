#pragma once
#include "dev_window_shop.hpp"

namespace viewer_item_description {
// Equipment names and descriptions have the same entry count. Descriptions
// have longer records and end each display page with the game's control pair.
inline bool group_ok(const viewer_shop::Ram& r,uint32_t group){
    const int count=viewer_shop::item_name_count;
    if(!viewer_shop::group_ok(r,group,count,1024) || r.u32(group+12)<=40)return false;
    for(int k:{1,2,3}){
        const auto slot=group+2u+10u*k,len=r.u32(slot),off=r.u32(slot+4);
        if(len<4 || len>1024 || !r.ok(group+off,len) ||
           r.u8(group+off+len-4)!=0xc2 || r.u8(group+off+len-2)!=0xc1)return false;
    }
    return true;
}
struct Reader {
    void reset(){group=0;last=-1;wait=0;value.clear();}
    const std::string& get(const uint8_t* ram,uint32_t charset,int id){
        const viewer_shop::Ram r{ram};
        if(id<1 || id>=viewer_shop::item_name_count || !viewer_shop::charset_ok(r,charset)){
            value.clear();last=-1;return value;
        }
        if(!group_ok(r,group)){
            if(group)wait=0;
            group=0;last=-1;value.clear();
            if(wait){--wait;return value;}
            wait=90;
            constexpr uint32_t first=2+viewer_shop::item_name_count*10;
            for(uint32_t i=0;i+22<viewer_shop::ram_size;i+=2){
                if(ram[i]!=(viewer_shop::item_name_count&255) ||
                   ram[i+1]!=(viewer_shop::item_name_count>>8) || ram[i+6]!=(first&255) ||
                   ram[i+7]!=(first>>8))continue;
                if(group_ok(r,viewer_shop::ram_base+i)){group=viewer_shop::ram_base+i;break;}
            }
        }
        if(group && last!=id){
            char text[512]{};
            viewer_shop::decode(r,charset,group,id,text,sizeof(text));
            value.clear();
            for(char ch:text){
                if(!ch)break;
                if(ch!=' ' || (!value.empty() && value.back()!=' '))value+=ch;
            }
            if(!value.empty() && value.back()==' ')value.pop_back();
            last=id;
        }
        return value;
    }
private:
    uint32_t group=0;int last=-1,wait=0;std::string value;
};
}
