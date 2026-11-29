/* Authored observer-copy checks for default hosted CMake, no translator needed. */
#include "ivalice_native_exmem_stage.h"
#include "ivalice_native_continuation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
static void check(int b){++checks;if(!b){fprintf(stderr,"STATE_COPY_MISMATCH check=%u\n",checks);exit(2);}}
static unsigned callback_fault,callback_count;
/* Scheduler unit fixture, not an instruction implementation or CPU fallback. */
static IvnResult counted_step(IvnWorld* w,unsigned c,void* arg) {
    (void)arg;++callback_count;w->cpu[c].r[15]+=4;
    if(callback_fault!=1)++w->cpu[c].steps;
    return callback_fault==2?IVN_DONE:IVN_OK;
}
static void stop_checks(const IvnWorld* source,const IvnEventJournal* journal) {
    const IvnNativeStep callbacks[2]={counted_step,counted_step};
    for(unsigned fault=0;fault<3;++fault) {
        IvnStateCopy a={0};check(ivn_state_copy(&a,source,journal)==IVN_OK);IvnWorld* w=&a.world;
        w->cpu[0].step_limit=4;w->turn_limit=12;w->time_limit=8;callback_count=0;callback_fault=fault;
        IvaliceNativeCpuContext peer=w->cpu[1];
        check(ivn_run_counted_to_stop(w,callbacks,NULL,0,0x2004)==(fault?IVN_INVALID:IVN_DONE));
        check(callback_count==1 && !memcmp(&peer,w->cpu+1,sizeof(peer)) && w->cpu[0].r[15]==0x2004);
        check(w->now==(fault?7u:8u) && w->turns==(fault?11u:12u));
        check(w->cpu[0].steps==(fault==1?3u:4u));check(ivn_state_guards(&a)==IVN_OK);ivn_state_release(&a);
    }
    for(unsigned fault=0;fault<6;++fault) {
        IvnStateCopy a={0};check(ivn_state_copy(&a,source,journal)==IVN_OK);IvnWorld* w=&a.world;
        w->cpu[0].r[15]=0x2004;callback_count=0;callback_fault=0;
        unsigned cpu=0;uint32_t pc=0x2004;IvnResult expected=IVN_INVALID;
        if(fault==0)cpu=2;
        if(fault==1)pc=0x2005;
        if(fault==2){w->cpu[0].known&=~0x8000u;expected=IVN_UNKNOWN_VALUE;}
        if(fault==3)w->cpu[0].blocked=1;
        if(fault==4){w->ipc.master_enable[0]=1;expected=IVN_UNSUPPORTED;}
        if(fault==5){w->cpu[0].r[15]=pc=0x2002;}
        IvnWorld before=*w;check(ivn_run_counted_to_stop(w,callbacks,NULL,cpu,pc)==expected);
        check(!callback_count && !memcmp(&before,w,sizeof(*w)));ivn_state_release(&a);
    }
    /* Read-only observer must retain the advance path's pending-return checks,
     * without invoking advance to validate or complete a supplied fixture. */
    for(unsigned fault=0;fault<5;++fault) {
        IvnStateCopy a={0};check(ivn_state_copy(&a,source,journal)==IVN_OK);IvnWorld* w=&a.world;
        w->cpu[0].r[15]=0x2004;w->cpu[1].cpsr|=32;w->cpu[1].blocked=1;
        w->cpu[1].deadline=9;w->cpu[1].continuation=0x2002;
        w->port_delay=(IvnPortDelaySite){1,1,0x2000,1,31,0xdf03,1024};
        w->port_pending.active=1;w->port_pending.depth=1;w->port_pending.sp=0x2030;
        w->port_pending.lr=0x2004;w->port_pending.control=w->cpu[1].cpsr&255;
        w->port_pending.frames[0]=w->cpu[1].frames[0];
        IvnResult expected=IVN_RETURN;
        if(!fault)expected=IVN_DONE;
        if(fault==1)w->port_pending.frames[0].tag^=4;
        if(fault==2)++w->port_pending.depth;
        if(fault==3)w->cpu[1].known&=~0x2000u;
        if(fault==4){w->cpu[1].deadline=w->now;expected=IVN_UNSUPPORTED;}
        IvnWorld before=*w;callback_count=0;
        check(ivn_run_counted_to_stop(w,callbacks,NULL,0,0x2004)==expected);
        check(!callback_count && !memcmp(&before,w,sizeof(*w)));ivn_state_release(&a);
    }
}
/* Counted-callback protocol tests, not ARM instruction implementation. Hosted
 * default checks need no translator. Real authored ARM coverage is separate. */
