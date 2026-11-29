/* Project-owned checked native protocol support; no CPU interpreter/BIOS code. */
#ifndef IVALICE_NATIVE_CONTEXT_H
#define IVALICE_NATIVE_CONTEXT_H
#include "ivalice_ipc.h"
#include "ivalice_exmem.h"
#include <stddef.h>
#include <stdint.h>

#define IVN_MAX_FRAMES 8
#define IVN_MAX_EVENTS 256
#define IVN_N UINT32_C(0x80000000)
#define IVN_Z UINT32_C(0x40000000)
#define IVN_C UINT32_C(0x20000000)
#define IVN_V UINT32_C(0x10000000)
#define IVN_FLAGS UINT32_C(0xf0000000)
#define IVN_R 1u
#define IVN_W 2u
#define IVN_X 4u
#define IVN_UNKNOWN 0u
#define IVN_KNOWN 1u
#define IVN_OPAQUE 2u
#define IVN_SCRATCH 3u

typedef enum IvnResult {
    IVN_OK,IVN_DONE,IVN_BLOCKED,IVN_INVALID,IVN_UNSUPPORTED,IVN_UNKNOWN_VALUE,
    IVN_MEMORY,IVN_RETURN,IVN_LIMIT
} IvnResult;
typedef enum IvnEventKind {
    IVN_CALL,IVN_RETURNED,IVN_TAIL,IVN_DELAY_BEGIN,IVN_DELAY_END,IVN_IO_READ,IVN_IO_WRITE
} IvnEventKind;
typedef struct IvnFrame { uint32_t cpu,tag,mode,sp; } IvnFrame;
typedef struct IvnBank { uint32_t sp,lr,known,spsr,spsr_known,low,high; } IvnBank;
typedef struct IvaliceNativeCpuContext {
    uint32_t id,r[16],known,cpsr,flags_known;
    IvnBank banks[3]; /* System/User, IRQ, Supervisor. Other banks unsupported. */
    IvnFrame frames[IVN_MAX_FRAMES];
    uint32_t depth,frame_limit,blocked,halted;
    uint64_t steps,step_limit,memory_ops,memory_limit,delay_used,delay_limit,deadline;
    uint32_t continuation;
} IvaliceNativeCpuContext;
typedef struct IvnRegion {
    uint32_t physical,size;
    uint8_t *bytes,*state,*permissions;
} IvnRegion;
typedef struct IvnMap { uint32_t cpu,guest,physical,size,permissions; } IvnMap;
typedef struct IvnTarget { uint32_t cpu,pc,thumb,mode; } IvnTarget;
typedef struct IvnDelaySite {
    uint32_t enabled,cpu,pc,thumb,mode,instruction;
    /* Entire declared scratch partitions, not a guessed BIOS footprint. */
    uint32_t supervisor_low,supervisor_size,system_low,system_size;
} IvnDelaySite;

/* Explicit PC port API, not a BIOS-footprint/equivalence certificate. Version 0
 * disables it. No guest RAM/IPC writes or scratch exclusions are permitted. */
#define IVN_PORT_DELAY_V1 1u
typedef struct IvnPortDelaySite {
    uint32_t version,cpu,pc,thumb,mode,instruction,max_ticks;
} IvnPortDelaySite;
typedef struct IvnPortDelayPending {
    uint32_t active,depth,sp,lr,control;
    IvnFrame frames[IVN_MAX_FRAMES];
} IvnPortDelayPending;
typedef struct IvnEvent { uint32_t kind,cpu,pc,a,b;uint64_t time; } IvnEvent;
typedef struct IvnWorld {
    IvaliceNativeCpuContext cpu[2];
    IvaliceIpcState ipc;
    IvaliceExmemState exmem; /* All zero disables this separately supplied model. */
    IvnRegion *regions;size_t region_count;
    const IvnMap *maps;size_t map_count;
    const IvnTarget *targets;size_t target_count;
    IvnDelaySite delay;
    IvnPortDelaySite port_delay;
    IvnPortDelayPending port_pending;
    IvnEvent events[IVN_MAX_EVENTS];uint32_t event_count,event_limit;
    uint64_t now,time_limit,turns,turn_limit;
    uint32_t next_cpu,quantum[2],remaining,prepared,external_quiescent;
} IvnWorld;
typedef IvnResult (*IvnNativeStep)(IvnWorld*,unsigned,void*);

IvnResult ivn_validate(const IvnWorld*);
IvnResult ivn_prepare(IvnWorld*);
IvnResult ivn_read_reg(const IvnWorld*,unsigned,unsigned,uint32_t*);
IvnResult ivn_write_reg(IvnWorld*,unsigned,unsigned,uint32_t);
IvnResult ivn_read_flags(const IvnWorld*,unsigned,uint32_t,uint32_t*);
IvnResult ivn_write_flags(IvnWorld*,unsigned,uint32_t,uint32_t);
IvnResult ivn_read_memory(IvnWorld*,unsigned,uint32_t,unsigned,int,uint32_t*);
IvnResult ivn_write_memory(IvnWorld*,unsigned,uint32_t,unsigned,uint32_t);
/* Read-only preflight for one cooperative ARM SWP/SWPB. Native generated C
 * performs the exchange; this supplies no instruction result or guest write. */
IvnResult ivn_check_exchange(const IvnWorld*,unsigned,uint32_t,unsigned);
IvnResult ivn_mode_switch(IvnWorld*,unsigned,uint32_t);
IvnResult ivn_call(IvnWorld*,unsigned,uint32_t,uint32_t);
IvnResult ivn_tail(IvnWorld*,unsigned,uint32_t);
IvnResult ivn_bx_return(IvnWorld*,unsigned);
IvnResult ivn_return_to(IvnWorld*,unsigned,uint32_t);
IvnResult ivn_stack_save_unknown(IvnWorld*,unsigned,uint32_t);
IvnResult ivn_stack_restore_unknown(IvnWorld*,unsigned,uint32_t,unsigned);
IvnResult ivn_admit_arm_word(IvnWorld*,unsigned,uint32_t,uint32_t);
IvnResult ivn_check_instruction(const IvnWorld*,unsigned,uint32_t,unsigned,uint32_t);
IvnResult ivn_admit_instruction(IvnWorld*,unsigned,uint32_t,unsigned,uint32_t);
IvnResult ivn_delay_begin(IvnWorld*,unsigned,uint32_t);
IvnResult ivn_port_delay_check(const IvnWorld*,unsigned,uint32_t);
IvnResult ivn_port_delay_begin(IvnWorld*,unsigned,uint32_t);
IvnResult ivn_advance(IvnWorld*,uint64_t);
IvnResult ivn_ipc_access(IvnWorld*,unsigned,uint32_t,unsigned,int,uint32_t*);
/* Existing IPC route unchanged; EXMEM is separately opt-in. Output storage for
 * EXMEM must be separate from the world and all its guest/backing metadata. */
IvnResult ivn_io_access(IvnWorld*,unsigned,uint32_t,unsigned,int,uint32_t*);
IvnResult ivn_run(IvnWorld*,const IvnNativeStep[2],void*);
const char* ivn_result_name(IvnResult);
#endif
