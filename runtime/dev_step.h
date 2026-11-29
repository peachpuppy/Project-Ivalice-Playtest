#ifndef IVALICE_DEV_STEP_H
#define IVALICE_DEV_STEP_H
#include "dev_input.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Optional host-only command gate; never restores or decodes guest state. */
int dev_step_initialize(uint64_t final_replay_frame);
/* Call once per completed frame, after ordinary replay input is applied.
 * Returns zero for a clean close/timeout/bounded completion; inputs are released. */
int dev_step_frame(uint64_t frame,uint32_t* buttons,DevTouch* touch);
void dev_step_shutdown(void);
#ifdef __cplusplus
}
#endif
#endif
