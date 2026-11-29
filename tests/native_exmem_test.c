/* Authored complete parameters and field expectations, not game boot values. */
#include "ivalice_native_journal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do {++checks;if(!(x)){fprintf(stderr,"EXMEM_FAIL line=%d\n",__LINE__);exit(2);}} while(0)
#define OK(x) CHECK((x)==IVN_OK)
#define DEVICE_OK(x) CHECK((x)==IVALICE_EXMEM_OK)
static const struct {uint32_t initial[2],middle[2],final[2];} cases[]={
    {{0x0000,0x007f},{0x0800,0x087f},{0x0880,0x08ff}},
    {{0xa093,0xa0e4},{0xa893,0xa8e4},{0xa893,0xa8e4}},
    {{0x4855,0x482a},{0x4855,0x482a},{0x48d5,0x48aa}},
    {{0xe8ff,0xe881},{0xe8ff,0xe881},{0xe8ff,0xe881}}
};
static IvaliceExmemParameters parameters(unsigned k) {
    IvaliceExmemParameters p={IVALICE_EXMEM_DS_IDLE_V1,{cases[k].initial[0],cases[k].initial[1]},1};return p;
}
static void views(const IvaliceExmemState* s,const uint32_t wanted[2]) {
    IvaliceExmemState before=*s;
    for(unsigned c=0;c<2;++c) {uint32_t value=0xdeadbeef;DEVICE_OK(ivalice_exmem_read(s,c,IVALICE_EXMEM_ADDRESS,2,&value));CHECK(value==wanted[c]);}
    CHECK(!memcmp(&before,s,sizeof(before)));
}
static void device_tests(void) {
    IvaliceExmemState s={0};uint32_t value=0xdeadbeef;
    DEVICE_OK(ivalice_exmem_validate(&s));
    CHECK(ivalice_exmem_read(&s,0,IVALICE_EXMEM_ADDRESS,2,&value)==IVALICE_EXMEM_UNKNOWN_STATE && value==0xdeadbeef);
    CHECK(ivalice_exmem_write(&s,0,IVALICE_EXMEM_ADDRESS,2,0)==IVALICE_EXMEM_UNKNOWN_STATE);
    for(unsigned k=0;k<4;++k) {
        IvaliceExmemParameters p=parameters(k);DEVICE_OK(ivalice_exmem_init(&s,&p));views(&s,cases[k].initial);
        DEVICE_OK(ivalice_exmem_write(&s,0,IVALICE_EXMEM_ADDRESS,2,cases[k].middle[0]));views(&s,cases[k].middle);
        DEVICE_OK(ivalice_exmem_write(&s,0,IVALICE_EXMEM_ADDRESS,2,cases[k].final[0]));views(&s,cases[k].final);
        /* Ownership can move back while idle; other fields cannot change. */
        DEVICE_OK(ivalice_exmem_write(&s,0,IVALICE_EXMEM_ADDRESS,2,cases[k].initial[0]));views(&s,cases[k].initial);
    }
    for(unsigned control=0;control<14;++control) {
        IvaliceExmemParameters p=parameters(3);IvaliceExmemState before=s;
        if(control==0)p.profile=0;
        if(control==1)p.profile=2; /* DSi/other profiles not admitted. */
        if(control==2)p.cartridge_idle=0;
        if(control==3)p.cartridge_idle=2;
        if(control>=4 && control<=7)p.view[control&1]|=1u<<(control==7?12:control+4);
        if(control==8)p.view[0]|=0x10000;
        if(control>=9)p.view[1]^=1u<<(control==9?7:control==10?11:control==11?13:control==12?14:15);
        CHECK(ivalice_exmem_init(&s,&p)!=IVALICE_EXMEM_OK && !memcmp(&before,&s,sizeof(s)));
    }
    IvaliceExmemParameters p=parameters(3);DEVICE_OK(ivalice_exmem_init(&s,&p));
    CHECK(ivalice_exmem_init(NULL,&p)==IVALICE_EXMEM_INVALID_STATE);
    CHECK(ivalice_exmem_init(&s,NULL)==IVALICE_EXMEM_INVALID_STATE);
    for(unsigned control=0;control<18;++control) {
        unsigned c=0,n=2;uint32_t a=IVALICE_EXMEM_ADDRESS,v=p.view[0];
        if(control<2)c=control+1;
        if(control>=2 && control<=4)n=control==2?0:control==3?1:4;
        if(control>=5 && control<=7)a=control==5?IVALICE_EXMEM_ADDRESS-1:IVALICE_EXMEM_ADDRESS+(control==6?1u:2u);
        if(control>=8 && control<=14)v^=1u<<(control==8?0:control==9?8:control==10?10:control==11?12:control==12?13:control==13?14:15);
        if(control==15)v|=0x10000;
        if(control==16)s.cartridge_idle=0;
        if(control==17)s.local_timing[0]=0x80;
        IvaliceExmemState before=s;
        CHECK(ivalice_exmem_write(&s,c,a,n,v)!=IVALICE_EXMEM_OK && !memcmp(&before,&s,sizeof(s)));
        s.cartridge_idle=1;s.local_timing[0]=0x7f;
    }
    IvaliceExmemState before=s;value=0xdeadbeef;
    CHECK(ivalice_exmem_read(&s,2,IVALICE_EXMEM_ADDRESS,2,&value)==IVALICE_EXMEM_UNSUPPORTED && value==0xdeadbeef);
    CHECK(ivalice_exmem_read(&s,0,IVALICE_EXMEM_ADDRESS,2,NULL)==IVALICE_EXMEM_INVALID_STATE);
    CHECK(ivalice_exmem_read(&s,0,IVALICE_EXMEM_ADDRESS,2,&s.shared)==IVALICE_EXMEM_INVALID_STATE);
    CHECK(!memcmp(&before,&s,sizeof(s)));
    s.profile=0;CHECK(ivalice_exmem_validate(&s)==IVALICE_EXMEM_INVALID_STATE);
    s=(IvaliceExmemState){0};s.profile=99;CHECK(ivalice_exmem_validate(&s)==IVALICE_EXMEM_UNSUPPORTED);
    s=(IvaliceExmemState){0};s.profile=1;s.cartridge_idle=1;s.shared=0x100;
    CHECK(ivalice_exmem_validate(&s)==IVALICE_EXMEM_INVALID_STATE);
}
typedef struct Fixture {
    IvnWorld w;uint32_t words[16];uint8_t state[64],permissions[64];
    IvnRegion region;IvnMap maps[2];IvnTarget target;
    IvnEvent storage[8];IvnEventJournal journal;
} Fixture;
static void setup(Fixture* f,unsigned k,int pending) {
    memset(f,0,sizeof(*f));memset(f->words,0xa5,sizeof(f->words));
    memset(f->state,IVN_KNOWN,64);memset(f->permissions,IVN_R|IVN_W,64);
    f->region=(IvnRegion){0x1000,64,(uint8_t*)f->words,f->state,f->permissions};
    f->maps[0]=(IvnMap){0,0x1000,0x1000,64,3};f->maps[1]=f->maps[0];f->maps[1].cpu=1;
    f->target=(IvnTarget){0,0x1000,0,31};f->w.targets=&f->target;f->w.target_count=1;
    f->w.regions=&f->region;f->w.region_count=1;f->w.maps=f->maps;f->w.map_count=2;
    f->w.prepared=f->w.external_quiescent=1;f->w.quantum[0]=f->w.quantum[1]=1;
    f->w.time_limit=f->w.turn_limit=200;f->w.now=7;f->w.event_limit=8;
    f->w.ipc.known=IVALICE_IPC_KNOWN_ALL;f->w.ipc.event_limit=16;f->w.ipc.events=3;
    f->w.ipc.count[0]=1;f->w.ipc.queue[0][0]=17;f->w.ipc.count[1]=1;f->w.ipc.queue[1][0]=29;
    f->w.ipc.interrupt_flags[0]=0x100;f->w.ipc.interrupt_flags[1]=0x200;
    f->w.ipc.control[0]=0x8404;f->w.ipc.control[1]=0xc404;
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext* p=&f->w.cpu[c];p->id=c;p->cpsr=0xdf|IVN_C;p->flags_known=IVN_FLAGS;p->known=0xffff;
        p->r[15]=0x1000;p->step_limit=p->memory_limit=p->delay_limit=100;p->frame_limit=4;p->depth=3;
        p->steps=9;p->memory_ops=2;p->delay_used=5;
        for(unsigned b=0;b<3;++b) {p->banks[b].high=4;p->frames[b]=(IvnFrame){c,0x1004+4*b,31,0};}
    }
    if(pending) {
        f->w.port_delay=(IvnPortDelaySite){1,1,0x1000,1,31,0xdf03,100};
        f->w.cpu[1].blocked=1;f->w.cpu[1].deadline=100;f->w.cpu[1].continuation=0x1002;
        f->w.port_pending.active=1;f->w.port_pending.depth=3;f->w.port_pending.control=f->w.cpu[1].cpsr&255u;
        memcpy(f->w.port_pending.frames,f->w.cpu[1].frames,sizeof(f->w.port_pending.frames));
    }
    IvaliceExmemParameters p=parameters(k);DEVICE_OK(ivalice_exmem_init(&f->w.exmem,&p));
    f->storage[0]=(IvnEvent){IVN_CALL,0,0x1000,0x1004,0,1};f->storage[1]=(IvnEvent){IVN_CALL,1,0x1000,0x1004,0,2};
    f->journal=(IvnEventJournal){f->storage,7,2};
    f->w.events[0]=(IvnEvent){IVN_IO_WRITE,1,0x1000,0x04000180,0,3};f->w.event_count=1;
    OK(ivn_validate(&f->w));
}
static void rejected(Fixture* f,unsigned c,uint32_t a,unsigned n,int write,uint32_t* value,IvnResult wanted) {
    Fixture before=*f;uint32_t old=0;if(value)memcpy(&old,value,sizeof(old));
    IvnResult got=ivn_io_access(&f->w,c,a,n,write,value);
    uint32_t after=old;if(value)memcpy(&after,value,sizeof(after));
    if(got!=wanted)fprintf(stderr,"EXMEM_REJECT expected=%s actual=%s world_changed=%d output_changed=%d\n",
        ivn_result_name(wanted),ivn_result_name(got),memcmp(&before,f,sizeof(*f))!=0,after!=old);
    CHECK(got==wanted);
    CHECK(!memcmp(&before,f,sizeof(*f)) && after==old);
}
static void backing_alias_tests(void) {
    for(unsigned backing=0;backing<3;++backing)for(unsigned location=0;location<5;++location)for(unsigned op=0;op<2;++op) {
        Fixture f;setup(&f,0,1);
        uint8_t* address=location==0?(uint8_t*)&f.w.exmem:location==1?(uint8_t*)&f.w.cpu[0].memory_ops:
            location==2?(uint8_t*)&f.w.event_count:location==3?(uint8_t*)&f.w.events[1]:(uint8_t*)&f.w.cpu[0].r[0];
        f.region.size=sizeof(f.w.exmem);f.maps[0].size=f.maps[1].size=f.region.size;
        if(backing==0)f.region.bytes=address;
        if(backing==1)f.region.state=address;
        if(backing==2)f.region.permissions=address;
        /* External output is disjoint. First case reproduces the reviewed
         * writable latch / read-only guest-byte alias, not output aliasing. */
        memset(f.permissions,IVN_R,sizeof(f.permissions));
        uint32_t value=op?0xdeadbeef:0x0800;
        rejected(&f,0,IVALICE_EXMEM_ADDRESS,2,op?0:1,&value,IVN_INVALID);
    }
    printf("EXMEM_BACKING_ALIAS_PASS combinations=30 reads_writes=1\n");
}
static void set_backing(Fixture* f,unsigned backing,uint8_t* address,unsigned size) {
    f->region.size=size;f->maps[0].size=f->maps[1].size=size;
    if(backing==0)f->region.bytes=address;
    if(backing==1)f->region.state=address;
    if(backing==2)f->region.permissions=address;
}
static void positive_access(Fixture* f,int write) {
    Fixture before=*f;uint32_t value=write?0x0800:0xdeadbeef;
    OK(ivn_validate(&f->w));OK(ivn_io_access(&f->w,0,IVALICE_EXMEM_ADDRESS,2,write,&value));
    CHECK(value==(write?0x0800u:0u));
    if(write)before.w.exmem.shared=0x0800;
    ++before.w.cpu[0].memory_ops;++before.w.event_count;
    const IvnEvent* e=&f->w.events[1];CHECK(e->kind==(uint32_t)(write?IVN_IO_WRITE:IVN_IO_READ) && e->cpu==0 &&
        e->pc==0x1000 && e->a==IVALICE_EXMEM_ADDRESS && e->b==(write?0x0800u:0u) && e->time==7);
    memcpy(&before.w.events[1],e,sizeof(*e));CHECK(!memcmp(&before,f,sizeof(*f)));
}
static void layout_range_tests(void) {
    /* Enclosing object permits legal byte arithmetic before/after the world.
     * Half-open touching spans are valid; a single shared byte is not. */
    typedef struct Envelope {uint8_t prefix[32];Fixture fixture;} Envelope;
    for(unsigned backing=0;backing<3;++backing)for(unsigned edge=0;edge<4;++edge)for(unsigned write=0;write<2;++write) {
        Envelope envelope;memset(&envelope,backing==1?IVN_KNOWN:backing==2?IVN_R|IVN_W:0xa5,sizeof(envelope));
        Fixture* f=&envelope.fixture;setup(f,0,1);
        memset(f->words,backing==1?IVN_KNOWN:backing==2?IVN_R|IVN_W:0xa5,sizeof(f->words));
        size_t start=offsetof(Envelope,fixture)+offsetof(Fixture,w);
        size_t offset=edge==0?start-1:edge==1?start+sizeof(f->w)-1:edge==2?start-2:start+sizeof(f->w);
        set_backing(f,backing,(uint8_t*)&envelope+offset,2);
        Envelope before=envelope;
        if(edge<2) {
            uint32_t value=write?0x0800:0xdeadbeef;
            rejected(f,0,IVALICE_EXMEM_ADDRESS,2,(int)write,&value,IVN_INVALID);
            CHECK(!memcmp(&before,&envelope,sizeof(envelope)));
        } else {
            positive_access(f,(int)write);
            /* positive_access checks every fixture byte; prefix is backing too. */
            CHECK(!memcmp(before.prefix,envelope.prefix,sizeof(before.prefix)));
        }
    }
    for(unsigned backing=0;backing<3;++backing)for(unsigned write=0;write<2;++write) {
        Fixture f;setup(&f,0,1);set_backing(&f,backing,(uint8_t*)(UINTPTR_MAX-1),4);
        uint32_t value=write?0x0800:0xdeadbeef;
        rejected(&f,0,IVALICE_EXMEM_ADDRESS,2,(int)write,&value,IVN_INVALID);
    }
    for(unsigned array=0;array<3;++array)for(unsigned bad=0;bad<3;++bad)for(unsigned write=0;write<2;++write) {
        Fixture f;setup(&f,0,1);
        if(array==0) {
            if(bad==0)f.w.region_count=SIZE_MAX/sizeof(*f.w.regions)+1;
            if(bad==1)f.w.regions=(IvnRegion*)(UINTPTR_MAX-sizeof(*f.w.regions)+2);
            if(bad==2)f.w.regions=(IvnRegion*)&f.w;
        }
        if(array==1) {
            if(bad==0)f.w.map_count=SIZE_MAX/sizeof(*f.w.maps)+1;
            if(bad==1) {f.w.maps=(IvnMap*)(UINTPTR_MAX-sizeof(*f.w.maps)+2);f.w.map_count=1;}
            if(bad==2)f.w.maps=(IvnMap*)&f.w;
        }
        if(array==2) {
            if(bad==0)f.w.target_count=SIZE_MAX/sizeof(*f.w.targets)+1;
            if(bad==1)f.w.targets=(IvnTarget*)(UINTPTR_MAX-sizeof(*f.w.targets)+2);
            if(bad==2)f.w.targets=(IvnTarget*)&f.w;
        }
        uint32_t value=write?0x0800:0xdeadbeef;
        rejected(&f,0,IVALICE_EXMEM_ADDRESS,2,(int)write,&value,IVN_INVALID);
    }
    CHECK(ivn_validate(NULL)==IVN_INVALID);
    CHECK(ivn_validate((IvnWorld*)(UINTPTR_MAX-sizeof(IvnWorld)+2))==IVN_INVALID);
    for(unsigned write=0;write<2;++write) {
        Fixture f;setup(&f,0,1);f.w.targets=NULL;f.w.target_count=0;positive_access(&f,(int)write);
        /* The broader invariant does not enable EXMEM or alter valid old IPC. */
        setup(&f,0,0);f.w.exmem=(IvaliceExmemState){0};OK(ivn_validate(&f.w));
        IvnWorld old=f.w;uint32_t a=write?0x8000:0,b=a;
        OK(ivn_ipc_access(&old,0,0x04000184,2,(int)write,&a));OK(ivn_io_access(&f.w,0,0x04000184,2,(int)write,&b));
        CHECK(a==b);const IvnEvent* e=&old.events[1];const IvnEvent* actual=&f.w.events[1];
        CHECK(e->kind==actual->kind && e->cpu==actual->cpu && e->pc==actual->pc && e->a==actual->a && e->b==actual->b && e->time==actual->time);
        memcpy(old.events,f.w.events,sizeof(old.events));CHECK(!memcmp(&old,&f.w,sizeof(old)));
    }
    printf("EXMEM_LAYOUT_RANGE_PASS edges=24 backing_wrap=6 descriptor_controls=18 disabled_ipc_preserved=1\n");
}
static void context_tests(void) {
    for(unsigned k=0;k<4;++k) {
        Fixture f;setup(&f,k,1);Fixture before=f;
        OK(ivn_journal_reserve(&f.journal,&f.w,4));CHECK(!memcmp(&before,&f,sizeof(f)));
        uint32_t v=0;
        OK(ivn_io_access(&f.w,0,IVALICE_EXMEM_ADDRESS,2,0,&v));CHECK(v==cases[k].initial[0]);
        ++f.w.now;v=cases[k].middle[0];OK(ivn_io_access(&f.w,0,IVALICE_EXMEM_ADDRESS,2,1,&v));
        ++f.w.now;v=0;OK(ivn_io_access(&f.w,0,IVALICE_EXMEM_ADDRESS,2,0,&v));CHECK(v==cases[k].middle[0]);
        ++f.w.now;v=cases[k].final[0];OK(ivn_io_access(&f.w,0,IVALICE_EXMEM_ADDRESS,2,1,&v));
        views(&f.w.exmem,cases[k].final);
        const uint32_t values[]={cases[k].initial[0],cases[k].middle[0],cases[k].middle[0],cases[k].final[0]};
        for(unsigned i=0;i<4;++i) {
            IvnEvent wanted={i&1?IVN_IO_WRITE:IVN_IO_READ,0,0x1000,IVALICE_EXMEM_ADDRESS,values[i],7+i};
            const IvnEvent* e=&f.w.events[i+1];CHECK(e->kind==wanted.kind && e->cpu==wanted.cpu &&
                e->pc==wanted.pc && e->a==wanted.a && e->b==wanted.b && e->time==wanted.time);
        }
        /* Only EXMEM, CPU0 operation count, four observer records and explicit
         * test clock advances change. Every other byte includes pending state. */
        before.w.exmem=f.w.exmem;before.w.cpu[0].memory_ops+=4;before.w.now+=3;before.w.event_count+=4;
        memcpy(before.w.events+1,f.w.events+1,4*sizeof(IvnEvent));CHECK(!memcmp(&before,&f,sizeof(f)));
        IvnEvent expected[7];memcpy(expected,f.storage,2*sizeof(IvnEvent));memcpy(expected+2,f.w.events,5*sizeof(IvnEvent));
        OK(ivn_journal_drain(&f.journal,&f.w));CHECK(f.journal.count==7 && !f.w.event_count && !memcmp(expected,f.storage,sizeof(expected)));
        before.w.event_count=0;before.journal.count=7;memcpy(before.storage,expected,sizeof(expected));CHECK(!memcmp(&before,&f,sizeof(f)));
        OK(ivn_journal_drain(&f.journal,&f.w));CHECK(f.journal.count==7);
    }
    Fixture f;uint32_t v=0xdeadbeef;
    setup(&f,1,0);OK(ivn_io_access(&f.w,1,IVALICE_EXMEM_ADDRESS,2,0,&v));CHECK(v==cases[1].initial[1] && f.w.cpu[1].memory_ops==3);
    for(unsigned control=0;control<22;++control) {
        setup(&f,3,0);unsigned c=0,n=2;uint32_t a=IVALICE_EXMEM_ADDRESS;int write=0;v=cases[3].initial[0];IvnResult want=IVN_UNSUPPORTED;
        if(control==0) {f.w.exmem=(IvaliceExmemState){0};want=IVN_UNKNOWN_VALUE;}
        if(control==1) {f.w.exmem.cartridge_idle=0;want=IVN_INVALID;}
        if(control==2) {c=1;write=1;}
        if(control==3) {c=2;want=IVN_INVALID;}
        if(control==4)n=1;
        if(control==5)n=4;
        if(control==6)++a;
        if(control==7) {write=1;v^=1;}
        if(control==8) {write=1;v^=0x8000;}
        if(control==9) {write=1;v^=0x2000;}
        if(control==10) {write=1;v^=0x4000;}
        if(control==11) {write=1;v|=0x100;}
        if(control==12) {write=1;v|=0x10000;}
        if(control==13) {f.w.cpu[0].memory_ops=f.w.cpu[0].memory_limit;want=IVN_LIMIT;}
        if(control==14) {f.w.event_count=f.w.event_limit;want=IVN_LIMIT;}
        if(control==15) {write=1;f.w.cpu[0].memory_ops=f.w.cpu[0].memory_limit;want=IVN_LIMIT;v&=~0x880u;}
        if(control==16) {write=1;f.w.event_count=f.w.event_limit;want=IVN_LIMIT;v&=~0x880u;}
        if(control==17) {write=2;want=IVN_INVALID;}
        if(control==18) {f.w.prepared=0;want=IVN_INVALID;}
        if(control==19) {f.w.cpu[0].blocked=1;want=IVN_BLOCKED;}
        if(control==20) {f.w.ipc.master_enable[0]=1;want=IVN_UNSUPPORTED;}
        if(control==21) {f.w.external_quiescent=0;want=IVN_INVALID;}
        rejected(&f,c,a,n,write,&v,want);
    }
    setup(&f,0,1);rejected(&f,0,IVALICE_EXMEM_ADDRESS,2,0,NULL,IVN_INVALID);
    uint32_t* aliases[]={&f.w.cpu[0].r[0],&f.words[0],(uint32_t*)f.state,(uint32_t*)f.permissions,&f.region.physical,&f.maps[0].guest,&f.target.pc};
    for(unsigned i=0;i<sizeof(aliases)/sizeof(aliases[0]);++i)rejected(&f,0,IVALICE_EXMEM_ADDRESS,2,0,aliases[i],IVN_INVALID);
    /* Old IPC entry does not gain EXMEM permission. Generic I/O preserves old
     * IPC behavior exactly, whether EXMEM is enabled or absent. */
    setup(&f,0,0);Fixture before=f;v=0xdeadbeef;
    CHECK(ivn_ipc_access(&f.w,0,IVALICE_EXMEM_ADDRESS,2,0,&v)==IVN_UNSUPPORTED && v==0xdeadbeef && !memcmp(&f,&before,sizeof(f)));
    IvnWorld old=f.w;uint32_t a=0,b=0;OK(ivn_ipc_access(&old,0,0x04000184,2,0,&a));OK(ivn_io_access(&f.w,0,0x04000184,2,0,&b));
    CHECK(a==b);const IvnEvent* e=&old.events[1];const IvnEvent* actual=&f.w.events[1];
    CHECK(e->kind==actual->kind && e->cpu==actual->cpu && e->pc==actual->pc && e->a==actual->a && e->b==actual->b && e->time==actual->time);
    /* Event padding is unspecified C storage, not observable guest state. */
    memcpy(old.events,f.w.events,sizeof(old.events));CHECK(!memcmp(&old,&f.w,sizeof(old)));
    for(unsigned control=0;control<9;++control) {
        setup(&f,0,1);IvnResult want=IVN_LIMIT;
        if(control==0)f.journal.capacity=6;
        if(control==1)f.w.event_limit=4;
        if(control==2)f.journal.count=f.journal.capacity;
        if(control==3) {f.w.events[0].time=f.w.now+1;want=IVN_INVALID;}
        if(control==4) {f.journal.events=f.w.events;want=IVN_INVALID;}
        if(control==5) {f.journal.count=8;want=IVN_INVALID;}
        if(control==6) {f.storage[0].time=f.w.now+1;want=IVN_INVALID;}
        if(control==7) {f.storage[0].cpu=2;want=IVN_INVALID;}
        if(control==8) {f.storage[0].time=3;want=IVN_INVALID;}
        before=f;CHECK(ivn_journal_reserve(&f.journal,&f.w,4)==want && !memcmp(&before,&f,sizeof(f)));
    }
    setup(&f,0,1);f.journal.capacity=2;before=f;
    CHECK(ivn_journal_drain(&f.journal,&f.w)==IVN_LIMIT && !memcmp(&before,&f,sizeof(f)));
}
int main(int argc,char** argv) {
    if(argc>1 && !strcmp(argv[1],"--backing-alias")) {backing_alias_tests();return 0;}
    device_tests();context_tests();backing_alias_tests();layout_range_tests();
    printf("EXMEM_CONTRACT_PASS fixtures=4 checks=%u authored_only=1\n",checks);return 0;
}
