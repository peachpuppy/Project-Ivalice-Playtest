#ifndef IVALICE_DEV_INPUT_REPLAY_H
#define IVALICE_DEV_INPUT_REPLAY_H
#include <stdint.h>
#include <stdio.h>
#include "dev_input.h"
/* Each row replaces the previous state: frame buttons [lower-screen x y].
 * The final row must release all buttons and the stylus. */
#define DEV_INPUT_REPLAY_MAX_EVENTS 8192u
typedef struct DevInputReplay {
    struct {uint64_t frame;uint32_t buttons;DevTouch touch;} events[DEV_INPUT_REPLAY_MAX_EVENTS];
    unsigned count,next;
    uint32_t buttons;
    DevTouch touch;
} DevInputReplay;
int dev_input_replay_read(DevInputReplay*,FILE*);
int dev_input_replay_step(DevInputReplay*,uint64_t);
/* Optional observation stop after all events, including the final release.
 * A zero tail disables it; this never changes input or guest state. */
int dev_input_replay_observed(const DevInputReplay*,uint64_t,unsigned);
#endif
