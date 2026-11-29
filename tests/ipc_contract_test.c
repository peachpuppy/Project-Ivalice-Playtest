/* Authored expectations: fixed queue words, independently enumerated status and
 * edge transitions. No ROM data, generated ARM or external runtime code. */
#include "ivalice_ipc.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { ++checks;if(!(x)) { fprintf(stderr,"IPC_CHECK_FAILED line %d\n",__LINE__);return 1; } } while(0)
#define W(c,a,n,v) CHECK(ivalice_ipc_write(&s,c,a,n,v)==IVALICE_IPC_OK)
#define R(c,a,n,v) do { uint32_t actual=0;CHECK(ivalice_ipc_read(&s,c,a,n,&actual)==IVALICE_IPC_OK);CHECK(actual==(v)); } while(0)
int main(void) {
    unsigned checks=0;IvaliceIpcState s={0};
    CHECK(ivalice_ipc_validate(&s)==IVALICE_IPC_UNKNOWN_STATE);
    s.known=IVALICE_IPC_KNOWN_ALL;s.event_limit=100000;
    R(0,0x04000184,2,0x101);W(0,0x04000184,2,0x8404);
    CHECK(s.interrupt_flags[0]==0x20000);W(0,0x04000214,4,0x20000);
    R(0,0x04000184,2,0x8505);CHECK(!s.interrupt_flags[0]);
    W(1,0x04000184,2,0x8004);W(1,0x04000188,4,0x11223344);
    CHECK(s.interrupt_flags[0]==0x40000);CHECK(s.interrupt_flags[1]==0x20000);
    W(0,0x04000214,4,0x40000);R(0,0x04100000,4,0x11223344);
    CHECK(s.count[1]==0);R(0,0x04100000,4,0x11223344);CHECK(s.control[0]&0x4000);
    W(0,0x04000184,2,0xc404);CHECK(!(s.control[0]&0x4000));
    W(1,0x04000188,4,0xaabbccdd);W(0,0x04000184,2,0x400);
    R(0,0x04100000,4,0xaabbccdd);R(0,0x04100000,4,0xaabbccdd);CHECK(s.count[1]==1);
    W(1,0x04000184,2,0x800c);CHECK(s.count[1]==0 && s.last_received[0]==0);
    R(0,0x04100000,4,0);W(0,0x04000188,4,123);CHECK(s.count[0]==0);
    W(0,0x04000184,2,0x8000);
    for(unsigned i=0;i<16;++i) { W(0,0x04000188,4,0x100+i); }
    W(0,0x04000188,4,0xdeadbeef);CHECK(s.count[0]==16 && (s.control[0]&0x4000));
    W(1,0x04000184,2,0x8000);
    for(unsigned i=0;i<16;++i) { R(1,0x04100000,4,0x100+i); }
    CHECK(s.count[0]==0);W(0,0x04000188,4,0x76543210);R(1,0x04100000,4,0x76543210);
    W(1,0x04000180,2,0x4a00);W(0,0x04000180,2,0x2300);
    R(0,0x04000180,2,0x30a);R(1,0x04000180,2,0x4a03);CHECK(s.interrupt_flags[1]&0x10000);
    W(0,0x04000210,4,0x40000);W(0,0x04000208,4,1);
    CHECK(ivalice_ipc_irq_line(&s,0)==1);W(0,0x04000214,4,0x40000);CHECK(ivalice_ipc_irq_line(&s,0)==0);
    /* Every occupancy pair, with either prior IRQ-enable latch: no empty-queue
     * assumption, and enabling receive IRQ must preserve existing IF bits. */
    for(unsigned a=0;a<=16;++a)for(unsigned b=0;b<=16;++b)for(unsigned enabled=0;enabled<2;++enabled) {
        memset(&s,0,sizeof(s));s.known=IVALICE_IPC_KNOWN_ALL;s.event_limit=4;
        s.count[0]=a;s.count[1]=b;s.control[0]=enabled?0x400:0;s.interrupt_flags[0]=0x80;
        W(0,0x04000184,2,0xc408);
        CHECK(s.count[0]==0 && s.count[1]==b && s.control[0]==0x8400);
        CHECK(s.interrupt_flags[0]==(0x80u|((b && !enabled)?0x40000u:0u)));
        CHECK(s.head[0]==0 && s.last_received[1]==0);
    }
    IvaliceIpcState before=s;
    CHECK(ivalice_ipc_write(&s,0,0x04000184,4,0)==IVALICE_IPC_UNSUPPORTED);
    CHECK(ivalice_ipc_write(&s,2,0x04000184,2,0)==IVALICE_IPC_UNSUPPORTED);
    CHECK(ivalice_ipc_write(&s,0,0x04000184,2,0x10)==IVALICE_IPC_UNSUPPORTED);
    CHECK(!memcmp(&s,&before,sizeof(s)));s.events=s.event_limit;
    CHECK(ivalice_ipc_write(&s,0,0x04000184,2,0)==IVALICE_IPC_LIMIT);
    s.count[0]=17;CHECK(ivalice_ipc_validate(&s)==IVALICE_IPC_INVALID_STATE);
    printf("IPC_CONTRACT_PASS %u checks\n",checks);return 0;
}
