/* Original keypad/RCNT model. No cable/SIO/RTC transfers. */
#include "dev_input.h"
#include <string.h>
void dev_input_reset(DevInput* s){memset(s,0,sizeof(*s));s->rcnt=0x8000;}
static int selected_keys(uint16_t control,uint32_t buttons){
    unsigned selected=control&0x3ffu,down=buttons&selected;
    return control&0x8000u?down==selected:down!=0;
}
int dev_input_set_buttons(DevInput* s,uint32_t buttons,uint32_t irq[2]){
    if(!s || !irq || (buttons&~0xfffu))return 0;
    for(unsigned cpu=0;cpu<2;++cpu){
        uint16_t control=s->key_control[cpu];
        int edge=!selected_keys(control,s->buttons) && selected_keys(control,buttons);
        irq[cpu]=(control&0x4000u) && edge?1u<<12:0;
    }
    s->buttons=(uint16_t)buttons;return 1;
}
int dev_input_address(uint32_t a){return a>=0x04000130 && a<0x04000138;}
static int access(unsigned cpu,uint32_t a,unsigned n){
    return cpu<2 && dev_input_address(a) && (cpu==1 || a<0x04000134) &&
        (n==1 || n==2 || n==4) && !(a&(n-1));
}
int dev_input_read(const DevInput* s,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return 0;
    uint32_t extended=0x7fu&~(s->buttons>>10);
    if(s->pen_irq_low)extended&=~0x40u;
    uint32_t v=a<0x04000134?(0x3ffu&~s->buttons)|((uint32_t)s->key_control[cpu]<<16):s->rcnt|(extended<<16);
    uint32_t bits=n==4?UINT32_MAX:(1u<<(8*n))-1u;*value=(v>>((a&3u)*8))&bits;return 1;
}
int dev_input_write(DevInput* s,unsigned cpu,uint32_t a,unsigned n,uint32_t v){
    if(!access(cpu,a,n))return 0;
    if(a>=0x04000134){
        if(a<0x04000136){unsigned shift=(a&1u)*8;uint32_t bits=(n==1?0xffu:0xffffu)<<shift;
            s->rcnt=(uint16_t)(((s->rcnt&~bits)|((v<<shift)&bits))&0xc1ffu);}
    }else if(a>=0x04000132 || n==4){
        if(n==4)v>>=16;
        unsigned shift=(a&1u)*8;uint32_t bits=(n==1?0xffu:0xffffu)<<shift;
        s->key_control[cpu]=(uint16_t)(((s->key_control[cpu]&~bits)|((v<<shift)&bits))&0xc3ffu);
    }
    return 1;
}
