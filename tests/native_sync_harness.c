/* Conditional native experiment. Private cases/oracles are separate input data.
 * Actual producer handoff is authoritative; no interpreter/service reply. */
#include "ivalice_native_handoff.h"
#include "ivalice_native_sync_case.h"
#ifdef IVN_DELAY_EXTENSION
#include "ivalice_native_delay_case.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GUARD 16u
static unsigned received;
static IvnWorld world;static IvnArmBridge bridge;static IvnRegion regions[8];
static uint8_t* allocations[8];
static void mismatch(const char* why) {fprintf(stderr,"NATIVE_SYNC_MISMATCH: %s\n",why);exit(2);}
static void reject(const char* why) {fprintf(stderr,"NATIVE_SYNC_REJECT: %s\n",why);exit(86);}
static void require(int yes,const char* why) {if(!yes)mismatch(why);}
static void ok(IvnResult z) {if(z!=IVN_OK)reject(ivn_result_name(z));}
static FILE* input(const char* path) {FILE* f=fopen(path,"rb");if(!f)reject("private input unavailable");return f;}
static void exact(FILE* f,uint8_t* bytes,uint32_t n) {require(fread(bytes,1,n,f)==n,"input length");}
static void compare_cpu(unsigned c,const IvnSyncExpectedCpu* e) {
    const IvaliceNativeCpuContext* p=&world.cpu[c];
    require(p->known==e->known && p->cpsr==e->cpsr && p->flags_known==IVN_FLAGS,"CPU validity/status");
    for(unsigned r=0;r<16;++r)if(p->known&(1u<<r))require(p->r[r]==e->r[r],"CPU registers");
    require(p->depth==e->depth && !memcmp(p->frames,e->frames,p->depth*sizeof(IvnFrame)),"ordered typed frames");
    require(p->steps==e->steps && p->memory_ops==e->memory_ops && bridge.path_hash[c]==e->path_hash,"execution bounds/path");
    require(!p->blocked && !p->halted && !p->deadline && !p->delay_used,"unexpected service state");
    require(!p->banks[1].known && !p->banks[1].spsr_known && !p->banks[2].known && !p->banks[2].spsr_known,"inactive bank validity");
}
static void compare_memory(const char* bytes_path,const char* state_path) {
    FILE* a=input(bytes_path);FILE* b=input(state_path);uint8_t av[4096],bv[4096];
    for(unsigned r=0;r<world.region_count;++r) {
        for(uint32_t off=0;off<regions[r].size;) {
            uint32_t n=regions[r].size-off;if(n>sizeof(av))n=sizeof(av);exact(a,av,n);exact(b,bv,n);
            require(!memcmp(bv,regions[r].state+off,n),"complete memory validity");
            for(unsigned i=0;i<n;++i)if(bv[i]==IVN_KNOWN)require(av[i]==regions[r].bytes[off+i],"known memory bytes");
            off+=n;
        }
        for(unsigned j=0;j<GUARD;++j)require(allocations[r][j]==0xcd && allocations[r][GUARD+regions[r].size+j]==0xcd,"physical guards");
    }
    require(fgetc(a)==EOF && fgetc(b)==EOF,"expected memory trailing data");fclose(a);fclose(b);
}
static void seed_memory(const IvnSyncCase* c) {
    FILE* a=input(c->seed_bytes);FILE* b=input(c->seed_state);
    require(ivn_sync_region_count<=8,"region count");
    for(unsigned r=0;r<ivn_sync_region_count;++r) {
        regions[r]=ivn_sync_region_specs[r];uint32_t n=regions[r].size;
        allocations[r]=malloc((size_t)n+2*GUARD);regions[r].state=malloc(n);regions[r].permissions=malloc(n);
        if(!allocations[r] || !regions[r].state || !regions[r].permissions)reject("allocation");
        memset(allocations[r],0xcd,(size_t)n+2*GUARD);regions[r].bytes=allocations[r]+GUARD;
        exact(a,regions[r].bytes,n);exact(b,regions[r].state,n);memset(regions[r].permissions,IVN_R|IVN_W,n);
    }
    require(fgetc(a)==EOF && fgetc(b)==EOF,"seed trailing data");fclose(a);fclose(b);
}
static void actual_region(const IvaliceNativeHandoffRegion* h) {
    for(uint32_t i=0;i<h->size;++i) {
        uint32_t guest=h->guest+i,physical=0;int mapped=0;
        for(size_t m=0;m<world.map_count;++m) {
            const IvnMap* map=&world.maps[m];
            if(map->cpu==0 && guest>=map->guest && (uint64_t)guest<map->guest+(uint64_t)map->size) {
                physical=map->physical+guest-map->guest;++mapped;
            }
        }
        require(mapped==1,"producer physical mapping");int found=0;
        for(unsigned r=0;r<world.region_count;++r)if(physical>=regions[r].physical && (uint64_t)physical<regions[r].physical+(uint64_t)regions[r].size) {
            uint32_t off=physical-regions[r].physical;
            require(regions[r].state[off]==(h->initialized[i]?IVN_KNOWN:IVN_UNKNOWN),"producer initialized mask");
            if(h->initialized[i])require(regions[r].bytes[off]==h->bytes[i],"actual producer differs from joint entry");
            /* Copy actual native producer bytes; expectation files cannot
             * replace the producer's authoritative output in covered RAM. */
            regions[r].bytes[off]=h->bytes[i];regions[r].state[off]=h->initialized[i]?IVN_KNOWN:IVN_UNKNOWN;++found;
        }
        require(found==1,"producer region availability");
    }
}
static IvnResult step(unsigned c) {
    IvnResult z=ivn_arm_step(&bridge,c);if(z!=IVN_OK)return z;
    ++world.turns;ok(ivn_advance(&world,world.now+1));return IVN_OK;
}
static void run_peer(const IvnSyncCase* c) {
    int seen=0;
    while(world.cpu[1].r[15]!=c->peer_stop) {
        ok(step(1));
        if(world.cpu[1].r[15]==c->handoff) {require(!seen,"repeated handoff");seen=1;
            compare_cpu(1,&c->handoff_cpu);compare_memory(c->handoff_bytes,c->handoff_state);}
    }
    require(seen,"missing original copy handoff");compare_cpu(1,&c->peer_final);
}
void ivalice_native_handoff(const IvaliceNativeHandoff* h) {
    require(h && received<ivn_sync_case_count && h->cpu==0 && h->known==0xffff && h->flags_known==IVN_FLAGS,"producer context");
    const IvnSyncCase* c=&ivn_sync_cases[received];
    for(unsigned order=0;order<
#ifdef IVN_DELAY_EXTENSION
        1
#else
        2
#endif
        ;++order) {
        memset(&world,0,sizeof(world));memset(&bridge,0,sizeof(bridge));seed_memory(c);
        world.regions=regions;world.region_count=ivn_sync_region_count;world.maps=ivn_sync_maps;world.map_count=ivn_sync_map_count;
        world.targets=ivn_sync_targets;world.target_count=ivn_sync_target_count;world.ipc=*h->ipc;
        world.event_limit=IVN_MAX_EVENTS;world.time_limit=400000;world.turn_limit=400000;
        world.quantum[0]=world.quantum[1]=1;world.external_quiescent=1;world.cpu[1]=c->peer_entry;
        IvaliceNativeCpuContext* p=&world.cpu[0];p->id=0;p->known=h->known;p->flags_known=h->flags_known;
        memcpy(p->r,h->registers,sizeof(p->r));p->cpsr=h->cpsr;p->depth=h->depth;
        uint32_t low=p->r[13],high=low;
        for(unsigned i=0;i<h->depth;++i) {
            p->frames[i]=(IvnFrame){0,h->return_tags[i],h->return_modes[i],h->return_sp[i]};
            if(h->return_sp[i]<low)low=h->return_sp[i];if(h->return_sp[i]>high)high=h->return_sp[i];
        }
        low &=~4095u;high=(high+4095)&~4095u;if(high==low)high+=4096;
        p->banks[0]=(IvnBank){p->r[13],p->r[14],3,0,0,low,high};
        p->banks[1].high=p->banks[2].high=4; /* Unavailable banks; never entered. */
        p->frame_limit=8;p->step_limit=512;p->memory_limit=100000;p->delay_limit=1;
        for(size_t r=0;r<h->region_count;++r)actual_region(&h->regions[r]);
        bridge.world=&world;bridge.reject=reject;ivn_sync_banks(&bridge);ok(ivn_prepare(&world));
        if(!order)ok(step(0)); /* Real native baseline load, before peer work. */
        run_peer(c);IvnResult result=IVN_OK;
        while(world.cpu[0].r[15]!=c->host_stop && result==IVN_OK)result=step(0);
        require(result==(order?IVN_LIMIT:IVN_OK),"schedule termination");
        IvnSyncExpectedCpu host_expected=c->host_final[order];
        require(host_expected.depth==h->depth,"producer frame depth continuity");
        for(unsigned i=0;i<h->depth;++i) {
            require(host_expected.frames[i].tag==h->return_tags[i] && host_expected.frames[i].mode==h->return_modes[i],"producer return identity");
            host_expected.frames[i].sp=h->return_sp[i];
        }
        compare_cpu(0,&host_expected);compare_memory(c->final_bytes,c->final_state);
        require(!memcmp(&world.ipc,&c->final_ipc[order],sizeof(world.ipc)),"complete shared IPC state");
        require(world.event_count==c->event_counts[order],"communication/call event count");
        for(unsigned i=0;i<world.event_count;++i) {
            const IvnEvent *a=&world.events[i],*b=&c->events[order][i];
            require(a->kind==b->kind && a->cpu==b->cpu && a->pc==b->pc && a->a==b->a && a->b==b->b && a->time==b->time,"complete communication/call ordering");
        }
#ifdef IVN_DELAY_EXTENSION
        ivn_delay_continue(&world,&bridge,received);
#endif
        for(unsigned r=0;r<world.region_count;++r) {free(allocations[r]);free(regions[r].state);free(regions[r].permissions);}
        printf("NATIVE_SYNC_CASE_PASS case=%u order=%u peer_steps=%llu host_steps=%llu\n",received,order,
            (unsigned long long)world.cpu[1].steps,(unsigned long long)world.cpu[0].steps);
    }
    ++received;
}
int ivalice_bootstrap_main(int,char**);
int main(int argc,char** argv) {
    require(argc==1,"unsupported experiment arguments");int result=ivalice_bootstrap_main(argc,argv);
    require(!result && received==ivn_sync_case_count,"producer case continuity");
#ifdef IVN_POST_SYNC_EXTENSION
    printf("NATIVE_POST_SYNC_PASS conditional_schedules=%u\n",received*6);
#elif defined(IVN_PROTOCOL_EXTENSION)
    printf("NATIVE_PROTOCOL_PASS conditional_schedules=%u\n",received*6);
#elif defined(IVN_DELAY_EXTENSION)
    printf("NATIVE_DELAY_PASS conditional_schedules=%u\n",received*6);
#else
    printf("NATIVE_SYNC_PASS conditional_cases=%u\n",received*2);
#endif
    return 0;
}
