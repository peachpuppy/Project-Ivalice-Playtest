/* Authored C protocol checks; expected values precede the implementation.
 * These are not translated ARM, BIOS tests or original-game execution. */
#include "ivalice_native_context.h"
#include "ivalice_native_schedule.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do { ++checks;if(!(x)){fprintf(stderr,"NATIVE_CONTEXT_FAIL line %d\n",__LINE__);return 1;} } while(0)
#define OK(x) CHECK((x)==IVN_OK)
typedef struct Fixture {
    IvnWorld w;uint8_t bytes[2048],state[2048],permissions[2048];
    IvnRegion region;IvnMap maps[4];IvnTarget targets[8];
} Fixture;
static void setup(Fixture* f) {
    memset(f,0,sizeof(*f));memset(f->bytes,0xa5,sizeof(f->bytes));
    memset(f->state,IVN_KNOWN,sizeof(f->state));memset(f->permissions,IVN_R|IVN_W,sizeof(f->permissions));
    memset(f->permissions,IVN_R|IVN_X,256);
    f->bytes[0x40]=3;f->bytes[0x41]=0xdf;f->bytes[0x42]=0x70;f->bytes[0x43]=0x47;
    f->bytes[0xa0]=3;f->bytes[0xa1]=0;f->bytes[0xa2]=0;f->bytes[0xa3]=0xef;
    f->region=(IvnRegion){0x1000,2048,f->bytes,f->state,f->permissions};
    f->maps[0]=(IvnMap){0,0x1000,0x1000,2048,IVN_R|IVN_W|IVN_X};
    f->maps[1]=(IvnMap){1,0x1000,0x1000,2048,IVN_R|IVN_W|IVN_X};
    f->maps[2]=(IvnMap){1,0x2000,0x1100,128,IVN_R|IVN_W};
    f->maps[3]=(IvnMap){0,0x3000,0x1400,128,IVN_R|IVN_W};
    f->targets[0]=(IvnTarget){1,0x1020,0,31};f->targets[1]=(IvnTarget){1,0x1040,1,31};
    f->targets[2]=(IvnTarget){1,0x1004,0,31};f->targets[3]=(IvnTarget){1,0x1064,1,31};
    f->targets[4]=(IvnTarget){1,0x1050,1,31};f->targets[5]=(IvnTarget){0,0x1004,0,31};
    f->targets[6]=(IvnTarget){1,0x1060,0,31};f->targets[7]=(IvnTarget){1,0x1024,0,31};
    f->w.regions=&f->region;f->w.region_count=1;f->w.maps=f->maps;f->w.map_count=4;f->w.external_quiescent=1;
    f->w.targets=f->targets;f->w.target_count=8;f->w.event_limit=128;
    f->w.time_limit=100;f->w.turn_limit=100;f->w.quantum[0]=f->w.quantum[1]=1;
    f->w.delay=(IvnDelaySite){1,1,0x1040,1,31,0xdf03,0x14c0,0x40,0x1400,0x60};
    f->w.ipc.known=IVALICE_IPC_KNOWN_ALL;f->w.ipc.event_limit=100;
    f->w.ipc.count[0]=2;f->w.ipc.count[1]=1;f->w.ipc.queue[0][0]=17;f->w.ipc.queue[0][1]=19;
    f->w.ipc.queue[1][0]=23;f->w.ipc.control[0]=f->w.ipc.control[1]=0x8000;
    f->w.ipc.sync[0]=0x300;f->w.ipc.sync[1]=0x700;
    f->w.ipc.interrupt_flags[0]=0x100;f->w.ipc.interrupt_flags[1]=0x200;
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext* p=&f->w.cpu[c];p->id=c;p->known=0xffff;p->cpsr=0xdf;p->flags_known=IVN_FLAGS;
        for(unsigned r=0;r<16;++r)p->r[r]=(c+1)*0x100+r;
        uint32_t lo=c?0x1400:0x1200;
        p->banks[0]=(IvnBank){lo+0x60,0x1004,3,0,0,lo,lo+0x80};
        p->banks[1]=(IvnBank){lo+0xc0,0x1100+c,3,0x1234+c,1,lo+0x80,lo+0xc0};
        p->banks[2]=(IvnBank){lo+0x100,0x2200+c,3,0x5678+c,1,lo+0xc0,lo+0x100};
        p->r[13]=lo+0x60;p->r[14]=0x1004;p->r[15]=0x1000;
        p->frame_limit=4;p->step_limit=40;p->memory_limit=40;p->delay_limit=20;
    }
    if(ivn_prepare(&f->w)!=IVN_OK) { fprintf(stderr,"authored preparation failed\n");abort(); }
}
#define REJECT(expr,code) do { Fixture saved=f;CHECK((expr)==(code));CHECK(!memcmp(&f,&saved,sizeof(f))); } while(0)
static int entry_cases(void) {
    Fixture f;uint32_t value;setup(&f);OK(ivn_validate(&f.w));
    REJECT(ivn_read_memory(&f.w,0,0x3000,4,0,&value),IVN_UNKNOWN_VALUE); /* Alias: excluded before first execution. */
    OK(ivn_write_memory(&f.w,1,0x2000,4,0x12345678));value=0;OK(ivn_read_memory(&f.w,0,0x1100,4,0,&value));CHECK(value==0x12345678);
    f.state[0x104]=IVN_UNKNOWN;value=0xdeadbeef;REJECT(ivn_read_memory(&f.w,0,0x1104,4,0,&value),IVN_UNKNOWN_VALUE);CHECK(value==0xdeadbeef);
    f.state[0x108]=IVN_OPAQUE;REJECT(ivn_read_memory(&f.w,1,0x2008,4,0,&value),IVN_UNKNOWN_VALUE);
    REJECT(ivn_write_memory(&f.w,1,0x1040,2,0),IVN_MEMORY);
    REJECT(ivn_read_memory(&f.w,0,0x1100,4,1,&value),IVN_MEMORY);
    REJECT(ivn_read_memory(&f.w,0,0x4000,4,0,&value),IVN_MEMORY);
    REJECT(ivn_write_memory(&f.w,1,0x1101,4,0),IVN_MEMORY);
    f.permissions[0x113]=0;REJECT(ivn_write_memory(&f.w,0,0x1110,4,99),IVN_MEMORY);
    setup(&f);IvaliceNativeCpuContext peer=f.w.cpu[0];
    OK(ivn_mode_switch(&f.w,1,0xd2));CHECK(f.w.cpu[1].r[13]==0x14c0);
    OK(ivn_write_reg(&f.w,1,14,0x456));OK(ivn_mode_switch(&f.w,1,0xdf));CHECK(f.w.cpu[1].r[13]==0x1460 && f.w.cpu[1].r[14]==0x1004);
    OK(ivn_mode_switch(&f.w,1,0xd2));CHECK(f.w.cpu[1].r[14]==0x456);CHECK(!memcmp(&peer,&f.w.cpu[0],sizeof(peer)));
    REJECT(ivn_mode_switch(&f.w,1,0xd1),IVN_UNSUPPORTED);
    OK(ivn_mode_switch(&f.w,1,0xdf));f.w.cpu[1].banks[1].known=0;
    OK(ivn_mode_switch(&f.w,1,0xd2));value=99;REJECT(ivn_read_reg(&f.w,1,13,&value),IVN_UNKNOWN_VALUE);CHECK(value==99);
    setup(&f);REJECT(ivn_call(&f.w,1,0x1041,0x1004),IVN_UNSUPPORTED); /* No ARM7 BLX shortcut. */
    OK(ivn_call(&f.w,1,0x1020,0x1004));CHECK(f.w.cpu[1].depth==1);
    OK(ivn_tail(&f.w,1,0x1051));CHECK((f.w.cpu[1].cpsr&0x20) && f.w.cpu[1].depth==1);
    f.w.cpu[1].frames[0].cpu=0;REJECT(ivn_bx_return(&f.w,1),IVN_RETURN);f.w.cpu[1].frames[0].cpu=1;
    f.w.cpu[1].r[14]=0x1008;REJECT(ivn_bx_return(&f.w,1),IVN_RETURN);f.w.cpu[1].r[14]=0x1004;
    OK(ivn_bx_return(&f.w,1));CHECK(!f.w.cpu[1].depth && f.w.cpu[1].r[15]==0x1004 && !(f.w.cpu[1].cpsr&0x20));
    REJECT(ivn_bx_return(&f.w,1),IVN_RETURN);
    setup(&f);OK(ivn_call(&f.w,1,0x1020,0x1004));OK(ivn_write_reg(&f.w,1,13,0x145c));
    OK(ivn_write_memory(&f.w,1,0x145c,4,0x1004));OK(ivn_call(&f.w,1,0x1060,0x1024));CHECK(f.w.cpu[1].depth==2);
    OK(ivn_write_reg(&f.w,1,14,0x1004));REJECT(ivn_bx_return(&f.w,1),IVN_RETURN);
    OK(ivn_write_reg(&f.w,1,14,0x1024));OK(ivn_bx_return(&f.w,1));CHECK(f.w.cpu[1].depth==1 && f.w.cpu[1].r[15]==0x1024);
    OK(ivn_read_memory(&f.w,1,0x145c,4,0,&value));OK(ivn_write_reg(&f.w,1,14,value));OK(ivn_write_reg(&f.w,1,13,0x1460));
    OK(ivn_bx_return(&f.w,1));CHECK(f.w.cpu[1].depth==0 && f.w.cpu[1].r[15]==0x1004);
    setup(&f);f.w.cpu[1].cpsr|=0x20;f.w.cpu[1].r[15]=0x1060;
    OK(ivn_call(&f.w,1,0x1051,0x1064));CHECK(f.w.cpu[1].r[14]==0x1065);OK(ivn_bx_return(&f.w,1));CHECK(f.w.cpu[1].r[15]==0x1064 && (f.w.cpu[1].cpsr&0x20));
    setup(&f);value=0xbeef0500;OK(ivn_ipc_access(&f.w,1,0x04000180,2,1,&value));
    value=0;OK(ivn_ipc_access(&f.w,0,0x04000180,2,0,&value));CHECK(value==0x305);
    CHECK(f.w.ipc.count[0]==2 && f.w.ipc.count[1]==1 && f.w.ipc.interrupt_flags[0]==0x100);
    value=1;REJECT(ivn_ipc_access(&f.w,1,0x04000208,4,1,&value),IVN_UNSUPPORTED);
    f.w.cpu[0].memory_ops=f.w.cpu[0].memory_limit;REJECT(ivn_read_memory(&f.w,0,0x1100,4,0,&value),IVN_LIMIT);
    /* Copied bytes stay writable data until exact initialized-word admission.
     * The physical permission change also rejects writes through an alias. */
    setup(&f);OK(ivn_write_memory(&f.w,1,0x1100,4,0xe3a00001));
    REJECT(ivn_admit_arm_word(&f.w,1,0x1100,0xe3a00002),IVN_MEMORY);
    REJECT(ivn_admit_arm_word(&f.w,1,0x2000,0xe3a00001),IVN_MEMORY);
    f.state[0x103]=IVN_UNKNOWN;REJECT(ivn_admit_arm_word(&f.w,1,0x1100,0xe3a00001),IVN_UNKNOWN_VALUE);f.state[0x103]=IVN_KNOWN;
    OK(ivn_admit_arm_word(&f.w,1,0x1100,0xe3a00001));OK(ivn_read_memory(&f.w,0,0x1100,4,1,&value));CHECK(value==0xe3a00001);
    REJECT(ivn_write_memory(&f.w,1,0x2000,4,0),IVN_MEMORY);CHECK(f.permissions[0x104]==(IVN_R|IVN_W));
    /* Unavailable values may be saved/restored symbolically in declared stack
     * storage; they cannot turn into an available data/control value. */
    setup(&f);OK(ivn_stack_save_unknown(&f.w,1,0x1450));
    REJECT(ivn_read_memory(&f.w,0,0x3050,4,0,&value),IVN_UNKNOWN_VALUE);
    REJECT(ivn_stack_save_unknown(&f.w,1,0x1100),IVN_MEMORY);
    REJECT(ivn_stack_restore_unknown(&f.w,1,0x1450,15),IVN_UNSUPPORTED);
    f.state[0x451]=IVN_KNOWN;REJECT(ivn_stack_restore_unknown(&f.w,1,0x1450,4),IVN_UNKNOWN_VALUE);f.state[0x451]=IVN_OPAQUE;
    OK(ivn_stack_restore_unknown(&f.w,1,0x1450,4));REJECT(ivn_read_reg(&f.w,1,4,&value),IVN_UNKNOWN_VALUE);
    OK(ivn_write_memory(&f.w,1,0x1450,4,7));OK(ivn_read_memory(&f.w,0,0x3050,4,0,&value));CHECK(value==7);
    setup(&f);OK(ivn_call(&f.w,1,0x1020,0x1004));f.w.cpu[1].known&=~0x4000u;
    REJECT(ivn_bx_return(&f.w,1),IVN_UNKNOWN_VALUE);REJECT(ivn_return_to(&f.w,1,0x1008),IVN_RETURN);
    OK(ivn_return_to(&f.w,1,0x1004));CHECK(!f.w.cpu[1].depth);REJECT(ivn_return_to(&f.w,1,0x1004),IVN_RETURN);
    return 0;
}
static int enter_wrapper(Fixture* f) {
    OK(ivn_call(&f->w,1,0x1020,0x1004));OK(ivn_tail(&f->w,1,0x1041));OK(ivn_write_reg(&f->w,1,0,3));return 0;
}
static int delay_cases(void) {
    Fixture f;uint32_t value;setup(&f);CHECK(!enter_wrapper(&f));
    IvaliceIpcState original=f.w.ipc;uint32_t preserved[16];memcpy(preserved,f.w.cpu[1].r,sizeof(preserved));
    REJECT(ivn_bx_return(&f.w,1),IVN_RETURN);
    OK(ivn_delay_begin(&f.w,1,3));CHECK(f.w.cpu[1].blocked && f.w.cpu[1].depth==1);
    REJECT(ivn_write_reg(&f.w,1,4,12),IVN_BLOCKED);REJECT(ivn_read_reg(&f.w,1,4,&value),IVN_BLOCKED);
    REJECT(ivn_delay_begin(&f.w,1,3),IVN_BLOCKED);
    OK(ivn_write_reg(&f.w,0,4,0x987));OK(ivn_advance(&f.w,2));CHECK(f.w.cpu[1].blocked);
    OK(ivn_advance(&f.w,3));CHECK(!f.w.cpu[1].blocked && f.w.cpu[1].r[15]==0x1042 && f.w.cpu[1].depth==1);
    CHECK(!memcmp(&original,&f.w.ipc,sizeof(original)));CHECK(f.w.cpu[0].r[4]==0x987);
    for(unsigned r=4;r<=11;++r)CHECK(f.w.cpu[1].r[r]==preserved[r]);
    CHECK(f.w.cpu[1].r[13]==preserved[13] && f.w.cpu[1].r[14]==preserved[14]);
    CHECK(f.w.cpu[1].known==(0xffffu&~0x100fu) && f.w.cpu[1].flags_known==0);
    CHECK(f.w.cpu[1].banks[2].known==1 && !f.w.cpu[1].banks[2].spsr_known);
    CHECK(f.state[0x400]==IVN_SCRATCH && f.state[0x45f]==IVN_SCRATCH && f.state[0x460]==IVN_KNOWN);
    value=0x777;REJECT(ivn_read_reg(&f.w,1,1,&value),IVN_UNKNOWN_VALUE);CHECK(value==0x777);
    REJECT(ivn_read_flags(&f.w,1,IVN_C,&value),IVN_UNKNOWN_VALUE);
    OK(ivn_write_flags(&f.w,1,IVN_N|IVN_Z,IVN_Z));REJECT(ivn_read_flags(&f.w,1,IVN_C,&value),IVN_UNKNOWN_VALUE);
    OK(ivn_write_flags(&f.w,1,IVN_C,IVN_C));OK(ivn_read_flags(&f.w,1,IVN_C,&value));CHECK(value==IVN_C);
    REJECT(ivn_read_memory(&f.w,1,0x1400,4,0,&value),IVN_UNKNOWN_VALUE);
    OK(ivn_bx_return(&f.w,1));CHECK(f.w.cpu[1].depth==0 && f.w.cpu[1].r[15]==0x1004);
    CHECK(f.w.events[2].kind==IVN_DELAY_BEGIN && f.w.events[2].time==0);
    CHECK(f.w.events[3].kind==IVN_DELAY_END && f.w.events[3].time==3);
    for(unsigned n=0;n<12;++n) {
        setup(&f);CHECK(!enter_wrapper(&f));
        if(n==0)f.w.cpu[1].r[0]=0;
        if(n==1)f.w.cpu[1].r[0]=0x80000000;
        if(n==2)f.w.cpu[1].known&=~1u;
        if(n==3)f.w.cpu[1].delay_limit=2;
        if(n==4)f.w.delay.enabled=0;
        if(n==5)f.w.delay.pc+=2;
        if(n==6)f.bytes[0x40]=4;
        if(n==7)f.w.delay.system_size=4;
        if(n==8)f.w.delay.supervisor_low=0x1040;
        if(n==9)f.w.event_limit=f.w.event_count;
        if(n==10)f.w.time_limit=2;
        if(n==11) { OK(ivn_mode_switch(&f.w,1,0xf3));f.w.delay.mode=19; }
        Fixture before=f;IvnResult r=ivn_delay_begin(&f.w,1,3);CHECK(r!=IVN_OK);CHECK(!memcmp(&f,&before,sizeof(f)));
    }
    setup(&f);CHECK(!enter_wrapper(&f));OK(ivn_mode_switch(&f.w,1,0xf3));REJECT(ivn_delay_begin(&f.w,1,3),IVN_UNSUPPORTED);
    setup(&f);CHECK(!enter_wrapper(&f));f.w.cpu[1].frames[0].mode=19;REJECT(ivn_delay_begin(&f.w,1,3),IVN_RETURN);
    setup(&f);CHECK(!enter_wrapper(&f));OK(ivn_delay_begin(&f.w,1,3));f.w.event_limit=f.w.event_count;REJECT(ivn_advance(&f.w,3),IVN_LIMIT);
    setup(&f);CHECK(!enter_wrapper(&f));f.w.time_limit=UINT64_MAX;f.w.now=UINT64_MAX-1;REJECT(ivn_delay_begin(&f.w,1,3),IVN_LIMIT);
    setup(&f);CHECK(!enter_wrapper(&f));f.w.cpu[0].banks[0].low=0x14c0;f.w.cpu[0].banks[0].high=0x1500;f.w.cpu[0].r[13]=f.w.cpu[0].banks[0].sp=0x14e0;
    REJECT(ivn_delay_begin(&f.w,1,3),IVN_MEMORY);
    setup(&f);CHECK(!enter_wrapper(&f));OK(ivn_write_reg(&f.w,1,0,1));OK(ivn_delay_begin(&f.w,1,3));OK(ivn_advance(&f.w,1));CHECK(!f.w.cpu[1].blocked);
    /* A nested callee may have live stack words below its caller's SP. The
     * service excludes only the currently free portion, never those live words. */
    setup(&f);CHECK(!enter_wrapper(&f));OK(ivn_write_reg(&f.w,1,13,0x1450));OK(ivn_write_memory(&f.w,1,0x1450,4,0xabcdef01));
    OK(ivn_delay_begin(&f.w,1,3));OK(ivn_advance(&f.w,3));OK(ivn_read_memory(&f.w,0,0x3050,4,0,&value));CHECK(value==0xabcdef01);
    REJECT(ivn_bx_return(&f.w,1),IVN_RETURN);OK(ivn_write_reg(&f.w,1,13,0x1460));OK(ivn_bx_return(&f.w,1));
    /* Review counterexample: a live older Supervisor frame remains below a
     * System caller. Its saved word must not become scratch. */
    setup(&f);OK(ivn_mode_switch(&f.w,1,0xd3));f.targets[0].mode=f.targets[2].mode=19;
    OK(ivn_call(&f.w,1,0x1020,0x1004));OK(ivn_write_reg(&f.w,1,13,0x14fc));
    OK(ivn_write_memory(&f.w,1,0x14fc,4,0x12345678));OK(ivn_mode_switch(&f.w,1,0xdf));
    OK(ivn_call(&f.w,1,0x1060,0x1024));OK(ivn_tail(&f.w,1,0x1041));OK(ivn_write_reg(&f.w,1,0,3));
    REJECT(ivn_delay_begin(&f.w,1,3),IVN_MEMORY);CHECK(f.state[0x4fc]==IVN_KNOWN);
    f.w.cpu[1].banks[2].sp=f.w.cpu[1].banks[2].high;REJECT(ivn_delay_begin(&f.w,1,3),IVN_MEMORY);
    f.w.prepared=0;f.w.event_count=0;REJECT(ivn_prepare(&f.w),IVN_MEMORY);
    /* An entry-layout exclusion that includes the copied wrapper cannot be
     * admitted as scratch, even with a valid original-style bank ordering. */
    setup(&f);f.w.prepared=0;f.w.cpu[1].banks[0].low=0x1000;
    f.w.delay.system_low=0x1000;f.w.delay.system_size=0x460;
    REJECT(ivn_prepare(&f.w),IVN_MEMORY);
    return 0;
}
typedef struct OrderedDelay {unsigned phase,baseline_known,late;uint32_t baseline;uint64_t request,completion,signal,ack;} OrderedDelay;
static IvnResult ordered_delay_step(IvnWorld* w,unsigned c,void* arg) {
    OrderedDelay* s=arg;uint32_t value=0;IvnResult r;
    if(c==0) {
        r=ivn_ipc_access(w,0,0x04000180,2,0,&value);if(r!=IVN_OK)return r;
        if(!s->baseline_known) {
            if(s->late && w->ipc.sync[1]!=0x500)return IVN_OK;
            s->baseline=value&15;s->baseline_known=1;return IVN_OK;
        }
        if((value&15)!=s->baseline) {
            value=0x900;r=ivn_ipc_access(w,0,0x04000180,2,1,&value);if(r!=IVN_OK)return r;
            s->ack=w->now;w->cpu[0].halted=1;
        }
        return IVN_OK;
    }
    if(s->phase==0) {r=ivn_delay_begin(w,1,3);if(r==IVN_OK){s->request=w->now;++s->phase;}return r;}
    if(s->phase==1) {
        if(w->cpu[1].r[15]!=w->delay.pc+2 || !w->cpu[1].depth || w->cpu[1].flags_known)return IVN_RETURN;
        if(ivn_read_reg(w,1,0,&value)!=IVN_UNKNOWN_VALUE)return IVN_INVALID;
        s->completion=w->now;r=ivn_bx_return(w,1);if(r==IVN_OK)++s->phase;return r;
    }
    if(s->phase==2) {
        if(w->cpu[1].depth)return IVN_RETURN;
        value=0x500;r=ivn_ipc_access(w,1,0x04000180,2,1,&value);if(r==IVN_OK){s->signal=w->now;++s->phase;}return r;
    }
    r=ivn_ipc_access(w,1,0x04000180,2,0,&value);if(r!=IVN_OK)return r;
    if((value&15)==9)w->cpu[1].halted=1;
    return IVN_OK;
}
static IvnResult counted_ordered_delay_step(IvnWorld* w,unsigned c,void* arg) {
    IvnResult z=ordered_delay_step(w,c,arg);if(z==IVN_OK)++w->cpu[c].steps;return z;
}
static IvnResult missing_count(IvnWorld* w,unsigned c,void* arg) {(void)w;(void)c;(void)arg;return IVN_OK;}
static IvnResult double_count(IvnWorld* w,unsigned c,void* arg) {(void)arg;w->cpu[c].steps+=2;return IVN_OK;}
static IvnResult peer_count(IvnWorld* w,unsigned c,void* arg) {(void)arg;++w->cpu[c].steps;++w->cpu[c^1u].steps;return IVN_OK;}
static int ordered_delay_cases(void) {
    IvnNativeStep steps[2]={ordered_delay_step,ordered_delay_step};const unsigned durations[]={1,4,10};
    IvnNativeStep counted[2]={counted_ordered_delay_step,counted_ordered_delay_step};
    for(unsigned owned=0;owned<2;++owned)for(unsigned d=0;d<3;++d)for(unsigned q=1;q<=4;q*=2)for(unsigned first=0;first<2;++first) {
        Fixture f;OrderedDelay s={0};setup(&f);CHECK(!enter_wrapper(&f));OK(ivn_write_reg(&f.w,1,0,durations[d]));
        uint32_t baseline=0;OK(ivn_ipc_access(&f.w,0,0x04000180,2,0,&baseline));s.baseline=baseline&15;s.baseline_known=1;
        f.w.next_cpu=first;f.w.quantum[0]=f.w.quantum[1]=q;
        f.w.time_limit=f.w.turn_limit=200;f.w.cpu[0].step_limit=f.w.cpu[1].step_limit=100;
        CHECK((owned?ivn_run_counted(&f.w,counted,&s):ivn_run(&f.w,steps,&s))==IVN_DONE);
        CHECK(s.completion>=s.request+durations[d] && s.signal>s.completion && s.ack>s.signal);
        CHECK(f.w.ipc.count[0]==2 && f.w.ipc.count[1]==1 && f.w.ipc.interrupt_flags[0]==0x100 && f.w.ipc.interrupt_flags[1]==0x200);
        CHECK(f.w.ipc.sync[0]==0x900 && f.w.ipc.sync[1]==0x500 && f.w.ipc.control[0]==0x8000 && f.w.ipc.control[1]==0x8000);
        for(unsigned c=0;c<2;++c) {
            CHECK(f.w.ipc.head[c]==0 && f.w.ipc.last_received[c]==0 && !f.w.ipc.interrupt_enable[c] && !f.w.ipc.master_enable[c]);
            for(unsigned i=0;i<16;++i)CHECK(f.w.ipc.queue[c][i]==(c?(i==0?23u:0u):(i==0?17u:i==1?19u:0u)));
        }
        CHECK(f.w.cpu[1].depth==0 && !(f.w.cpu[1].cpsr&32) && !f.w.cpu[1].flags_known);
        unsigned begin=0,end=0,ret=0,signal=0,ack=0;
        for(unsigned i=0;i<f.w.event_count;++i) {
            IvnEvent* e=&f.w.events[i];
            if(e->kind==IVN_DELAY_BEGIN)begin=i;
            if(e->kind==IVN_DELAY_END)end=i;
            if(e->kind==IVN_RETURNED)ret=i;
            if(e->kind==IVN_IO_WRITE && e->cpu==1)signal=i;
            if(e->kind==IVN_IO_WRITE && e->cpu==0)ack=i;
        }
        CHECK(begin<end && end<ret && ret<signal && signal<ack);
        CHECK(f.w.turns==f.w.cpu[0].steps+f.w.cpu[1].steps && f.w.now==f.w.turns);
    }
    Fixture f;OrderedDelay late={0};setup(&f);CHECK(!enter_wrapper(&f));late.late=1;
    f.w.next_cpu=1;f.w.quantum[0]=f.w.quantum[1]=4;f.w.cpu[0].step_limit=16;
    CHECK(ivn_run(&f.w,steps,&late)==IVN_LIMIT);CHECK(late.baseline_known && late.baseline==5 && !late.ack && f.w.ipc.sync[0]==0x300);
    IvnNativeStep invalids[]={missing_count,double_count,peer_count};
    for(unsigned i=0;i<3;++i) {setup(&f);IvnNativeStep invalid[2]={invalids[i],invalids[i]};CHECK(ivn_run_counted(&f.w,invalid,NULL)==IVN_INVALID);}
    setup(&f);f.w.prepared=0;CHECK(ivn_run_counted(&f.w,counted,&late)==IVN_INVALID);
    return 0;
}
typedef struct Schedule { unsigned visits[2];uint64_t peer_time; } Schedule;
static IvnResult step(IvnWorld* w,unsigned cpu,void* arg) {
    Schedule* s=arg;IvnResult r;uint32_t value=0;
    if(cpu==1 && !s->visits[1])r=ivn_delay_begin(w,1,3);
    else if(cpu==0) { value=0x500;r=ivn_ipc_access(w,0,0x04000180,2,1,&value);s->peer_time=w->now;w->cpu[0].halted=1; }
    else { r=ivn_bx_return(w,1);w->cpu[1].halted=1; }
    ++s->visits[cpu];return r;
}
static IvnResult runaway(IvnWorld* w,unsigned c,void* a) {(void)w;(void)c;(void)a;return IVN_OK;}
static IvnResult polling(IvnWorld* w,unsigned c,void* a) {
    if(c==1)return step(w,c,a);
    uint32_t value=0;IvnResult r=ivn_ipc_access(w,0,0x04000180,2,0,&value);
    if(w->cpu[1].halted)w->cpu[0].halted=1;
    return r;
}
static int scheduler_cases(void) {
    for(unsigned q=1;q<=2;++q)for(unsigned first=0;first<2;++first) {
        Fixture f;Schedule s={{0,0},0};setup(&f);CHECK(!enter_wrapper(&f));
        f.w.next_cpu=first;f.w.quantum[0]=f.w.quantum[1]=q;IvnNativeStep steps[2]={step,step};
        OK(ivn_validate(&f.w));CHECK(ivn_run(&f.w,steps,&s)==IVN_DONE);
        CHECK(s.visits[0]==1 && s.visits[1]==2 && f.w.cpu[0].steps==1 && f.w.cpu[1].steps==2);
        CHECK(f.w.ipc.sync[0]==0x500 && f.w.ipc.sync[1]==0x700 && f.w.cpu[1].depth==0);
        CHECK(f.w.ipc.count[0]==2 && f.w.ipc.count[1]==1);
        if(first==1)CHECK(s.peer_time==1);
    }
    Fixture f;setup(&f);f.w.cpu[0].blocked=f.w.cpu[1].blocked=1;
    IvnNativeStep steps[2]={runaway,runaway};CHECK(ivn_run(&f.w,steps,NULL)==IVN_BLOCKED);
    setup(&f);f.w.cpu[0].step_limit=2;f.w.cpu[1].halted=1;CHECK(ivn_run(&f.w,steps,NULL)==IVN_LIMIT);CHECK(f.w.cpu[0].steps==2);
    setup(&f);CHECK(!enter_wrapper(&f));f.w.next_cpu=1;Schedule s={{0,0},0};IvnNativeStep poll[2]={polling,polling};
    CHECK(ivn_run(&f.w,poll,&s)==IVN_DONE);CHECK(f.w.now>=4 && f.w.cpu[0].steps>=2);
    CHECK(f.w.ipc.sync[0]==0x300 && f.w.ipc.sync[1]==0x700); /* Polling/time never writes a peer event. */
    return 0;
}
int main(int argc,char** argv) {
    int delay=argc>1 && !strcmp(argv[1],"--delay");
    int order=argc>1 && !strcmp(argv[1],"--order");
    if((order?ordered_delay_cases():delay?delay_cases():entry_cases()) || scheduler_cases())return 1;
    printf("NATIVE_CONTEXT_PASS %s %u assertions\n",order?"order":delay?"delay":"entry",checks);return 0;
}
