/* Authored display, input and audio only, using SDL's dummy devices. Including
 * the adapter tests actual event/composition paths without exposing test APIs. */
#include "../runtime/dev_window_sdl.cpp"
#include "../runtime/dev_geometry.h"
#include "item_list_picture.hpp"
#include <memory>
#define CHECK(x) do {if(!(x)) {std::fprintf(stderr,"SDL viewer check failed line %d: %s\n",__LINE__,SDL_GetError());std::exit(1);}} while(0)

namespace {
unsigned audio_calls=0,audio_frames=1024;
std::thread::id caller_thread;
unsigned authored_audio(int16_t* samples,unsigned capacity) {
    CHECK(std::this_thread::get_id()==caller_thread);
    CHECK(capacity==8192);++audio_calls;
    std::fill(samples,samples+2*audio_frames,int16_t{128});
    return audio_frames;
}
void key(DevWindow* window,SDL_Scancode code,bool down,Uint8 repeat=0) {
    SDL_Event event{};event.type=down?SDL_KEYDOWN:SDL_KEYUP;
    event.key.windowID=SDL_GetWindowID(window->handle);
    event.key.keysym.scancode=code;event.key.repeat=repeat;
    handle_event(window,event);
}
void focus(DevWindow* window,bool value) {
    SDL_Event event{};event.type=SDL_WINDOWEVENT;
    event.window.windowID=SDL_GetWindowID(window->handle);
    event.window.event=value?SDL_WINDOWEVENT_FOCUS_GAINED:SDL_WINDOWEVENT_FOCUS_LOST;
    handle_event(window,event);
}
uint32_t buttons(DevWindow* window) {
    uint32_t result=0;
    // Direct synthetic events above must not be overwritten by the dummy host.
    window->next_pump=viewer_sdl::Clock::now()+std::chrono::hours(1);
    CHECK(dev_window_poll(window,&result));return result;
}
void check_pacing() {
    Pacing pacing;const auto now=pacing.origin;
    CHECK(pacing.deadline(2,now)==now+std::chrono::microseconds(33430));
    pacing.press();CHECK(pacing.deadline(1000,now)==now);
    pacing.release();pacing.release();
    CHECK(pacing.deadline(1234,now)==now);
    CHECK(pacing.deadline(1235,now)==now+std::chrono::microseconds(16715));
    CHECK(pacing.deadline(1,now)==now); // Frame reset cannot underflow.
    // Shared Windows pacing: after a slow stretch the debt is dropped, so the
    // next frames run at real time instead of catching up faster.
    const auto late=now+std::chrono::seconds(2);
    CHECK(pacing.deadline(10,late)==late && pacing.rebases==1);
    CHECK(pacing.deadline(11,late)==late+std::chrono::microseconds(16715));
}
// Losing a controller during fast-forward leaves a held Tab in control.
void check_fast_forward_disconnect(DevWindow* window) {
    constexpr SDL_JoystickID controller_id = 44;
    window->controllers.push_back({nullptr, controller_id, 0});
    SDL_Event trigger{};
    trigger.type = SDL_CONTROLLERAXISMOTION;
    trigger.caxis.which = controller_id;
    trigger.caxis.axis = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    trigger.caxis.value = SDL_JOYSTICK_AXIS_MAX;
    handle_event(window, trigger);
    CHECK(window->pacing.mode == Pacing::Mode::fast_forward);
    key(window, SDL_SCANCODE_TAB, true);
    key(window, SDL_SCANCODE_TAB, false);
    CHECK(window->pacing.mode == Pacing::Mode::fast_forward);
    CHECK(buttons(window) == 0);

    key(window, SDL_SCANCODE_TAB, true);
    SDL_Event removal{};
    removal.type = SDL_CONTROLLERDEVICEREMOVED;
    removal.cdevice.which = controller_id;
    handle_event(window, removal);
    CHECK(window->controllers.empty());
    CHECK(window->pacing.mode == Pacing::Mode::fast_forward);
    key(window, SDL_SCANCODE_TAB, false);
    CHECK(window->pacing.mode == Pacing::Mode::resume);
}
void check_input(DevWindow* window) {
    focus(window,true);window->frames=10;
    key(window,SDL_SCANCODE_Z,true);key(window,SDL_SCANCODE_A,true);
    key(window,SDL_SCANCODE_Z,false);CHECK(buttons(window)==DEV_BUTTON_A);
    key(window,SDL_SCANCODE_A,false);CHECK(buttons(window)==DEV_BUTTON_A);
    window->frames=13;CHECK(buttons(window)==0);
    key(window,SDL_SCANCODE_RIGHT,true);key(window,SDL_SCANCODE_LSHIFT,true);
    key(window,SDL_SCANCODE_RSHIFT,true);key(window,SDL_SCANCODE_LSHIFT,false);
    CHECK(buttons(window)==(DEV_BUTTON_RIGHT|DEV_BUTTON_SELECT));
    key(window,SDL_SCANCODE_TAB,true);CHECK(window->pacing.mode==Pacing::Mode::fast_forward);
    focus(window,false);CHECK(buttons(window)==0);
    CHECK(window->pacing.mode==Pacing::Mode::resume);
    key(window,SDL_SCANCODE_Z,true);CHECK(buttons(window)==0);
    focus(window,true);key(window,SDL_SCANCODE_TAB,true,1);
    CHECK(window->pacing.mode==Pacing::Mode::resume);
    window->controllers.push_back({nullptr,42,0});
    SDL_Event event{};event.type=SDL_CONTROLLERBUTTONDOWN;event.cbutton.which=42;
    event.cbutton.button=SDL_CONTROLLER_BUTTON_A;handle_event(window,event);
    CHECK(buttons(window)==DEV_BUTTON_A);
    key(window,SDL_SCANCODE_Z,true);
    event.type=SDL_CONTROLLERBUTTONUP;handle_event(window,event);
    window->frames+=3;CHECK(buttons(window)==DEV_BUTTON_A);
    key(window,SDL_SCANCODE_Z,false);CHECK(buttons(window)==0);
    event.type=SDL_CONTROLLERBUTTONDOWN;event.cbutton.button=SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
    handle_event(window,event);CHECK(buttons(window)==DEV_BUTTON_L);
    focus(window,false);CHECK(buttons(window)==0);
    window->controllers.clear();focus(window,true);
    auto pad=[&](Uint8 b){return window->pad_map.apply(controller_button(b));};
    CHECK(pad(SDL_CONTROLLER_BUTTON_DPAD_UP)==DEV_BUTTON_UP);
    CHECK(pad(SDL_CONTROLLER_BUTTON_START)==DEV_BUTTON_START);
    CHECK(controller_button(SDL_CONTROLLER_BUTTON_GUIDE)==0);
    // Face buttons by position, as on Windows: left (X) is DS Y, top (Y) is DS X.
    CHECK(pad(SDL_CONTROLLER_BUTTON_X)==DEV_BUTTON_Y);
    CHECK(pad(SDL_CONTROLLER_BUTTON_Y)==DEV_BUTTON_X);
    CHECK(pad(SDL_CONTROLLER_BUTTON_B)==DEV_BUTTON_B);
    CHECK(pad(SDL_CONTROLLER_BUTTON_RIGHTSTICK)==viewer_pad::VIEWER_HOST_INFO);
    // Left stick works as a D-pad with hysteresis.
    window->controllers.push_back({nullptr,43,0});window->frames=20;
    SDL_Event axis{};axis.type=SDL_CONTROLLERAXISMOTION;axis.caxis.which=43;
    axis.caxis.axis=SDL_CONTROLLER_AXIS_LEFTX;axis.caxis.value=-30000;handle_event(window,axis);
    CHECK(buttons(window)==DEV_BUTTON_LEFT);
    axis.caxis.value=-12000;handle_event(window,axis); // still held above the release level
    window->frames=30;CHECK(buttons(window)==DEV_BUTTON_LEFT);
    axis.caxis.value=0;handle_event(window,axis);CHECK(buttons(window)==0);
    axis.caxis.axis=SDL_CONTROLLER_AXIS_LEFTY;axis.caxis.value=30000;handle_event(window,axis);
    window->frames=40;CHECK(buttons(window)==DEV_BUTTON_DOWN);
    focus(window,false);CHECK(buttons(window)==0);
    window->controllers.clear();focus(window,true);
    CHECK(window->keys[SDL_SCANCODE_TAB]==0 && window->keys[SDL_SCANCODE_ESCAPE]==0);
    check_fast_forward_disconnect(window);
    // Esc: a short press never closes; releasing cancels; a held Esc closes.
    key(window,SDL_SCANCODE_ESCAPE,true);CHECK(window->quit_hold.held && !window->closing);
    check_quit_hold(window);CHECK(!window->closing);
    key(window,SDL_SCANCODE_ESCAPE,false);CHECK(!window->quit_hold.held && !window->closing);
}
void check_stylus(DevWindow* window) {
    // Events carry window units; the picture is the 256x384 pair at an even scale.
    SDL_SetWindowSize(window->handle,512,768+44);pump(window);
    int out_w=0,out_h=0;output_size(window,out_w,out_h);
    const viewer_layout::Rect at=stacked_rect(out_w,out_h);CHECK(at.w==512 && at.h==768 && at.y==44);
    auto px=[&](int x){return at.x+x*2+1;};
    auto py=[&](int y){return at.y+y*2+1;};
    focus(window,true);window->frames=10;
    SDL_Event click{};click.type=SDL_MOUSEBUTTONDOWN;
    click.button.windowID=SDL_GetWindowID(window->handle);
    click.button.button=SDL_BUTTON_LEFT;
    click.button.x=px(42);click.button.y=py(191);handle_event(window,click);
    CHECK(!dev_window_touch(window).down);
    click.button.y=py(192);handle_event(window,click);
    auto pen=dev_window_touch(window);CHECK(pen.down && pen.x==42 && pen.y==0);
    SDL_Event drag{};drag.type=SDL_MOUSEMOTION;drag.motion.windowID=click.button.windowID;
    drag.motion.x=px(255);drag.motion.y=py(383);handle_event(window,drag);
    pen=dev_window_touch(window);CHECK(pen.down && pen.x==255 && pen.y==191);
    click.type=SDL_MOUSEBUTTONUP;click.button.x=px(255);click.button.y=py(383);handle_event(window,click);
    window->frames=12;CHECK(dev_window_touch(window).down);
    window->frames=13;CHECK(!dev_window_touch(window).down);
    click.type=SDL_MOUSEBUTTONDOWN;click.button.button=SDL_BUTTON_RIGHT;handle_event(window,click);
    CHECK(!dev_window_touch(window).down);
    click.button.button=SDL_BUTTON_LEFT;handle_event(window,click);
    drag.motion.y=py(191);handle_event(window,drag);
    CHECK(!dev_window_touch(window).down);
    drag.motion.y=py(192);handle_event(window,drag);
    CHECK(!dev_window_touch(window).down);
    handle_event(window,click);
    SDL_Event leave{};leave.type=SDL_WINDOWEVENT;leave.window.windowID=click.button.windowID;
    leave.window.event=SDL_WINDOWEVENT_LEAVE;handle_event(window,leave);
    CHECK(!dev_window_touch(window).down);
    handle_event(window,click);
    focus(window,false);CHECK(!dev_window_touch(window).down);
    handle_event(window,click);CHECK(!dev_window_touch(window).down);
    focus(window,true);
}
void check_notice(DevWindow* window,const viewer_layout::Rect& view); // below
void check_key_help(DevWindow* window);
void check_quit_box(DevWindow* window,const viewer_layout::Rect& view);
void check_pixels(DevWindow* window) {
    SDL_SetWindowSize(window->handle,256,384+44);pump(window);
    std::fill(window->pixels.begin(),window->pixels.begin()+256*192,0x00ff0000);
    std::fill(window->pixels.begin()+256*192,window->pixels.end(),0x000000ff);
    CHECK(render_frame(window));
    std::array<uint32_t,256*384> output{};
    const SDL_Rect pair{0,44,256,384}; // the key-help band stands above both screens
    CHECK(SDL_RenderReadPixels(window->renderer,&pair,SDL_PIXELFORMAT_RGB888,output.data(),256*4)==0);
    CHECK((output[0]&0xffffff)==0xff0000);
    CHECK((output[256*191+255]&0xffffff)==0xff0000);
    CHECK((output[256*192]&0xffffff)==0x0000ff);
    CHECK((output.back()&0xffffff)==0x0000ff);
    SDL_Event reset{};reset.type=SDL_RENDER_DEVICE_RESET;
    handle_event(window,reset);CHECK(!window->closing && window->texture);
    // Draw recovered contents directly: render_frame would upload again and
    // could hide a missing upload in the renderer-reset path.
    CHECK(SDL_RenderClear(window->renderer)==0);
    CHECK(SDL_RenderCopy(window->renderer,window->texture,nullptr,&pair)==0);
    CHECK(SDL_RenderReadPixels(window->renderer,&pair,SDL_PIXELFORMAT_RGB888,output.data(),256*4)==0);
    CHECK((output[0]&0xffffff)==0xff0000 && (output.back()&0xffffff)==0x0000ff);
    check_key_help(window);
    // A message over the two screens.
    SDL_SetWindowSize(window->handle,610,959);pump(window);
    {int w=0,h=0;output_size(window,w,h);CHECK(w==610 && h==959);check_notice(window,stacked_rect(w,h));check_quit_box(window,stacked_rect(w,h));}
    // Real present accepts and retains complete replacement screen pairs.
    std::array<uint32_t,256*192> upper{},lower{};
    upper.fill(0x0000ff00);lower.fill(0x00ffffff);
    key(window,SDL_SCANCODE_TAB,true);
    CHECK(dev_window_present(window,upper.data(),lower.data(),100));
    CHECK(window->pixels[0]==0x0000ff00 && window->pixels.back()==0x00ffffff);
    CHECK(dev_window_present(nullptr,upper.data(),lower.data(),0)==0);
}
void check_audio(DevWindow* window) {
    // The shared Playback (same code as Windows) with the SDL queue output.
    auto& audio=window->audio;auto& out=window->sound_device;
    audio.enable(authored_audio);CHECK(audio.enabled() && out.device && out.initialized);
    audio.present(true);CHECK(audio_calls==1 && SDL_GetQueuedAudioSize(out.device)==0); // pre-focus samples dropped
    audio_frames=1024;
    for(int i=0;i<12;++i)audio.present(true);
    CHECK(SDL_GetQueuedAudioSize(out.device)>0 && SDL_GetQueuedAudioSize(out.device)<=2048*4);
    audio.present(false);CHECK(SDL_GetQueuedAudioSize(out.device)==0); // suspended and cleared
    audio_frames=8192;audio.present(true);CHECK(SDL_GetQueuedAudioSize(out.device)==0); // stale ring dropped
    audio.close();CHECK(!audio.enabled());
    out.shutdown();out.shutdown();CHECK(!out.device && !out.initialized);
}
uint32_t pixel_at(DevWindow* window,int x,int y) {
    uint32_t value=0;const SDL_Rect one{x,y,1,1};
    CHECK(SDL_RenderReadPixels(window->renderer,&one,SDL_PIXELFORMAT_RGB888,&value,4)==0);
    return value&0xffffff;
}
// How many pixels of `rgb` there are between the rows from..to of the whole picture.
int count_pixels(DevWindow* window,int from,int to,uint32_t rgb){
    int w=0,h=0;output_size(window,w,h);
    std::vector<uint32_t> shot(static_cast<size_t>(w)*static_cast<size_t>(h));
    CHECK(SDL_RenderReadPixels(window->renderer,nullptr,SDL_PIXELFORMAT_RGB888,shot.data(),w*4)==0);
    int found=0;
    for(int y=std::max(0,from);y<std::min(h,to);++y)for(int x=0;x<w;++x)
        found+=(shot[static_cast<size_t>(y)*static_cast<size_t>(w)+static_cast<size_t>(x)]&0xffffffu)==rgb;
    return found;
}
// "State saved" and the start messages: in the picture, at the place and with
// the colours of the Windows box, and gone when their time is over.
void check_notice(DevWindow* window,const viewer_layout::Rect& view){
    int w=0,h=0;output_size(window,w,h);
    const std::string title=SDL_GetWindowTitle(window->handle);
    window->notice.clear();CHECK(render_frame(window) && count_pixels(window,0,h,viewer_notice::frame_rgb)==0);
    dev_window_notice(window,"State saved");CHECK(window->notice=="State saved" && title==SDL_GetWindowTitle(window->handle));
    CHECK(render_frame(window));
    const int size=viewer_notice::letter_size(view.h);
    const auto text=viewer_notice::text("State saved",size,viewer_notice::text_room(view.w,size));
    const auto box=viewer_notice::box(view,size,text.w,text.h());
    CHECK(box.y==view.y+size && box.h==text.h()+size);
    // The frame is two pixels wide on every side; the paper starts right inside it.
    CHECK(pixel_at(window,box.x-2,box.y-2)==viewer_notice::frame_rgb && pixel_at(window,box.x+box.w+1,box.y+box.h+1)==viewer_notice::frame_rgb);
    CHECK(pixel_at(window,box.x,box.y)==viewer_notice::paper_rgb && pixel_at(window,box.x+box.w-1,box.y+box.h-1)==viewer_notice::paper_rgb);
    CHECK(count_pixels(window,0,h,viewer_notice::frame_rgb)==2*(box.w+4)*2+2*box.h*2);
    // Every letter is there, inside the box.
    int ink=0;text.draw(text.w,true,[&](int,int,int rw,int rh){ink+=rw*rh;});
    CHECK(ink>0 && count_pixels(window,box.y,box.y+box.h,viewer_notice::ink_rgb)==ink && count_pixels(window,0,h,viewer_notice::ink_rgb)==ink);
    // The time is over: the next picture is clean again.
    window->notice_until=viewer_sdl::Clock::now()-std::chrono::milliseconds(1);
    CHECK(render_frame(window) && count_pixels(window,0,h,viewer_notice::frame_rgb)==0);
    // A long answer stays longer and wraps inside the view.
    const std::string longer(120,'n');dev_window_notice(window,(longer+" "+longer).c_str());
    CHECK(window->notice_until>viewer_sdl::Clock::now()+std::chrono::milliseconds(9000));
    CHECK(render_frame(window) && count_pixels(window,view.y,view.y+view.h,viewer_notice::frame_rgb)==count_pixels(window,0,h,viewer_notice::frame_rgb));
    window->notice.clear();
}
// "Keep holding Esc to quit": words and a filling bar in the middle of the view, only while the key is held.
void check_quit_box(DevWindow* window,const viewer_layout::Rect& view){
    int w=0,h=0;output_size(window,w,h);
    window->notice.clear();window->quit_hold.release();
    CHECK(render_frame(window) && count_pixels(window,0,h,viewer_notice::track_rgb)==0);
    const std::string title=SDL_GetWindowTitle(window->handle);
    window->quit_hold.press(viewer_sdl::Clock::now()-std::chrono::milliseconds(700)); // about half way
    CHECK(render_frame(window) && title==SDL_GetWindowTitle(window->handle));
    const int size=viewer_notice::quit_letter_size(view.h);
    const auto text=viewer_notice::one_line(viewer_controls::quit_hold_text(),size,view.w-8-2*size);
    CHECK(text.lines.size()==1 && text.w<=view.w-8-2*size); // one line, inside the box
    const auto at=viewer_notice::quit_box(view,size,text.w,text.h(),0);
    CHECK(pixel_at(window,at.box.x-2,at.box.y-2)==viewer_notice::frame_rgb && pixel_at(window,at.box.x+at.box.w+1,at.box.y+at.box.h+1)==viewer_notice::frame_rgb);
    CHECK(pixel_at(window,at.box.x,at.box.y)==viewer_notice::paper_rgb);
    // Bar: gold on the left, dark on the right.
    CHECK(pixel_at(window,at.track.x,at.track.y)==viewer_notice::frame_rgb);
    CHECK(pixel_at(window,at.track.x+at.track.w-1,at.track.y+at.track.h-1)==viewer_notice::track_rgb);
    int ink=0;text.draw(text.w,true,[&](int,int,int rw,int rh){ink+=rw*rh;});
    CHECK(ink>0 && count_pixels(window,at.box.y,at.track.y,viewer_notice::ink_rgb)==ink && count_pixels(window,0,h,viewer_notice::ink_rgb)==ink);
    window->quit_hold.release();
    CHECK(render_frame(window) && count_pixels(window,0,h,viewer_notice::track_rgb)==0);
}
// The key help of the Standard window: whole, above the picture and never over it.
void check_key_help(DevWindow* window){
    window->notice.clear();
    for(const auto [w,h,scale]:{std::array<int,3>{512,812,1},{610,959,1},{1280,800,1},{1920,1200,2},{3840,2160,3},{256,428,1}}){
        SDL_SetWindowSize(window->handle,w,h);pump(window);
        const viewer_layout::Rect at=stacked_rect(w,h);
        CHECK(at.y>=44*scale && at.w>0 && std::abs(at.h*2-at.w*3)<=2 && viewer_notice::band_scale(h)==scale);
        CHECK(render_frame(window));
        viewer_notice::Text text;text.scale=scale;text.line_h=13*scale;
        text.lines=viewer_notice::wrap(viewer_notice::key_help(viewer_notice::xbox_names),scale,w);
        const bool whole=text.h()<=44*scale-2;CHECK(whole==(w>256) && (!whole || text.lines.size()==2));
        int ink=0;text.draw(w,true,[&](int,int,int rw,int rh){ink+=rw*rh;});
        const int drawn=count_pixels(window,0,at.y,viewer_notice::help_rgb);
        CHECK(whole?drawn==ink:drawn>0 && drawn<ink);
        CHECK(count_pixels(window,at.y,h,viewer_notice::help_rgb)==0);
    }
    // No gamepad: the names on SteamOS handhelds. The words are the ones Windows shows.
    CHECK(std::strcmp(pad_names(window).start,"Menu")==0);
}
// v0.4.3 widescreen on Linux: the same 16:9 card rule as the Windows viewer (a ready card fills the
// 16:9 box), the classic two-screen view, and the developer capture switch writing the presented picture.
// A picture that cannot be drawn is left out, and the next one is there again. Only a lasting failure ends the game.
void check_lost_pictures() {
    DevWindow* window=dev_window_create(nullptr);CHECK(window);pump(window);
    const std::vector<uint32_t> screen(256*192,0x00123456);
    const auto present=[&](uint64_t frame){return dev_window_present(window,screen.data(),screen.data(),frame);};
    key(window,SDL_SCANCODE_TAB,true); // as fast as possible
    CHECK(present(1));

    SDL_DestroyTexture(window->texture);window->texture=nullptr;
    window->fast_paint={};
    CHECK(present(2) && !window->closing && window->texture);
    window->fast_paint={};
    CHECK(present(3) && window->lost_pictures==0);

    // The renderer itself is gone: the third picture is there again.
    const auto lose_renderer = [&] {
        window->painter.release();
        if (window->texture) SDL_DestroyTexture(window->texture);
        if (window->renderer) SDL_DestroyRenderer(window->renderer);
        window->texture = nullptr;
        window->renderer = nullptr;
        window->painter.renderer = nullptr;
    };
    lose_renderer();
    for (uint64_t frame = 4; frame < 7; ++frame) {
        window->fast_paint = {};
        CHECK(present(frame) && !window->closing);
    }
    CHECK(window->renderer && window->lost_pictures == 0);
    // The new one fails as well: the processor draws.
    window->lost_pictures = 2;
    lose_renderer();
    CHECK(!give_up_after_lost_picture(window));
    SDL_RendererInfo info{};
    CHECK(SDL_GetRendererInfo(window->renderer, &info) == 0 && (info.flags & SDL_RENDERER_SOFTWARE) != 0);
    window->lost_pictures = 0;

    for(int i=1;i<300;++i)CHECK(!give_up_after_lost_picture(window));
    CHECK(give_up_after_lost_picture(window));
    dev_window_destroy(window);
}
// On the big world map a click opens the clan page at the button's place (bottom right), and not at its old one.
void check_clan_button_click() {
    SDL_setenv("IVALICE_DEV_LAYOUT", "single-hud", 1);
    SDL_setenv("IVALICE_DEV_WIDE", "1", 1);
    DevWindow* window = dev_window_create(nullptr);
    CHECK(window);
    SDL_SetWindowSize(window->handle, 1280, 800);
    pump(window);
    focus(window, true);

    std::vector<uint32_t> clan_sheet(256 * 192, 0x71ba82); // only the marks by which the viewer knows the sheet
    clan_sheet[42 * 256 + 123] = 0xc3d392;
    clan_sheet[21 * 256 + 226] = 0xd3c379;
    clan_sheet[21 * 256 + 62] = 0x189279;
    clan_sheet[164] = 0x283830;
    viewer_clan_page::Input world_map;
    world_map.allowed = true;
    world_map.upper = clan_sheet.data();
    world_map.spot = viewer_clan_page::Spot::world;
    for (unsigned i = 0; i < viewer_clan_page::slide_frames; ++i) window->clan_page.update(world_map);
    window->clan_layer = true;
    CHECK(window->clan_page.visible());

    const viewer_layout::Rect box = layout_box(window, 1280, 800);
    const auto click_at = [&](int x, int y) { // in pixels of the 384x216 page
        SDL_Event click{};
        click.type = SDL_MOUSEBUTTONDOWN;
        click.button.windowID = SDL_GetWindowID(window->handle);
        click.button.button = SDL_BUTTON_LEFT;
        click.button.x = box.x + (2 * x + 1) * box.w / (2 * viewer_clan::width);
        click.button.y = box.y + (2 * y + 1) * box.h / (2 * viewer_clan::height);
        handle_event(window, click);
        click.type = SDL_MOUSEBUTTONUP;
        handle_event(window, click);
    };
    click_at(349, 85); // the middle of the old place, under the date
    CHECK(!window->clan_page.open);
    click_at(357, 184);
    CHECK(window->clan_page.open);
    dev_window_destroy(window);
    for (const char* name : {"IVALICE_DEV_LAYOUT", "IVALICE_DEV_WIDE"}) CHECK(::unsetenv(name) == 0);
}

// Give each part of the quest one visible piece, as read by viewer_parts::part and draws_anything.
void write_settled_quest(std::vector<uint8_t>& ram) {
    constexpr uint32_t first_part = viewer_shop::ram_base + 0x2000;
    constexpr uint32_t part_spacing = 0x400;
    constexpr uint32_t part_state = 0x78, at_rest = 7;
    constexpr uint32_t table_offset = 0x28, count_offset = 0x2c;
    constexpr uint32_t piece_state = 0x08, drawn = 0x400000;
    const auto write_word = [&](uint32_t address, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) {
            ram[address - viewer_shop::ram_base + i] = static_cast<uint8_t>(value >> (8 * i));
        }
    };
    uint32_t count = 0;
    for (const auto kind : {viewer_pub_cards::notice_page_part, viewer_pub_cards::notice_header_part,
                            viewer_quest_text::page_number_part, viewer_pub_cards::notice_text_part}) {
        const uint32_t part = first_part + part_spacing * count;
        const uint32_t table = part + 0x200;
        const uint32_t piece = part + 0x240;
        write_word(viewer_parts::list + 4 * count, part);
        write_word(part, kind);
        write_word(part + part_state, at_rest);
        write_word(part + table_offset, table);
        write_word(part + count_offset, 1);
        write_word(table, piece);
        write_word(piece + piece_state, drawn);
        ++count;
    }
    write_word(viewer_parts::list_count, count);
}

