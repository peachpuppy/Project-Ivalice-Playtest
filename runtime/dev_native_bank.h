#ifndef IVALICE_DEV_NATIVE_BANK_H
#define IVALICE_DEV_NATIVE_BANK_H
#include "runtime_arm.h"
#include <stddef.h>
/* Sorted by (addr,thumb); equal keys are immutable code versions. */
typedef struct DevNativeBank {const NdsDispatchEntry* entries;unsigned count;unsigned (*compiled_cpu)(void);} DevNativeBank;
typedef int (*DevNativeBytesMatch)(unsigned,uint32_t,size_t,const uint8_t*);
typedef enum DevNativeSelection {
    DEV_NATIVE_MISSING,DEV_NATIVE_MATCH,DEV_NATIVE_CODE_CHANGED,
    DEV_NATIVE_DEPENDENCY_CHANGED,DEV_NATIVE_BAD_DEPENDENCIES,DEV_NATIVE_BAD_FUNCTION
} DevNativeSelection;
/* Storage must be disjoint from both input tables. At most65 versions/key. */
int dev_boot_merge_bank(DevNativeBank*,const DevNativeBank*,NdsDispatchEntry*,size_t);
/* No function-pointer cache: prove live code AND dependencies on every lookup. */
DevNativeSelection dev_native_select(const DevNativeBank*,unsigned,uint32_t,unsigned,
                                    DevNativeBytesMatch,const NdsDispatchEntry**);
/* Optional immutable-table index, CPU/owner bound. Build only after all merges.
 * Destroy before table storage is freed or modified in place. Pointer/count/CPU
 * identity changes automatically use the original selector. NULL always falls back.
 * Sparse 4KiB direct pages, at most32MiB per CPU.
 * Construction rejects unsupported/sparse layouts or allocation failure cleanly. */
typedef struct DevNativeIndex DevNativeIndex;
DevNativeIndex* dev_native_index_create(const DevNativeBank*,unsigned cpu);
void dev_native_index_destroy(DevNativeIndex*);
size_t dev_native_index_bytes(const DevNativeIndex*);
DevNativeSelection dev_native_select_indexed(const DevNativeIndex*,const DevNativeBank*,unsigned,
    uint32_t,unsigned,DevNativeBytesMatch,const NdsDispatchEntry**);
#endif
