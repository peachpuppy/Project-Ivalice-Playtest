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
/* The upper DS screen's 256-colour backgrounds as 256x192 texels (BGR555, bit 15 set), without the screen's own
 * brightness. 0 when that screen is built in another way. Read only; for the window's 16:9 title. */
int dev_video_upper_picture(uint16_t* texels);
/* Developer diagnostic (IVALICE_DEV_VRAM_DUMP=1 with the RAM dump): both 2D engines' BG and OBJ tile
 * memory, palettes and OAM to <dir>/vram-<frame>-<engine>-<part>.bin. Read-only. */
void dev_video_dump_vram(const char* dir,unsigned long long frame);
/* A display effect may enter the wings only after wide presentation opens. */
int dev_video_wide_effect_visible(void);
/* Presentation-only: the screen as the 2D engine's adaptive compositor widens
 * it (IVALICE_DEV_WIDE); width 256 (the native framebuffer) otherwise. */
const uint32_t* dev_video_presented_wide(unsigned screen,unsigned* width);
/* Window only. Keep edge dialogue visible over black through the scene fade. */
const uint32_t* dev_video_window_wide(unsigned* width);
/* v0.4.3: the presentation the last completed frame's 16:9 rows were rendered for (dev_geometry_presented_mode). */
int dev_video_presented_ui_mode(void);
/* The Unit Info roster's own floor going on beyond this picture's 16:9 frame (dev_roster_floor.hpp): 384x216 pixels with
 * the frame `frame_width` columns wide at (0,24), only those outside the frame are filled in. NULL: no such floor here. */
const uint32_t* dev_video_roster_floor(unsigned* frame_width);
/* Read the middle 256 x 192 pixels of the completed 3-D plane, before
   overlays. Only the Dispatch viewer requests this for a covered board. */
int dev_video_dispatch_board(uint32_t* pixels);
/* The completed picture's lower screen without the open Help box (dev_geometry_set_page_under_help), 256 x 192.
   0: this picture has none. */
int dev_video_page_under_help(uint32_t* pixels);
/* A summon over both DS screens (dev_two_screen_scene.hpp): the whole scene in 16:9, 0xRRGGBB, or NULL when the
 * completed picture is an ordinary one. The pixels stay until the next picture is completed. */
const uint32_t* dev_video_two_screen_scene(unsigned* width,unsigned* height);
/* Completed picture: 0 no map dial, 1 shifted wide, 2 native position. */
int dev_video_shifted_dial(void);
/* Completed picture: the DS row of the area map's location panel (dev_geometry_area_panel_top), or -1. */
int dev_video_area_panel_top(void);
/* Completed picture: the lower screen's brightness as the game faded it: 0 black, 16 its own colours, 32 white. */
int dev_video_light(void);
/* The same for the upper screen. A screen that fades only some of its layers counts as not faded. */
int dev_video_upper_light(void);
/* Presentation-only internal render scale (IVALICE_DEV_RENDER_SCALE=2..4, default 1 = off): the
 * presented lower screen at that many times the DS resolution. Pixels that show the 3D layer
 * unchanged come from the sharper 3D render; all others (2D layers, blends) are enlarged with
 * nearest neighbour. The returned buffer is borrowed until the next scaled presentation.
 * Capture masks and per-pixel diagnostics are generated only by the capture path.
 * With the setting at 1 it returns NULL and nothing is drawn. */
const uint32_t* dev_video_presented_scaled(const uint32_t* native,unsigned native_width,
                                          unsigned* width,unsigned* height);
/* The same for the live window, which comes after the VBlank swap: the 3D engine has the next picture's pieces then, so
 * the sharper one has to be ready already. The first request has the following pictures prepared. */
const uint32_t* dev_video_window_scaled(const uint32_t* native,unsigned native_width,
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
