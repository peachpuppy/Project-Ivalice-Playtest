/* Private target: replay accepted original setup; new suffix is separately
 * admitted. No saved expected world is restored into native execution. */
#include "ivalice_native_exmem_extension.h"
#define IVN_POST_SYNC_EXTENSION 1
#define main ivn_unused_legacy_sync_main
#include "native_protocol_harness.c"
#undef main
extern const IvnExmemObservation ivn_exmem_observations[];
extern const unsigned ivn_exmem_observation_count;
static unsigned exmem_completed;
void ivn_post_sync_continue(IvnWorld* w,IvnArmBridge* b,unsigned c,unsigned first,unsigned quantum,IvnEventJournal* journal) {
    const IvnPostSyncCase* old=NULL;unsigned matched=0,n=0;IvnExmemObservation selected[4];
    require(w==&world && b==&bridge && journal==&protocol_journal,"EXMEM actual protocol output");
    for(unsigned i=0;i<ivn_post_sync_case_count;++i)if(ivn_post_sync_cases[i].run.case_index==c &&
        ivn_post_sync_cases[i].run.first==first && ivn_post_sync_cases[i].run.quantum==quantum){old=ivn_post_sync_cases+i;++matched;}
    for(unsigned i=0;i<ivn_exmem_observation_count;++i) {
        const IvnExmemObservation* e=ivn_exmem_observations+i;
        if(e->case_index==c && e->first==first && e->quantum==quantum){require(n<4,"EXMEM extra fixture");selected[n++]=*e;}
    }
    require(matched==1 && n==4,"EXMEM exact old/new case relationships");
    ok(ivn_exmem_extend_actual(w,b,journal,old,selected,4,1));exmem_completed+=4;
}
int main(int argc,char** argv) {
    require(argc==1 && ivn_exmem_observation_count==48 && ivn_post_sync_case_count==12,"EXMEM declared matrix/arguments");
    IvnExmemStageCase matrix[48]={{0}};
    for(unsigned i=0;i<48;++i) {
        const IvnExmemObservation* e=ivn_exmem_observations+i;
        matrix[i].version=1;matrix[i].case_index=e->case_index;matrix[i].first=e->first;
        matrix[i].quantum=e->quantum;matrix[i].fixture=e->fixture;matrix[i].parameters=e->parameters;
    }
    ok(ivn_exmem_stage_matrix(matrix,48));
    int result=ivalice_bootstrap_main(argc,argv);
    require(!result && received==ivn_sync_case_count && received==2 && exmem_completed==48,"EXMEM whole actual chain/matrix");
    puts("NATIVE_EXMEM_PASS conditional_schedules=48 old_checkpoint=141 total=149 original_scope=8");return 0;
}
