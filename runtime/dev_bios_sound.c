#include "dev_bios_sound.h"
#include <math.h>

int dev_bios_sound_volume(uint32_t index,uint32_t* result){
    if(!result || index>723u)return 0;
    int attenuation=(int)index-723;
    unsigned divisor=attenuation<-240?16u:attenuation<-120?4u:attenuation<-60?2u:1u;
    double gain=128.0*divisor*pow(10.0,attenuation/200.0);
    uint32_t value=(uint32_t)floor(gain+0.5);
    *result=value>127u?127u:value;
    return 1;
}

int dev_bios_sound_pitch(uint32_t index,uint32_t* result){
    if(!result || index>=768u)return 0;
    double octave_part=(double)index/768.0;
    double delta=ldexp(exp2(octave_part)-1.0,16);
    *result=(uint32_t)floor(delta+0.5);
    return 1;
}
