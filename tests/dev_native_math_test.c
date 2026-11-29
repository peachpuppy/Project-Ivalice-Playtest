/* Native-mode math unit ("results at once") against the reference model.
 * Authored operands only; no game data. For every operation the reference
 * device is advanced to its busy deadline, the native device is not advanced
 * at all, and every readable math register must then be identical. The native
 * device must never show a busy bit. */
#include "dev_math.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native math check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static DevMath ref,nat;
static void write_both(unsigned off,unsigned n,uint32_t v){
    CHECK(dev_math_write(&ref,0,0x04000280u+off,n,v));
    CHECK(dev_math_write(&nat,0,0x04000280u+off,n,v));
    uint32_t div=0,root=0;
    CHECK(dev_math_read(&nat,0,0x04000280u,4,&div));CHECK(dev_math_read(&nat,0,0x040002b0u,4,&root));
    CHECK(!(div&0x8000u) && !(root&0x8000u)); /* busy is never visible in native mode */
}
static void write64_both(unsigned off,uint64_t v){write_both(off,4,(uint32_t)v);write_both(off+4,4,(uint32_t)(v>>32));}
/* Advance the reference past both deadlines, then compare all 16 words. */
static void settle_and_compare(void){
    uint64_t until=ref.div_deadline>ref.sqrt_deadline?ref.div_deadline:ref.sqrt_deadline;
    if(until<ref.time)until=ref.time;
    CHECK(dev_math_advance(&ref,until));
    CHECK(!ref.div_busy && !ref.sqrt_busy);
    for(unsigned off=0;off<0x40;off+=4){
        uint32_t a=0,b=0;
        CHECK(dev_math_read(&ref,0,0x04000280u+off,4,&a));CHECK(dev_math_read(&nat,0,0x04000280u+off,4,&b));
        if(a!=b){fprintf(stderr,"register +%02x reference=%08x native=%08x\n",off,a,b);CHECK(a==b);}
    }
    CHECK(ref.divisions==nat.divisions && ref.roots==nat.roots);
    /* The native device later advancing to the same time changes nothing. */
    CHECK(dev_math_advance(&nat,ref.time));
    for(unsigned off=0;off<0x40;off+=4){
        uint32_t a=0,b=0;
        CHECK(dev_math_read(&ref,0,0x04000280u+off,4,&a));CHECK(dev_math_read(&nat,0,0x04000280u+off,4,&b));CHECK(a==b);
    }
}
static void division(unsigned mode,uint64_t a,uint64_t b){
    write_both(0,4,mode);write64_both(0x10,a);write64_both(0x18,b);settle_and_compare();
}
static void root(unsigned mode,uint64_t a){write_both(0x30,4,mode);write64_both(0x38,a);settle_and_compare();}
static uint64_t state=0x243f6a8885a308d3ull;
static uint64_t next(void){state=state*6364136223846793005ull+1442695040888963407ull;return state;}
int main(void){
    dev_math_reset(&ref);dev_math_reset(&nat);nat.immediate=1;
    static const uint64_t edges[]={0,1,2,3,7,0x7fffffffull,0x80000000ull,0xffffffffull,0x100000000ull,
        0xffffffff80000000ull,0xffffffffffffffffull,0xfffffffffffffffeull,0x7fffffffffffffffull,0x8000000000000000ull,
        0x123456789abcdef0ull,0xfedcba9876543210ull,0x00000001ffffffffull,0xffffffff00000001ull};
    const unsigned n=(unsigned)(sizeof(edges)/sizeof(edges[0]));
    for(unsigned mode=0;mode<4;++mode)
        for(unsigned i=0;i<n;++i)for(unsigned j=0;j<n;++j)division(mode,edges[i],edges[j]);
    /* Divide by zero and the overflow pairs, named explicitly. */
    for(unsigned mode=0;mode<4;++mode){
        division(mode,0x12345678u,0);division(mode,0xffffffff87654321ull,0);division(mode,0,0);
        division(mode,0xffffffff80000000ull,0xffffffffffffffffull);division(mode,0x8000000000000000ull,0xffffffffffffffffull);
    }
    for(unsigned i=0;i<200000;++i){
        uint64_t a=next(),b=next();unsigned shape=(unsigned)(next()>>60);
        if(shape&1)b>>=(unsigned)(next()>>58);if(shape&2)a>>=(unsigned)(next()>>58);if(shape==15)b=0;
        division((unsigned)(next()>>62),a,b);
    }
    for(unsigned mode=0;mode<2;++mode){
        for(unsigned i=0;i<n;++i)root(mode,edges[i]);
        for(uint64_t v=0;v<70000;++v)root(mode,v*v-(v&1));
    }
    for(unsigned i=0;i<200000;++i)root((unsigned)(next()>>63),next()>>(unsigned)(next()>>58));
    /* Partial (8/16-bit) operand writes each restart the operation, as on hardware. */
    for(unsigned i=0;i<20000;++i){
        write_both(0,2,(uint32_t)(next()>>62));
        write_both(0x10+(unsigned)(next()>>61),1,(uint32_t)(next()>>56));
        write_both(0x18+2*(unsigned)(next()>>62),2,(uint32_t)(next()>>48));
        write_both(0x30,1,(uint32_t)(next()>>63));
        write_both(0x38+(unsigned)(next()>>61),1,(uint32_t)(next()>>56));
        settle_and_compare();
    }
    /* Reference reads during busy return the previous result; native returns
     * the new one at once. This is the declared timing difference. */
    division(1,100,7);write_both(0x18,4,3);
    { uint32_t q=0;CHECK(dev_math_read(&nat,0,0x040002a0u,4,&q));CHECK(q==33);
      CHECK(dev_math_read(&ref,0,0x040002a0u,4,&q));CHECK(q==14); }
    settle_and_compare();
    printf("dev_native_math checks=%llu divisions=%llu roots=%llu\n",checks,(unsigned long long)nat.divisions,(unsigned long long)nat.roots);
    return 0;
}
