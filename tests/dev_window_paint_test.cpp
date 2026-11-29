/* Authored pixels, memory DCs and a hidden window. No game inputs.
 * Include the adapter to exercise its actual private compositor/resource path. */
#include "../runtime/dev_window_win32.cpp"
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"window paint check failed line %d\n",__LINE__);std::exit(1);}}while(0)
static void check_viewer_pacing(){
    ViewerPacing pacing;
    const auto start=pacing.origin;
    const auto period=std::chrono::microseconds(16715);
    CHECK(key_button(VK_TAB)==0);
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
    for(int i=0;i<3;++i)window.hud.update(window.pixels.data());CHECK(window.hud.page==viewer_hud::Page::battle && window.hud.queue.count==2);
    CHECK(compose_frame(&window,target,area));
    { const auto hp=hud_plan(&window,area);
      CHECK(hp.base.main==viewer_layout::fit(0,0,1280,800) && hp.queue && hp.law.w>0);
      CHECK(GetPixel(target,640,400)==RGB(255,0,0));                                 // battlefield
      { const auto& q=window.hud.queue;   // first opaque pixel of each window
        CHECK(GetPixel(target,hp.place[0].x+q.slot[0].ox0+1,hp.place[0].y+q.slot[0].oy0+1)==RGB(0xc0,0x40,0xe0));   // actor sprite
        CHECK(GetPixel(target,hp.place[1].x+q.slot[1].ox0+1,hp.place[1].y+q.slot[1].oy0+1)==RGB(0xd0,0x48,0x48)); } // next unit
      bool gold=false;for(int x=hp.lip.x;x<hp.lip.x+hp.lip.w;++x)gold|=GetPixel(target,x,hp.lip.y+viewer_hud::ds_to_px(hp,1)+1)==RGB(0xf7,0xdf,0x65);
      CHECK(gold);                                                                      // marker inside the lip
      CHECK(GetPixel(target,hp.helm.x+viewer_hud::ds_to_px(hp,1)+1,hp.helm.y+viewer_hud::ds_to_px(hp,6))==RGB(0x14,0x4d,0x7d)); // helm plate
      CHECK(GetPixel(target,hp.law.x+hp.law.w/2,hp.law.y+hp.law.h/2)==RGB(0xeb,0xd3,0x8a)); } // law panel (header)
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x00002830);   // blue info page
    window.pixels[4*256+60]=0x000082a2;window.pixels[4*256+200]=0x0000598a;
    for(int i=0;i<10;++i)window.hud.update(window.pixels.data());CHECK(window.hud.page==viewer_hud::Page::info);
    CHECK(compose_frame(&window,target,area));
    { const auto hp=hud_plan(&window,area);
      CHECK(GetPixel(target,hp.side.x+hp.side.w/2,hp.side.y+hp.side.h/2)==RGB(0,0x28,0x30));
      CHECK(GetPixel(target,hp.base.main.x+hp.base.main.w/2,400)==RGB(255,0,0)); }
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
int main(){
    check_single();
    check_stylus();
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
