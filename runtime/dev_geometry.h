#ifndef IVALICE_DEV_GEOMETRY_H
#define IVALICE_DEV_GEOMETRY_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int dev_geometry_enabled(void);
const uint8_t* dev_terrain_memory(uint32_t address,unsigned bytes);
int dev_geometry_wide_effect_active(void);
void dev_geometry_reset(void);
void dev_geometry_shutdown(void);
int dev_geometry_address(unsigned,uint32_t);
uint32_t dev_geometry_read(uint32_t,unsigned);
void dev_geometry_write(uint32_t,uint32_t,unsigned);
void dev_geometry_power(uint16_t);
void dev_geometry_time(uint64_t); /* ARM9 cycles; monotonic/clamped */
void dev_geometry_raster(unsigned);
void dev_geometry_frame(void);
const uint32_t* dev_geometry_line(int);
const uint32_t* dev_geometry_attributes(int);
/* Presentation-only widescreen (IVALICE_DEV_WIDE): the 3D engine renders
 * `width` pixels (256..448, even) with a wider horizontal field of view at the
 * native pixel scale. dev_geometry_line() and dev_geometry_attributes() keep
 * returning the middle 256 pixels (what the guest's 2D engine and captures
 * use); dev_geometry_wide_line() returns the whole line for the host. */
void dev_geometry_set_width(unsigned width);
unsigned dev_geometry_width(void);
const uint32_t* dev_geometry_wide_line(int);
/* A summon over both DS screens (dev_two_screen_scene.hpp) is drawn in the width of the whole scene, which is wider
 * than the 16:9 picture of one screen. dev_geometry_width() and the lines above keep giving the normal 16:9 picture:
 * the middle of the wider one.
 * dev_geometry_set_scene(1), called before the VBlank swap: the next picture belongs to such a scene.
 * dev_geometry_set_scene_view(): the window shows its 16:9 view (1) or another one (0).
 * dev_geometry_shows_scenes(): 1 while somebody looks at scenes in 16:9: that view, or IVALICE_DEV_WIDE_SCENES=1 in a
 * run without a window.
 * dev_geometry_scene_line(): the whole row of the picture just finished, or NULL if it had the normal width. */
void dev_geometry_set_scene(int on);
void dev_geometry_set_scene_view(int on);
int dev_geometry_shows_scenes(void);
const uint32_t* dev_geometry_scene_line(int);
/* Presentation-only internal render scale (runtime/dev_render_scale.hpp): the polygon list of
 * the picture just composed, drawn again at `scale` (1..4) times the DS resolution by the same
 * software rasterizer, in tiles. Call between the last scanline and the VBlank swap. Returns
 * (width*scale) x (192*scale) pixels in the 3D colour format, or NULL when the frame is refused
 * (*refused says why). The guest never reads it. */
const uint32_t* dev_geometry_scaled_frame(unsigned scale,unsigned* width,unsigned* height,unsigned* refused);
/* The same for the live window, which asks after the VBlank swap: the sharper version of the picture that is complete,
 * drawn beside the game (runtime/dev_fine_picture.hpp), dev_geometry_width()*scale columns wide. `rows` gets its DS-sized
 * 3D rows, dev_geometry_width() columns each. Asking once has the next pictures prepared. NULL: this one was not,
 * and the window shows it as the game drew it, because the engine could only redraw the next one. */
const uint32_t* dev_geometry_finished_fine_picture(unsigned scale,const uint32_t** rows);
/* The first rows of the 16:9 picture, as many as `rows` says, with the map pieces that cross the upper edge one row
 * higher than the DS draws them (runtime/dev_top_edge.hpp). NULL when dev_geometry_wide_line() is right everywhere. A
 * second thread draws them: ask late, with the last row of the picture, because this waits for it. `width` is the
 * caller's: NULL too if the rows were drawn with another one. */
