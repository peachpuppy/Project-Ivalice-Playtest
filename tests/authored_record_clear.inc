/* Project-authored only. Independent equations: RECORD_CLEAR_CASES.md.
 * Included by the existing connected EXMEM harness, never a separate runtime. */
static const unsigned record_path[]={768,800,804,808,832,836,840,844,848,852,856,
    932,936,940,944,948,860,864,868,872,876,880,884,888,952,956,960,964,968,972,892,896};
typedef struct RecordStep {
    IvnArmBridge* bridge;const IvnStateCopy* before;unsigned dispatches,helper_checks;
} RecordStep;
static int record_is(const char* name){return !strcmp(record_fault,name);}
static uint32_t record_word(unsigned offset) {
    for(size_t i=0;i<sizeof(rec)/sizeof(rec[0]);++i)if(rec[i].offset==offset)return rec[i].word;
    check(0);return 0;
}
static void record_helper_cpu(IvaliceNativeCpuContext* p,const IvaliceNativeCpuContext* before,unsigned second) {
    *p=*before;p->r[2]=0;p->r[6]=p->r[7]=0x600000df;p->r[12]=BASE+832;
    p->r[13]-=24;p->r[14]=p->r[15]=BASE+(second?892:860);
    if(second)p->r[5]=0;
    p->flags_known=IVN_FLAGS;p->cpsr=0x600000df;p->depth=4;
    p->frames[3]=(IvnFrame){0,BASE+772,31,before->r[13]};
    p->frames[4]=(IvnFrame){0,BASE+(second?892:860),31,before->r[13]-24};
    p->steps+=second?30:16;p->memory_ops+=second?10:8;
}
static IvnResult record_step(IvnWorld* w,unsigned c,void* arg) {
    RecordStep* x=arg;if(c)return IVN_UNSUPPORTED;
    unsigned pc=w->cpu[0].r[15]-BASE;
    if(record_is("fake-done") && !x->dispatches)return IVN_DONE;
    if(record_is("missing-charge") && !x->dispatches)return IVN_OK;
    if(record_is("bad-return") && pc==896)w->cpu[0].frames[3].tag+=4;
    if(record_is("unknown-flags") && pc==932)w->cpu[0].flags_known=IVN_Z;
    IvnResult z=ivn_arm_step(x->bridge,0);if(z!=IVN_OK)return z;
    ++x->dispatches;
    if(record_is("alternate-target") && pc==804)w->cpu[0].r[2]=1;
    if(record_is("peer-mutation"))++w->cpu[1].steps;
    if(record_is("ipc-mutation"))w->ipc.queue[1][0]^=1;
    if(record_is("extra-io") && pc==768)w->events[0].kind=IVN_IO_WRITE;
    if(record_is("early-stop") && pc==768)w->cpu[0].r[15]=BASE+772;
    if(pc==948 || pc==972) {
        if(record_is("helper-register"))w->cpu[0].r[5]^=1;
        if(record_is("helper-flags"))w->cpu[0].cpsr^=IVN_C;
        if(record_is("helper-control"))w->cpu[0].cpsr^=0x80;
        IvaliceNativeCpuContext expected;record_helper_cpu(&expected,x->before->world.cpu,pc==972);
        if(!ivn_cpu_state_equal(&expected,w->cpu))return IVN_INVALID;
        ++x->helper_checks;
    }
    if(record_is("mask-corruption") && pc==896)w->cpu[0].known|=1u<<11;
    if(record_is("pending-mutation") && pc==896)w->port_pending.lr^=4;
    return IVN_OK;
}
static void record_oracle(IvnStateCopy* out,const IvnStateCopy* start,unsigned mismatch) {
    ok(ivn_state_copy(out,&start->world,&start->journal));IvnWorld* w=&out->world;
    IvaliceNativeCpuContext* p=w->cpu;const IvaliceNativeCpuContext* old=start->world.cpu;
    unsigned n=mismatch?8:32;p->r[2]=0;p->r[12]=BASE+832;p->r[14]=BASE+(mismatch?772:892);p->r[15]=BASE+772;
    if(!mismatch)p->r[0]=0;
    p->flags_known=IVN_FLAGS;p->cpsr=mismatch?0x200000df:0x600000df;
    p->steps+=n;p->memory_ops+=mismatch?14:16;
    p->frames[3]=(IvnFrame){0,BASE+772,31,old->r[13]};
    if(!mismatch)p->frames[4]=(IvnFrame){0,BASE+892,31,old->r[13]-24};
    unsigned stack=old->r[13]-BASE-24;
    for(unsigned i=0;i<6;++i) {
        put32(out->regions[0].bytes+stack+4*i,i==5?BASE+772:old->r[4+i]);
        memset(out->regions[0].state+stack+4*i,IVN_KNOWN,4);
    }
    if(!mismatch){memset(out->regions[0].bytes+1024,0,6);memset(out->regions[0].state+1024,IVN_KNOWN,6);}
    for(unsigned i=0;i<n;++i)memset(out->regions[0].permissions+record_path[i],IVN_R|IVN_X,4);
    memset(out->regions[0].permissions+772,IVN_R|IVN_X,4);
    for(unsigned i=0;i<n;++i) {
        if(w->next_cpu==1){w->next_cpu=0;w->remaining=0;}
        if(!w->remaining)w->remaining=w->quantum[0];
        if(!--w->remaining)w->next_cpu=1;
    }
    if(w->next_cpu==1){w->next_cpu=0;w->remaining=0;}
    w->now+=n;w->turns+=n;
    const unsigned indices[7]={0,3,10,15,23,29,31};
    const unsigned offsets[7]={768,808,856,948,888,972,896};
    const unsigned kind[7]={IVN_CALL,IVN_TAIL,IVN_CALL,IVN_RETURNED,IVN_CALL,IVN_RETURNED,IVN_RETURNED};
    const unsigned a[7]={800,832,932,860,952,892,772};
    const unsigned b[7]={BASE+772,0,BASE+860,5,BASE+892,5,4};
    unsigned total=mismatch?3:7;
    check(total<=out->journal.capacity-out->journal.count);
    for(unsigned i=0;i<total;++i) {
        unsigned j=mismatch && i==2?6:i;
        IvnEvent e={kind[j],0,BASE+(mismatch && i==2?844:offsets[j]),BASE+a[j],b[j],start->world.now+(mismatch && i==2?7:indices[j])};
        out->events[out->journal.count++]=e;
    }
}
static IvnResult record_inputs(const IvnStateCopy* a,const IvnExmemObservation* e,unsigned mismatch) {
    IvnResult z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    const IvnWorld* w=&a->world;const IvaliceNativeCpuContext* p=w->cpu;
    if((p->known&0xa3f1u)!=0xa3f1u || !(p->known&(1u<<9)))return IVN_UNKNOWN_VALUE;
    if(p->r[0]!=(e->case_index?29u:17u)+mismatch || p->r[8]!=BASE+1024 || p->r[9])return IVN_UNSUPPORTED;
    if(p->depth!=3 || p->frame_limit<5 || (p->r[13]&3u) || p->r[13]<p->banks[0].low+24 || p->r[13]>p->banks[0].high)return IVN_MEMORY;
    for(unsigned i=0;i<2;++i)if(a->regions[0].state[1024+i]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
    unsigned id=a->regions[0].bytes[1024]|((unsigned)a->regions[0].bytes[1025]<<8);
    if(id!=(e->case_index?29u:17u))return IVN_INVALID;
    for(unsigned i=0;i<4;++i)if(a->regions[0].state[1020+i]!=IVN_KNOWN ||
        a->regions[0].bytes[1020+i]!=(uint8_t)((BASE+832)>>(8*i)))return IVN_MEMORY;
    const unsigned required[]={800,832,932,952,860,892,772};
    for(unsigned j=0;j<sizeof(required)/sizeof(required[0]);++j) {
        unsigned found=0;for(size_t i=0;i<w->target_count;++i) {
            const IvnTarget* t=w->targets+i;
            if(!t->cpu && t->pc==BASE+required[j] && !t->thumb && t->mode==31)++found;
        }
        if(found!=1)return IVN_UNSUPPORTED;
    }
    return IVN_OK;
}
static IvnResult record_continue(IvnStateCopy* actual,IvnArmBridge* bridge,const IvnExmemObservation* e,void* unused) {
    (void)unused;record_active=1;IvnWorld* w=&actual->world;
    unsigned mismatch=record_mode==2,n=mismatch?8:32;
    IvnStateCopy before={0},expected={0};
    /* Faults below are synthetic controls, not repairs of actual guest state. */
    if(record_is("identifier"))++w->cpu[0].r[0];
    if(record_is("callback"))w->cpu[0].r[9]=1;
    if(record_is("selector"))actual->regions[0].bytes[804]=1;
    if(record_is("literal"))actual->regions[0].bytes[1020]^=4;
    if(record_is("uninitialized"))actual->regions[0].state[1024]=IVN_UNKNOWN;
    if(record_is("unknown-code"))actual->regions[0].state[832]=IVN_UNKNOWN;
    if(record_is("unknown-mask"))w->cpu[0].known&=~(1u<<8);
    if(record_is("bad-sp"))w->cpu[0].r[13]+=2;
    if(record_is("stack-bank"))w->cpu[0].banks[0].low=w->cpu[0].r[13]-20;
    if(record_is("stack-bound"))actual->maps[0].size=1200;
    if(record_is("guard"))actual->allocations[0][0]^=1;
    if(record_is("pending-entry"))w->cpu[1].continuation+=2;
    if(record_is("unknown-target"))for(size_t i=0;i<w->target_count;++i)if(!actual->targets[i].cpu && actual->targets[i].pc==BASE+832)actual->targets[i].pc+=2;
    IvnResult z=record_inputs(actual,e,mismatch);
    if(z!=IVN_OK){if(record_mode==3)reject(ivn_result_name(z));return z;}
    if(record_mode==5 || record_is("global-step") || record_is("global-data") || record_is("global-time") || record_is("global-turn")) {
        /* Stricter authored boundary probes: never increase an inherited limit. */
        uint64_t step=w->cpu[0].steps+n,data=w->cpu[0].memory_ops+(mismatch?14:16),time=w->now+n,turn=w->turns+n;
        check(step<w->cpu[0].step_limit && data<w->cpu[0].memory_limit && time<w->time_limit && turn<w->turn_limit);
        if(record_mode==5 || record_is("global-step"))w->cpu[0].step_limit=step-record_is("global-step");
        if(record_mode==5 || record_is("global-data"))w->cpu[0].memory_limit=data-record_is("global-data");
        if(record_mode==5 || record_is("global-time"))w->time_limit=time-record_is("global-time");
        if(record_mode==5 || record_is("global-turn"))w->turn_limit=turn-record_is("global-turn");
    }
    ok(ivn_state_copy(&before,w,&actual->journal));
    /* An impossible-history negative has no representable success oracle.
     * Use a valid unused placeholder and require LIMIT before any dispatch. */
    if(record_is("lifetime-short") || record_is("global-step") || record_is("global-data") || record_is("global-time") || record_is("global-turn"))
        ok(ivn_state_copy(&expected,&before.world,&before.journal));
    else record_oracle(&expected,&before,mismatch);
    IvnContinuationStep path[32];
    for(unsigned i=0;i<n;++i) {
        unsigned offset=record_path[i],data=offset==800 || offset==836 || offset==872 || offset==876?1:
            offset==832 || (offset==844 && mismatch) || offset==896?6:0;
        unsigned event=offset==768 || offset==808 || offset==856 || offset==948 || offset==888 || offset==972 ||
            offset==896 || (mismatch && offset==844);
        path[i]=(IvnContinuationStep){BASE+offset,record_word(offset),data,event};
    }
    IvnContinuationSpan spans[3]={{BASE+1020,4,IVN_R,1},{BASE+1024,6,IVN_R|IVN_W,1},
        {w->cpu[0].r[13]-24,24,IVN_R|IVN_W,0}};
    IvnContinuationPlan plan={1,STOP,BASE+772,0xe7f000f0,path,n,spans,3,64,32,64,64,8,&expected.world,&expected.journal};
    if(record_mode==5){plan.max_steps=plan.max_ticks=plan.max_turns=n;plan.max_data=mismatch?14:16;plan.max_events=mismatch?3:7;}
    if(record_is("local-step"))plan.max_steps=n-1;
    if(record_is("local-data"))plan.max_data=15;
    if(record_is("local-time"))plan.max_ticks=n-1;
    if(record_is("local-turn"))plan.max_turns=n-1;
    if(record_is("local-journal"))plan.max_events=6;
    if(record_is("span-alias"))spans[1].address=ALIAS+w->cpu[0].r[13]-BASE-24;
    if(record_is("code-alias"))spans[1].address=ALIAS+832;
    if(record_is("expected-alias")){plan.after=w;plan.after_history=&actual->journal;}
    if(record_is("wrong-memory"))expected.regions[0].bytes[1024]=1;
    if(record_is("wrong-order"))expected.events[expected.journal.count-1].kind=IVN_CALL;
    if(record_is("wrong-stop"))plan.stop_pc+=4;
    RecordStep x={bridge,&before,0,0};
    z=ivn_run_continuation(w,record_step,&x,&actual->journal,&plan);
    if(record_mode==3) {
        check(z!=IVN_DONE);
        if(record_is("local-step") || record_is("local-data") || record_is("local-time") || record_is("local-turn") || record_is("local-journal") ||
           record_is("global-step") || record_is("global-data") || record_is("global-time") || record_is("global-turn") || record_is("lifetime-short") ||
           record_is("span-alias") || record_is("code-alias") || record_is("expected-alias") || record_is("unknown-code")) {
            check(x.dispatches==0);
            if(record_is("local-step") || record_is("local-data") || record_is("local-time") || record_is("local-turn") || record_is("local-journal") ||
               record_is("global-step") || record_is("global-data") || record_is("global-time") || record_is("global-turn") || record_is("lifetime-short"))check(z==IVN_LIMIT);
            ok(ivn_state_equal(w,&actual->journal,&before.world,&before.journal));
        }
        reject(ivn_result_name(z));
    }
    check(z==IVN_DONE && x.dispatches==n && x.helper_checks==(mismatch?0u:2u));
    check(bridge->compiled_instructions[0]==128+1+n && bridge->compiled_instructions[1]==22);
    uint32_t hash=bridge_seed.path_hash[0];
    for(unsigned i=0;i<128;++i)hash=(hash^(BASE+256+4*i))*16777619u;
    for(unsigned i=0;i<n;++i)hash=(hash^(BASE+record_path[i]))*16777619u;
    check(bridge->path_hash[0]==hash);
    ok(ivn_state_guards(actual));ok(ivn_state_guards(&expected));ok(ivn_state_guards(&before));
    if(record_mode==4)check(actual->journal.count==512);
    printf("RECORD_CLEAR_CASE case=%u first=%u quantum=%u fixture=%u retired=%u data=%u events=%u helpers=%u pending=1 mode=%u\n",
        e->case_index,e->first,e->quantum,e->fixture,n,mismatch?14:16,mismatch?3:7,x.helper_checks,record_mode);
    ++record_seen;ivn_state_release(&before);ivn_state_release(&expected);record_active=0;return IVN_OK;
}