// The same touch belongs to quest text before the load and the Territory map immediately afterwards.
void check_loaded_clan_targets(DevWindow* window) {
    const auto* previous_memory = window->guest_ram;
    const bool previous_prototype = window->clan_menu_prototype;
    window->clan_menu_prototype = true;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    write_settled_quest(ram);
    dev_window_guest_ram(window, ram.data());
    std::vector<uint32_t> upper(256 * 192), lower(256 * 192, 0xa65138);
    upper[42 * 256 + 123] = 0xc3d392;
    upper[21 * 256 + 226] = 0xd3c379;
    upper[21 * 256 + 62] = 0x189279;
    upper[164] = 0x283830;
    const auto touch_page = [&] {
        auto& page = window->clan_transition;
        page.update(upper.data(), lower.data(), nullptr, 256, false, nullptr, {}, {window->guest_ram});
        CHECK(menu_view(window).hits == &page.hits);
        return single_touch(window, viewer_clan::width, viewer_clan::height, 108, 93);
    };
    const auto quest = touch_page();
    CHECK(quest.x == 108 && quest.y == 192 + 89);

    std::fill(ram.begin(), ram.end(), 0);
    std::fill(lower.begin(), lower.end(), 0x123456);
    lower[31 * 256 + 3] = lower[110 * 256 + 4] = 0x753c2c;
    lower[129 * 256 + 4] = lower[160 * 256 + 3] = lower[190 * 256 + 253] = 0xa6553c;
    CHECK(viewer_clan::territory_page(lower.data()));
    dev_window_snapshot_loaded(window);
    CHECK(!window->clan_transition.visible && window->clan_transition.hits.pieces.empty());
    for (int frame = 0; frame < 2; ++frame) {
        const auto map = touch_page();
        CHECK(map.x == 100 && map.y == 192 + 40);
    }
    window->clan_menu_prototype = previous_prototype;
    dev_window_guest_ram(window, previous_memory);
    dev_window_snapshot_loaded(window);
}

