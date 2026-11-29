/* Authored machine instructions only. Expected results are elementary arithmetic,
 * not an interpreter or generated expected answers. */
#include "ivalice_native_arm_bridge.h"
#include "ivalice_native_journal.h"
#include "runtime_arm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BASE 0x02010000u
void authored_cpu0_authored_cpu0_arm(void);void authored_cpu1_authored_cpu1_arm(void);
unsigned authored_cpu0_static(void);unsigned authored_cpu1_static(void);
static IvnWorld world;static IvnArmBridge bridge;
static uint8_t bytes[2048],state[2048],permissions[2048];
static IvnRegion region;static IvnMap maps[4];static IvnTarget targets[128];
static IvnArmEdge edges[128];static unsigned edge_count;
static IvnArmSite sites[2][64];
extern const NdsDispatchEntry g_dispatch_authored_cpu0[],g_dispatch_authored_cpu1[];
extern const unsigned g_dispatch_authored_cpu0_len,g_dispatch_authored_cpu1_len;
static const struct {uint32_t offset,word,reads,writes,flags,kind,registers,owner;} records[]={
#include "authored_arm_metadata.inc"
};
static int exmem_rejection;static IvnWorld exmem_before;
static void reject(const char* reason) {
    if(exmem_rejection && (strcmp(reason,exmem_rejection==1?"UNKNOWN_VALUE":"UNSUPPORTED") ||
       memcmp(&exmem_before,&world,sizeof(world)))) {fprintf(stderr,"EXMEM_REJECTION_MUTATED\n");exit(2);}
    fprintf(stderr,"ARM_BRIDGE_REJECT: %s\n",reason);exit(86);
}
static void check_at(int yes,unsigned line) {if(!yes){fprintf(stderr,"ARM_BRIDGE_MISMATCH line=%u\n",line);exit(2);}}
#define check(yes) check_at((yes),__LINE__)
static void ok_at(IvnResult r,unsigned line) {if(r!=IVN_OK){fprintf(stderr,"ARM_BRIDGE_RESULT line=%u result=%s\n",line,ivn_result_name(r));exit(2);}}
#define ok(r) ok_at((r),__LINE__)
static void setup(void) {
    memset(&world,0,sizeof(world));memset(&bridge,0,sizeof(bridge));memset(bytes,0xa5,sizeof(bytes));
    memset(state,IVN_KNOWN,sizeof(state));memset(permissions,IVN_R|IVN_W,sizeof(permissions));
    FILE* input=fopen(AUTHORED_ARM_IMAGE,"rb");check(input!=NULL);
    check(fread(bytes,1,256,input)==256 && fgetc(input)==EOF);fclose(input);
    size_t count=sizeof(records)/sizeof(records[0]);check(count<64);edge_count=0;
    for(size_t i=0;i<count;++i) {
        unsigned pc=BASE+records[i].offset,kind=records[i].kind;
        if(kind==IVNA_RETURN) {
            edges[edge_count++]=(IvnArmEdge){pc,BASE+128};edges[edge_count++]=(IvnArmEdge){pc,BASE+240};
            if(records[i].offset==164)edges[edge_count++]=(IvnArmEdge){pc,BASE+140};
        } else {
            edges[edge_count++]=(IvnArmEdge){pc,kind==IVNA_CALL?BASE+160:pc+4};
            if(records[i].offset==52)edges[edge_count++]=(IvnArmEdge){pc,BASE+48};
        }
    }
    region=(IvnRegion){0x1000,2048,bytes,state,permissions};world.regions=&region;world.region_count=1;
    world.maps=maps;world.map_count=2;world.targets=targets;world.target_count=2*count;
    world.event_limit=100;world.time_limit=100;world.turn_limit=100;world.quantum[0]=world.quantum[1]=1;world.external_quiescent=1;
    world.ipc.known=IVALICE_IPC_KNOWN_ALL;world.ipc.event_limit=100;world.ipc.count[0]=world.ipc.count[1]=1;
    world.ipc.queue[0][0]=17;world.ipc.queue[1][0]=19;world.ipc.interrupt_flags[0]=0x100;
    for(unsigned c=0;c<2;++c) {
        maps[c]=(IvnMap){c,BASE,0x1000,2048,7};IvaliceNativeCpuContext* p=&world.cpu[c];
        p->id=c;p->known=0xffff;p->flags_known=IVN_FLAGS;p->cpsr=0xdf|IVN_C;
        for(unsigned r=0;r<16;++r)p->r[r]=0x100*c+r;
        p->r[1]=10;p->r[2]=BASE+0x100;p->r[13]=BASE+0x260+0x200*c;p->r[14]=BASE+128;p->r[15]=BASE;
        uint32_t low=BASE+0x200+0x200*c;
        p->banks[0]=(IvnBank){p->r[13],p->r[14],3,0,0,low,low+128};
        p->banks[1]=(IvnBank){low+192,0,1,0,0,low+128,low+192};p->banks[2]=(IvnBank){low+256,0,1,0,0,low+192,low+256};
        p->frame_limit=4;p->step_limit=20;p->memory_limit=100;p->delay_limit=1;
        p->depth=1;p->frames[0]=(IvnFrame){c,BASE+128,31,p->r[13]};
        for(size_t i=0;i<count;++i) {
            uint32_t pc=BASE+records[i].offset;void (*fn)(void)=NULL;
            const NdsDispatchEntry* table=c?g_dispatch_authored_cpu1:g_dispatch_authored_cpu0;
            unsigned length=c?g_dispatch_authored_cpu1_len:g_dispatch_authored_cpu0_len;
            for(unsigned j=0;j<length;++j)if(!table[j].thumb && table[j].addr==BASE+records[i].owner)fn=table[j].fn;
            check(records[i].offset==240 || fn!=NULL);
            targets[c*count+i]=(IvnTarget){c,pc,0,31};
            sites[c][i]=(IvnArmSite){pc,records[i].word,records[i].reads,records[i].writes,records[i].flags,
                records[i].kind,records[i].registers,fn};
        }
        bridge.bank[c]=(IvnArmBank){c,c?authored_cpu1_static:authored_cpu0_static,sites[c],count,edges,edge_count};
    }
    bridge.world=&world;bridge.reject=reject;ok(ivn_prepare(&world));
}
static void start(unsigned c,uint32_t offset) {
    IvaliceNativeCpuContext* p=&world.cpu[c];p->r[15]=BASE+offset;p->r[14]=BASE+240;
    p->frames[0].tag=BASE+240;p->steps=0;
}
static void exchange_unchanged(IvnResult wanted) {
    IvnWorld before=world;uint8_t bb[2048],ss[2048],pp[2048];
    memcpy(bb,bytes,sizeof(bb));memcpy(ss,state,sizeof(ss));memcpy(pp,permissions,sizeof(pp));
    IvnResult got=ivn_arm_step(&bridge,0);
    if(got!=wanted)fprintf(stderr,"EXCHANGE_PREFLIGHT expected=%s actual=%s\n",ivn_result_name(wanted),ivn_result_name(got));
    check(got==wanted && !memcmp(&before,&world,sizeof(world)) && !memcmp(bb,bytes,sizeof(bb)) &&
        !memcmp(ss,state,sizeof(ss)) && !memcmp(pp,permissions,sizeof(pp)) && !bridge.compiled_instructions[0]);
}
static void exchange_tests(void) {
    const unsigned offsets[]={112,120,152};
    for(unsigned c=0;c<2;++c)for(unsigned k=0;k<3;++k) {
        setup();start(c,offsets[k]);world.cpu[c].r[0]=0x11223344u;world.cpu[c].r[2]=BASE+384;
        bytes[384]=0xd4;bytes[385]=0xc3;bytes[386]=0xb2;bytes[387]=0xa1;
        uint32_t psr=world.cpu[c].cpsr;world.cpu[c].flags_known=0;
        IvaliceNativeCpuContext peer=world.cpu[c^1];IvaliceIpcState ipc=world.ipc;
        ok(ivn_arm_step(&bridge,c));check(bridge.memory_index==2 && world.cpu[c].memory_ops==2);
        check(world.cpu[c].r[k==2?0:1]==(k==1?0xd4u:0xa1b2c3d4u));
        check(bytes[384]==0x44 && bytes[385]==(k==1?0xc3:0x33) && bytes[386]==(k==1?0xb2:0x22) && bytes[387]==(k==1?0xa1:0x11));
        ok(ivn_arm_step(&bridge,c));check(world.cpu[c].steps==2 && world.cpu[c].r[15]==BASE+240 && !world.cpu[c].depth);
        check(world.cpu[c].cpsr==psr && !world.cpu[c].flags_known && !memcmp(&peer,&world.cpu[c^1],sizeof(peer)) && !memcmp(&ipc,&world.ipc,sizeof(ipc)));
    }
    setup();start(0,144);world.cpu[0].flags_known=IVN_Z;world.cpu[0].cpsr&=~IVN_Z;
    world.cpu[0].r[2]=0x04000180;uint32_t old=world.cpu[0].r[1];
    ok(ivn_arm_step(&bridge,0));check(!bridge.memory_index && !world.cpu[0].memory_ops && world.cpu[0].r[1]==old && !world.ipc.events);
    for(unsigned control=0;control<13;++control) {
        setup();start(0,112);world.cpu[0].r[2]=BASE+384;IvnResult wanted=IVN_MEMORY;
        if(control==0) {state[384]=IVN_UNKNOWN;wanted=IVN_UNKNOWN_VALUE;}
        if(control==1) {state[384]=IVN_OPAQUE;wanted=IVN_UNKNOWN_VALUE;}
        if(control==2)permissions[384]=IVN_R;
        if(control==3)permissions[384]=IVN_R|IVN_X;
        if(control==4) {world.cpu[0].memory_limit=1;wanted=IVN_LIMIT;}
        if(control==5)world.cpu[0].r[2]++;
        if(control==6) {world.cpu[0].r[2]=0x04000180;wanted=IVN_UNSUPPORTED;}
        if(control==7) {world.cpu[0].known&=~1u;wanted=IVN_UNKNOWN_VALUE;}
        if(control==8) {world.cpu[0].known&=~4u;wanted=IVN_UNKNOWN_VALUE;}
        if(control==9) {start(0,144);world.cpu[0].flags_known=0;wanted=IVN_UNKNOWN_VALUE;}
        if(control==10)world.cpu[0].r[2]=BASE+112;
        if(control==11 || control==12) {
            for(size_t i=0;i<bridge.bank[0].site_count;++i)if(sites[0][i].pc==BASE+112) {
                if(control==11)sites[0][i].kind=IVNA_DATA;
                else sites[0][i].writes=0;
            }
            wanted=IVN_UNSUPPORTED;
        }
        exchange_unchanged(wanted);
    }
    for(unsigned first=0;first<2;++first) {
        setup();uint8_t expected[2048],expected_state[2048],expected_permissions[2048];
        memcpy(expected,bytes,sizeof(bytes));memcpy(expected_state,state,sizeof(state));memcpy(expected_permissions,permissions,sizeof(permissions));
        bytes[384]=expected[384]=7;bytes[385]=expected[385]=bytes[386]=expected[386]=bytes[387]=expected[387]=0;
        maps[2]=(IvnMap){0,BASE+0x400000,0x1000,2048,7};maps[3]=(IvnMap){1,BASE+0x400000,0x1000,2048,7};world.map_count=4;
        IvaliceIpcState ipc=world.ipc;IvnBank banks[2][3];uint32_t registers[2][16];
        for(unsigned c=0;c<2;++c) {
            start(c,112);world.cpu[c].r[0]=c?29:11;world.cpu[c].r[2]=BASE+0x400000+384;
            memcpy(registers[c],world.cpu[c].r,sizeof(registers[c]));memcpy(banks[c],world.cpu[c].banks,sizeof(banks[c]));
        }
        for(unsigned stage=0;stage<2;++stage) {
            unsigned c=first^stage;IvaliceNativeCpuContext peer=world.cpu[c^1];
            for(unsigned step=0;step<2;++step) {ok(ivn_arm_step(&bridge,c));++world.turns;ok(ivn_advance(&world,world.now+1));}
            registers[c][1]=stage?(first?29u:11u):7u;registers[c][15]=BASE+240;
            check(!memcmp(registers[c],world.cpu[c].r,sizeof(registers[c])) && !memcmp(&peer,&world.cpu[c^1],sizeof(peer)));
            check(!memcmp(banks[c],world.cpu[c].banks,sizeof(banks[c])) && world.cpu[c].cpsr==(IVN_C|0xdfu) &&
                world.cpu[c].flags_known==IVN_FLAGS && world.cpu[c].known==0xffff && !world.cpu[c].depth && world.cpu[c].steps==2 && world.cpu[c].memory_ops==2);
            uint32_t hash=(112u+BASE)*16777619u;hash=(hash^(116u+BASE))*16777619u;
            check(bridge.path_hash[c]==hash && bridge.compiled_instructions[c]==2);
        }
        expected[384]=first?11:29;memset(expected_permissions+112,IVN_R|IVN_X,8);memset(expected_permissions+240,IVN_R|IVN_X,4);
        check(!memcmp(expected,bytes,sizeof(bytes)) && !memcmp(expected_state,state,sizeof(state)) && !memcmp(expected_permissions,permissions,sizeof(permissions)));
        check(!memcmp(&ipc,&world.ipc,sizeof(ipc)) && world.now==4 && world.turns==4 && world.event_count==2);
        for(unsigned j=0;j<2;++j)check(world.events[j].kind==IVN_RETURNED && world.events[j].cpu==(first^j) && world.events[j].pc==BASE+116 &&
            world.events[j].a==BASE+240 && world.events[j].b==1 && world.events[j].time==1+2*j);
    }
    printf("AUTHORED_EXCHANGE_PASS word_byte_overlap_predicate=1 controls=13 dual_cpu_orders=2\n");
}
static void exmem_tests(void) {
    /* Complete authored parameters; protected patterns test preservation only. */
    static const uint32_t initial[4][2]={{0,0x7f},{0xa093,0xa0e4},{0x4855,0x482a},{0xe8ff,0xe881}};
    static const uint32_t middle[4]={0x800,0xa893,0x4855,0xe8ff};
    static const uint32_t final[4][2]={{0x880,0x8ff},{0xa893,0xa8e4},{0x48d5,0x48aa},{0xe8ff,0xe881}};
    for(unsigned k=0;k<4;++k) {
        setup();start(0,72);world.cpu[0].r[2]=IVALICE_EXMEM_ADDRESS;
        world.cpu[0].known&=~2u;world.cpu[0].flags_known=0;
        IvaliceExmemParameters p={1,{initial[k][0],initial[k][1]},1};check(ivalice_exmem_init(&world.exmem,&p)==IVALICE_EXMEM_OK);
        /* Produce a real pending PC-API request from authored wrapper bytes,
         * then retain it unchanged throughout the ARM9-only six instructions. */
        world.port_delay=(IvnPortDelaySite){1,1,BASE+96,1,31,0xdf03,80};
        world.cpu[1].r[15]=BASE+96;world.cpu[1].cpsr|=32u;world.cpu[1].r[0]=80;world.cpu[1].delay_limit=100;
        ok(ivn_admit_arm_word(&world,1,BASE+128,0xe92d4010));
        ok(ivn_port_delay_begin(&world,1,3));
        IvnEvent storage[5]={0};IvnEventJournal journal={storage,5,0};
        ok(ivn_journal_reserve(&journal,&world,4));IvnWorld before=world;
        uint8_t bb[2048],ss[2048],pp[2048];memcpy(bb,bytes,sizeof(bb));memcpy(ss,state,sizeof(ss));memcpy(pp,permissions,sizeof(pp));
        uint32_t hash=0;
        for(unsigned i=0;i<6;++i) {
            ok(ivn_arm_step(&bridge,0));hash=(hash^(BASE+72+4*i))*16777619u;
            ++world.turns;ok(ivn_advance(&world,world.now+1));
            if(i==0)check(world.cpu[0].r[1]==initial[k][0] && world.cpu[0].known==0xffff);
            if(i==2 || i==3)check(world.cpu[0].r[1]==middle[k]);
        }
        check(world.cpu[0].r[1]==final[k][0] && world.cpu[0].r[15]==BASE+96 && world.cpu[0].steps==6 &&
            world.cpu[0].memory_ops==4 && bridge.compiled_instructions[0]==6 && !bridge.compiled_instructions[1] && bridge.path_hash[0]==hash);
        const uint32_t values[]={initial[k][0],middle[k],middle[k],final[k][0]};const unsigned ticks[]={0,2,3,5};
        for(unsigned i=0;i<4;++i) {
            const IvnEvent* e=&world.events[i+1];check(e->kind==(uint32_t)(i&1?IVN_IO_WRITE:IVN_IO_READ) && e->cpu==0 &&
                e->pc==BASE+72+4*ticks[i] && e->a==IVALICE_EXMEM_ADDRESS && e->b==values[i] && e->time==ticks[i]);
        }
        uint32_t value=0;check(ivalice_exmem_read(&world.exmem,1,IVALICE_EXMEM_ADDRESS,2,&value)==IVALICE_EXMEM_OK && value==final[k][1]);
        before.exmem=world.exmem;before.cpu[0].r[1]=final[k][0];before.cpu[0].r[15]=BASE+96;before.cpu[0].known|=2u;
        before.cpu[0].steps+=6;before.cpu[0].memory_ops+=4;before.now+=6;before.turns+=6;
        before.event_count+=4;memcpy(before.events+1,world.events+1,4*sizeof(IvnEvent));
        check(!memcmp(&before,&world,sizeof(world)));memset(pp+72,IVN_R|IVN_X,24);
        check(!memcmp(bb,bytes,sizeof(bb)) && !memcmp(ss,state,sizeof(ss)) && !memcmp(pp,permissions,sizeof(pp)));
        ok(ivn_journal_drain(&journal,&world));check(journal.count==5 && !world.event_count && !memcmp(storage,world.events,sizeof(storage)));
        before.event_count=0;check(!memcmp(&before,&world,sizeof(world)) && world.port_pending.active && world.cpu[1].deadline==80 && world.now==6);
    }
    for(unsigned control=0;control<4;++control) {
        setup();start(0,control==1?80:72);world.cpu[0].r[2]=IVALICE_EXMEM_ADDRESS;
        IvaliceExmemParameters p={1,{0,0x7f},1};check(ivalice_exmem_init(&world.exmem,&p)==IVALICE_EXMEM_OK);
        IvnEvent storage[4]={0};IvnEventJournal j={storage,control==2?3u:4u,0};
        if(control<2) {
            world.cpu[0].known&=~(control==1?2u:4u);IvnWorld before=world;
            check(ivn_arm_step(&bridge,0)==IVN_UNKNOWN_VALUE && !memcmp(&before,&world,sizeof(world)) && !bridge.compiled_instructions[0]);
        } else {
            if(control==3)world.event_limit=3;
            IvnWorld before=world;IvnEventJournal old=j;
            check(ivn_journal_reserve(&j,&world,4)==IVN_LIMIT && !memcmp(&before,&world,sizeof(world)) && !memcmp(&old,&j,sizeof(j)) && !bridge.compiled_instructions[0]);
        }
    }
    printf("EXMEM_BRIDGE_PASS fixtures=4 instructions_each=6 io_each=4 controls=4 pending_unchanged=1\n");
}
int main(int argc,char** argv) {
    setup();
    if(argc>1 && !strcmp(argv[1],"--exmem")) {exmem_tests();return 0;}
    if(argc>1 && (!strcmp(argv[1],"--exmem-disabled") || !strcmp(argv[1],"--exmem-arm7-write"))) {
        unsigned c=!strcmp(argv[1],"--exmem-arm7-write");start(c,c?80:72);world.cpu[c].r[2]=IVALICE_EXMEM_ADDRESS;
        if(c) {IvaliceExmemParameters p={1,{0xe8ff,0xe881},1};check(ivalice_exmem_init(&world.exmem,&p)==IVALICE_EXMEM_OK);world.cpu[c].r[1]=0xe881;}
        /* Admission's code protection is a separate earlier operation. */
        ok(ivn_admit_instruction(&world,c,world.cpu[c].r[15],4,c?0xe1c210b0:0xe1d210b0));
        exmem_before=world;exmem_rejection=c?2:1;ok(ivn_arm_step(&bridge,c));return 2;
    }
    if(argc>1 && !strcmp(argv[1],"--bad-return")) {
        world.cpu[1].frames[0].tag+=4;for(unsigned i=0;i<4;++i)ok(ivn_arm_step(&bridge,1));return 2;
    }
    if(argc>1 && !strcmp(argv[1],"--bad-edge")) {
        bridge.bank[1].edge_count=0;ok(ivn_arm_step(&bridge,1));return 2;
    }
    if(argc>1 && !strcmp(argv[1],"--unaligned")) {
        world.cpu[1].r[2]++;for(unsigned i=0;i<3;++i)ok(ivn_arm_step(&bridge,1));return 2;
    }
    if(argc>1 && !strcmp(argv[1],"--uninitialized")) {
        start(1,224);world.cpu[1].r[2]=BASE+384;state[384]=IVN_UNKNOWN;ok(ivn_arm_step(&bridge,1));return 2;
    }
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext peer=world.cpu[c^1];IvaliceIpcState ipc=world.ipc;
        for(unsigned i=0;i<4;++i) {ok(ivn_arm_step(&bridge,c));check(world.cpu[c].steps==i+1);}
        uint32_t v=0;ok(ivn_read_memory(&world,c,BASE+0x100,4,0,&v));check(v==11);
        check(world.cpu[c].r[0]==0 && world.cpu[c].r[1]==11 && world.cpu[c].r[15]==BASE+128 && !world.cpu[c].depth);
        check(!memcmp(&peer,&world.cpu[c^1],sizeof(peer)) && !memcmp(&ipc,&world.ipc,sizeof(ipc)));
    }
    setup();world.cpu[1].flags_known=0;ok(ivn_arm_step(&bridge,1));
    check(world.cpu[1].flags_known==(IVN_N|IVN_Z));IvaliceNativeCpuContext before=world.cpu[1];
    check(ivn_arm_step(&bridge,1)==IVN_UNKNOWN_VALUE && !memcmp(&before,&world.cpu[1],sizeof(before)));
    setup();world.cpu[1].known&=~4u;ok(ivn_arm_step(&bridge,1));ok(ivn_arm_step(&bridge,1));
    before=world.cpu[1];check(ivn_arm_step(&bridge,1)==IVN_UNKNOWN_VALUE && !memcmp(&before,&world.cpu[1],sizeof(before)));
    setup();world.cpu[1].step_limit=1;ok(ivn_arm_step(&bridge,1));check(ivn_arm_step(&bridge,1)==IVN_LIMIT);
    setup();bridge.bank[1].compiled_cpu=authored_cpu0_static;before=world.cpu[1];
    check(ivn_arm_step(&bridge,1)==IVN_UNSUPPORTED && !memcmp(&before,&world.cpu[1],sizeof(before)));
    for(unsigned c=0;c<2;++c) {
        setup();start(c,128);world.cpu[c].known&=~16u;world.cpu[c].r[0]=5;
        for(unsigned i=0;i<6;++i)ok(ivn_arm_step(&bridge,c));
        check(world.cpu[c].r[0]==8 && world.cpu[c].r[15]==BASE+240 && !world.cpu[c].depth && !(world.cpu[c].known&16u));
        setup();start(c,200);for(unsigned i=0;i<4;++i)ok(ivn_arm_step(&bridge,c));
        check(world.cpu[c].cpsr==(IVN_C|31u) && world.cpu[c].r[4]==(IVN_C|31u));
        setup();start(c,224);world.cpu[c].r[2]=BASE+384;bytes[384]=11;world.cpu[c].r[1]=2;world.cpu[c].r[4]=7;
        for(unsigned i=0;i<4;++i)ok(ivn_arm_step(&bridge,c));
        check(bytes[385]==11 && world.cpu[c].r[3]==11 && world.cpu[c].r[0]==29);
        for(unsigned nonzero=0;nonzero<2;++nonzero) {
            setup();start(c,32);world.cpu[c].r[0]=nonzero;
            for(unsigned i=0;i<4;++i)ok(ivn_arm_step(&bridge,c));check(world.cpu[c].r[1]==(nonzero?12u:5u));
        }
        setup();start(c,48);world.cpu[c].r[0]=3;
        for(unsigned i=0;i<7;++i)ok(ivn_arm_step(&bridge,c));check(world.cpu[c].r[0]==0 && !world.cpu[c].depth);
        const unsigned shifts[]={0,1,31,32,33,255};
        const uint32_t shifted[]={0x80000001u,2,0x80000000u,0,0,0};
        for(unsigned i=0;i<6;++i) {
            setup();start(c,16);world.cpu[c].r[1]=0x80000001u;world.cpu[c].r[2]=shifts[i];
            ok(ivn_arm_step(&bridge,c));ok(ivn_arm_step(&bridge,c));check(world.cpu[c].r[1]==shifted[i]);
        }
    }
    setup();start(1,176);world.cpu[1].r[2]=0x04000180;world.cpu[1].r[1]=0x500;
    for(unsigned i=0;i<2;++i)ok(ivn_arm_step(&bridge,1));IvaliceNativeCpuContext peer=world.cpu[1];
    start(0,184);world.cpu[0].r[2]=0x04000180;
    for(unsigned i=0;i<2;++i)ok(ivn_arm_step(&bridge,0));
    check(world.cpu[0].r[3]==5 && world.ipc.count[0]==1 && world.ipc.count[1]==1 && world.ipc.interrupt_flags[0]==0x100);
    check(!memcmp(&peer,&world.cpu[1],sizeof(peer)) && world.ipc.events==2);
    exchange_tests();printf("AUTHORED_ARM_BRIDGE_PASS nested_status_memory_conditional_ipc=1 unknowns_preserved=1\n");return 0;
}
