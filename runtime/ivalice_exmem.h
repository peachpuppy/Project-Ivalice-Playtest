/* Project-owned DS-only ownership latch contract. No cartridge/timing model. */
#ifndef IVALICE_EXMEM_H
#define IVALICE_EXMEM_H
#include <stdint.h>

#define IVALICE_EXMEM_DS_IDLE_V1 1u
#define IVALICE_EXMEM_ADDRESS UINT32_C(0x04000204)

/* Complete, explicitly supplied views; never inferred boot/reset values.
 * cpu 0 is ARM9, cpu 1 is ARM7. Idle includes both slots and their transfers. */
typedef struct IvaliceExmemParameters {
    uint32_t profile,view[2],cartridge_idle;
} IvaliceExmemParameters;
typedef struct IvaliceExmemState {
    uint32_t profile,local_timing[2],shared,cartridge_idle;
} IvaliceExmemState;
typedef enum IvaliceExmemResult {
    IVALICE_EXMEM_OK,IVALICE_EXMEM_UNKNOWN_STATE,IVALICE_EXMEM_INVALID_STATE,
    IVALICE_EXMEM_UNSUPPORTED
} IvaliceExmemResult;

/* All-zero state is valid but disabled; accesses reject. No implicit defaults.
 * Failed operations leave state/output unchanged. Output must not alias state. */
IvaliceExmemResult ivalice_exmem_init(IvaliceExmemState*,const IvaliceExmemParameters*);
IvaliceExmemResult ivalice_exmem_validate(const IvaliceExmemState*);
IvaliceExmemResult ivalice_exmem_read(const IvaliceExmemState*,unsigned,uint32_t,unsigned,uint32_t*);
IvaliceExmemResult ivalice_exmem_write(IvaliceExmemState*,unsigned,uint32_t,unsigned,uint32_t);
#endif