// The same restored slot must give the same picture in a new window and after another unit's inventory.
void check_equipment_reload() {
    using Equipment = viewer_party_equipment::View;
    constexpr int native_rows = 0, card_rows = 1, columns = 342;
    constexpr uint32_t inventory_colour = 0xcf2548, slot_colour = 0x25cf82;
    const std::vector<uint8_t> memory(viewer_shop::ram_size);
    const std::vector<uint32_t> roster(columns * 192, 0x304050);
    const auto make_window = [&] {
        auto window = std::make_unique<DevWindow>();
        window->layout.mode = viewer_layout::Mode::single;
        window->shop_panel = true;
        window->wide_mode = true;
        window->wide_w = columns;
        dev_window_guest_ram(window.get(), memory.data());
        return window;
    };
    const auto show = [&](DevWindow* window, int rows, uint64_t layout, uint32_t colour) {
        auto& card = window->party_equipment;
        card.visible = true;
        card.drawn = layout;
        card.canvas.assign(viewer_clan::width * viewer_clan::height, colour);
        dev_window_presented_frame(window, rows, 0);
        update_unit_view(window, roster.data(), window->frames);
        return menu_view(window).canvas;
    };
    for (int rows : {card_rows, native_rows}) {
        const auto fresh = make_window();
        const auto used = make_window();
        const auto* previous = show(used.get(), card_rows, Equipment::inventory_card, inventory_colour);
        CHECK(previous && previous->front() == inventory_colour);
        dev_window_snapshot_loaded(fresh.get());
        dev_window_snapshot_loaded(used.get());
        CHECK(!used->party_equipment.visible);
        const auto* expected = show(fresh.get(), rows, Equipment::slots_card, slot_colour);
        const auto* actual = show(used.get(), rows, Equipment::slots_card, slot_colour);
        if (rows == native_rows) {
            CHECK(!expected && !actual); // The presenter waits for rows without the game's own windows.
        } else {
            CHECK(expected && expected->front() == slot_colour);
            CHECK(actual && *actual == *expected);
        }
        CHECK(used->unit_view.live_card == fresh->unit_view.live_card);
        const auto* settled = show(used.get(), card_rows, Equipment::slots_card, slot_colour);
        CHECK(settled && settled->front() == slot_colour && used->unit_view.live_card);
    }
    // The usual change of pages within a visit still dissolves the inventory into the slots.
    const auto live = make_window();
    show(live.get(), card_rows, Equipment::inventory_card, inventory_colour);
    show(live.get(), card_rows, Equipment::slots_card, slot_colour);
    CHECK(live->unit_view.fade_left > 0 && !live->unit_view.live_card);
}

