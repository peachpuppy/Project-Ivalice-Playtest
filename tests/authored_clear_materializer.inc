/* Independent source equations for the existing AUTHORED 32-step fixture.
 * This is not the original39 profile and never supplies an execution seed. */
#include "ivalice_native_record_clear.h"
static const unsigned clear_offsets[]={768,800,804,808,832,836,840,844,848,852,856,
    932,936,940,944,948,860,864,868,872,876,880,884,888,952,956,960,964,968,972,892,896};
static IvnClearValue clear_input(unsigned r){return (IvnClearValue){IVNC_INPUT,r,0};}
static IvnClearValue clear_constant(uint32_t v){return (IvnClearValue){IVNC_CONSTANT,0,v};}
static IvnResult clear_native(IvnWorld* w,unsigned c,void* arg) {
    IvnArmBridge* b=arg;if(c || b->world!=w)return IVN_INVALID;return ivn_arm_step(b,c);
}
static IvnResult record_continue(IvnStateCopy* actual,IvnArmBridge* b,const IvnExmemObservation* e,void* unused) {
    (void)unused;check(record_mode==1);IvnClearSpec p={0};
    p.version=1;p.case_index=e->case_index;p.first=e->first;p.quantum=e->quantum;p.fixture=e->fixture;p.count=32;
    p.stop_pc=BASE+772;p.stop_word=0xe7f000f0;p.literal_address=BASE+1020;p.literal_word=BASE+832;
    p.guard_address=BASE+1024;p.identifier_reg=0;p.callback_reg=9;
    p.stores[0].address=BASE+1024;p.stores[0].width=4;p.stores[1].address=BASE+1028;p.stores[1].width=2;
    for(unsigned i=0;i<5;++i){p.saved[i]=4+i;p.saved_words[i]=clear_input(4+i);}
    p.saved[5]=14;p.saved_words[5]=clear_constant(BASE+772);
    p.max_steps=p.max_ticks=p.max_turns=64;p.max_data=32;p.max_events=8;
    p.old_targets=p.new_targets=targets;p.old_target_count=p.new_target_count=seed.target_count;
    for(unsigned c=0;c<2;++c){p.site_count[c]=sizeof(rec)/sizeof(rec[0]);p.edge_count[c]=p.site_count[c]+1;memcpy(p.bank_sha256[c],STAGE_BANK_SHA256,65);memcpy(p.site_sha256[c],STAGE_SITE_SHA256,65);}
    const unsigned at[7]={0,3,10,15,23,29,31},kind[7]={IVN_CALL,IVN_TAIL,IVN_CALL,IVN_RETURNED,IVN_CALL,IVN_RETURNED,IVN_RETURNED};
    const unsigned ea[7]={800,832,932,860,952,892,772},eb[7]={BASE+772,0,BASE+860,5,BASE+892,5,4};
    for(unsigned i=0;i<7;++i)p.events[i]=(IvnEvent){kind[i],0,BASE+clear_offsets[at[i]],BASE+ea[i],eb[i],at[i]};
    for(unsigned i=0;i<32;++i) {
        unsigned offset=clear_offsets[i],event=0,word=0,found=0;
        for(unsigned j=0;j<7;++j)if(at[j]==i)event=1;
        for(size_t j=0;j<sizeof(rec)/sizeof(rec[0]);++j)if(rec[j].offset==offset){word=rec[j].word;++found;}
        check(found==1);unsigned data=offset==832 || offset==896?6:offset==800 || offset==836 || offset==872 || offset==876;
        p.path[i]=(IvnContinuationStep){BASE+offset,word,data,event};
    }
    const unsigned retired[6]={1,11,16,24,30,32},data[6]={0,8,8,10,10,16},depth[6]={4,5,4,5,4,3},frames[6]={1,2,2,3,3,3};
    const unsigned pc[6]={800,932,860,952,892,772},lr[6]={772,860,860,892,892,892};
    for(unsigned i=0;i<6;++i) {
        IvnClearPoint* a=p.points+i;a->retired=retired[i];a->data=data[i];a->depth=depth[i];a->frames=frames[i];a->entry_flags=i==0;a->cpsr=i?0x600000df:0;
        for(unsigned r=0;r<16;++r)a->r[r]=clear_input(r);
        a->r[14]=clear_constant(BASE+lr[i]);a->r[15]=clear_constant(BASE+pc[i]);
        if(i){a->r[2]=clear_constant(0);a->r[12]=clear_constant(BASE+832);}
        if(i>0 && i<5){a->r[4]=clear_input(0);a->r[13]=(IvnClearValue){IVNC_STACK,13,24};}
        if(i>=2 && i<5)a->r[6]=a->r[7]=clear_constant(0x600000df);
        if(i>=3 && i<5)a->r[5]=clear_constant(0);
        if(i==5)a->r[0]=clear_constant(0);
    }
    /* The preceding real149 checks consumed independently authored observations.
     * These comparison inputs are not copied from the just-produced actual CPU. */
    memcpy(p.entry.r,e->cpu0_after.r,sizeof(p.entry.r));p.entry.cpsr=e->cpu0_after.cpsr;p.entry.flags_known=e->cpu0_after.flags_known;
    p.entry.now=e->after_time;p.entry.turns=e->after_turns;p.entry.history=e->history_after;p.entry.deadline=e->deadline;
    p.entry.next=e->after_next;p.entry.remaining=e->after_remaining;
    p.entry.time_limit=5098;p.entry.turn_limit=4798;
    for(unsigned c=0;c<2;++c){p.entry.steps[c]=e->after_steps[c];p.entry.memory[c]=e->after_memory[c];}
    p.entry.step_limit[0]=4107;p.entry.step_limit[1]=4117;p.entry.memory_limit[0]=4103;p.entry.memory_limit[1]=4105;
    p.entry.delay_limit[0]=100;p.entry.delay_limit[1]=1031;
    uint64_t counts[2]={b->compiled_instructions[0],b->compiled_instructions[1]};
    uint32_t hashes[2]={b->path_hash[0],b->path_hash[1]};
    IvnResult z=ivn_clear_run(actual,b,&p,clear_native,b);if(z!=IVN_DONE)return z;
    for(unsigned i=0;i<32;++i)hashes[0]=(hashes[0]^p.path[i].pc)*16777619u;
    check(b->compiled_instructions[0]==counts[0]+32 && b->compiled_instructions[1]==counts[1]);
    check(b->path_hash[0]==hashes[0] && b->path_hash[1]==hashes[1]);
    printf("RECORD_CLEAR_CASE case=%u first=%u quantum=%u fixture=%u retired=32 data=16 events=7 helpers=2 pending=1 mode=1\n",e->case_index,e->first,e->quantum,e->fixture);
    ++record_seen;return IVN_OK;
}
