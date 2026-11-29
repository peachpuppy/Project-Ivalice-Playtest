/* Independently written local arithmetic reference before the external oracle
 * handoff. Fixed two-operation algebra, no instruction decoder/evaluator. */
#ifndef IVALICE_CALLER_DECISION_REFERENCE_H
#define IVALICE_CALLER_DECISION_REFERENCE_H
#include <stdint.h>
#include <string.h>
typedef struct CallerReference {
    uint32_t r[16],known,cpsr,flags_known,depth,quantum,remaining,path;
    uint64_t steps,memory,cycles,compiled,now,turns,history;
} CallerReference;
typedef struct CallerReferenceEffects {unsigned taken,reads,events,cycles;} CallerReferenceEffects;
static CallerReferenceEffects caller_reference(CallerReference *after,const CallerReference *before,
    const unsigned saved[5],const uint32_t words[6],unsigned opaque,
    uint32_t compare_pc,uint32_t return_pc,uint32_t fallthrough,uint32_t returned)
{
    memcpy(after,before,sizeof(*after));
    uint32_t value=before->r[0];
    unsigned zero=value==0,negative=(value>>31)!=0;
    CallerReferenceEffects effects={zero || negative,0,0,2};
    after->cpsr=(before->cpsr&UINT32_C(0x0fffffff))|
        (negative?UINT32_C(0x80000000):0)|(zero?UINT32_C(0x40000000):0)|UINT32_C(0x20000000);
    after->flags_known=UINT32_C(0xf0000000);
    if(effects.taken){effects.reads=6;effects.events=1;effects.cycles=8;
        for(unsigned i=0;i<5;++i){unsigned reg=saved[i];
            after->r[reg]=(opaque&(1u<<i))?0:words[i];
            if(opaque&(1u<<i))after->known&=~(1u<<reg);else after->known|=1u<<reg;
        }
        after->r[13]+=24;--after->depth;after->r[15]=returned;
    }else after->r[15]=fallthrough;
    after->known|=UINT32_C(0x8000);
    after->steps+=2;after->memory+=effects.reads;after->cycles+=effects.cycles;
    after->compiled+=2;after->now+=2;after->turns+=2;after->history+=effects.events;
    unsigned remaining=before->remaining;
    for(unsigned slot=0;slot<2;++slot){if(!remaining)remaining=before->quantum;--remaining;}
    after->remaining=remaining;
    after->path=((before->path^compare_pc)*UINT32_C(16777619)^return_pc)*UINT32_C(16777619);
    return effects;
}
#endif
