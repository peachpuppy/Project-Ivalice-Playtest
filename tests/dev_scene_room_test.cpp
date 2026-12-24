// Room for a taller panel over the Unit Info roster (dev_scene_room.hpp): the numbers of p102's own polygon lists,
// Unit Menu with the first and with the last of six units chosen.
#include "dev_scene_room.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace scene_room;
int main(){
    CHECK(mode_of(pack(1,{7,20}))==1 && room_of(pack(1,{7,20}))==(Room{7,20}));
    CHECK(room_of(pack(1,{7,20,29}))==(Room{7,20,29}) && mode_of(pack(1,{7,20,127}))==1 && pack(1,{255,255,127})>0);
    CHECK((!Room{}.any() && Room{1,20}.any() && Room{0,0,1}.any() && !Room{0,20}.any()));
    for(int side=0;side<64;++side)for(const int top:{0,48,88}){ // to the right only; under a taller panel the wider way counts
        CHECK(shift({0,0,side},top).x==side && shift({0,0,side},top).y==0);
        for(int g=1;g<=20;++g){
            const auto a=shift({g,20},top),b=shift({g,20,side},top);
            CHECK(b.x==std::max(a.x,side) && b.y==a.y);
        }
    }
    CHECK(pack(3,{})==3 && pack(0,{})==0 && room_of(2)==Room{});   // callers without room are unchanged
    CHECK(shift({},48).x==0 && shift({},48).y==0 && shift({0,20},48).y==0);
    for(const int full:{20,32})for(const int top:{48,56,64,72,80,88}){   // the chosen unit is the last ... the first
        const auto s=shift({full,full},top);
        CHECK(s.x==32 && s.y>=0 && s.y<=most_down);
        CHECK(top+head_room+s.y>menu_bottom+full);        // the whole of every unit under the panel
        CHECK(crystal_top+s.y>menu_bottom+full);          // and the crystal
        int x=0,y=0;
        for(int g=1;g<=full;++g){                         // on the way: never back, never a jump
            const auto a=shift({g,full},top);
            CHECK(a.x>=x && a.y>=y && a.x-x<=2 && a.y-y<=3);x=a.x;y=a.y;
        }
        CHECK(x==s.x && y==s.y);
    }
    for(int g=0;g<=20;++g)for(const int top:{48,64,88})   // five rows of names become known on the way: no step back
        CHECK(shift({g,20},top).x==shift({g,32},top).x && shift({g,20},top).y==shift({g,32},top).y);
    CHECK(shift({20,20},0).y==most_down);                 // a large clan's back rows never push the chosen unit out
    for(int x=0;x<64;++x)for(int y=0;y<48;++y){           // the pattern moves with the benches, by whole texels
        CHECK((pattern_s(0,x)/16+x)%32==0 && pattern_s(0,x)>=0 && pattern_s(2048,x)<=32767);
        CHECK((pattern_t(0,y)/16+y)%16==0 && pattern_t(0,y)>=0);
    }
    std::puts("dev_scene_room: PASS");
}
