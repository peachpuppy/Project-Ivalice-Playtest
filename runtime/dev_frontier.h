#ifndef IVALICE_DEV_FRONTIER_H
#define IVALICE_DEV_FRONTIER_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Address-only diagnostic; directory must exist and file must be fresh. */
int dev_copy_write(const char*,unsigned,uint32_t,unsigned,uint32_t,uint32_t,size_t);
int dev_copy_requested(void);
int dev_copy_write_requested(unsigned,uint32_t,unsigned,uint32_t,uint32_t,size_t);
#ifdef __cplusplus
}
#endif
#endif
