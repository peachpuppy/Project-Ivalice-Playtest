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
/* v0.4.3 B + rework: 1 while a Unit Info card replaces the game's own windows, so the 16:9 picture is rendered without
   them (dev_geometry_set_presented_ui); 0 otherwise. */
/* Mode 3 supplies an unobscured formation for the Dispatch viewer only. */
int dev_window_presented_ui(const DevWindow*);
/* 1 while the window shows the single 16:9 picture: the game's full-screen pictures are then drawn for it wide
   (dev_geometry_set_full_pictures). 0 in every other view, and while the optional local title art is loaded. */
int dev_window_full_pictures(const DevWindow*);
/* 1 while this view shows a summon over both DS screens as one 16:9 scene (dev_geometry_set_scene_view). */
int dev_window_shows_scenes(const DevWindow*);
/* The finished picture's scene (dev_video_two_screen_scene) or NULL; called before dev_window_present_wide. */
void dev_window_scene(DevWindow*,const uint32_t* pixels,unsigned width,unsigned height);
/* v0.4.3: the presentation this frame's 16:9 rows were rendered for (dev_video_presented_ui_mode); called before
   dev_window_present_wide. */
void dev_window_presented_frame(DevWindow*,int mode,int shifted_dial);
/* The roster's floor beyond this picture's 16:9 frame (dev_video_roster_floor) or NULL; called before
   dev_window_present_wide. The pixels must stay until that call returns. */
void dev_window_roster_floor(DevWindow*,const uint32_t* pixels,unsigned frame_width);
/* The area map's location panel in this frame's 16:9 picture (dev_video_area_panel_top, -1: none) and the picture's
   brightness (dev_video_light); called before dev_window_present_wide. The clan page on the map uses both.
   `upper_light`: the upper screen's (dev_video_upper_light); the battle's turn order, name and Judge button follow it. */
void dev_window_area_panel(DevWindow*,int panel_top,int light,int upper_light);
/* Read-only view of ARM9 main RAM (0x02000000, 4 MiB) for presentation
 * panels that show game values (shop Buy details). The viewer never writes it. */
void dev_window_guest_ram(DevWindow*,const uint8_t* main_ram);
typedef int (*DevWindowBoardSource)(uint32_t* pixels);
void dev_window_board_source(DevWindow*,DevWindowBoardSource);
/* Change Equipment with Help open: where the game's Help window stands, as x, y, columns, rows, while the window wants
   the page under it (dev_geometry_set_page_under_help). 0: it does not. The source is dev_video_page_under_help. */
int dev_window_wants_page_under_help(const DevWindow*,int place[4]);
void dev_window_page_under_help_source(DevWindow*,DevWindowBoardSource);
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
