#ifndef IVALICE_DEV_MATH_H
#define IVALICE_DEV_MATH_H
#include <stdint.h>
typedef struct DevMath {
    uint64_t numerator,denominator,quotient,remainder,param;
    uint64_t pending_quotient,pending_remainder,time,div_deadline,sqrt_deadline;
    uint32_t root,pending_root;
    unsigned div_mode,sqrt_mode,div_busy,sqrt_busy,div_zero;
    /* Native mode (opt-in, set after dev_math_reset): every result is
     * available in the same write that starts it, so the busy bits are never
     * seen set. Results are bit-identical; only their timing differs. */
    unsigned immediate;
    uint64_t divisions,roots; /* operations started (both modes) */
} DevMath;
void dev_math_reset(DevMath*);
int dev_math_address(uint32_t);
int dev_math_read(const DevMath*,unsigned,uint32_t,unsigned,uint32_t*);
int dev_math_write(DevMath*,unsigned,uint32_t,unsigned,uint32_t);
/* Absolute 33MHz system ticks; results become visible at a scheduler boundary. */
int dev_math_advance(DevMath*,uint64_t);
#endif
