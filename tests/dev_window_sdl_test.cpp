/* Authored display, input and audio only, using SDL's dummy devices. Including
 * the adapter tests actual event/composition paths without exposing test APIs. */
#include "../runtime/dev_window_sdl.cpp"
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
    check_widescreen();
    CHECK(SDL_WasInit(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_AUDIO)==0);
    std::puts("SDL viewer authored pixels, input, pacing, audio, widescreen cards, capture and lifecycle: PASS");
}
