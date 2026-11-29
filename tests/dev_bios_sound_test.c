#include "dev_bios_sound.h"
#include <stdio.h>
#include <stdint.h>
static unsigned checks;
static int check(int condition,const char* why){
    ++checks;if(!condition){fprintf(stderr,"FAIL: %s\n",why);return 0;}return 1;
}
#define CHECK(c,m) do{if(!check((c),(m)))return 1;}while(0)
int main(void){
    static const struct {uint32_t index,value;} points[]={
        {0,0},{1,1},{60,1},{120,2},{240,8},{363,32},
        {482,127},{483,32},{602,127},{603,64},{662,127},{663,64},{723,127}
    };
    uint32_t value=0,previous=0;
    for(unsigned i=0;i<sizeof(points)/sizeof(points[0]);++i){
        CHECK(dev_bios_sound_volume(points[i].index,&value),"defined lookup");
        CHECK(value==points[i].value,"attenuation/quantization boundary");
    }
    for(uint32_t index=0;index<724;++index){
        CHECK(dev_bios_sound_volume(index,&value),"all defined inputs accepted");
        CHECK(value<=127,"hardware gain fits seven bits");
        if(index && index!=483 && index!=603 && index!=663)CHECK(value>=previous,"gain monotonic within divider range");
        previous=value;
    }
    value=0x12345678u;
    CHECK(!dev_bios_sound_volume(724,&value),"upper bound rejected");
    CHECK(value==0x12345678u,"invalid lookup preserves output");
    CHECK(!dev_bios_sound_volume(UINT32_MAX,&value),"wrapped negative rejected");
    CHECK(!dev_bios_sound_volume(0,NULL),"missing output rejected");
    static const struct {uint32_t index,value;} pitch[]={
        {0,0},{64,3897},{128,8026},{384,27146},{512,38496},{767,65418}
    };
    for(unsigned i=0;i<sizeof(pitch)/sizeof(pitch[0]);++i){
        CHECK(dev_bios_sound_pitch(pitch[i].index,&value),"defined pitch lookup");
        CHECK(value==pitch[i].value,"semitone/octave Q16 boundary");
    }
    previous=0;
    for(uint32_t index=0;index<768;++index){
        CHECK(dev_bios_sound_pitch(index,&value),"all defined pitch inputs accepted");
        CHECK(value<=65535,"pitch fits unsigned halfword");
        if(index)CHECK(value>previous,"fractional-octave ratio strictly increases");
        previous=value;
    }
    value=0x12345678u;
    CHECK(!dev_bios_sound_pitch(768,&value),"pitch upper bound rejected");
    CHECK(value==0x12345678u,"invalid pitch preserves output");
    CHECK(!dev_bios_sound_pitch(UINT32_MAX,&value),"wrapped pitch index rejected");
    CHECK(!dev_bios_sound_pitch(0,NULL),"missing pitch output rejected");
    printf("PASS: %u BIOS sound functional-model checks\n",checks);return 0;
}
