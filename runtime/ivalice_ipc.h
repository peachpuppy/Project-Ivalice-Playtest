/* Project-owned bounded IPC model. No upstream implementation is incorporated. */
#ifndef IVALICE_IPC_H
#define IVALICE_IPC_H
#include <stdint.h>
#define IVALICE_IPC_KNOWN_ALL 0x49504331u
typedef struct IvaliceIpcState {
    uint32_t known,queue[2][16],count[2],head[2],last_received[2];
    uint32_t control[2],sync[2],interrupt_flags[2],interrupt_enable[2],master_enable[2];
    uint32_t events,event_limit;
} IvaliceIpcState;
typedef enum IvaliceIpcResult {
    IVALICE_IPC_OK=0,IVALICE_IPC_UNKNOWN_STATE,IVALICE_IPC_INVALID_STATE,
    IVALICE_IPC_UNSUPPORTED,IVALICE_IPC_LIMIT
} IvaliceIpcResult;
IvaliceIpcResult ivalice_ipc_validate(const IvaliceIpcState* s);
IvaliceIpcResult ivalice_ipc_read(IvaliceIpcState* s,unsigned cpu,uint32_t address,unsigned width,uint32_t* value);
IvaliceIpcResult ivalice_ipc_write(IvaliceIpcState* s,unsigned cpu,uint32_t address,unsigned width,uint32_t value);
int ivalice_ipc_irq_line(const IvaliceIpcState* s,unsigned cpu);
/* Raw guest IME halfword/word writes ignore reserved bits. */
IvaliceIpcResult ivalice_ipc_write_raw(IvaliceIpcState*,unsigned,uint32_t,unsigned,uint32_t);
#endif
