/* Original optional-device stubs; no third-party headers or implementation. */
#include "dev_geometry.h"
#include "dev_roster_floor.hpp"
#include "dev_geometry_resume.hpp"
void dev_geometry_set_ui_shift(unsigned){}
void dev_geometry_set_guest_ram(const uint8_t*){}
void dev_geometry_set_presented_ui(int){}
void dev_geometry_set_full_pictures(int){}
void dev_geometry_set_page_under_help(int,int,int,int){}
const uint32_t* dev_geometry_page_under_help_line(int){return nullptr;}
int dev_geometry_presented_mode(void){return 0;}
int dev_geometry_wide_rows_come_last(void){return 0;}
int dev_geometry_shifted_dial(void){return 0;}
int dev_geometry_area_panel_top(void){return -1;}
unsigned dev_geometry_ui_groups(const DevUiGroup** groups){if(groups)*groups=nullptr;return 0;}
#include "dev_video.h"
#include "dev_snapshot.h"
extern "C" void dev_geometry_snapshot(DevSnap*){} /* no 3D device in this build */
extern "C" int dev_geometry_enabled(){return 0;}
extern "C" int dev_geometry_wide_effect_active(){return 0;}
extern "C" void dev_geometry_reset(){}
extern "C" void dev_geometry_shutdown(){}
extern "C" int dev_geometry_address(unsigned,uint32_t){return 0;}
extern "C" uint32_t dev_geometry_read(uint32_t,unsigned){dev_fail("software3D backend unavailable");}
extern "C" void dev_geometry_write(uint32_t,uint32_t,unsigned){dev_fail("software3D backend unavailable");}
extern "C" void dev_geometry_power(uint16_t){}
extern "C" void dev_geometry_time(uint64_t){}
extern "C" void dev_geometry_raster(unsigned){}
extern "C" void dev_geometry_frame(){}
extern "C" const uint32_t* dev_geometry_line(int){return nullptr;}
extern "C" const uint32_t* dev_geometry_attributes(int){return nullptr;}
extern "C" void dev_geometry_set_width(unsigned){}
extern "C" void dev_geometry_set_scene(int){}
extern "C" int dev_geometry_shows_scenes(){return 0;}
extern "C" void dev_geometry_set_scene_view(int){}
extern "C" const uint32_t* dev_geometry_scene_line(int){return nullptr;}
extern "C" unsigned dev_geometry_width(){return 256;}
extern "C" const uint32_t* dev_geometry_wide_line(int){return nullptr;}
extern "C" const uint32_t* dev_geometry_scaled_frame(unsigned,unsigned*,unsigned*,unsigned*){return nullptr;}
extern "C" const uint32_t* dev_geometry_finished_fine_picture(unsigned,const uint32_t**){return nullptr;}
extern "C" const uint32_t* dev_geometry_top_rows_in_step(unsigned,unsigned* rows){*rows=0;return nullptr;}
extern "C" unsigned long long dev_geometry_scaled_check(){return 0;}
extern "C" void dev_geometry_scaled_report(){}
extern "C" void dev_geometry_sprite_dump(const char*){}
extern "C" void dev_geometry_xpos(uint16_t){}
extern "C" uint16_t dev_geometry_get_xpos(){return 0;}
extern "C" unsigned dev_geometry_polygons(){return 0;}
extern "C" int dev_geometry_backdrop_enabled(){return 0;}
extern "C" unsigned dev_geometry_wide_scene(){return 0;}
extern "C" unsigned dev_geometry_stage_cards(){return 0;}
extern "C" int dev_geometry_screen_layer_active(){return 0;}
extern "C" void dev_geometry_backdrop_ids(uint64_t* opaque,uint64_t* translucent,uint32_t* clear_id){*opaque=*translucent=0;*clear_id=0;}
extern "C" void dev_geometry_backdrop_report(){}
extern "C" const uint32_t* dev_geometry_wide_attributes(int){return nullptr;}
extern "C" int dev_geometry_perspective(){return 0;}
extern "C" uint32_t dev_geometry_irq(){return 0;}
extern "C" int dev_geometry_dma_ready(){return 0;}
extern "C" int dev_geometry_stalled(){return 0;}
extern "C" int dev_geometry_idle(){return 1;}
extern "C" unsigned dev_geometry_stall_ticks(){return 1;}
extern "C" int dev_geometry_peek_toon(uint32_t,uint8_t*){return 0;}
extern "C" void dev_geometry_set_native_wait(unsigned){}
extern "C" void dev_geometry_native_wait_report(){}
extern "C" void dev_geometry_native_wait_repeat(unsigned long long){}
extern "C" int dev_geometry_fifo_static(){return 1;}
extern "C" int dev_geometry_rows_deferred(){return 0;}
extern "C" uint32_t dev_geometry_line_defer(int){return 0;}
extern "C" void dev_geometry_line_fetch(int,uint32_t,uint32_t*){dev_fail("software3D backend unavailable");}
extern "C" void dev_geometry_rows_wait(unsigned long long* waits,unsigned long long* nanoseconds){*waits=0;*nanoseconds=0;}
std::vector<uint32_t> dev_geometry_save_cards(){return {};}
const roster_floor::Pieces& dev_geometry_roster_floor(){static const roster_floor::Pieces none{};return none;}
