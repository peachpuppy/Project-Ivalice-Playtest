#ifndef IVALICE_DEV_VIDEO_H
#define IVALICE_DEV_VIDEO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
[[noreturn]]
#else
_Noreturn
#endif
void dev_fail(const char*);
void dev_video_reset(void);
/* Reset clears the callback. It runs once on entry to scanline 192. */
void dev_video_set_hblank_callback(void (*callback)(void)); /* ARM9 visible scanlines */
void dev_video_set_vblank_callback(void (*callback)(void));
void dev_video_shutdown(void);
double dev_elapsed_seconds(void);
/* Exclude only a measured host command-wait interval from development watchdogs. */
void dev_video_exclude_host_pause(uint64_t nanoseconds);
int dev_set_wall_seconds(unsigned);
/* Player session only (run_dev_boot.py --player-session): no wall-time limit at all. */
void dev_set_wall_unlimited(void);
double dev_wall_seconds(void);
void dev_video_time(uint64_t);
uint64_t dev_video_frames(void);
const uint32_t* dev_video_presented_screen(unsigned screen);
/* Developer diagnostic (IVALICE_DEV_VRAM_DUMP=1 with the RAM dump): both 2D engines' BG and OBJ tile
 * memory, palettes and OAM to <dir>/vram-<frame>-<engine>-<part>.bin. Read-only. */
void dev_video_dump_vram(const char* dir,unsigned long long frame);
/* A display effect may enter the wings only after wide presentation opens. */
int dev_video_wide_effect_visible(void);
/* Presentation-only: the screen as the 2D engine's adaptive compositor widens
 * it (IVALICE_DEV_WIDE); width 256 (the native framebuffer) otherwise. */
const uint32_t* dev_video_presented_wide(unsigned screen,unsigned* width);
/* v0.4.3: the presentation the last completed frame's 16:9 rows were rendered for (dev_geometry_presented_mode). */
int dev_video_presented_ui_mode(void);
/* Completed picture: 0 no map dial, 1 shifted wide, 2 native position. */
int dev_video_shifted_dial(void);
/* Presentation-only internal render scale (IVALICE_DEV_RENDER_SCALE=2..4, default 1 = off): the
 * presented lower screen at that many times the DS resolution. Pixels that show the 3D layer
 * unchanged come from the sharper 3D render; all others (2D layers, blends) are enlarged with
 * nearest neighbour. The returned buffer is borrowed until the next scaled presentation.
 * Capture masks and per-pixel diagnostics are generated only by the capture path.
 * With the setting at 1 it returns NULL and nothing is drawn. */
const uint32_t* dev_video_presented_scaled(const uint32_t* native,unsigned native_width,
                                          unsigned* width,unsigned* height);
unsigned dev_video_render_scale(void);
int dev_video_address(unsigned,uint32_t);
void dev_video_write(unsigned,uint32_t,uint32_t,unsigned);
uint32_t dev_video_read(unsigned,uint32_t,unsigned);
void dev_video_capture(const char*);
void dev_video_capture_presented(const char*);
void dev_video_capture_step_pair(const char*);
void dev_video_capture_checkpoint_if_requested(void);
#ifdef __cplusplus
}
#endif
#endif