const uint32_t* dev_geometry_top_rows_in_step(unsigned width, unsigned* rows);
/* Self-test: draws the same frame through the tile path at scale 1 and counts the pixels that
 * differ from the game's own 3D picture (0 = the tile path is exact). */
unsigned long long dev_geometry_scaled_check(void);
void dev_geometry_scaled_report(void);
/* Diagnostic: the 8-bit-texel sprite textures of the current polygon list, as text (dev_render_scale.hpp). */
void dev_geometry_sprite_dump(const char* path);
void dev_geometry_xpos(uint16_t);
uint16_t dev_geometry_get_xpos(void);
unsigned dev_geometry_polygons(void);
/* Widescreen battle HUD (presentation only). The battle interface is drawn as
 * screen-space 3D cards in front of everything (polygon depth below the
 * world's). With a shift of `extra` (> 0, the side width in DS px), each
 * frame's cards are grouped (overlapping or touching cards form one piece) and
 * pieces anchored to only the left or only the right DS edge are moved `extra`
 * px outward just before the frame is rasterised; 0 = off. The geometry engine
 * and everything the game can read are unchanged; only the picture moves.
 * dev_geometry_ui_groups() lists the last frame's moved pieces (DS middle
 * coordinates, inclusive box, dx) so the viewer can map clicks back. */
typedef struct DevUiGroup {int x0,y0,x1,y1,dx;} DevUiGroup;
void dev_geometry_set_ui_shift(unsigned extra);
/* Read-only main RAM (4 MiB at 0x02000000), or NULL: the window list tells which edge an opening
 * window belongs to before it reaches it (dev_ui_windows.hpp). */
void dev_geometry_set_guest_ram(const uint8_t* main_ram);
/* v0.4.3 B + rework: 1 while a Unit Info card is up: the 16:9 picture (only) is rendered without the game's windows the
 * card replaces, and with the game's portrait and HP card at the 16:9 left edge; 2 for the plain Unit Info roster: only
 * that left-edge move. The guest's own render is unchanged. 0 off.
 * With 1 the request may carry room for a taller panel or a step to the right (scene_room::pack, dev_scene_room.hpp). */
void dev_geometry_set_presented_ui(int mode);
/* 1: the window shows the 16:9 picture, so the game's full-screen pictures (dev_full_picture.hpp) are drawn
 * for it a second time, wide. 0 (the default, and every headless run): nothing is drawn or measured. */
void dev_geometry_set_full_pictures(int on);
/* The page under the game's open Help box: from the next picture on, the lower screen is drawn once more without the
 * Help window at this place (dev_page_under_help.hpp). 0 columns: nothing. dev_geometry_page_under_help_line() returns
 * the DS's 256 pixels of a row in the 3D colour format, or NULL when this picture has none. */
void dev_geometry_set_page_under_help(int x,int y,int columns,int rows);
const uint32_t* dev_geometry_page_under_help_line(int y);
/* Every presentation has its number here and nowhere else; dev_geometry_roster_scenes.hpp does not compile when two
 * are the same. */
enum {
    dev_unit_info_mode=1,
    dev_plain_roster_mode=2,
    dev_dispatch_mode=3,
    dev_full_picture_mode=4,
    /* The live scene with no window, word or card of the game's at all. A card of ours slides over it. */
    dev_bare_scene_mode=5,
    /* The live field of a battle and the unit's portrait card, without the game's windows. The pages of a battle's
     * Unit Info lie over it. */
    dev_battle_unit_mode=6
};
/* The presentation the current 16:9 rows were rendered for (0 none, 1 card, 2 plain roster, 3 Dispatch board,
 * dev_full_picture_mode, dev_bare_scene_mode, dev_battle_unit_mode), and the room it was drawn with
 * (scene_room::pack). */