void check_battle_reload(DevWindow* window, const viewer_layout::Rect& box) {
    // A normal close can still show the previous unit. A load during that slide must end it immediately.
    window->wide_w = 342;
    window->shop_panel = true;
    window->hud.battle_open = true;
    window->fitting.active = true;
    window->bpage = {viewer_hud::law_slide_frames, true};
    const auto opened = hud_plan(window, box.w, box.h);
    CHECK(opened.cover.w > 0);
    viewer_battle_panel::update(window, merchant_show(window), opened, box.w, box.h);
    window->fitting.leave();
    window->bpage.step(false, 0, viewer_hud::law_slide_frames);
    const auto field = hud_plan(window, box.w, box.h);
    CHECK(field.cover.w == 0 && viewer_battle_panel::is_visible(window, field));

    dev_window_snapshot_loaded(window);
    window->bpage.step(false, 0, viewer_hud::law_slide_frames);
    CHECK(!viewer_battle_panel::is_visible(window, field));
    CHECK(window->bpage_px.empty() && window->bpage.slide == 0);
}

// Exercise the real load callback while the battle tracker is still waiting for the unit's values.
// dev_window_fitting_test also drives the tracker from authored screens and records.
void check_pending_reload() {
    const auto window = std::make_unique<DevWindow>();
    window->layout.mode = viewer_layout::Mode::single;
    window->wide_mode = true;
    window->shop_panel = true;
    window->wide_w = 342;
    auto& unit = window->fitting;
    unit.tracking = true;
    unit.unit.ok = true;
    CHECK(!unit.active);
    dev_window_snapshot_loaded(window.get());
    CHECK(unit.tracking && unit.unit.ok); // outside battle the menus own this tracker
    window->hud.battle_open = true;
    dev_window_snapshot_loaded(window.get());
    CHECK(!unit.tracking && !unit.active && !unit.unit.ok);
}

