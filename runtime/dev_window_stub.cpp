#include "dev_window.h"
#include <cstdlib>
int dev_window_requested(){const char* v=std::getenv("IVALICE_DEV_WINDOW");return v && v[0]=='1' && !v[1];}
DevWindow* dev_window_create(DevWindowReadAudio){return nullptr;}
int dev_window_poll(DevWindow*,uint32_t*){return 0;}
DevTouch dev_window_touch(const DevWindow*){return {};}
int dev_window_present(DevWindow*,const uint32_t*,const uint32_t*,uint64_t){return 0;}
int dev_window_present_wide(DevWindow*,const uint32_t*,const uint32_t*,const uint32_t*,unsigned,const int*,unsigned,uint64_t){return 0;}
int dev_window_wide_hud(const DevWindow*){return 0;}
int dev_window_presented_ui(const DevWindow*){return 0;}
int dev_window_full_pictures(const DevWindow*){return 0;}
int dev_window_shows_scenes(const DevWindow*){return 0;}
void dev_window_scene(DevWindow*,const uint32_t*,unsigned,unsigned){}
void dev_window_presented_frame(DevWindow*,int,int){}
void dev_window_roster_floor(DevWindow*,const uint32_t*,unsigned){}
void dev_window_area_panel(DevWindow*,int,int,int){}
void dev_window_guest_ram(DevWindow*,const uint8_t*){}
void dev_window_board_source(DevWindow*,DevWindowBoardSource){}
int dev_window_wants_page_under_help(const DevWindow*,int[4]){return 0;}
void dev_window_page_under_help_source(DevWindow*,DevWindowBoardSource){}
void dev_window_scaled_source(DevWindow*,DevWindowScaledSource,unsigned){}
unsigned dev_window_take_state_request(DevWindow*){return 0;}
void dev_window_snapshot_loaded(DevWindow*){}
void dev_window_notice(DevWindow*,const char*){}
void dev_window_destroy(DevWindow*){}
