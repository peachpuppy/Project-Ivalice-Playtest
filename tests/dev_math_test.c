#include "dev_math.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"math check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static DevMath m;
static void write32(unsigned off,uint32_t v){CHECK(dev_math_write(&m,0,0x04000280u+off,4,v));}
static uint32_t read32(unsigned off){uint32_t v=0;CHECK(dev_math_read(&m,0,0x04000280u+off,4,&v));return v;}
static uint64_t read64(unsigned off){uint64_t lo=read32(off);return lo|((uint64_t)read32(off+4)<<32);}
static void write64(unsigned off,uint64_t v){write32(off,(uint32_t)v);write32(off+4,(uint32_t)(v>>32));}
static void division(unsigned mode,uint64_t a,uint64_t b,uint64_t q,uint64_t r){
    write32(0,mode);write64(0x10,a);write64(0x18,b);
    unsigned duration=mode==0?18u:34u;
    CHECK((read32(0)&0x8003u)==(0x8000u|mode));
    CHECK(((read32(0)>>14)&1u)==(unsigned)(b==0));
    uint64_t old_q=read64(0x20),old_r=read64(0x28);
    CHECK(dev_math_advance(&m,m.time+duration-1));CHECK(read64(0x20)==old_q && read64(0x28)==old_r);
    CHECK(dev_math_advance(&m,m.time+1));CHECK(!(read32(0)&0x8000u));
    CHECK(read64(0x20)==q && read64(0x28)==r);
}
int main(void){
    dev_math_reset(&m);CHECK(read32(0)==0 && read32(0x30)==0);
    for(unsigned mode=0;mode<4;++mode){
        division(mode,123,10,12,3);division(mode,(uint64_t)-123ll,10,(uint64_t)-12ll,(uint64_t)-3ll);
        division(mode,123,(uint64_t)-10ll,(uint64_t)-12ll,3);
        division(mode,(uint64_t)-123ll,(uint64_t)-10ll,12,(uint64_t)-3ll);
        division(mode,0,1,0,0);
        division(mode,7,0,mode==0?0x00000000ffffffffull:UINT64_MAX,7);
        division(mode,(uint64_t)-7ll,0,mode==0?0xffffffff00000001ull:1,(uint64_t)-7ll);
        division(mode,0,0,mode==0?0x00000000ffffffffull:UINT64_MAX,0);
    }
    division(0,0x80000000,0xffffffff,0x80000000,0);
    division(1,1ull<<63,UINT64_MAX,1ull<<63,0);
    division(2,1ull<<63,UINT64_MAX,1ull<<63,0);
    division(3,1ull<<63,UINT64_MAX,1ull<<63,0);
    division(0,0x123456780000007bull,0x123456780000000aull,12,3);
    division(1,0x100000001ull,2,0x80000000ull,1);
    division(2,0x100000001ull,0x100000000ull,1,1);
    division(3,0x100000001ull,0x100000002ull,0x80000000ull,1);
    /* Low denominator zero with high bits set: DIV0 results, flag stays clear. */
    division(0,1,0x100000000ull,0xffffffffu,1);
    division(1,1,0x100000000ull,UINT64_MAX,1);
    /* Dense independent host signed-arithmetic oracle, within safe C range. */
    for(int a=-17;a<=17;++a)for(int b=-7;b<=7;++b)if(b)
        division(2,(uint64_t)(int64_t)a,(uint64_t)(int64_t)b,(uint64_t)(int64_t)(a/b),(uint64_t)(int64_t)(a%b));
    static const uint64_t inputs[]={0,1,2,3,4,15,16,17,144,0xffffffffull,0x100000000ull,UINT64_MAX,1ull<<63};
    static const uint32_t roots[]={0,1,1,1,2,3,4,4,12,65535,65536,0xffffffffu,3037000499u};
    for(unsigned i=0;i<sizeof(inputs)/sizeof(*inputs);++i){
        write32(0x30,1);write64(0x38,inputs[i]);uint32_t old=read32(0x34);
        CHECK(dev_math_advance(&m,m.time+12));CHECK(read32(0x34)==old && (read32(0x30)&0x8000));
        CHECK(dev_math_advance(&m,m.time+1));CHECK(read32(0x34)==roots[i] && read32(0x30)==1);
    }
    write32(0x30,0);write64(0x38,0xffffffff00000090ull);CHECK(dev_math_advance(&m,m.time+13));CHECK(read32(0x34)==12);
    /* Partial parameter writes, ignored reserved/result writes, restart timing. */
    dev_math_reset(&m);write64(0x10,0x1122334455667788ull);
    CHECK(dev_math_write(&m,0,0x04000291,1,0xaa));CHECK(read64(0x10)==0x112233445566aa88ull);
    CHECK(dev_math_write(&m,0,0x04000296,2,0xbbcc));CHECK(read64(0x10)==0xbbcc33445566aa88ull);
    write32(0,0xffffffff);CHECK(read32(0)==0xc003);
    CHECK(dev_math_write(&m,0,0x04000281,1,0));CHECK(read32(0)==0xc003);
    CHECK(dev_math_advance(&m,20));write32(0x18,3);CHECK(m.div_deadline==54);
    write32(0x20,99);CHECK(read32(0x20)==0);write32(4,0xffffffff);CHECK(read32(4)==0);
    write32(0x30,0xffffffff);CHECK(read32(0x30)==0x8001);
    CHECK(dev_math_write(&m,0,0x040002b1,1,0));CHECK(read32(0x30)==0x8001);
    write32(0x34,99);CHECK(read32(0x34)==0);
    uint32_t v;CHECK(!dev_math_read(&m,1,0x04000280,4,&v));CHECK(!dev_math_write(&m,1,0x04000280,4,0));
    CHECK(!dev_math_read(&m,0,0x04000291,2,&v));CHECK(!dev_math_read(&m,0,0x040002c0,4,&v));
    CHECK(!dev_math_write(&m,0,0x04000280,8,0));CHECK(!dev_math_advance(&m,19));
    CHECK(dev_math_advance(&m,UINT64_MAX));CHECK(!dev_math_write(&m,0,0x04000280,4,0));
    printf("PASS: %u authored math checks\n",checks);return 0;
}