static void continuation_checks(const IvnWorld* source,const IvnEventJournal* history) {
    for(unsigned fault=0;fault<3;++fault) {
        IvnStateCopy a={0},expected={0};check(ivn_state_copy(&a,source,history)==IVN_OK);
        IvnWorld* w=&a.world;IvnEvent events[512]={0};
        memcpy(events,history->events,history->count*sizeof(IvnEvent));
        IvnEventJournal journal={events,512,history->count};
        check(ivn_journal_drain(&journal,w)==IVN_OK);
        w->event_limit=IVN_MAX_EVENTS;w->cpu[0].cpsr=(w->cpu[0].cpsr&IVN_FLAGS)|0xdf;
        for(unsigned i=0;i<8;++i) {a.regions[0].state[i]=IVN_KNOWN;a.regions[0].bytes[i]=(uint8_t)(0xe1a00000u>>((i%4)*8));}
        memset(a.regions[0].state+16,IVN_KNOWN,4);
        w->port_delay=(IvnPortDelaySite){1,1,0x2000,1,31,0xdf03,1024};
        w->cpu[1].cpsr=(w->cpu[1].cpsr&IVN_FLAGS)|0xff;w->cpu[1].blocked=1;
        w->cpu[1].deadline=w->now+5;w->cpu[1].continuation=0x2002;
        w->port_pending.active=1;w->port_pending.depth=1;w->port_pending.sp=w->cpu[1].r[13];
        w->port_pending.lr=w->cpu[1].r[14];w->port_pending.control=0xff;
        w->port_pending.frames[0]=w->cpu[1].frames[0];
        w->cpu[0].step_limit=w->cpu[0].steps+1;w->time_limit=w->now+1;w->turn_limit=w->turns+1;
        check(ivn_state_copy(&expected,w,&journal)==IVN_OK);
        ++expected.world.cpu[0].steps;expected.world.cpu[0].r[15]+=4;
        ++expected.world.now;++expected.world.turns;
        IvnContinuationStep path={0x2000,0xe1a00000,0,0};
        IvnContinuationSpan spans={0x2010,4,IVN_R,1};
        IvnContinuationPlan plan={1,0x2000,0x2004,0xe1a00000,&path,1,&spans,1,1,0,1,1,0,&expected.world,&expected.journal};
        callback_fault=fault;callback_count=0;
        check(ivn_run_continuation(w,counted_step,NULL,&journal,&plan)==(fault?IVN_INVALID:IVN_DONE));
        check(callback_count==1);check(ivn_state_guards(&a)==IVN_OK && ivn_state_guards(&expected)==IVN_OK);
        ivn_state_release(&a);ivn_state_release(&expected);
    }
    puts("CONTINUATION_CONTRACT_PASS cases=3 authored_callbacks_only=1");
}
/* Typed metadata in malloc-backed authored storage. No ARM interpreter or guest
 * instruction implementation. The callback only tests dispatch/accounting. */
