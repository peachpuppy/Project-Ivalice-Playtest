/* Separate caller-exchange harness, derived from project-owned status-return harness.
 * The historical harness is preserved unchanged. Private-only target. Original instructions are unreachable from main while
 * the compile-time RUN gate is OFF. No private addresses/values in this file. */
#include "ivalice_native_record_clear.h"
#include "ivalice_native_status_return.h"
#include "ivalice_native_caller_exchange.h"
#include "ivalice_native_post_classification.h"
extern const IvnPostClassificationPackage ivn_post_classification_package;
static unsigned post_classification_completed;
extern const IvnResultClassificationPackage ivn_result_classification_package;
static unsigned result_classification_completed;
extern const IvnCallerExchangePackage ivn_caller_exchange_package;
static unsigned caller_exchange_completed;
extern const IvnStatusReturnPackage ivn_status_return_package;
static unsigned status_return_completed;
#include "ivalice_native_exmem_extension.h"
#include "post_classification_witness.inc"
#define IVN_POST_SYNC_EXTENSION 1
#define main ivn_unused_legacy_sync_main
#include "native_protocol_harness.c"
#undef main
extern const IvnExmemObservation ivn_exmem_observations[];
extern const unsigned ivn_exmem_observation_count;
extern const IvnClearSpec ivn_clear_specs[];
extern const unsigned ivn_clear_spec_count;
static unsigned clear_completed;
static IvnResult compiled_step(IvnWorld* w,unsigned c,void* arg) {
    IvnArmBridge* b=arg;if(c || b->world!=w)return IVN_INVALID;
    return ivn_arm_step(b,c);
}
static IvnResult continue_actual(IvnStateCopy* actual,IvnArmBridge* b,const IvnExmemObservation* e,void* unused) {
    (void)unused;const IvnClearSpec* p=NULL;unsigned found=0;
    for(unsigned i=0;i<ivn_clear_spec_count;++i)if(ivn_clear_specs[i].case_index==e->case_index &&
        ivn_clear_specs[i].first==e->first && ivn_clear_specs[i].quantum==e->quantum && ivn_clear_specs[i].fixture==e->fixture){p=ivn_clear_specs+i;++found;}
    if(found!=1 || p->count!=39 || p->path[0].pc!=e->stop_pc || b->world!=&actual->world)return IVN_INVALID;
    IvnResult z=ivn_clear_preflight(actual,b,p,0);if(z!=IVN_OK)return z;
    printf("NATIVE_CLEAR_ENTRY_PASS case=%u first=%u quantum=%u fixture=%u old=149 history=%zu now=%llu deadline=%llu pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline);
    uint64_t counts[2]={b->compiled_instructions[0],b->compiled_instructions[1]};
    uint32_t hashes[2]={b->path_hash[0],b->path_hash[1]};
    z=ivn_clear_run(actual,b,p,compiled_step,b);if(z!=IVN_DONE)return z;
    for(unsigned i=0;i<p->count;++i)hashes[0]=(hashes[0]^p->path[i].pc)*16777619u;
    if(b->compiled_instructions[0]!=counts[0]+39 || b->compiled_instructions[1]!=counts[1] ||
       b->path_hash[0]!=hashes[0] || b->path_hash[1]!=hashes[1] || b->world!=&actual->world)return IVN_INVALID;
    printf("NATIVE_CLEAR_CASE_PASS case=%u first=%u quantum=%u fixture=%u retired=39 data=16 events=7 history=%zu now=%llu deadline=%llu cpu0_steps=%llu cpu1_steps=%llu witness=full pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline,
        (unsigned long long)actual->world.cpu[0].steps,(unsigned long long)actual->world.cpu[1].steps);
    z=ivn_status_return_admit(actual,b,&ivn_status_return_package);if(z!=IVN_OK)return z;
    printf("NATIVE_STATUS_RETURN_ENTRY_PASS case=%u first=%u quantum=%u fixture=%u old=188 history=%zu now=%llu deadline=%llu pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline);
    z=ivn_status_return_run(actual,b,&ivn_status_return_package);if(z!=IVN_DONE)return z;
    printf("NATIVE_STATUS_RETURN_CASE_PASS case=%u first=%u quantum=%u fixture=%u retired=25 data=16 events=5 history=%zu now=%llu deadline=%llu cpu0_steps=%llu cpu1_steps=%llu witness=full pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline,
        (unsigned long long)actual->world.cpu[0].steps,(unsigned long long)actual->world.cpu[1].steps);
    z=ivn_caller_exchange_admit(actual,b,&ivn_caller_exchange_package);if(z!=IVN_OK)return z;
    printf("NATIVE_CALLER_EXCHANGE_ENTRY_PASS case=%u first=%u quantum=%u fixture=%u old=213 history=%zu now=%llu deadline=%llu pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline);
    z=ivn_caller_exchange_run(actual,b,&ivn_caller_exchange_package);if(z!=IVN_DONE)return z;
    printf("NATIVE_CALLER_EXCHANGE_CASE_PASS case=%u first=%u quantum=%u fixture=%u retired=6 data=2 events=2 history=%zu now=%llu deadline=%llu cpu0_steps=%llu cpu1_steps=%llu witness=full pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline,
        (unsigned long long)actual->world.cpu[0].steps,(unsigned long long)actual->world.cpu[1].steps);
    const IvnArmBridge producer_bridge=*b;
    IvnArmBridge classification_bridge=producer_bridge;
    z=ivn_result_classification_admit(actual,&classification_bridge,&ivn_result_classification_package);if(z!=IVN_OK)return z;
    if(memcmp(b,&producer_bridge,sizeof(producer_bridge)))return IVN_INVALID;
    printf("NATIVE_RESULT_CLASSIFICATION_ENTRY_PASS case=%u first=%u quantum=%u fixture=%u old=219 history=%zu now=%llu deadline=%llu pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline);
    IvnPostClassificationInput fresh_input={0};
    z=ivn_post_classification_produce_input(actual,&classification_bridge,&ivn_post_classification_package,&fresh_input);if(z!=IVN_OK)return z;
    if(memcmp(b,&producer_bridge,sizeof(producer_bridge)))return IVN_INVALID;
    printf("NATIVE_RESULT_CLASSIFICATION_CASE_PASS case=%u first=%u quantum=%u fixture=%u retired=2 data=0 events=0 history=%zu now=%llu deadline=%llu cpu0_steps=%llu cpu1_steps=%llu witness=full pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline,
        (unsigned long long)actual->world.cpu[0].steps,(unsigned long long)actual->world.cpu[1].steps);
    ivnp_print_witness(&fresh_input.witness,e,"input");fflush(stdout);
    printf("NATIVE_POST_CLASSIFICATION_ENTRY_PASS case=%u first=%u quantum=%u fixture=%u old=221 history=%zu now=%llu deadline=%llu pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline);
    z=ivn_post_classification_admit(actual,&classification_bridge,&ivn_post_classification_package,&fresh_input);
    IvnPostClassificationWitness exit_witness={0};
    if(z==IVN_OK)z=ivn_post_classification_run(actual,&classification_bridge,&ivn_post_classification_package,&fresh_input,&exit_witness);
    if(z!=IVN_DONE){ivn_post_classification_input_release(&fresh_input);return z;}
    ivnp_print_witness(&exit_witness,e,"exit");
    printf("NATIVE_POST_CLASSIFICATION_CASE_PASS case=%u first=%u quantum=%u fixture=%u retired=%llu data=%llu events=%zu history=%zu now=%llu deadline=%llu cpu0_steps=%llu cpu1_steps=%llu witness=full pending=1\n",
        e->case_index,e->first,e->quantum,e->fixture,
        (unsigned long long)(exit_witness.steps[0]-fresh_input.witness.steps[0]),
        (unsigned long long)(exit_witness.memory[0]-fresh_input.witness.memory[0]),
        (size_t)(exit_witness.journal_count-fresh_input.witness.journal_count),actual->journal.count,
        (unsigned long long)actual->world.now,(unsigned long long)actual->world.cpu[1].deadline,
        (unsigned long long)actual->world.cpu[0].steps,(unsigned long long)actual->world.cpu[1].steps);
    ivn_post_classification_input_release(&fresh_input);++post_classification_completed;
    ++result_classification_completed;
    ++caller_exchange_completed;++status_return_completed;++clear_completed;return IVN_OK;
}
void ivn_post_sync_continue(IvnWorld* w,IvnArmBridge* b,unsigned c,unsigned first,unsigned quantum,IvnEventJournal* j) {
    const IvnPostSyncCase* old=NULL;unsigned matched=0,n=0;IvnExmemObservation selected[4];
    require(w==&world && b==&bridge && j==&protocol_journal,"clear actual protocol output");
    for(unsigned i=0;i<ivn_post_sync_case_count;++i)if(ivn_post_sync_cases[i].run.case_index==c &&
        ivn_post_sync_cases[i].run.first==first && ivn_post_sync_cases[i].run.quantum==quantum){old=ivn_post_sync_cases+i;++matched;}
    for(unsigned i=0;i<ivn_exmem_observation_count;++i) {
        const IvnExmemObservation* e=ivn_exmem_observations+i;
        if(e->case_index==c && e->first==first && e->quantum==quantum){require(n<4,"clear extra fixture");selected[n++]=*e;}
    }
    require(matched==1 && n==4,"clear exact old/new case relationships");
    ok(ivn_exmem_extend_with_continuation(w,b,j,old,selected,4,1,continue_actual,NULL));
}
static int ivn_post_classification_batch(int argc,char** argv) {
    require(argc==1 && ivn_exmem_observation_count==48 && ivn_post_sync_case_count==12 && ivn_clear_spec_count==48,"clear declared matrix/arguments");
    unsigned seen[48]={0};
    for(unsigned i=0;i<48;++i) {
        const IvnClearSpec* p=ivn_clear_specs+i;
        require(p->version==1 && p->case_index<2 && p->first<2 && p->fixture<4 &&
            (p->quantum==1 || p->quantum==2 || p->quantum==4) && p->count==39,"clear matrix values");
        unsigned q=p->quantum==1?0:p->quantum==2?1:2,key=((p->case_index*2+p->first)*3+q)*4+p->fixture;
        require(!seen[key]++,"clear duplicate case");
    }
    int result=ivalice_bootstrap_main(argc,argv);
    require(!result && received==ivn_sync_case_count && received==2 && clear_completed==48 && status_return_completed==48 && caller_exchange_completed==48 && result_classification_completed==48 && post_classification_completed==48,"clear/status whole actual chain/matrix");
    puts("NATIVE_CLEAR_PASS conditional_schedules=48 old=149 additional=39 data=16 events=7 pending=1");
    puts("NATIVE_STATUS_RETURN_PASS conditional_schedules=48 old=188 additional=25 data=16 events=5 pending=1");
    puts("NATIVE_CALLER_EXCHANGE_PASS conditional_schedules=48 old=213 additional=6 data=2 events=2 pending=1");
    puts("NATIVE_RESULT_CLASSIFICATION_PASS conditional_schedules=48 old=219 additional=2 data=0 events=0 pending=1");
    puts("NATIVE_POST_CLASSIFICATION_PASS conditional_schedules=48 old=221 max_additional=14 max_data=1 max_events=2 pending=1");return 0;
}
#include "post_classification_entry.inc"
