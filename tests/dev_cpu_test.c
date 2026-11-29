#include "dev_cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"CPU mode check failed line %d\n",__LINE__);exit(1);}}while(0)
static unsigned checks;
int main(void){
    ArmCpuState s={0},other={0};s.cpsr=other.cpsr=0xdf;s.R[13]=100;s.R[14]=101;
    const uint32_t modes[]={0xd1,0xd2,0xd3,0xd7,0xdb};
    for(unsigned i=0;i<5;++i){
        CHECK(dev_cpu_msr(&s,modes[i],1,0));CHECK(s.R[13]==0 && s.R[14]==0);
        s.R[13]=200+i;s.R[14]=300+i;CHECK(dev_cpu_msr(&s,0xdf,1,0));CHECK(s.R[13]==100 && s.R[14]==101);
    }
    for(unsigned i=0;i<5;++i){CHECK(dev_cpu_msr(&s,modes[i],1,0));CHECK(s.R[13]==200+i && s.R[14]==300+i);}
    CHECK(other.cpsr==0xdf && other.R[13]==0 && other.banked_sp[3]==0);
    CHECK(dev_cpu_msr(&s,0xdf,1,0));for(unsigned i=8;i<=12;++i)s.R[i]=i;
    CHECK(dev_cpu_msr(&s,0xd1,1,0));
    for(unsigned i=8;i<=12;++i){CHECK(s.R[i]==0);CHECK(dev_cpu_user_read(&s,i)==i);s.R[i]=i+50;dev_cpu_user_write(&s,i,i+100);}
    dev_cpu_user_write(&s,13,1234);CHECK(s.R[13]==200);
    CHECK(dev_cpu_msr(&s,0xd3,1,0));for(unsigned i=8;i<=12;++i)CHECK(s.R[i]==i+100);
    CHECK(dev_cpu_msr(&s,0xd1,1,0));for(unsigned i=8;i<=12;++i)CHECK(s.R[i]==i+50);
    CHECK(dev_cpu_msr(&s,0xdf,1,0));CHECK(s.R[13]==1234);
    CHECK(dev_cpu_msr(&s,0xd0,1,0));CHECK(dev_cpu_msr(&s,0xa00000d3,9,0));CHECK(s.cpsr==0xa00000d0);
    CHECK(dev_cpu_set_cpsr(&s,0xdf));CHECK(dev_cpu_msr(&s,0xff,1,0));CHECK(s.cpsr==0xdf);
    ArmCpuState copy=s;CHECK(!dev_cpu_msr(&s,0x15,1,0));CHECK(!memcmp(&copy,&s,sizeof(s)));
    uint32_t value=0;CHECK(!dev_cpu_spsr(&s,&value));CHECK(!dev_cpu_restore(&s));CHECK(!dev_cpu_msr(&s,0,1,1));
    CHECK(dev_cpu_msr(&s,0xd3,1,0));CHECK(dev_cpu_msr(&s,0xa00000ff,9,1));CHECK(dev_cpu_spsr(&s,&value) && value==0xa00000ff);
    CHECK(dev_cpu_restore(&s));CHECK(s.cpsr==0xa00000ff && s.R[13]==1234);
    CHECK(dev_cpu_msr(&s,0,6,0));CHECK(s.cpsr==0xa00000ff);
    printf("DEV_CPU_PASS checks=%u\n",checks);return 0;
}
