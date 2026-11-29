/* Authored observer expectations, no game inputs or native guest callbacks. */
#include "ivalice_native_journal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static IvnWorld w;static IvnRegion region;static IvnMap maps[2];
static union {IvnEvent alignment;uint8_t bytes[sizeof(IvnEvent)];} guest_storage;
static uint8_t state[4],permissions[4];
static IvnEvent storage[8];static IvnEventJournal j;
static void check(int value) {if(!value){fprintf(stderr,"JOURNAL_MISMATCH\n");exit(2);}}
static void setup(void) {
    memset(&w,0,sizeof(w));memset(storage,0,sizeof(storage));memset(state,1,4);memset(permissions,3,4);
    region=(IvnRegion){0x1000,4,guest_storage.bytes,state,permissions};maps[0]=(IvnMap){0,0x02000000,0x1000,4,3};maps[1]=maps[0];maps[1].cpu=1;
    w.regions=&region;w.region_count=1;w.maps=maps;w.map_count=2;w.event_limit=8;
    w.time_limit=w.turn_limit=100;w.quantum[0]=w.quantum[1]=1;w.external_quiescent=1;w.prepared=1;
    w.ipc.known=IVALICE_IPC_KNOWN_ALL;w.ipc.event_limit=100;w.ipc.count[0]=1;w.ipc.queue[0][0]=17;w.ipc.interrupt_flags[1]=0x100;
    for(unsigned c=0;c<2;++c) {IvaliceNativeCpuContext* p=&w.cpu[c];p->id=c;p->cpsr=31;p->frame_limit=1;p->step_limit=p->memory_limit=p->delay_limit=1;for(unsigned b=0;b<3;++b)p->banks[b].high=4;}
    j=(IvnEventJournal){storage,8,0};check(ivn_validate(&w)==IVN_OK);
}
static void rejects(IvnResult expected) {
    IvnWorld old;memcpy(&old,&w,sizeof(old));IvnEventJournal before=j;IvnEvent copy[8];memcpy(copy,storage,sizeof(copy));
    check(ivn_journal_drain(&j,&w)==expected && !memcmp(&old,&w,sizeof(w)) && !memcmp(&before,&j,sizeof(j)) && !memcmp(copy,storage,sizeof(copy)));
}
int main(void) {
    setup();w.now=10;w.events[0]=(IvnEvent){IVN_CALL,1,0x200,0x300,0x204,2};w.events[1]=(IvnEvent){IVN_DELAY_BEGIN,1,0x300,4,1,3};w.event_count=2;
    IvnWorld old;memcpy(&old,&w,sizeof(old));check(ivn_journal_drain(&j,&w)==IVN_OK);old.event_count=0;
    check(!memcmp(&old,&w,sizeof(w)) && j.count==2 && !memcmp(storage,w.events,2*sizeof(IvnEvent)));
    check(ivn_journal_drain(&j,&w)==IVN_OK && j.count==2); /* Empty drain cannot duplicate records. */
    w.events[0]=(IvnEvent){IVN_DELAY_END,1,0x300,0x302,0,7};w.events[1]=(IvnEvent){IVN_RETURNED,1,0x302,0x204,2,8};w.events[2]=(IvnEvent){IVN_IO_WRITE,1,0x204,0x04000180,0x100,9};w.event_count=3;
    check(ivn_journal_drain(&j,&w)==IVN_OK && j.count==5 && storage[2].kind==IVN_DELAY_END && storage[4].kind==IVN_IO_WRITE);
    w.event_count=4;rejects(IVN_LIMIT);
    setup();w.now=10;w.event_count=1;w.events[0]=(IvnEvent){IVN_IO_READ,0,0x400,0x04000180,1,11};rejects(IVN_INVALID);
    w.events[0].time=1;w.events[0].cpu=2;rejects(IVN_INVALID);w.events[0].cpu=0;w.events[0].kind=99;rejects(IVN_INVALID);
    setup();w.now=10;j.count=1;storage[0].time=5;w.event_count=1;w.events[0]=(IvnEvent){IVN_IO_READ,0,0x400,0x04000180,1,4};rejects(IVN_INVALID);
    setup();j.count=9;rejects(IVN_INVALID);
    setup();w.prepared=0;rejects(IVN_INVALID);
    setup();j.events=w.events;rejects(IVN_INVALID);
    setup();j.events=(IvnEvent*)&w;j.capacity=1;rejects(IVN_INVALID);
    setup();j.events=(IvnEvent*)region.bytes;j.capacity=1;rejects(IVN_INVALID);
    printf("EVENT_JOURNAL_PASS bounded_lossless_guest_unchanged=1\n");return 0;
}
