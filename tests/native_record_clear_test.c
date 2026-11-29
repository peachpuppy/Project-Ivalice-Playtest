/* Authored C program with 39 retirements; no decoder/generated/game inputs. */
#include "ivalice_native_record_clear.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BASE 0x02010000u
#define ALIAS 0x02410000u
#define SIZE 65536u
static unsigned assertions,controls,site_dispatches;
static const char* active_case="setup";
static void check(int x){++assertions;if(!x){fprintf(stderr,"CLEAR_TEST_FAILURE case=%s assertion=%u\n",active_case,assertions);exit(2);}}
static void ok(IvnResult z){check(z==IVN_OK);}
static unsigned cpu0(void){return 0;}static unsigned cpu1(void){return 1;}
static const char hash[]="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static const char* identity(void){return hash;}
static void site(void){++site_dispatches;abort();} /* Preflight must never call it. */
static const unsigned pcs[39]={0,64,68,72,128,132,136,140,144,148,152,156,160,164,
    256,260,264,268,272,168,172,176,180,184,188,192,196,200,204,288,292,296,300,304,308,208,212,216,220};
static uint8_t bytes[SIZE],state[SIZE],permissions[SIZE];
static IvnRegion region;static IvnMap maps[3];static IvnTarget old_targets[2],new_targets[42];
static IvnArmSite sites0[40],sites1[1];static IvnArmEdge edges0[39],edges1[1];
static IvnEvent events[512];static IvnClearSpec spec;static IvnArmBridge bridge;
static void put(uint8_t* b,uint32_t v){for(unsigned i=0;i<4;++i)b[i]=(uint8_t)(v>>(8*i));}
static IvnClearValue input(unsigned r){return (IvnClearValue){IVNC_INPUT,r,0};}
static IvnClearValue constant(uint32_t v){return (IvnClearValue){IVNC_CONSTANT,0,v};}
static void setup(IvnStateCopy* a,unsigned q,unsigned history) {
    memset(&spec,0,sizeof(spec));memset(&bridge,0,sizeof(bridge));
    memset(bytes,0xa5,sizeof(bytes));memset(state,IVN_KNOWN,sizeof(state));memset(permissions,IVN_R|IVN_W,sizeof(permissions));
    IvnWorld w={0};region=(IvnRegion){0x1000,SIZE,bytes,state,permissions};
    maps[0]=(IvnMap){0,BASE,0x1000,SIZE,7};maps[1]=(IvnMap){0,ALIAS,0x1000,SIZE,7};maps[2]=(IvnMap){1,BASE,0x1000,SIZE,7};
    old_targets[0]=(IvnTarget){0,BASE,0,31};old_targets[1]=(IvnTarget){1,BASE+400,1,31};
    new_targets[0]=old_targets[0];new_targets[1]=old_targets[1];unsigned target_count=2;
    for(unsigned i=0;i<39;++i) {
        put(bytes+pcs[i],0xe1a00000);sites0[i]=(IvnArmSite){BASE+pcs[i],0xe1a00000,0,0,0,IVNA_DATA,0,site,0};
        edges0[i]=(IvnArmEdge){BASE+pcs[i],BASE+(i==38?4:pcs[i+1])};
        if(i)new_targets[target_count++]=(IvnTarget){0,BASE+pcs[i],0,31};
    }
    put(bytes+4,0xe7f000f0);sites0[39]=(IvnArmSite){BASE+4,0xe7f000f0,0,0,0,IVNA_DATA,0,NULL,0};
    new_targets[target_count++]=(IvnTarget){0,BASE+4,0,31};check(target_count==41);
    bytes[400]=3;bytes[401]=0xdf;sites1[0]=(IvnArmSite){BASE+400,0xdf03,0,0,0,IVNA_SERVICE,0,site,1};edges1[0]=(IvnArmEdge){BASE+400,BASE+402};
    put(bytes+0x800,BASE+128);put(bytes+0x1000,17);
    w.regions=&region;w.region_count=1;w.maps=maps;w.map_count=3;w.targets=old_targets;w.target_count=2;
    w.now=100;w.turns=80;w.time_limit=4196;w.turn_limit=4176;w.event_limit=IVN_MAX_EVENTS;
    w.quantum[0]=w.quantum[1]=q;w.external_quiescent=1;w.ipc.known=IVALICE_IPC_KNOWN_ALL;w.ipc.event_limit=999;
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext* p=w.cpu+c;p->id=c;p->known=0xffff;p->flags_known=IVN_Z;p->cpsr=c?0xff:0x300000df;
        for(unsigned r=0;r<16;++r)p->r[r]=0x12340000+c*256+r;
        p->r[13]=BASE+(c?0x7000:0x2800);p->r[14]=BASE+404;p->r[15]=BASE+(c?400:0);
        p->depth=3;p->frame_limit=5;p->steps=20+c;p->step_limit=p->steps+4096;p->memory_ops=7+c;p->memory_limit=p->memory_ops+4096;
        p->delay_used=3+c;p->delay_limit=p->delay_used+1024;
        p->banks[0]=(IvnBank){p->r[13],p->r[14],3,0x87654321,0,BASE+(c?0x6000:0x2000),BASE+(c?0x8000:0x3000)};
        p->banks[1]=(IvnBank){BASE+0x9000,0x88776655,0,0xfedcba98,0,BASE+0x9000,BASE+0x9100};
        p->banks[2]=(IvnBank){BASE+0xa000,0x12345678,0,0x98765432,0,BASE+0xa000,BASE+0xa100};
        for(unsigned f=0;f<3;++f)p->frames[f]=(IvnFrame){c,p->r[14],31,p->r[13]};
        p->frames[7]=(IvnFrame){71,72,73,74};
    }
    w.cpu[0].r[0]=17;w.cpu[0].r[3]=0;w.cpu[0].r[8]=BASE+0x1000;
    w.cpu[1].known&=~(1u<<11);w.cpu[1].blocked=1;w.cpu[1].deadline=1100;w.cpu[1].continuation=BASE+402;
    w.port_delay=(IvnPortDelaySite){1,1,BASE+400,1,31,0xdf03,1024};
    w.port_pending.active=1;w.port_pending.depth=3;w.port_pending.sp=w.cpu[1].r[13];w.port_pending.lr=w.cpu[1].r[14];w.port_pending.control=255;
    memcpy(w.port_pending.frames,w.cpu[1].frames,3*sizeof(IvnFrame));w.port_pending.frames[7]=(IvnFrame){81,82,83,84};
    for(unsigned i=0;i<IVN_MAX_EVENTS;++i)w.events[i]=(IvnEvent){91,92,93,94+i,95,96};
    for(unsigned i=0;i<512;++i)events[i]=(IvnEvent){i<history?IVN_IO_READ:101,i<history?0:102,103,104+i,105,i<history?99:UINT64_C(0xfedcba9876543210)};
    w.turns=0;ok(ivn_prepare(&w));w.turns=80;
    IvnEventJournal j={events,512,history};ok(ivn_state_copy(a,&w,&j));memcpy(a->events,events,sizeof(events));
    bridge.world=&a->world;bridge.bank[0]=(IvnArmBank){0,cpu0,sites0,40,edges0,39};bridge.bank[1]=(IvnArmBank){1,cpu1,sites1,1,edges1,1};
    for(unsigned c=0;c<2;++c){bridge.compiled_bank_sha256[c]=identity;bridge.compiled_site_sha256[c]=identity;}
    spec.version=1;spec.quantum=q;spec.count=39;spec.stop_pc=BASE+4;spec.stop_word=0xe7f000f0;
    spec.literal_address=BASE+0x800;spec.literal_word=BASE+128;spec.guard_address=BASE+0x1000;spec.identifier_reg=0;spec.callback_reg=3;
    spec.stores[0].address=BASE+0x1000;spec.stores[0].width=2;spec.stores[1].address=BASE+0x1004;spec.stores[1].width=4;
    const unsigned saved[6]={2,4,5,6,7,14};
    for(unsigned i=0;i<6;++i){spec.saved[i]=saved[i];spec.saved_words[i]=input(saved[i]);}
    spec.saved_words[0]=constant(0);spec.saved_words[5]=constant(BASE+4);
    spec.max_steps=spec.max_ticks=spec.max_turns=64;spec.max_data=32;spec.max_events=8;
    spec.old_targets=old_targets;spec.old_target_count=2;spec.new_targets=new_targets;spec.new_target_count=target_count;
    spec.site_count[0]=40;spec.site_count[1]=1;spec.edge_count[0]=39;spec.edge_count[1]=1;
    for(unsigned c=0;c<2;++c){memcpy(spec.bank_sha256[c],hash,65);memcpy(spec.site_sha256[c],hash,65);}
    const unsigned event_at[7]={0,3,13,18,28,34,38},kind[7]={IVN_CALL,IVN_TAIL,IVN_CALL,IVN_RETURNED,IVN_CALL,IVN_RETURNED,IVN_RETURNED};
    const unsigned ea[7]={64,128,256,168,288,208,4},eb[7]={BASE+4,0,BASE+168,5,BASE+208,5,4};
    for(unsigned i=0;i<7;++i)spec.events[i]=(IvnEvent){kind[i],0,BASE+pcs[event_at[i]],BASE+ea[i],eb[i],event_at[i]};
    for(unsigned i=0;i<39;++i) {
        unsigned data=i==4 || i==38?6:i==1 || i==5 || i==23 || i==24;
        unsigned event=0;for(unsigned k=0;k<7;++k)if(event_at[k]==i)event=1;
        spec.path[i]=(IvnContinuationStep){BASE+pcs[i],0xe1a00000,data,event};
    }
    const unsigned point_at[6]={1,14,19,29,35,39},point_data[6]={0,8,8,10,10,16},depth[6]={4,5,4,5,4,3},frames[6]={1,2,2,3,3,3};
    const unsigned point_pc[6]={64,256,168,288,208,4},point_lr[6]={4,168,168,208,208,208};
    for(unsigned i=0;i<6;++i) {
        IvnClearPoint* p=spec.points+i;p->retired=point_at[i];p->data=point_data[i];p->depth=depth[i];p->frames=frames[i];p->entry_flags=i==0;p->cpsr=i?0x600000df:0;
        for(unsigned r=0;r<16;++r)p->r[r]=input(r);
        p->r[14]=constant(BASE+point_lr[i]);p->r[15]=constant(BASE+point_pc[i]);
        if(i){p->r[2]=constant(0);p->r[12]=constant(BASE+128);}
        if(i>0 && i<5){p->r[4]=input(0);p->r[5]=input(8);p->r[6]=input(3);p->r[13]=(IvnClearValue){IVNC_STACK,13,24};}
        if(i>=2 && i<5)p->r[0]=p->r[1]=constant(0x600000df);
        if(i>=3 && i<5){p->r[3]=constant(0);p->r[7]=constant(0x600000df);}
        if(i==5){p->r[0]=p->r[2]=p->r[3]=constant(0);p->r[1]=constant(0x600000df);}
    }
    IvnClearEntry* en=&spec.entry;memcpy(en->r,w.cpu[0].r,sizeof(en->r));en->cpsr=w.cpu[0].cpsr;en->flags_known=w.cpu[0].flags_known;
    en->now=100;en->turns=80;en->history=history;en->deadline=1100;en->time_limit=4196;en->turn_limit=4176;
    for(unsigned c=0;c<2;++c){en->steps[c]=20+c;en->memory[c]=7+c;en->step_limit[c]=20+c+4096;en->memory_limit[c]=7+c+4096;en->delay_limit[c]=3+c+1024;}
}
typedef struct Program {IvnStateCopy* actual;unsigned cursor;const char* fault;} Program;
static int fault(const Program* p,const char* name){return !strcmp(p->fault,name);}
static IvnResult authored_step(IvnWorld* w,unsigned c,void* arg) {
    Program* x=arg;unsigned i=x->cursor++;if(c || i>=39 || w->cpu[0].r[15]!=BASE+pcs[i])return IVN_INVALID;
    IvaliceNativeCpuContext* p=w->cpu;IvnResult z=IVN_OK;uint32_t v=0;
    if(fault(x,"fake-done") && !i)return IVN_DONE;
    if(fault(x,"missing-charge") && !i)return IVN_OK;
    switch(i) {
    case 0:z=ivn_call(w,0,BASE+64,BASE+4);break;
    case 1:z=ivn_read_memory(w,0,BASE+0x800,4,0,&v);if(z==IVN_OK)z=ivn_write_reg(w,0,12,v);break;
    case 2:z=ivn_write_reg(w,0,2,0);break;
    case 3:z=ivn_tail(w,0,BASE+128);break;
    case 4:
        {const unsigned saved[5]={2,4,5,6,7};
        for(unsigned k=0;k<5 && z==IVN_OK;++k)z=ivn_write_memory(w,0,p->r[13]-24+4*k,4,p->r[saved[k]]);}
        if(z==IVN_OK)z=ivn_write_memory(w,0,p->r[13]-4,4,p->r[14]);if(z==IVN_OK)z=ivn_write_reg(w,0,13,p->r[13]-24);break;
    case 5:z=ivn_read_memory(w,0,BASE+0x1000,2,0,&v);if(z==IVN_OK)z=ivn_write_reg(w,0,4,v);break;
    case 6:if(p->r[0]!=p->r[4])return IVN_UNSUPPORTED;z=ivn_write_flags(w,0,IVN_FLAGS,IVN_Z|IVN_C);break;
    case 9:z=ivn_write_reg(w,0,5,p->r[8]);break;
    case 10:z=ivn_write_reg(w,0,6,p->r[3]);break;
    case 11:case 26:if(p->r[2])return IVN_UNSUPPORTED;z=ivn_write_flags(w,0,IVN_FLAGS,IVN_Z|IVN_C);break;
    case 13:z=ivn_call(w,0,BASE+256,BASE+168);break;
    case 14:case 29:if(p->flags_known!=IVN_FLAGS)return IVN_UNKNOWN_VALUE;z=ivn_write_reg(w,0,0,p->cpsr);break;
    case 15:case 30:z=ivn_write_reg(w,0,1,p->r[0]|0xc0);break;
    case 16:case 32:p->cpsr=(p->cpsr&~255u)|(p->r[1]&255u);break;
    case 18:case 34:z=ivn_bx_return(w,0);break;
    case 19:z=ivn_write_reg(w,0,7,p->r[0]);break;
    case 20:if(p->r[6])return IVN_UNSUPPORTED;z=ivn_write_flags(w,0,IVN_FLAGS,IVN_Z|IVN_C);break;
    case 22:z=ivn_write_reg(w,0,3,0);break;
    case 23:z=ivn_write_memory(w,0,BASE+0x1000,2,p->r[3]);break;
    case 24:z=ivn_write_memory(w,0,BASE+0x1004,4,fault(x,"wrong-zero")?1:p->r[3]);break;
    case 25:z=ivn_write_reg(w,0,0,p->r[7]);break;
    case 35:z=ivn_write_reg(w,0,0,0);break;
    case 38:
        {const unsigned restored[5]={2,4,5,6,7};
        for(unsigned k=0;k<5 && z==IVN_OK;++k){z=ivn_read_memory(w,0,p->r[13]+4*k,4,0,&v);if(z==IVN_OK)z=ivn_write_reg(w,0,restored[k],v);}}
        if(z==IVN_OK)z=ivn_read_memory(w,0,p->r[13]+20,4,0,&v);
        if(z==IVN_OK)z=ivn_write_reg(w,0,13,p->r[13]+24);if(z==IVN_OK)z=ivn_return_to(w,0,v);break;
    default:break;
    }
    if(z!=IVN_OK)return z;
    if(i!=0 && i!=3 && i!=13 && i!=18 && i!=28 && i!=34 && i!=38)p->r[15]=BASE+pcs[i+1];
    if(i==28){z=ivn_call(w,0,BASE+288,BASE+208);if(z!=IVN_OK)return z;}
    ++p->steps;
    if(fault(x,"extra-charge") && !i)++p->steps;
    if(fault(x,"extra-data") && !i)++p->memory_ops;
    if(fault(x,"missing-event") && !i)w->event_count=0;
    if(fault(x,"extra-event") && i==1){w->events[0]=(IvnEvent){IVN_IO_WRITE,0,p->r[15],0,0,w->now};w->event_count=1;}
    if(fault(x,"helper-register") && i==18)p->r[7]^=1;
    if(fault(x,"helper-flags") && i==18)p->cpsr^=IVN_C;
    if(fault(x,"helper-control") && i==18)p->cpsr^=0x80;
    if(fault(x,"bank-raw") && i==18)p->banks[1].spsr^=1;
    if(fault(x,"inactive-frame") && i==18)p->frames[7].tag^=1;
    if(fault(x,"known-mask") && i==18)p->known^=1u<<11;
    if(fault(x,"peer-unknown-raw") && i==1)w->cpu[1].r[11]^=1;
    if(fault(x,"pending-raw") && i==1)w->port_pending.frames[7].tag^=1;
    if(fault(x,"journal-unused") && i==1)x->actual->events[511].a^=1;
    if(fault(x,"event-unused") && i==1)w->events[200].a^=1;
    if(fault(x,"wrong-stack") && i==38)x->actual->regions[0].bytes[0x2800-24]^=1;
    if(fault(x,"early-stop") && !i)p->r[15]=BASE+4;
    return IVN_OK;
}
static int raw_event_equal(const IvnEvent* a,const IvnEvent* b) {
    return a->kind==b->kind && a->cpu==b->cpu && a->pc==b->pc && a->a==b->a && a->b==b->b && a->time==b->time;
}
static void unchanged(const IvnStateCopy* a,const IvnStateCopy* before) {
    ok(ivn_state_equal(&a->world,&a->journal,&before->world,&before->journal));
    for(unsigned i=0;i<512;++i)check(raw_event_equal(a->events+i,before->events+i));
    for(unsigned i=0;i<IVN_MAX_EVENTS;++i)check(raw_event_equal(a->world.events+i,before->world.events+i));
    ok(ivn_state_guards(a));
}
int main(void) {
    for(unsigned q=1;q<=4;q*=2) {
        active_case=q==2?"positive-inactive-bank-alias":"positive-disjoint-system-frames";
        IvnStateCopy a={0};setup(&a,q,q==4?505:2);
        if(q==2) {
            /* Same physical aliases as the rejecting live-frame cases below,
             * but these IRQ/SVC banks have no live frame in this profile. */
            a.world.cpu[1].banks[1].low=ALIAS+0x2800-24;a.world.cpu[1].banks[1].high=ALIAS+0x2800;
            a.world.cpu[1].banks[2].low=ALIAS+0x1000;a.world.cpu[1].banks[2].high=ALIAS+0x1008;
        }
        IvnStateCopy before={0};ok(ivn_state_copy(&before,&a.world,&a.journal));memcpy(before.events,a.events,512*sizeof(IvnEvent));
        ok(ivn_clear_preflight(&a,&bridge,&spec,0));unchanged(&a,&before);check(!site_dispatches);
        Program program={&a,0,"none"};check(ivn_clear_run(&a,&bridge,&spec,authored_step,&program)==IVN_DONE);check(program.cursor==39);
        check(a.world.cpu[0].r[0]==0 && a.world.cpu[0].r[14]==BASE+208 && a.world.cpu[0].r[15]==BASE+4);
        check(a.world.cpu[0].frames[3].tag==BASE+4 && a.world.cpu[0].frames[4].tag==BASE+208);
        check(a.journal.count==(q==4?512u:9u));ok(ivn_state_guards(&a));ivn_state_release(&a);ivn_state_release(&before);
    }
    const char* pre[]={"entry-gpr","entry-known","entry-flags","pending-tag","callback","unknown-guard","invalid-state","invalid-permission","peer-irq-save","peer-svc-save","peer-irq-store","peer-svc-store","stop","span-alias","code-alias","bank-bound","bank-identity","site-count","target-keyset","local-step","local-data","local-time","local-turn","local-events","global-step","global-data","global-time","global-turn","journal-short","peer-deadline","spec-alias"};
    for(unsigned k=0;k<sizeof(pre)/sizeof(pre[0]);++k) {
        IvnStateCopy a={0},before={0};setup(&a,2,2);const char* f=pre[k];active_case=f;const IvnClearSpec* selected=&spec;
        if(!strcmp(f,"entry-gpr"))a.world.cpu[0].r[7]^=1;
        if(!strcmp(f,"entry-known"))a.world.cpu[0].known^=1u<<11;
        if(!strcmp(f,"entry-flags"))a.world.cpu[0].flags_known=0;
        if(!strcmp(f,"pending-tag"))a.world.port_pending.lr^=4;
        if(!strcmp(f,"callback"))a.world.cpu[0].r[3]=1;
        if(!strcmp(f,"unknown-guard"))a.regions[0].state[0x1000]=IVN_UNKNOWN;
        if(!strcmp(f,"invalid-state"))a.regions[0].state[0x1004]=255;
        if(!strcmp(f,"invalid-permission"))a.regions[0].permissions[0x1004]=IVN_R|IVN_W|8u;
        if(!strncmp(f,"peer-",5) && (strstr(f,"irq-") || strstr(f,"svc-"))) {
            unsigned bank=strstr(f,"irq-")?1:2,save=strstr(f,"-save")!=NULL;
            uint32_t low=save?ALIAS+0x2800-24:ALIAS+0x1000,high=save?ALIAS+0x2800:ALIAS+0x1008;
            IvaliceNativeCpuContext* peer=a.world.cpu+1;
            peer->banks[bank].low=low;peer->banks[bank].high=high;
            /* Older frame, not the system-mode top service frame; pending
             * snapshot stays consistent so no unrelated guard hides the gap. */
            peer->frames[0].mode=bank==1?18:19;peer->frames[0].sp=low;
            a.world.port_pending.frames[0]=peer->frames[0];
            ok(ivn_validate(&a.world));
        }
        if(!strcmp(f,"stop"))spec.stop_pc+=4;
        if(!strcmp(f,"span-alias"))spec.stores[1].address=ALIAS+0x2800-24;
        if(!strcmp(f,"code-alias"))spec.stores[1].address=ALIAS+128;
        if(!strcmp(f,"bank-bound"))a.world.cpu[0].banks[0].low=a.world.cpu[0].r[13];
        if(!strcmp(f,"bank-identity"))spec.bank_sha256[0][0]='b';
        if(!strcmp(f,"site-count"))--spec.site_count[0];
        if(!strcmp(f,"target-keyset"))new_targets[40]=new_targets[39];
        if(!strcmp(f,"local-step"))spec.max_steps=38;
        if(!strcmp(f,"local-data"))spec.max_data=15;
        if(!strcmp(f,"local-time"))spec.max_ticks=38;
        if(!strcmp(f,"local-turn"))spec.max_turns=38;
        if(!strcmp(f,"local-events"))spec.max_events=6;
        if(!strcmp(f,"global-step"))spec.entry.step_limit[0]=a.world.cpu[0].step_limit=a.world.cpu[0].steps+38;
        if(!strcmp(f,"global-data"))spec.entry.memory_limit[0]=a.world.cpu[0].memory_limit=a.world.cpu[0].memory_ops+15;
        if(!strcmp(f,"global-time"))spec.entry.time_limit=a.world.time_limit=a.world.now+38;
        if(!strcmp(f,"global-turn"))spec.entry.turn_limit=a.world.turn_limit=a.world.turns+38;
        if(!strcmp(f,"journal-short")){a.journal.count=spec.entry.history=506;for(unsigned i=2;i<506;++i)a.events[i]=a.events[1];}
        if(!strcmp(f,"peer-deadline"))spec.entry.deadline=a.world.cpu[1].deadline=a.world.now+39;
        if(!strcmp(f,"spec-alias")){memcpy(a.regions[0].bytes+0x9000,&spec,sizeof(spec));selected=(const IvnClearSpec*)(a.regions[0].bytes+0x9000);}
        ok(ivn_state_copy(&before,&a.world,&a.journal));memcpy(before.events,a.events,512*sizeof(IvnEvent));
        Program program={&a,0,"none"};check(ivn_clear_run(&a,&bridge,selected,authored_step,&program)!=IVN_DONE);check(program.cursor==0);unchanged(&a,&before);++controls;
        ivn_state_release(&before);ivn_state_release(&a);
    }
    const char* post[]={"fake-done","missing-charge","extra-charge","extra-data","missing-event","extra-event","helper-register","helper-flags","helper-control","bank-raw","inactive-frame","known-mask","peer-unknown-raw","pending-raw","journal-unused","event-unused","wrong-stack","wrong-zero","early-stop","wrong-expected-gpr","wrong-saved-source"};
    for(unsigned k=0;k<sizeof(post)/sizeof(post[0]);++k) {
        active_case=post[k];
        IvnStateCopy a={0};setup(&a,1,2);
        if(!strcmp(post[k],"wrong-expected-gpr"))spec.points[5].r[1]=constant(1);
        if(!strcmp(post[k],"wrong-saved-source"))spec.saved_words[0]=input(4);
        Program program={&a,0,post[k]};check(ivn_clear_run(&a,&bridge,&spec,authored_step,&program)!=IVN_DONE);check(program.cursor>0);++controls;ivn_state_release(&a);
    }
    {
        IvnStateCopy a={0},before={0};setup(&a,1,2);ok(ivn_clear_admit(&a,&bridge,&spec));
        a.regions[0].permissions[pcs[1]]=IVN_R|IVN_W|IVN_X;
        ok(ivn_state_copy(&before,&a.world,&a.journal));memcpy(before.events,a.events,512*sizeof(IvnEvent));
        IvnClearPrepared p={0};check(ivn_clear_prepare(&a,&bridge,&spec,&p)==IVN_MEMORY);unchanged(&a,&before);++controls;
        ivn_state_release(&before);ivn_state_release(&a);
    }
    {
        IvnStateCopy a={0},before={0};setup(&a,1,2);ok(ivn_clear_admit(&a,&bridge,&spec));
        ok(ivn_state_copy(&before,&a.world,&a.journal));memcpy(before.events,a.events,512*sizeof(IvnEvent));
        check(ivn_clear_prepare(&a,&bridge,&spec,(IvnClearPrepared*)(a.regions[0].bytes+0x9000))==IVN_INVALID);unchanged(&a,&before);++controls;
        ivn_state_release(&before);ivn_state_release(&a);
    }
    check(!site_dispatches);printf("AUTHORED_CLEAR_MATERIALIZER_PASS assertions=%u controls=%u original_execution=0\n",assertions,controls);return 0;
}