// The first geometry request follows a load before the window sees another picture.
void check_shop_after_load() {
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const auto write = [&](uint32_t address, uint32_t value) {
        std::memcpy(memory.data() + (address - viewer_shop::ram_base), &value, sizeof(value));
    };
    // The authored list and its widget occupy separate blocks of otherwise empty RAM.
    constexpr uint32_t list = viewer_shop::ram_base + 0x2000;
    constexpr uint32_t widget = viewer_shop::ram_base + 0x3000;
    write(viewer_shop::list_ptr_addr, list);
    write(viewer_shop::list_widget_ptr_addr, widget);
    write(widget, viewer_shop::list_widget_class);
    const auto window = std::make_unique<DevWindow>();
    window->layout.mode = viewer_layout::Mode::single;
    window->wide_mode = true;
    window->wide_w = 342;
    dev_window_guest_ram(window.get(), memory.data());
    window->held_card = {0x123456};
    window->held_family = viewer_card_owner::Family::fitting;
    window->bidding_page = BiddingPage::modal;
    window->bidding_has_picture = true;
    window->touch.press(10, 200, window->frames);
    window->law_cards.page.broken = true;
    window->law_cards.popup.left = 1;
    CHECK(dev_window_touch(window.get()).down);
    dev_window_snapshot_loaded(window.get());
    CHECK(!dev_window_touch(window.get()).down);
    CHECK(!window->bidding_has_picture && window->bidding_page == BiddingPage::native);
    CHECK(window->held_card.empty() && window->held_family == viewer_card_owner::Family::none);
    CHECK(!window->law_cards.page.broken && window->law_cards.popup.left == 0);
    CHECK(dev_window_presented_ui(window.get()) == dev_bare_scene_mode);

    // Jump straight from the Unit Item List to a saved Buy or Sell list, without any closing pictures.
    window->shop_panel = true;
    window->law_assets.font.chars = {0x2603};
    window->law_assets.font.width = {1};
    window->law_assets.font.image.assign(16, 0);
    const auto upper = item_list_picture::item_page();
    const auto items = item_list_picture::item_list();
    const auto stock = item_list_picture::shop_list();
    const std::vector<uint32_t> room(window->wide_w * 192, 0x234567);
    for (const auto mode : {viewer_shop::Mode::buy, viewer_shop::Mode::sell}) {
        write(viewer_shop::list_ptr_addr, 0);
        window->shop.update(upper.data(), items.data(), memory.data(), true, true);
        CHECK(window->shop.unit_list && window->shop.list_next);
        write(viewer_shop::list_ptr_addr, list);
        write(list + 4, mode == viewer_shop::Mode::sell ? 1u : 0u);
        dev_window_snapshot_loaded(window.get());
        window->shop.update(upper.data(), stock.data(), memory.data(), true);
        viewer_merchant_cards::update_shop_or_unit_menu(window.get(), upper.data(), stock.data(), room.data(), 1);
        CHECK(window->shop_cards.visible && !window->shop_cards.canvas.empty());
        CHECK(window->shop.visit.mode == mode && !window->item_cards.visible);
    }

    write(viewer_shop::list_ptr_addr, 0);
    window->touch.press(10, 200, window->frames);
    dev_window_snapshot_loaded(window.get());
    CHECK(dev_window_touch(window.get()).down); // no auction modal to cancel
    CHECK(dev_window_presented_ui(window.get()) != dev_bare_scene_mode);
}