int dev_geometry_presented_mode(void);
/* 1: dev_geometry_wide_line() has the rows of this picture only when all of them are finished, so ask for them last. */
int dev_geometry_wide_rows_come_last(void);
/* Dial metadata for this picture: 0 absent, 1 shifted wide, 2 native map. */
int dev_geometry_shifted_dial(void);
/* The area map's location panel in this picture, as the 16:9 view lays it out: the DS row of its top edge, or -1
 * without one (other pages, no 16:9 HUD). Read only; the clan page on the map stands on it. */
int dev_geometry_area_panel_top(void);
unsigned dev_geometry_ui_groups(const DevUiGroup** groups);
/* Widescreen battle backdrop (IVALICE_DEV_WIDE_BACKDROP=1 with IVALICE_DEV_WIDE;
 * presentation only). Far screen-space background quads that end exactly at
 * the old DS edges are stretched to the widened edges before rasterising
 * (vertical-gradient bands keep their colours; tiled textures keep their
 * scale and repeat). dev_geometry_backdrop_enabled() is 1 with these or with
 * the widened effects. dev_geometry_backdrop_ids() gives the opaque and
 * translucent polygon IDs (bit masks) of the pieces stretched for the frame
 * about to be drawn, and the clear plane's ID; dev_geometry_wide_attributes()
 * is a whole 16:9 row of attributes. Nothing in the program uses these three
 * at present. */
int dev_geometry_backdrop_enabled(void);
/* ws6: nonzero when the list being drawn may be shown 16:9: it has battle/town
 * terrain (polygons at 13.7M .. backdrop depth) or the area map's frame
 * (dev_ui::is_frame_border on both sides), which lay_out_displays then moves outward. */
unsigned dev_geometry_wide_scene(void);
/* v0.4: screen cards at least 64 px wide (dialogue boxes, banners) in the list just swapped in. */
unsigned dev_geometry_stage_cards(void);
/* v0.4: the list just swapped in had a whole-screen layer widened (intro shaft); its BG3 light may extend too. */
int dev_geometry_screen_layer_active(void);
void dev_geometry_backdrop_ids(uint64_t* opaque,uint64_t* translucent,uint32_t* clear_id);
void dev_geometry_backdrop_report(void);
const uint32_t* dev_geometry_wide_attributes(int);
int dev_geometry_perspective(void);
uint32_t dev_geometry_irq(void);
int dev_geometry_dma_ready(void);
int dev_geometry_stalled(void);
/* Nonzero when no command is queued or executing, so time passing alone cannot
 * change the FIFO level, GXSTAT or the FIFO IRQ. */
int dev_geometry_idle(void);
unsigned dev_geometry_stall_ticks(void);
/* Toon-table byte without side effects (native-mode shadow checks only); 0 if unavailable. */
int dev_geometry_peek_toon(uint32_t,uint8_t*);
/* GXSTAT busy-read census (dev_gxwait.h): nonzero turns it on; it changes nothing. */
void dev_geometry_set_native_wait(unsigned);
void dev_geometry_native_wait_report(void);
void dev_geometry_native_wait_repeat(unsigned long long reads);
/* Nonzero when the GXFIFO IRQ level cannot change before the next VBlank
 * without a CPU write: a swap is pending, or nothing is queued. */
int dev_geometry_fifo_static(void);
/* IVALICE_DEV_3D_ROWS (worker|check; default submit): the 2D line renderer fetches its 3D row.
 * defer: at submit, 0 = copy now through dev_geometry_line, else a token of the latched state;
 * fetch: on the rendering thread, waits for the finished row and writes 256 pixels to out. */
int dev_geometry_rows_deferred(void);
uint32_t dev_geometry_line_defer(int);
void dev_geometry_line_fetch(int,uint32_t,uint32_t*);
/* Diagnostics (speed-965): fetches that waited for their row, and the nanoseconds waited. */
void dev_geometry_rows_wait(unsigned long long* waits,unsigned long long* nanoseconds);
#ifdef __cplusplus
}
#endif
#endif
