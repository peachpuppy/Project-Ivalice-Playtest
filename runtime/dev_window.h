#ifndef IVALICE_DEV_WINDOW_H
#define IVALICE_DEV_WINDOW_H
#include <stdint.h>
#include "dev_input.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct DevWindow DevWindow;
int dev_window_requested(void);
/* Pull at most the requested number of interleaved stereo S16 frames. */
typedef unsigned (*DevWindowReadAudio)(int16_t*,unsigned);
DevWindow* dev_window_create(DevWindowReadAudio);
int dev_window_poll(DevWindow*,uint32_t* buttons);
DevTouch dev_window_touch(const DevWindow*);
int dev_window_present(DevWindow*,const uint32_t* upper,const uint32_t* lower,uint64_t frame);
/* Same, plus the lower screen widened by the adaptive compositor (`lower_wide`,
 * lower_width x 192; may equal `lower` with width 256). Presentation only. */
/* ui_groups: the battle HUD pieces the runtime moved in this wide frame
 * (dev_geometry_ui_groups), ui_count x {x0,y0,x1,y1,dx} in DS middle
 * coordinates; used to map clicks back to the game's own positions. */
int dev_window_present_wide(DevWindow*,const uint32_t* upper,const uint32_t* lower,
                            const uint32_t* lower_wide,unsigned lower_width,
                            const int* ui_groups,unsigned ui_count,uint64_t frame);
/* 1 while the viewer shows a widescreen battle (the runtime then moves the
 * battle HUD pieces to the widened edges). */
int dev_window_wide_hud(const DevWindow*);
/* Read-only view of ARM9 main RAM (0x02000000, 4 MiB) for presentation
 * panels that show game values (shop Buy details). The viewer never writes it. */
void dev_window_guest_ram(DevWindow*,const uint8_t* main_ram);
/* Optional fine rendering of the lower game picture. Called only by viewers
 * that can display it. The source must describe this frame, in native pixels. */
typedef const uint32_t* (*DevWindowScaledSource)(const uint32_t*,unsigned,unsigned*,unsigned*);
void dev_window_scaled_source(DevWindow*,DevWindowScaledSource,unsigned scale);
/* Player save states (F5 / F8 or the State menu): 0 none, 1 save, 2 load. Each
 * request is returned once; the runtime acts on it between two game turns. */
unsigned dev_window_take_state_request(DevWindow*);
/* Start a new presentation timeline after a successful machine restore. */
void dev_window_snapshot_loaded(DevWindow*);
/* A short message over the play view (about 2.5 s), e.g. "State saved". */
void dev_window_notice(DevWindow*,const char* text);
void dev_window_destroy(DevWindow*);
#ifdef __cplusplus
}
#endif
#endif
