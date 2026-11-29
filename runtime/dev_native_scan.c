/* Native linear key scans (see dev_native_scan.h). Pure logic. */
#include "dev_native_scan.h"
#include <string.h>
static const uint32_t item_code[10]={
    0xE1D020B0u, /* ldrh r2,[r0]            */
    0xE3520000u, /* cmp r2,#0               */
    0x0A000002u, /* beq +2 (to add r3)      */
    0xE1520004u, /* cmp r2,r4               */
    0x028DD004u, /* addeq sp,sp,#4          */
    0x08BD8018u, /* ldmeqia sp!,{r3,r4,pc}  */
    0xE2833001u, /* add r3,r3,#1            */
    0xE2800004u, /* add r0,r0,#4            */
    0xE1530001u, /* cmp r3,r1               */
    0xBAFFFFF5u, /* blt head                */
};
static const uint32_t quest_code[11]={
    0xE592C000u, /* ldr r12,[r2]            */
    0xE15C0001u, /* cmp r12,r1              */
    0x1A000003u, /* bne +3 (to add lr)      */
    0xE5922004u, /* ldr r2,[r2,#4]          */
    0xE12FFF32u, /* blx r2                  */
    0xE1A04000u, /* mov r4,r0               */
    0xEA000003u, /* b end                   */
    0xE28EE001u, /* add lr,lr,#1            */
    0xE2822008u, /* add r2,r2,#8            */
    0xE15E0003u, /* cmp lr,r3               */
    0xBAFFFFF4u, /* blt head                */
};
const DevNativeScan dev_native_scans[DEV_NATIVE_SCANS]={
    /* name, head, words, code, found, end, pointer, counter, limit, key, loaded, width, stride, skip_zero, per_entry, per_zero, to_found */
    {"item",0x020F14E4u,10u,item_code,0x020F14F4u,0x020F150Cu,0,3,1,4,2,2,4,1,10,7,4},
    {"quest",0x0203C0A4u,11u,quest_code,0x0203C0B0u,0x0203C0D0u,2,14,3,1,12,4,8,0,7,0,3},
};
int dev_native_scan_at(uint32_t pc){
    for(int i=0;i<DEV_NATIVE_SCANS;++i)if(dev_native_scans[i].head==pc)return i;
    return -1;
}
static uint32_t cmp_flags(uint32_t a,uint32_t b){
    const uint32_t d=a-b;uint32_t f=0;
    if(d&0x80000000u)f|=1u<<31;
    if(!d)f|=1u<<30;
    if(a>=b)f|=1u<<29;
    if(((a^b)&(a^d))&0x80000000u)f|=1u<<28;
    return f;
}
DevNativeScanCheck dev_native_scan_plan(unsigned scan,const uint32_t r[16],DevNativeScanPlan* plan){
    const DevNativeScan* s=&dev_native_scans[scan];
    memset(plan,0,sizeof(*plan));plan->scan=scan;
    const int64_t remaining=(int64_t)(int32_t)r[s->limit]-(int64_t)(int32_t)r[s->counter];
    const uint64_t entries=remaining>0?(uint64_t)remaining:1u; /* the head runs the body at least once */
    if(entries>DEV_NATIVE_SCAN_MAX_ENTRIES)return DEV_NATIVE_SCAN_COUNT;
    const uint32_t first=r[s->pointer];
    if(first&(s->width-1u))return DEV_NATIVE_SCAN_ALIGN;
    const uint64_t bytes=(entries-1u)*s->stride+s->width;
    if((uint64_t)first+bytes>DEV_NATIVE_SCAN_ADDRESS_LIMIT)return DEV_NATIVE_SCAN_ADDRESS;
    plan->first=first;plan->bytes=(uint32_t)bytes;plan->entries=(uint32_t)entries;
    return DEV_NATIVE_SCAN_OK;
}
DevNativeScanResult dev_native_scan_run(const DevNativeScanPlan* plan,uint32_t r[16],uint32_t* cpsr,const DevNativeScanBus* bus){
    const DevNativeScan* s=&dev_native_scans[plan->scan];
    DevNativeScanResult out={0,0,0};
    uint32_t flags=0;
    for(;;){
        const uint32_t v=bus->read(bus->context,r[s->pointer],s->width);
        r[s->loaded]=v;++out.iterations;
        if(s->skip_zero && !v){
            out.guest_instructions+=s->per_zero;
        }else if(v==r[s->key]){
            flags=cmp_flags(v,r[s->key]);out.found=1;out.guest_instructions+=s->to_found;r[15]=s->found_pc;break;
        }else out.guest_instructions+=s->per_entry;
        r[s->counter]+=1u;r[s->pointer]+=s->stride;
        flags=cmp_flags(r[s->counter],r[s->limit]);
        if(!((int32_t)r[s->counter]<(int32_t)r[s->limit])){r[15]=s->end_pc;break;}
    }
    *cpsr=(*cpsr&0x0fffffffu)|flags;
    return out;
}
/* ---- exact-timing step ---- */
static int less(uint32_t cpsr){return ((cpsr>>31)&1u)!=((cpsr>>28)&1u);} /* LT: N != V */
unsigned dev_native_scan_step(unsigned scan,uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t tick_bound,
                              const DevNativeScanBus* bus,const DevNativeScanTiming* t,unsigned* stop){
    const DevNativeScan* s=&dev_native_scans[scan];
    void* tc=t->context;unsigned executed=0;*stop=0;
    for(;;){
        const uint32_t pc=r[15];
        if(executed && pc==s->end_pc){*stop=DEV_NATIVE_SCAN_STOP_END;return executed;}
        if(executed && pc==s->found_pc && ((*cpsr>>30)&1u)){*stop=DEV_NATIVE_SCAN_STOP_FOUND;return executed;}
        if(executed && ((*cycles)>>1)>=tick_bound){*stop=DEV_NATIVE_SCAN_STOP_BOUND;return executed;}
        if(pc<s->head || pc-s->head>=4u*s->words){*stop=DEV_NATIVE_SCAN_STOP_END;return executed;}
        const unsigned i=(pc-s->head)/4u;
        const uint32_t code=t->code(tc,pc);
        const unsigned z=(*cpsr>>30)&1u;
        uint32_t tick=0,next=pc+4u;
        if(scan==DEV_NATIVE_SCAN_ITEM){
            switch(i){
            case 0:tick=t->combine(code,t->mem(tc,r[0],2,0),0,1);r[2]=bus->read(bus->context,r[0],2);break; /* ldrh r2,[r0] */
            case 1:*cpsr=(*cpsr&0x0fffffffu)|cmp_flags(r[2],0);tick=t->combine(code,0,0,0);break;           /* cmp r2,#0    */
            case 2:if(z){next=0x020F14FCu;tick=t->refill(tc,next);}else tick=t->combine(code,0,0,0);break;  /* beq          */
            case 3:*cpsr=(*cpsr&0x0fffffffu)|cmp_flags(r[2],r[4]);tick=t->combine(code,0,0,0);break;        /* cmp r2,r4    */
            case 4:case 5:tick=t->combine(code,0,0,i==5u);break;            /* addeq / ldmeq, condition false here */
            case 6:r[3]+=1u;tick=t->combine(code,0,0,0);break;
            case 7:r[0]+=4u;tick=t->combine(code,0,0,0);break;
            case 8:*cpsr=(*cpsr&0x0fffffffu)|cmp_flags(r[3],r[1]);tick=t->combine(code,0,0,0);break;
            default:if(less(*cpsr)){next=s->head;tick=t->refill(tc,next);}else tick=t->combine(code,0,0,0);break; /* blt */
            }
        }else{
            switch(i){
            case 0:tick=t->combine(code,t->mem(tc,r[2],4,0),0,1);r[12]=bus->read(bus->context,r[2],4);break; /* ldr r12,[r2] */
            case 1:*cpsr=(*cpsr&0x0fffffffu)|cmp_flags(r[12],r[1]);tick=t->combine(code,0,0,0);break;       /* cmp r12,r1   */
            case 2:if(!z){next=0x0203C0C0u;tick=t->refill(tc,next);}else tick=t->combine(code,0,0,0);break; /* bne          */
            case 7:r[14]+=1u;tick=t->combine(code,0,0,0);break;
            case 8:r[2]+=8u;tick=t->combine(code,0,0,0);break;
            case 9:*cpsr=(*cpsr&0x0fffffffu)|cmp_flags(r[14],r[3]);tick=t->combine(code,0,0,0);break;
            case 10:if(less(*cpsr)){next=s->head;tick=t->refill(tc,next);}else tick=t->combine(code,0,0,0);break; /* blt */
            default:*stop=DEV_NATIVE_SCAN_STOP_FOUND;return executed; /* the found path is left to the guest */
            }
        }
        r[15]=next;++executed;*cycles+=tick?tick:1u;
    }
}
