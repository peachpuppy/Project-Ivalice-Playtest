/* Project-owned native checkpoint view. Borrowed buffers remain owned by caller.
 * No serialized expectation is substituted for the actual producer state. */
#ifndef IVALICE_NATIVE_HANDOFF_H
#define IVALICE_NATIVE_HANDOFF_H
#include "ivalice_ipc.h"
#include <stddef.h>
#include <stdint.h>
typedef struct IvaliceNativeHandoffRegion {
    uint32_t guest,size;
    const uint8_t *bytes,*initialized;
} IvaliceNativeHandoffRegion;
typedef struct IvaliceNativeHandoff {
    uint32_t cpu,registers[16],cpsr,known,flags_known;
    uint32_t depth,return_tags[8],return_sp[8],return_modes[8];
    uint64_t instructions;
    const IvaliceIpcState* ipc;
    const IvaliceNativeHandoffRegion* regions;
    size_t region_count;
} IvaliceNativeHandoff;
/* Invoked only AFTER all producer CPU, RAM, mask, guard, event and bound checks.
 * Consumer must copy borrowed data before returning; no retained pointer lease. */
void ivalice_native_handoff(const IvaliceNativeHandoff*);
#endif
