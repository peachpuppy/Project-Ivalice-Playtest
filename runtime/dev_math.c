/* Original portable arithmetic-device model, using the public GBATEK register
 * specification. No BIOS code and no signed-C overflow or floating point. */
#include "dev_math.h"
#include <string.h>
void dev_math_reset(DevMath* m){memset(m,0,sizeof(*m));}
int dev_math_address(uint32_t a){return a>=0x04000280 && a<0x040002c0;}
static int access(unsigned cpu,uint32_t a,unsigned n){
    return cpu==0 && dev_math_address(a) && (n==1 || n==2 || n==4) && !(a&(n-1));
}
static uint64_t sign32(uint64_t v){return (v&0x80000000u)?(v&0xffffffffu)|0xffffffff00000000ull:v&0xffffffffu;}
static void divide(DevMath* m){
    uint64_t a=m->div_mode==0?sign32(m->numerator):m->numerator;
    uint64_t b=m->div_mode==2?m->denominator:sign32(m->denominator);
    unsigned negative_a=(unsigned)(a>>63),negative_b=(unsigned)(b>>63);
    uint64_t abs_a=negative_a?0-a:a,abs_b=negative_b?0-b:b;
    uint64_t q,r;
    if(!b){q=negative_a?1:UINT64_MAX;r=a;}
    else{q=abs_a/abs_b;r=abs_a%abs_b;if(negative_a!=negative_b)q=0-q;if(negative_a)r=0-r;}
    if(m->div_mode==0){
        q=sign32(q);r=sign32(r);
        if(!b || (a==0xffffffff80000000ull && b==UINT64_MAX))q^=0xffffffff00000000ull;
    }
    m->div_zero=m->denominator==0;
    m->pending_quotient=q;m->pending_remainder=r;m->div_busy=1;
    m->div_deadline=m->time+(m->div_mode==0?18u:34u);
    ++m->divisions;
    if(m->immediate){m->div_deadline=m->time;m->quotient=q;m->remainder=r;m->div_busy=0;}
}
static uint32_t square_root(uint64_t a){
    uint64_t root=0,bit=1ull<<62;
    while(bit){if(a>=root+bit){a-=root+bit;root=(root>>1)+bit;}else root>>=1;bit>>=2;}
    return (uint32_t)root;
}
static uint32_t read_word(const DevMath* m,unsigned off){
    switch(off){
    case 0:return m->div_mode|(m->div_zero?0x4000u:0u)|(m->div_busy?0x8000u:0u);
    case 0x10:return (uint32_t)m->numerator;case 0x14:return (uint32_t)(m->numerator>>32);
    case 0x18:return (uint32_t)m->denominator;case 0x1c:return (uint32_t)(m->denominator>>32);
    case 0x20:return (uint32_t)m->quotient;case 0x24:return (uint32_t)(m->quotient>>32);
    case 0x28:return (uint32_t)m->remainder;case 0x2c:return (uint32_t)(m->remainder>>32);
    case 0x30:return m->sqrt_mode|(m->sqrt_busy?0x8000u:0u);
    case 0x34:return m->root;
    case 0x38:return (uint32_t)m->param;case 0x3c:return (uint32_t)(m->param>>32);
    default:return 0;
    }
}
int dev_math_read(const DevMath* m,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return 0;
    unsigned off=a-0x04000280u,shift=(off&3u)*8;
    uint32_t mask=n==4?UINT32_MAX:(1u<<(8*n))-1u;
    *value=(read_word(m,off&~3u)>>shift)&mask;return 1;
}
static void merge64(uint64_t* target,unsigned off,unsigned n,uint32_t v){
    unsigned shift=8*(off&7u);uint64_t mask=(n==4?0xffffffffull:(1ull<<(8*n))-1ull)<<shift;
    *target=(*target&~mask)|(((uint64_t)v<<shift)&mask);
}
int dev_math_write(DevMath* m,unsigned cpu,uint32_t a,unsigned n,uint32_t v){
    if(!access(cpu,a,n))return 0;
    unsigned off=a-0x04000280u;
    int div=off<2 || (off>=0x10 && off<0x20);
    int sqrt=(off>=0x30 && off<0x32) || (off>=0x38 && off<0x40);
    if((div || sqrt) && m->time>UINT64_MAX-34)return 0;
    if(off==0)m->div_mode=v&3u;
    else if(off>=0x10 && off<0x18)merge64(&m->numerator,off,n,v);
    else if(off>=0x18 && off<0x20)merge64(&m->denominator,off,n,v);
    else if(off==0x30)m->sqrt_mode=v&1u;
    else if(off>=0x38 && off<0x40)merge64(&m->param,off,n,v);
    if(div)divide(m);
    if(sqrt){m->pending_root=square_root(m->sqrt_mode?m->param:m->param&0xffffffffu);m->sqrt_busy=1;m->sqrt_deadline=m->time+13;++m->roots;
        if(m->immediate){m->sqrt_deadline=m->time;m->root=m->pending_root;m->sqrt_busy=0;}}
    return 1;
}
int dev_math_advance(DevMath* m,uint64_t time){
    if(time<m->time)return 0;
    m->time=time;
    if(m->div_busy && time>=m->div_deadline){m->quotient=m->pending_quotient;m->remainder=m->pending_remainder;m->div_busy=0;}
    if(m->sqrt_busy && time>=m->sqrt_deadline){m->root=m->pending_root;m->sqrt_busy=0;}
    return 1;
}
