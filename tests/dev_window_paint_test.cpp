/* Authored pixels, memory DCs and a hidden window. No game inputs.
 * Include the adapter to exercise its actual private compositor/resource path. */
#include "../runtime/dev_window_win32.cpp"
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"window paint check failed line %d\n",__LINE__);std::exit(1);}}while(0)
static void check_pixel_coverage(){
    // Two source pixels contribute equally to the middle column and row at 1.5x.
    // The crop starts one pixel into each row and ignores the non-image padding.
    const uint32_t sample[]={7,0,0xff0000,8, 9,0x00ff00,0xffff00,10};
    EnlargedPixels enlarged;
    enlarged.render(sample+1,4,2,2,3,3);
    const uint32_t expected[]={0,0x800000,0xff0000,0x008000,0x808000,0xff8000,
                               0x00ff00,0x80ff00,0xffff00};
    CHECK(std::equal(std::begin(expected),std::end(expected),enlarged.output.begin()));
    enlarged.render(sample+1,4,2,2,4,4);
    for(int y=0;y<4;++y)for(int x=0;x<4;++x)
        CHECK(enlarged.output[y*4+x]==sample[1+(y/2)*4+x/2]);
}
static void check_viewer_pacing(){
    ViewerPacing pacing;
    const auto start=pacing.origin;
    const auto period=std::chrono::microseconds(16715);
    CHECK(viewer_controls::Map{}.win32_table()[VK_TAB]==0 && viewer_controls::Map{}.win32_table()[VK_ESCAPE]==0);
    pacing.release(); // A stray release in normal play must preserve the schedule.
    CHECK(pacing.deadline(1,start)==start+period);
    pacing.press();
    CHECK(pacing.deadline(2,start)==start);
    pacing.press();
    const auto held_at=start+std::chrono::milliseconds(50);
    CHECK(pacing.deadline(600,held_at)==held_at);
    pacing.release();
    pacing.release(); // Both focus loss and key-up may arrive before presentation.
    const auto resumed=held_at+std::chrono::milliseconds(1);
    CHECK(pacing.deadline(690,resumed)==resumed);
    CHECK(pacing.deadline(691,resumed)==resumed+period);
    pacing.press();pacing.release();pacing.press(); // Re-press before a paced frame.
    CHECK(pacing.deadline(705,resumed)==resumed);
    pacing.release();
    const auto later=resumed+std::chrono::seconds(20);
    CHECK(pacing.deadline(850,later)==later);
    CHECK(pacing.deadline(852,later)==later+2*period);
}
static void check_stylus(){
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=window_proc;
    type.lpszClassName=L"IvaliceAuthoredTouch";CHECK(RegisterClassW(&type));
    DevWindow window;
    HWND handle=CreateWindowExW(0,type.lpszClassName,L"",WS_POPUP,0,0,600,812,
        nullptr,nullptr,instance,&window);
    CHECK(handle);window.frames=10;
    // Hidden 600x812 client: physical lower LCD occupies [44,556) x [428,812).
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(44,427));
    CHECK(!dev_window_touch(&window).down);
    SendMessageW(handle,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(44,428));
    CHECK(!dev_window_touch(&window).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(44,428));
    auto pen=dev_window_touch(&window);CHECK(pen.down && pen.x==0 && pen.y==0);
    SendMessageW(handle,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(555,811));
    pen=dev_window_touch(&window);CHECK(pen.down && pen.x==255 && pen.y==191);
    SendMessageW(handle,WM_LBUTTONUP,0,MAKELPARAM(555,811));
    window.frames=12;CHECK(dev_window_touch(&window).down);
    window.frames=13;CHECK(!dev_window_touch(&window).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(300,620));
    pen=dev_window_touch(&window);CHECK(pen.down && pen.x==128 && pen.y==96);
    window.frames+=10;CHECK(dev_window_touch(&window).down);
    SendMessageW(handle,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(556,620));
    CHECK(!dev_window_touch(&window).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(300,620));
    SendMessageW(handle,WM_KILLFOCUS,0,0);
    CHECK(!dev_window_touch(&window).down);
    CHECK(DestroyWindow(handle));CHECK(UnregisterClassW(type.lpszClassName,instance));
}
// Single-screen presentation (IVALICE_DEV_LAYOUT=single): lower screen fills
// the height, upper screen is a toggleable pop-up; touches map to the lower
// screen and never through the pop-up; host-only R3 never reaches the game.
static void check_single(){
    HDC target=CreateCompatibleDC(nullptr);CHECK(target);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=1280;info.bmiHeader.biHeight=-800;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* data=nullptr;HBITMAP bitmap=CreateDIBSection(target,&info,DIB_RGB_COLORS,&data,nullptr,0);CHECK(bitmap && data);
    HGDIOBJ original=SelectObject(target,bitmap);CHECK(original && original!=HGDI_ERROR);
    DevWindow window;window.layout=viewer_layout::parse("single");
    CHECK(single_screen(&window) && !window.layout.info);
    // Warm up Windows' font cache (normal and semibold Segoe UI) before counting objects.
    window.hint_until=std::chrono::steady_clock::now()+std::chrono::hours(1);
    RECT warmup{0,0,1280,800};CHECK(compose_frame(&window,target,warmup));release_backing(&window);
    window.hint_until={};CHECK(compose_frame(&window,target,warmup));release_backing(&window);
    const DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x0000ff00);  // upper green
    std::fill(window.pixels.begin()+256*192,window.pixels.end(),0x00ff0000);    // lower red
    RECT area{0,0,1280,800};
    CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,640,400)==RGB(255,0,0));   // main = lower screen
    CHECK(GetPixel(target,1100,100)==RGB(255,0,0));  // no pop-up while hidden
    CHECK(GetPixel(target,107,0)==RGB(255,0,0) && GetPixel(target,1172,799)==RGB(255,0,0));
    CHECK(GetPixel(target,1200,400)==RGB(0,0,0));    // right bar
    window.layout.info=true;CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,1100,100)==RGB(0,255,0));  // pop-up = upper screen
    CHECK(GetPixel(target,640,400)==RGB(255,0,0));
    for(auto arrange:{viewer_layout::Arrange::side,viewer_layout::Arrange::panel}){
        window.layout.arrange=arrange;CHECK(compose_frame(&window,target,area));
        const auto plan=single_plan(&window,area);
        CHECK(GetPixel(target,plan.main.x+plan.main.w/2,plan.main.y+plan.main.h/2)==RGB(255,0,0));
        CHECK(GetPixel(target,plan.info.x+plan.info.w/2,plan.info.y+plan.info.h/2)==RGB(0,255,0));
    }
    // Startup hint: drawn over the top of the play view while active, gone after.
    window.layout.arrange=viewer_layout::Arrange::overlay;window.layout.info=false;
    window.hint_until=std::chrono::steady_clock::now()+std::chrono::hours(1);
    CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,640,84)==RGB(20,24,36));   // hint box background
    CHECK(GetPixel(target,640,400)==RGB(255,0,0));   // rest of the play view untouched
    window.hint_until={};CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,640,84)==RGB(255,0,0));
    window.hint_until=std::chrono::steady_clock::now()+std::chrono::hours(1);
    for(int n=0;n<100;++n){area.right=640+n*7;area.bottom=400+n*5;CHECK(compose_frame(&window,target,area));}
    window.hint_until={};
    // Battle HUD (single-hud, pass 2): battlefield fills the height; the turn
    // queue (keyed game minis) stands on the lip under the height readout with
    // the gold marker; helm plate upper right; law panel open at battle start.
    window.layout=viewer_layout::parse("single-hud");CHECK(hud_mode(&window));
    area={0,0,1280,800};
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x00ebd38a);   // cream
    for(int x:{60,200})window.pixels[4*256+x]=0x00b23028;window.pixels[40*256+20]=0x00928241;
    for(int y=130;y<166;++y)for(int x=112;x<132;++x)window.pixels[y*256+x]=0x00c040e0;  // actor
    for(int y=156;y<176;++y)for(int x=170;x<188;++x)window.pixels[y*256+x]=0x00d04848;  // next unit
    for(int y=178;y<183;++y){window.pixels[y*256+131]=0x00ebcb79;window.pixels[y*256+132]=0x00ebcb79;}  // "01"
    for(int y:{179,181})for(int x:{121,126})window.pixels[y*256+x]=0x00ebcb79;
    auto* battle_lower=window.pixels.data()+256*192;
    battle_lower[2*256]=0x142c34;
    for(auto xy:{std::pair{4,2},std::pair{6,5},std::pair{3,8}})
        battle_lower[xy.second*256+xy.first]=0x4dc786;
    for(int i=0;i<3;++i)window.hud.update(window.pixels.data(),battle_lower);
    CHECK(window.hud.page==viewer_hud::Page::battle && window.hud.queue.count==2);
    // v0.4.1 ("keep it all relative"): the single-screen HUD layouts live in the window's 16:9 box
    // (1280x720 at y 40 in this 1280x800 window, black bars above and below); positions are box-relative.
    const viewer_layout::Rect bx=layout_box(&window,area);const RECT inner{0,0,bx.w,bx.h};
    CHECK(bx.x==0 && bx.y==40 && bx.w==1280 && bx.h==720);
    auto at=[&](int x,int y){return GetPixel(target,bx.x+x,bx.y+y);};
    CHECK(compose_frame(&window,target,area));
    { const auto hp=hud_plan(&window,inner);
      CHECK(hp.base.main==viewer_layout::fit(0,0,bx.w,bx.h) && hp.queue && hp.law.w>0);
      CHECK(at(640,360)==RGB(255,0,0));                                 // battlefield
      { const auto& q=window.hud.queue;   // first opaque pixel of each window
        CHECK(at(hp.place[0].x+q.slot[0].ox0+1,hp.place[0].y+q.slot[0].oy0+1)==RGB(0xc0,0x40,0xe0));   // actor sprite
        CHECK(at(hp.place[1].x+q.slot[1].ox0+1,hp.place[1].y+q.slot[1].oy0+1)==RGB(0xd0,0x48,0x48)); } // next unit
      bool gold=false;for(int x=hp.lip.x;x<hp.lip.x+hp.lip.w;++x)gold|=at(x,hp.lip.y+viewer_hud::ds_to_px(hp,1)+1)==RGB(0xf7,0xdf,0x65);
      CHECK(gold);                                                                      // marker inside the lip
      CHECK(at(hp.helm.x+viewer_hud::ds_to_px(hp,1)+1,hp.helm.y+viewer_hud::ds_to_px(hp,6))==RGB(0x14,0x4d,0x7d)); // helm plate
      CHECK(at(hp.law.x+hp.law.w/2,hp.law.y+hp.law.h/2)==RGB(0xeb,0xd3,0x8a)); // law panel (header)
      // Widescreen (owner, 2026-12-06: never an older draft): the law is not readable here
      // (law.ok false), so no panel at all; the battlefield shows where the old crop was.
      CHECK(!window.law.ok);window.wide_mode=true;CHECK(compose_frame(&window,target,area));
      CHECK(at(hp.law.x+hp.law.w/2,hp.law.y+hp.law.h/2)==RGB(255,0,0));
      CHECK(at(hp.law.x+4,hp.law.y+4)==RGB(255,0,0));
      window.wide_mode=false;CHECK(compose_frame(&window,target,area)); }
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x00002830);   // blue info page
    window.pixels[4*256+60]=0x000082a2;window.pixels[4*256+200]=0x0000598a;
    for(int i=0;i<10;++i)window.hud.update(window.pixels.data());CHECK(window.hud.page==viewer_hud::Page::info);
    CHECK(compose_frame(&window,target,area));
    { const auto hp=hud_plan(&window,inner);
      CHECK(at(hp.side.x+hp.side.w/2,hp.side.y+hp.side.h/2)==RGB(0,0x28,0x30));
      CHECK(at(hp.base.main.x+hp.base.main.w/2,360)==RGB(255,0,0)); }
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x0000ff00);
    window.layout=viewer_layout::parse("single");window.hud={};
    release_backing(&window);
    CHECK(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==before);
    SelectObject(target,original);DeleteObject(bitmap);DeleteDC(target);

    // Touch through the real window procedure on a hidden 1280x800 client.
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=window_proc;
    type.lpszClassName=L"IvaliceAuthoredSingle";CHECK(RegisterClassW(&type));
    DevWindow touch;touch.layout=viewer_layout::parse("single");
    HWND handle=CreateWindowExW(0,type.lpszClassName,L"",WS_POPUP,0,0,1280,800,nullptr,nullptr,instance,&touch);
    CHECK(handle);touch.frames=10;
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(106,400));   // left bar
    CHECK(!dev_window_touch(&touch).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(107,0));
    auto pen=dev_window_touch(&touch);CHECK(pen.down && pen.x==0 && pen.y==0);
    SendMessageW(handle,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(1172,799));
    pen=dev_window_touch(&touch);CHECK(pen.down && pen.x==255 && pen.y==191);
    SendMessageW(handle,WM_LBUTTONUP,0,MAKELPARAM(1172,799));touch.frames=20;
    // 'I' toggles the pop-up; a press under it is not a touch.
    SendMessageW(handle,WM_KEYDOWN,'I',0);CHECK(touch.layout.info);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(1000,100));
    CHECK(!dev_window_touch(&touch).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(640,400));
    pen=dev_window_touch(&touch);CHECK(pen.down && pen.x==128 && pen.y==96);
    SendMessageW(handle,WM_LBUTTONUP,0,MAKELPARAM(640,400));
    SendMessageW(handle,WM_KEYDOWN,'I',0);CHECK(!touch.layout.info);
    // F2 cycles arrangements; side/panel always show the info screen.
    SendMessageW(handle,WM_KEYDOWN,VK_F2,0);CHECK(touch.layout.arrange==viewer_layout::Arrange::side && touch.layout.info);
    SendMessageW(handle,WM_KEYDOWN,VK_F2,0);CHECK(touch.layout.arrange==viewer_layout::Arrange::panel);
    SendMessageW(handle,WM_KEYDOWN,VK_F2,0);CHECK(touch.layout.arrange==viewer_layout::Arrange::overlay);
    // Esc: a short press never closes; releasing cancels (hold timing: controls test).
    SendMessageW(handle,WM_KEYDOWN,VK_ESCAPE,0);CHECK(touch.quit_hold.held && !touch.closing);
    check_quit_hold(&touch);CHECK(!touch.closing);
    SendMessageW(handle,WM_KEYDOWN,VK_ESCAPE,1L<<30);CHECK(touch.quit_hold.held); // a repeat keeps the start
    SendMessageW(handle,WM_KEYUP,VK_ESCAPE,0);CHECK(!touch.quit_hold.held && !touch.closing);
    // R3 (host bit) toggles info and is removed from the game's buttons.
    const bool shown=touch.layout.info;
    touch.pad_buttons=static_cast<uint32_t>(viewer_pad::VIEWER_HOST_INFO)|static_cast<uint32_t>(DEV_BUTTON_A);update_buttons(&touch);
    CHECK(touch.layout.info!=shown);
    uint32_t buttons=0;CHECK(dev_window_poll(&touch,&buttons));
    CHECK((buttons&~viewer_pad::DS_BUTTON_MASK)==0 && (buttons&DEV_BUTTON_A));
    CHECK(DestroyWindow(handle));CHECK(UnregisterClassW(type.lpszClassName,instance));
    // Stacked mode ignores the presentation keys and R3.
    DevWindow stacked;CHECK(!single_screen(&stacked));
    stacked.pad_buttons=viewer_pad::VIEWER_HOST_INFO;update_buttons(&stacked);CHECK(!stacked.layout.info);
}
// Menu bar and Settings > Controls on hidden windows (never shown, no game).
static void check_menu_and_controls(){
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=window_proc;
    type.lpszClassName=L"IvaliceAuthoredMenu";CHECK(RegisterClassW(&type));
    DevWindow window;window.layout=viewer_layout::parse("single");
    window.menu=build_menu();CHECK(window.menu);
    RECT frame{0,0,960,540};AdjustWindowRect(&frame,WS_OVERLAPPEDWINDOW,TRUE);
    HWND handle=CreateWindowExW(0,type.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,frame.right-frame.left,frame.bottom-frame.top,
                                nullptr,window.menu,instance,&window);
    CHECK(handle);window.handle=handle;
    fit_client(handle,960,540);
    RECT client{};GetClientRect(handle,&client);
    CHECK(client.right==960 && client.bottom==540 && GetMenu(handle)==window.menu); // 16:9 picture kept exactly
    // A narrow window whose menu might wrap is corrected too.
    fit_client(handle,320,180);GetClientRect(handle,&client);CHECK(client.right==320 && client.bottom==180);
    fit_client(handle,960,540);
    // Greyed / ticked items follow the layout.
    update_menu(&window);
    CHECK(!(GetMenuState(window.menu,MENU_INFO,MF_BYCOMMAND)&MF_GRAYED));
    CHECK(GetMenuState(window.menu,MENU_LAW,MF_BYCOMMAND)&MF_GRAYED); // no objective panel in plain single mode
    SendMessageW(handle,WM_COMMAND,MENU_INFO,0);CHECK(window.layout.info);
    update_menu(&window);CHECK(GetMenuState(window.menu,MENU_INFO,MF_BYCOMMAND)&MF_CHECKED);
    SendMessageW(handle,WM_COMMAND,MENU_INFO,0);CHECK(!window.layout.info);
    // Full screen hides the menu bar; leaving it brings the bar and the same picture size back.
    SendMessageW(handle,WM_COMMAND,MENU_FULLSCREEN,0);CHECK(window.fullscreen && GetMenu(handle)==nullptr);
    SendMessageW(handle,WM_COMMAND,MENU_FULLSCREEN,0);CHECK(!window.fullscreen && GetMenu(handle)==window.menu);
    GetClientRect(handle,&client);CHECK(client.right==960 && client.bottom==540);
    // Opening the menu (Alt, F10 or mouse) lets go of held game keys and the Esc hold.
    SendMessageW(handle,WM_KEYDOWN,'Z',0);uint32_t buttons=0;CHECK(dev_window_poll(&window,&buttons) && (buttons&DEV_BUTTON_A));
    SendMessageW(handle,WM_KEYDOWN,VK_ESCAPE,0);CHECK(window.quit_hold.held);
    SendMessageW(handle,WM_ENTERMENULOOP,FALSE,0);
    CHECK(window.held==0 && !window.down['Z'] && !window.quit_hold.held);
    window.frames+=10;CHECK(dev_window_poll(&window,&buttons) && buttons==0);
    SendMessageW(handle,WM_EXITMENULOOP,FALSE,0);CHECK(window.held==0);

    // Settings > Controls: change keys and pad buttons at once, reset, save.
    const std::filesystem::path file=std::filesystem::temp_directory_path()/"ivalice-controls-dialog-test.ini";
    std::error_code ignore;std::filesystem::remove(file,ignore);
    window.controls_path=file.native();
    using Dialog=viewer_controls::Win32ControlsDialog;
    Dialog::Host host;host.map=&window.controls;host.pads=&window.pads;host.path=window.controls_path;
    host.apply=apply_controls;host.context=&window;
    HWND dialog=Dialog::create(handle,host);CHECK(dialog);
    Dialog::State* s=Dialog::state(dialog);CHECK(s && s->capture_row<0);
    // Click the keyboard box of row 0 (DS A), then press K.
    SendMessageW(dialog,WM_LBUTTONDOWN,0,MAKELPARAM(s->px(200),s->px(74+10)));
    CHECK(s->capture_row==0 && s->capture_col==1);
    SendMessageW(dialog,WM_KEYDOWN,VK_TAB,0);CHECK(s->capture_row==0 && s->status.find(L"used by the game window")!=std::wstring::npos);
    SendMessageW(dialog,WM_KEYDOWN,'K',0);
    CHECK(s->capture_row<0 && window.keys['K']==DEV_BUTTON_A && window.keys['Z']==0 && s->dirty());
    // Ctrl+click adds: A gets Space as well.
    SendMessageW(dialog,WM_LBUTTONDOWN,MK_CONTROL,MAKELPARAM(s->px(200),s->px(74+10)));
    SendMessageW(dialog,WM_KEYDOWN,VK_SPACE,0);
    CHECK(window.keys['K']==DEV_BUTTON_A && window.keys[VK_SPACE]==DEV_BUTTON_A);
    // Gamepad box of row 1 (DS B): R3 refused, then L2 taken.
    SendMessageW(dialog,WM_LBUTTONDOWN,0,MAKELPARAM(s->px(400),s->px(74+26+10)));
    CHECK(s->capture_row==1 && s->capture_col==2);
    Dialog::pad(dialog,viewer_pad::PAD_R3);CHECK(s->capture_row==1);
    Dialog::pad(dialog,viewer_pad::PAD_L2);
    CHECK(s->capture_row<0 && window.controls.pad.pad[1]==viewer_pad::PAD_L2);
    uint32_t stick=0;CHECK(viewer_pad::xinput_to_ds(0,0,0,stick,window.controls.pad,200,0)==DEV_BUTTON_B); // the live pad map changed
    // Esc during a capture cancels it; Save writes the file; it reads back the same.
    Dialog::begin(dialog,2,1,false);SendMessageW(dialog,WM_KEYDOWN,VK_ESCAPE,0);CHECK(s->capture_row<0 && IsWindow(dialog));
    // Row 2 is DS X (rows are in reading order, not bit order): its key goes to X, not Select.
    Dialog::begin(dialog,2,1,false);SendMessageW(dialog,WM_KEYDOWN,'V',0);
    CHECK(s->capture_row<0 && window.keys['V']==DEV_BUTTON_X);
    // Save-state row: F6 replaces F5 at once; its gamepad box is refused.
    Dialog::begin(dialog,12,1,false);SendMessageW(dialog,WM_KEYDOWN,VK_F6,0);
    CHECK(window.actions[VK_F6]==1 && window.actions[VK_F5]==0 && window.actions[VK_F8]==2);
    Dialog::begin(dialog,12,2,false);CHECK(s->capture_row<0);
    CHECK(Dialog::save(dialog) && !s->dirty());
    std::string text;CHECK(viewer_controls::read_file(window.controls_path,text));
    CHECK(viewer_controls::parse(text).errors.empty() && viewer_controls::parse(text).map==window.controls);
    // Reset to defaults: applies at once (unsaved until Save).
    SendMessageW(dialog,WM_COMMAND,Dialog::ID_RESET,0);
    CHECK(window.controls==viewer_controls::Map{} && window.keys==viewer_controls::Map{}.win32_table() && s->dirty());
    CHECK(window.actions==viewer_controls::Map{}.win32_actions());
    // F5 in the game window asks for a save state once; F8 for a load; the answer shows as a notice.
    SendMessageW(handle,WM_KEYDOWN,VK_F5,0);
    CHECK(dev_window_take_state_request(&window)==1 && dev_window_take_state_request(&window)==0);
    SendMessageW(handle,WM_KEYDOWN,VK_F8,0);CHECK(dev_window_take_state_request(&window)==2);
    SendMessageW(handle,WM_KEYDOWN,VK_F8,1L<<30);CHECK(dev_window_take_state_request(&window)==0); // key repeat
    dev_window_notice(&window,"State saved");CHECK(window.notice==L"State saved");
    CHECK(DestroyWindow(dialog));
    std::filesystem::remove(file,ignore);
    // File > Quit ends the session the same way as closing the window.
    SendMessageW(handle,WM_COMMAND,MENU_QUIT,0);CHECK(window.closing && !IsWindowVisible(handle));
    CHECK(DestroyWindow(handle));CHECK(UnregisterClassW(type.lpszClassName,instance));
}
// DPI awareness, WM_DPICHANGED and the remembered place (window.ini) on a
// hidden window (never shown, no game). Monitor sizes are this machine's.
static void check_dpi_and_place(){
    const char* mode=viewer_dpi::make_aware();
    CHECK(mode && viewer_dpi::make_aware()==mode); // once per process
    std::fprintf(stderr,"paint test: dpi awareness=%s system_dpi=%d\n",mode,viewer_dpi::system_dpi());
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=window_proc;
    type.lpszClassName=L"IvaliceAuthoredDpi";CHECK(RegisterClassW(&type));
    DevWindow window;window.layout=viewer_layout::parse("single");
    window.menu=build_menu();CHECK(window.menu);
    RECT frame{0,0,320,180};AdjustWindowRect(&frame,WS_OVERLAPPEDWINDOW,TRUE);
    HWND handle=CreateWindowExW(0,type.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,frame.right-frame.left,frame.bottom-frame.top,
                                nullptr,window.menu,instance,&window);
    CHECK(handle);window.handle=handle;
    CHECK(viewer_dpi::for_window(handle)>=96);
    window.dpi=96;fit_client(handle,320,180);
    // 100% -> 150%: the picture grows by the same factor (Windows suggests the outer rectangle).
    auto change=[&](int dpi){
        RECT outer{};GetWindowRect(handle,&outer);RECT client{};GetClientRect(handle,&client);
        RECT to=viewer_dpi::frame_for(RECT{0,0,client.right*dpi/window.dpi,client.bottom*dpi/window.dpi},WS_OVERLAPPEDWINDOW,true,dpi);
        OffsetRect(&to,outer.left-to.left,outer.top-to.top);
        SendMessageW(handle,WM_DPICHANGED,MAKEWPARAM(dpi,dpi),reinterpret_cast<LPARAM>(&to));
        GetClientRect(handle,&client);return client;
    };
    RECT client=change(144);CHECK(window.dpi==144 && client.right==480 && client.bottom==270);
    client=change(96);CHECK(window.dpi==96 && client.right==320 && client.bottom==180);
    // Full screen keeps covering its monitor; only the DPI is noted.
    window.fullscreen=true;
    RECT to{0,0,100,100};SendMessageW(handle,WM_DPICHANGED,MAKEWPARAM(120,120),reinterpret_cast<LPARAM>(&to));
    GetClientRect(handle,&client);CHECK(window.dpi==120 && client.right==320 && client.bottom==180);
    window.fullscreen=false;window.dpi=96;

    // window.ini: where it comes from.
    const std::filesystem::path folder=std::filesystem::temp_directory_path()/"ivalice-place-test";
    std::error_code ignore;std::filesystem::remove_all(folder,ignore);std::filesystem::create_directories(folder);
    const std::wstring controls=(folder/L"controls.ini").native(),place=(folder/L"window.ini").native();
    _wputenv_s(L"IVALICE_DEV_WINDOW_STATE",L"");
    CHECK(placement_path(controls)==place);
    CHECK(placement_path(L"").empty()); // no user folder: nothing remembered
    _wputenv_s(L"IVALICE_DEV_WINDOW_STATE",L"off");CHECK(placement_path(controls).empty());
    const std::wstring other=(folder/L"other.ini").native();
    _wputenv_s(L"IVALICE_DEV_WINDOW_STATE",other.c_str());CHECK(placement_path(controls)==other);
    _wputenv_s(L"IVALICE_DEV_WINDOW_STATE",L"");

    // Saved on close, used next time.
    window.place_path=place;
    SetWindowPos(handle,nullptr,40,60,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    CHECK(!window.have_normal);       // hidden: nothing recorded by itself
    record_normal(&window,true);CHECK(window.have_normal && window.normal_w==320 && window.normal_h==180 &&
                                      window.normal_outer.left==40 && window.normal_outer.top==60);
    save_placement(&window);
    std::string text;CHECK(viewer_controls::read_file(place,text));
    viewer_place::Saved saved=viewer_place::read(text,"single");
    CHECK(saved.ok && saved.x==40 && saved.y==60 && saved.w==320 && saved.h==180 && saved.dpi==96 && !saved.maximized);
    Placement chosen=choose_placement(&window);
    if(std::strcmp(chosen.source,"saved")==0){ // the primary monitor's work area starts near 0,0 (usual)
        CHECK(chosen.outer.x>=40 || chosen.outer.y>=60);
        if(chosen.dpi==96)CHECK(chosen.w==320 && chosen.h==180);
    }else std::fprintf(stderr,"paint test: saved place not used here (%s)\n",chosen.source);
    // A place on a monitor that is gone is ignored: the default size, on a monitor.
    std::filesystem::remove(place,ignore);
    {std::ofstream out(std::filesystem::path(place),std::ios::binary);out<<"[single]\nx = -100000\ny = 50\nwidth = 320\nheight = 180\n";}
    chosen=choose_placement(&window);
    CHECK(std::strcmp(chosen.source,"default-saved-offscreen")==0 && chosen.w%16==0 && chosen.h*16==chosen.w*10);
    std::vector<MonitorArea> monitors;EnumDisplayMonitors(nullptr,nullptr,add_monitor,reinterpret_cast<LPARAM>(&monitors));
    std::vector<viewer_place::Box> works;for(const MonitorArea& m:monitors)works.push_back(m.work);
    CHECK(!monitors.empty() && viewer_place::pick_work(chosen.outer,works)>=0);
    std::fprintf(stderr,"paint test: default single client=%dx%d dpi=%d at=%d,%d\n",chosen.w,chosen.h,chosen.dpi,chosen.outer.x,chosen.outer.y);
    // Other presentations keep their own sections.
    window.layout=viewer_layout::Options{};CHECK(std::strcmp(place_section(&window),"standard")==0);
    window.layout=viewer_layout::parse("single-hud");window.wide_mode=true;CHECK(std::strcmp(place_section(&window),"widescreen")==0);
    chosen=choose_placement(&window);CHECK(chosen.w*9==chosen.h*16); // exact 16:9 by default
    // Battle in 16:9: the edge cards move outward, except in the R3 / I classic view, which shows
    // the true DS lower screen (owner, 2026-12-06).
    window.wide_w=342;window.hud.battle_open=true;
    CHECK(dev_window_wide_hud(&window));
    window.layout.info=true;CHECK(classic_view(&window) && !dev_window_wide_hud(&window));
    window.layout.info=false;CHECK(dev_window_wide_hud(&window));
    window.hud.battle_open=false;window.wide_w=256;
    window.layout=viewer_layout::parse("single");window.wide_mode=false;
    window.place_path.clear();
    CHECK(DestroyWindow(handle));CHECK(UnregisterClassW(type.lpszClassName,instance));
    std::filesystem::remove_all(folder,ignore);

    // Stacked window at 150%: a taller help band (66 pixels); no drawing objects left behind.
    HDC target=CreateCompatibleDC(nullptr);CHECK(target);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=256;info.bmiHeader.biHeight=-428;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* data=nullptr;HBITMAP bitmap=CreateDIBSection(target,&info,DIB_RGB_COLORS,&data,nullptr,0);CHECK(bitmap && data);
    HGDIOBJ original=SelectObject(target,bitmap);
    DevWindow stacked;stacked.dpi=144;
    std::fill(stacked.pixels.begin(),stacked.pixels.end(),0x0000ff00);
    RECT area{0,0,256,428};CHECK(compose_frame(&stacked,target,area));
    const DWORD objects=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    CHECK(compose_frame(&stacked,target,area));CHECK(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==objects);
    CHECK(GetPixel(target,128,60)==RGB(0,0,0) && GetPixel(target,128,70)==RGB(0,255,0));
    CHECK(display_point(area,viewer_place::stacked_band(144),128,66).y==0 && display_point(area,viewer_place::stacked_band(144),128,65).y==-1);
    release_backing(&stacked);SelectObject(target,original);DeleteObject(bitmap);DeleteDC(target);
}
int main(){
    check_dpi_and_place();
    check_menu_and_controls();
    check_single();
    check_stylus();
    check_pixel_coverage();
    check_viewer_pacing();
    HDC target=CreateCompatibleDC(nullptr);CHECK(target);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=512;info.bmiHeader.biHeight=-900;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* data=nullptr;HBITMAP bitmap=CreateDIBSection(target,&info,DIB_RGB_COLORS,&data,nullptr,0);CHECK(bitmap && data);
    HGDIOBJ original=SelectObject(target,bitmap);CHECK(original && original!=HGDI_ERROR);
    DevWindow window;
    // Warm up Windows' stock font cache before counting owned drawing objects.
    RECT warmup{0,0,256,428};CHECK(compose_frame(&window,target,warmup));release_backing(&window);
    DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x0000ff00);
    std::fill(window.pixels.begin()+256*192,window.pixels.end(),0x00ff0000);
    RECT area{0,0,256,428};CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,5,50)==RGB(0,255,0));CHECK(GetPixel(target,5,250)==RGB(255,0,0));
    CHECK(GetPixel(target,5,42)==RGB(0,0,0));
    HBITMAP reused=window.backing_bitmap;CHECK(compose_frame(&window,target,area));CHECK(window.backing_bitmap==reused);
    std::fill(window.pixels.begin(),window.pixels.end(),0);CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,5,50)==RGB(0,0,0) && GetPixel(target,5,250)==RGB(0,0,0));
    for(int n=0;n<200;++n){area.right=256+n%100;area.bottom=428+n%200;CHECK(compose_frame(&window,target,area));}
    release_backing(&window);release_backing(&window);
    CHECK(!window.backing_dc && !window.backing_bitmap && !window.original_bitmap);
    CHECK(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==before);
    SelectObject(target,original);DeleteObject(bitmap);DeleteDC(target);
    std::puts("window stylus gestures, memory composition, blank frames, reuse and resize cleanup PASS");return 0;
}