// SDL keeps its presented picture across a story flash. A load retires it even during battle.
void check_restart_picture() {
    const auto window = std::make_unique<DevWindow>();
    window->layout.mode = viewer_layout::Mode::single;
    window->presented_single = true;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    constexpr auto scene = viewer_page_memory::scene_addr - viewer_shop::ram_base;
    memory[scene + 3] = 1; // the high byte marks the battle module
    dev_window_guest_ram(window.get(), memory.data());
    window->bpage.slide = 1;
    window->shop.active = true;
    forget_restarted(window.get());
    CHECK(!window->shop.active && window->bpage.slide == 1 && window->has_last_picture());
    dev_window_snapshot_loaded(window.get());
    CHECK(!window->has_last_picture() && window->bpage.slide == 0);
}

void check_widescreen() {
    SDL_setenv("IVALICE_DEV_LAYOUT","single-hud",1);SDL_setenv("IVALICE_DEV_WIDE","1",1);
    SDL_setenv("IVALICE_DEV_WIDE_ASSETS","/nonexistent/wide-assets.ivwa",1);
    const auto dir=std::filesystem::temp_directory_path()/("ivalice-sdl-capture-"+std::to_string(static_cast<long long>(SDL_GetTicks())));
    std::filesystem::create_directories(dir);
    SDL_setenv("IVALICE_DEV_WINDOW_CAPTURE_DIR",dir.string().c_str(),1);
    SDL_setenv("IVALICE_DEV_WINDOW_CAPTURE_FRAMES","7,8",1);
    DevWindow* window=dev_window_create(nullptr);CHECK(window);
    CHECK(window->wide_mode && hud_mode(window) && window->captures.pending.size()==2);
    SDL_SetWindowSize(window->handle,1280,800);pump(window);
    int w=0,h=0;output_size(window,w,h);CHECK(w==1280 && h==800);
    const viewer_layout::Rect box=layout_box(window,w,h);CHECK(box.w==1280 && box.h==720 && box.y==40);
    check_loaded_clan_targets(window);
    // A ready card covers the whole 16:9 box; the bars outside it stay black.
    std::fill(window->pixels.begin(),window->pixels.begin()+256*192,0x00ff0000);
    std::fill(window->pixels.begin()+256*192,window->pixels.end(),0x000000ff);
    window->jobs_cards.visible=true;
    window->jobs_cards.canvas.assign(static_cast<size_t>(viewer_clan::width)*viewer_clan::height,0x00123456);
    window->jobs_cards.canvas[0]=0x00abcdef; // the card's own top-left pixel lands at the box's corner
    CHECK(menu_view(window).canvas==&window->jobs_cards.canvas);
    CHECK(render_frame(window));
    CHECK(pixel_at(window,640,400)==0x123456 && pixel_at(window,1279,759)==0x123456);
    CHECK(pixel_at(window,0,40)==0xabcdef && pixel_at(window,2,42)==0xabcdef);
    CHECK(pixel_at(window,640,10)==0 && pixel_at(window,640,790)==0);
    // A page without a picture yet: the game's screens stay, and nothing is read from the empty canvas.
    std::vector<uint32_t> jobs_picture;jobs_picture.swap(window->jobs_cards.canvas);
    CHECK(!menu_view(window).canvas && render_frame(window));
    window->system_page=DevWindow::SystemPage::slots;
    CHECK(!system_panel(window) && render_frame(window));
    window->system_page=DevWindow::SystemPage::none;
    jobs_picture.swap(window->jobs_cards.canvas);
    CHECK(render_frame(window));
    // A card button press reaches the game as a latched DS button only through the card's own map.
    CHECK(menu_button_at(window,box.w,box.h,-1,10)==0);
    check_notice(window,box); // over a drawn page: near the top of the 16:9 box
    check_quit_box(window,box);
    // Classic view (I / R3): both original screens side by side, upper left, lower (stylus) right.
    window->jobs_cards.visible=false;window->layout.info=true;
    CHECK(classic_view(window) && render_frame(window));
    CHECK(pixel_at(window,320,400)==0xff0000 && pixel_at(window,960,400)==0x0000ff);
    check_notice(window,box);
    window->layout.info=false;
    // Capture: the requested frames are written once, at the presented size.
    std::array<uint32_t,256*192> upper{},lower{};upper.fill(0x00ff0000);lower.fill(0x000000ff);
    focus(window,true);
    for(uint64_t frame=6;frame<=9;++frame)CHECK(dev_window_present(window,upper.data(),lower.data(),frame));
    for(int frame:{7,8}){
        const auto file=dir/("window-frame-"+std::to_string(frame)+".bmp");
        std::error_code ec;
        CHECK(std::filesystem::file_size(file,ec)==54u+1280u*800u*4u);
        std::filesystem::remove(file,ec);
    }
    CHECK(window->captures.pending.empty() && window->presented_single);
    // A held frame (previous picture kept on screen) is saved as the last presented picture.
    {
        viewer_capture::Frames held;held.directory=dir;held.pending={20,30,400};
        CHECK(!held.is_due_within(150) && held.is_due_within(19));
        CHECK(held.is_due_within(30) && !held.is_due_within(31,100));
        CHECK(!held.save_kept(20) && held.pending.size()==2); // nothing presented yet: dropped, not invented
        const std::array<uint32_t,4> px{1,2,3,4};held.keep(px.data(),2,2);
        CHECK(held.save_kept(30) && held.pending.size()==1);
        const auto file=dir/"window-frame-30.bmp";std::error_code ec;
        CHECK(std::filesystem::file_size(file,ec)==54u+16u);
        std::filesystem::remove(file,ec);
    }
    CHECK(!dev_window_wide_hud(window)); // no battle on screen: the runtime keeps every HUD piece at its DS place
    dev_window_snapshot_loaded(window);CHECK(!window->presented_single && !window->jobs_cards.visible);

    check_battle_reload(window, box);

    dev_window_destroy(window);
    std::error_code ec;std::filesystem::remove(dir,ec);
    for(const char* name:{"IVALICE_DEV_LAYOUT","IVALICE_DEV_WIDE","IVALICE_DEV_WIDE_ASSETS",
                          "IVALICE_DEV_WINDOW_CAPTURE_DIR","IVALICE_DEV_WINDOW_CAPTURE_FRAMES"})CHECK(::unsetenv(name)==0);
}
} // namespace