static void metadata_alias_checks(const IvnWorld* source,const IvnEventJournal* history) {
    const char* objects[]={"plan","path","spans"};
    const char* locations[]={"bytes","state","permissions","world-events","journal-events",
        "partial-bytes","partial-state","partial-permissions","partial-journal","adjacent-bytes"};
    unsigned rejected=0,positive=0;
    for(unsigned object=0;object<3;++object)for(unsigned location=0;location<10;++location) {
        IvnStateCopy base={0},before={0},expected={0};check(ivn_state_copy(&base,source,history)==IVN_OK);
        IvnWorld w=base.world;IvnRegion regions[2]={base.regions[0],{0}};IvnMap maps[6];
        memcpy(maps,base.maps,4*sizeof(IvnMap));
        uint8_t* pools[3];
        for(unsigned k=0;k<3;++k){pools[k]=malloc(256+2048+256);check(pools[k]!=NULL);memset(pools[k],k==0?0xa5:k==1?IVN_KNOWN:IVN_R|IVN_W,256+2048+256);}
        regions[1]=(IvnRegion){0x4000,2048,pools[0]+256,pools[1]+256,pools[2]+256};
        maps[4]=(IvnMap){0,0x4000,0x4000,2048,7};maps[5]=(IvnMap){1,0x4000,0x4000,2048,7};
        w.regions=regions;w.region_count=2;w.maps=maps;w.map_count=6;
        size_t journal_bytes=512*sizeof(IvnEvent);uint8_t* journal_pool=calloc(1,256+journal_bytes+256);check(journal_pool!=NULL);
        IvnEvent* events=(IvnEvent*)(journal_pool+256);memcpy(events,history->events,history->count*sizeof(IvnEvent));
        IvnEventJournal journal={events,512,history->count};check(ivn_journal_drain(&journal,&w)==IVN_OK);
        w.event_limit=IVN_MAX_EVENTS;w.cpu[0].cpsr=(w.cpu[0].cpsr&IVN_FLAGS)|0xdf;
        for(unsigned i=0;i<8;++i){regions[0].state[i]=IVN_KNOWN;regions[0].bytes[i]=(uint8_t)(0xe1a00000u>>((i%4)*8));}
        memset(regions[0].state+16,IVN_KNOWN,4);
        w.port_delay=(IvnPortDelaySite){1,1,0x2000,1,31,0xdf03,1024};
        w.cpu[1].cpsr=(w.cpu[1].cpsr&IVN_FLAGS)|0xff;w.cpu[1].blocked=1;
        w.cpu[1].deadline=w.now+5;w.cpu[1].continuation=0x2002;
        w.port_pending.active=1;w.port_pending.depth=1;w.port_pending.sp=w.cpu[1].r[13];w.port_pending.lr=w.cpu[1].r[14];
        w.port_pending.control=0xff;w.port_pending.frames[0]=w.cpu[1].frames[0];
        w.cpu[0].step_limit=w.cpu[0].steps+1;w.time_limit=w.now+1;w.turn_limit=w.turns+1;
        IvnContinuationStep path={0x2000,0xe1a00000,0,0};
        IvnContinuationSpan spans={0x2010,4,IVN_R,1};
        IvnContinuationPlan plan={1,0x2000,0x2004,0xe1a00000,&path,1,&spans,1,1,0,1,1,0,&expected.world,&expected.journal};
        size_t size=object==0?sizeof(plan):object==1?sizeof(path):sizeof(spans);
        uint8_t* destination;
        if(location<3)destination=pools[location]+256+64;
        else if(location==3)destination=(uint8_t*)(w.events+64);
        else if(location==4)destination=(uint8_t*)(events+64);
        else if(location<8)destination=pools[location-5]+256-(size-8);
        else if(location==8)destination=(uint8_t*)events+journal_bytes-8;
        else destination=pools[0]+256+2048;
        const IvnContinuationPlan* input=&plan;
        if(object==0){memcpy(destination,&plan,sizeof(plan));input=(const IvnContinuationPlan*)destination;}
        else if(object==1){memcpy(destination,&path,sizeof(path));plan.path=(const IvnContinuationStep*)destination;}
        else {memcpy(destination,&spans,sizeof(spans));plan.spans=(const IvnContinuationSpan*)destination;}
        check(ivn_state_copy(&before,&w,&journal)==IVN_OK);check(ivn_state_copy(&expected,&w,&journal)==IVN_OK);
        ++expected.world.cpu[0].steps;expected.world.cpu[0].r[15]+=4;++expected.world.now;++expected.world.turns;
        uint8_t raw_world[sizeof(w)],raw_journal[sizeof(journal)],metadata[sizeof(IvnContinuationPlan)];
        uint8_t* raw_events=malloc(journal_bytes);check(raw_events!=NULL);
        memcpy(raw_world,&w,sizeof(w));memcpy(raw_journal,&journal,sizeof(journal));
        memcpy(raw_events,events,journal_bytes);memcpy(metadata,destination,size);
        if(!object && location==9) {
            /* Metadata and descriptor range checks must not dereference overflow
             * addresses or let larger tables reach a traversal/multiplication. */
            for(unsigned bad=0;bad<14;++bad) {
                IvnContinuationPlan malformed=plan;const IvnContinuationPlan* argument=&malformed;
                switch(bad) {
                case 0:malformed.count=65;break;case 1:malformed.span_count=17;break;
                case 2:malformed.max_steps=65;break;case 3:malformed.max_ticks=65;break;
                case 4:malformed.max_turns=65;break;case 5:malformed.max_data=33;break;
                case 6:malformed.max_events=9;break;case 7:malformed.count=SIZE_MAX;break;
                case 8:malformed.span_count=SIZE_MAX;break;
                case 9:malformed.path=(const IvnContinuationStep*)(UINTPTR_MAX-7);break;
                case 10:malformed.spans=(const IvnContinuationSpan*)(UINTPTR_MAX-7);break;
                case 11:argument=(const IvnContinuationPlan*)(UINTPTR_MAX-7);break;
                case 12:malformed.path=NULL;break;case 13:malformed.spans=NULL;break;
                }
                callback_count=callback_fault=0;
                check(ivn_run_continuation(&w,counted_step,NULL,&journal,argument)==IVN_INVALID && !callback_count);
                check(ivn_state_equal(&w,&journal,&before.world,&before.journal)==IVN_OK);
                check(!memcmp(raw_world,&w,sizeof(w)) && !memcmp(raw_journal,&journal,sizeof(journal)) && !memcmp(raw_events,events,journal_bytes));
            }
            const void* protected[]={&w,&journal,regions,maps,events,regions[1].bytes,regions[1].state,regions[1].permissions};
            const size_t extents[]={sizeof(w),sizeof(journal),sizeof(regions),sizeof(maps),journal_bytes,2048,2048,2048};
            for(unsigned i=0;i<8;++i)check(ivn_state_storage_separate(protected[i],extents[i],&w,&journal)==IVN_INVALID);
            check(ivn_state_storage_separate(destination,size,&w,&journal)==IVN_OK);
            check(ivn_state_storage_separate(NULL,1,&w,&journal)==IVN_INVALID);
            check(ivn_state_storage_separate(destination,0,&w,&journal)==IVN_INVALID);
            check(ivn_state_storage_separate((const void*)(UINTPTR_MAX-7),16,&w,&journal)==IVN_INVALID);
            check(ivn_state_equal(&w,&journal,&before.world,&before.journal)==IVN_OK);
            check(!memcmp(raw_world,&w,sizeof(w)) && !memcmp(raw_journal,&journal,sizeof(journal)) && !memcmp(raw_events,events,journal_bytes));
        }
        callback_count=callback_fault=0;
        IvnResult result=ivn_run_continuation(&w,counted_step,NULL,&journal,input);
        if(location==9) {
            check(result==IVN_DONE && callback_count==1);
            check(ivn_state_equal(&w,&journal,&expected.world,&expected.journal)==IVN_OK);++positive;
        } else {
            if(result!=IVN_INVALID || callback_count)fprintf(stderr,"CONTINUATION_METADATA_MISMATCH object=%s storage=%s result=%s dispatches=%u\n",
                objects[object],locations[location],ivn_result_name(result),callback_count);
            check(result==IVN_INVALID && callback_count==0);
            check(ivn_state_equal(&w,&journal,&before.world,&before.journal)==IVN_OK);
            check(!memcmp(raw_world,&w,sizeof(w)) && !memcmp(raw_journal,&journal,sizeof(journal)) && !memcmp(raw_events,events,journal_bytes));
            ++rejected;
        }
        check(!memcmp(metadata,destination,size));
        check(ivn_state_guards(&base)==IVN_OK && ivn_state_guards(&before)==IVN_OK && ivn_state_guards(&expected)==IVN_OK);
        free(raw_events);free(journal_pool);for(unsigned k=0;k<3;++k)free(pools[k]);
        ivn_state_release(&base);ivn_state_release(&before);ivn_state_release(&expected);
    }
    check(rejected==27 && positive==3);
    printf("CONTINUATION_METADATA_PASS rejections=%u adjacent_positives=%u bounds_controls=14 protected_ranges=8 original_execution=0\n",rejected,positive);
}
int main(void) {
    IvnWorld w={0};uint8_t bytes[64],state[64],perms[64];
    memset(bytes,0x91,sizeof(bytes));memset(state,IVN_UNKNOWN,sizeof(state));memset(perms,IVN_R|IVN_W,sizeof(perms));
    state[4]=IVN_OPAQUE;state[8]=IVN_SCRATCH;state[12]=IVN_KNOWN;
    IvnRegion region={0x1000,64,bytes,state,perms};IvnMap maps[4];
    w.regions=&region;w.region_count=1;w.maps=maps;w.map_count=4;
    w.external_quiescent=1;w.event_limit=8;w.time_limit=w.turn_limit=1000;w.now=7;
    w.quantum[0]=w.quantum[1]=1;w.ipc.known=IVALICE_IPC_KNOWN_ALL;w.ipc.event_limit=64;
    for(unsigned c=0;c<2;++c) {
        maps[c*2]=(IvnMap){c,0x2000,0x1000,64,7};maps[c*2+1]=(IvnMap){c,0x3000,0x1000,64,7};
        IvaliceNativeCpuContext* p=w.cpu+c;p->id=c;p->cpsr=31|IVN_C;p->flags_known=0;p->known=0xe000;
        p->r[13]=0x2030;p->r[14]=0x2004;p->r[15]=0x2000;p->r[0]=0xbad00000+c;
        p->frame_limit=4;p->depth=1;p->frames[0]=(IvnFrame){c,0x2004,31,0x2030};
        p->steps=3;p->step_limit=100;p->memory_ops=5;p->memory_limit=100;p->delay_used=7;p->delay_limit=100;
        for(unsigned b=0;b<3;++b)p->banks[b]=(IvnBank){0x2030,0x87654321,1,0x12345678,0,0x2000,0x2040};
    }
    check(ivn_prepare(&w)==IVN_OK);w.turns=11;
    IvnEvent storage[16]={{IVN_IO_READ,0,0x2000,0x04000180,17,6}};IvnEventJournal journal={storage,16,1};
    w.events[0]=(IvnEvent){IVN_IO_READ,1,0x2000,0x04000180,19,7};w.event_count=1;
    IvnWorld preserved=w;uint8_t original[3][64];memcpy(original[0],bytes,64);memcpy(original[1],state,64);memcpy(original[2],perms,64);
    IvnStateCopy a={0},b={0};check(ivn_state_copy(&a,&w,&journal)==IVN_OK);
    check(ivn_state_copy(&b,&w,&journal)==IVN_OK);check(ivn_state_equal(&a.world,&a.journal,&w,&journal)==IVN_OK);
    check(a.maps!=maps && a.regions!=&region && a.regions[0].bytes!=bytes && a.events!=storage);
    check(a.world.target_count==0); /* Valid empty target table, no calloc(0) reliance. */
    /* Guest aliases remain physically shared within a copy. Distinct copies do
     * not share bytes, unavailable bits/masks, permissions, CPU or observer data. */
    check(ivn_write_memory(&a.world,0,0x3020,4,0x12345678)==IVN_OK);
    uint32_t value=0;check(ivn_read_memory(&a.world,1,0x2020,4,0,&value)==IVN_OK && value==0x12345678);
    check(bytes[32]==0x91 && state[32]==IVN_UNKNOWN && b.regions[0].state[32]==IVN_UNKNOWN);
    a.regions[0].permissions[20]=IVN_R|IVN_X;a.world.cpu[0].r[0]^=1;a.events[0].b^=1;
    check(ivn_state_equal(&b.world,&b.journal,&w,&journal)==IVN_OK);
    check(ivn_state_equal(&a.world,&a.journal,&w,&journal)==IVN_INVALID);
    check(ivn_journal_drain(&a.journal,&a.world)==IVN_OK && a.journal.count==2 && journal.count==1 && w.event_count==1);
    check(ivn_state_guards(&a)==IVN_OK && ivn_state_guards(&b)==IVN_OK);
    for(unsigned k=0;k<3;++k) {
        a.allocations[k][0]^=1;check(ivn_state_guards(&a)==IVN_MEMORY);a.allocations[k][0]^=1;
        a.allocations[k][16+64]^=1;check(ivn_state_guards(&a)==IVN_MEMORY);a.allocations[k][16+64]^=1;
    }
    ++a.regions[0].size;check(ivn_state_guards(&a)==IVN_INVALID);--a.regions[0].size;
    ++a.world.map_count;check(ivn_state_guards(&a)==IVN_INVALID);--a.world.map_count;
    ++a.world.target_count;check(ivn_state_guards(&a)==IVN_INVALID);--a.world.target_count;
    ++a.journal.capacity;check(ivn_state_guards(&a)==IVN_INVALID);--a.journal.capacity;
    check(ivn_state_copy(&a,&w,&journal)==IVN_INVALID);
    check(ivn_state_copy((IvnStateCopy*)bytes,&w,&journal)==IVN_INVALID);
    IvnStateCopy refused={0};region.state=bytes;
    check(ivn_state_copy(&refused,&w,&journal)==IVN_INVALID);region.state=state;
    storage[0].time=8;check(ivn_state_copy(&refused,&w,&journal)==IVN_INVALID);storage[0].time=6;
    check(!memcmp(&preserved,&w,sizeof(w)) && journal.count==1 && storage[0].b==17);
    check(!memcmp(bytes,original[0],64) && !memcmp(state,original[1],64) && !memcmp(perms,original[2],64));
    stop_checks(&w,&journal);
    continuation_checks(&w,&journal);
    metadata_alias_checks(&w,&journal);
    ivn_state_release(&a);ivn_state_release(&b);
    puts("STATE_COPY_PASS authored_only=1 original_execution=0");return 0;
}