int main() {
    caller_thread=std::this_thread::get_id();check_pacing();
    SDL_setenv("IVALICE_DEV_WINDOW","10",1);CHECK(!dev_window_requested());
    SDL_setenv("IVALICE_DEV_WINDOW","1",1);CHECK(dev_window_requested());
    SDL_setenv("IVALICE_DEV_WINDOW_AUDIO","0",1);
    SDL_setenv("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD","0",1);
    DevWindow* window=dev_window_create(authored_audio);CHECK(window);
    CHECK(std::strcmp(std::getenv("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD"),"0")==0);
    CHECK(!window->sound_device.device && !window->audio.enabled() && audio_calls==0);
    pump(window);check_input(window);check_stylus(window);check_pixels(window);check_audio(window);
    SDL_Event close{};close.type=SDL_QUIT;CHECK(SDL_PushEvent(&close)==1);
    window->next_pump={};uint32_t ignored=0;CHECK(!dev_window_poll(window,&ignored));
    dev_window_destroy(window);dev_window_destroy(nullptr);
    CHECK(SDL_WasInit(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_AUDIO)==0);
    // Creation and cleanup are reusable without global SDL_Quit side effects.
    CHECK(::unsetenv("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD")==0);
    window=dev_window_create(nullptr);CHECK(window);
    CHECK(std::strcmp(std::getenv("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD"),"1")==0);
    dev_window_destroy(window);
    check_lost_pictures();
    check_clan_button_click();
    check_equipment_reload();
    check_pending_reload();
    check_shop_after_load();
    check_restart_picture();
    check_widescreen();
    CHECK(SDL_WasInit(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_AUDIO)==0);
    std::puts("SDL viewer authored pixels, input, pacing, audio, widescreen cards, capture and lifecycle: PASS");
}
