/* Authored pixels, memory DCs and a hidden window. No game inputs.
 * Include the adapter to exercise its actual private compositor/resource path. */
#include "../runtime/dev_window_win32.cpp"
#include <memory>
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
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;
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
// The widescreen layout (IVALICE_DEV_LAYOUT=single-hud with IVALICE_DEV_WIDE), the only single-screen
// layout since v0.4.3 (decision 3), on a 4:3 frame: the lower screen fills the height of the 16:9 box;
// I / R3 shows the classic view (both DS screens side by side); touches map to the lower screen;
// host-only R3 never reaches the game.
static void widescreen(DevWindow& window){window.layout=viewer_layout::parse("single-hud",true);window.wide_mode=true;}
// A message ("State saved", a start notice) is drawn over every page, the optional local title art included.
static void check_notice_on_title(){
    HDC target=CreateCompatibleDC(nullptr);CHECK(target);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=640;info.bmiHeader.biHeight=-360;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* data=nullptr;HBITMAP bitmap=CreateDIBSection(target,&info,DIB_RGB_COLORS,&data,nullptr,0);CHECK(bitmap && data);
    HGDIOBJ original=SelectObject(target,bitmap);
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;widescreen(window);
    auto& page=window.title_crest.wide;page.w=64;page.h=36;
    page.art.assign(64u*36u,0x00204060u);page.frame=page.art;window.title_crest.shown=true;
    const RECT area{0,0,640,360};
    // The box is centred under the top edge: letters 15 high, so its paper starts at row 15 and is gone well above the menu.
    const auto gold=[&](){int n=0;for(int y=0;y<360;++y)n+=GetPixel(target,320,y)==RGB(200,170,90);return n;};
    CHECK(compose_frame(&window,target,area) && gold()==0 && GetPixel(target,320,100)==RGB(0x20,0x40,0x60));
    dev_window_notice(&window,"State saved");
    CHECK(compose_frame(&window,target,area) && gold()==4);   // its frame, two pixels above and below
    CHECK(GetPixel(target,320,100)==RGB(0x20,0x40,0x60) && GetPixel(target,320,300)==RGB(0x20,0x40,0x60));
    window.notice_until=std::chrono::steady_clock::now();
    CHECK(compose_frame(&window,target,area) && gold()==0);
    // A soft reset: both DS screens are switched off (white). Our page still holds its picture, but is not drawn.
    const auto screens=[&](uint32_t upper,uint32_t lower){
        std::fill_n(window.pixels.begin(),256u*192u,upper);std::fill_n(window.pixels.begin()+256u*192u,256u*192u,lower);
        window.restart.update(window.pixels.data(),window.pixels.data()+256u*192u);};
    const auto shows=[&](COLORREF c){return GetPixel(target,2,2)==c && GetPixel(target,320,100)==c && GetPixel(target,637,357)==c;};
    screens(0x102030,0xffffff);CHECK(compose_frame(&window,target,area) && shows(RGB(0x20,0x40,0x60))); // only one of them white: a page as before
    screens(0xffffff,0xffffff);CHECK(compose_frame(&window,target,area) && shows(RGB(255,255,255)));
    // After the white both screens stay black for 26 pictures, and our page does not come back over them.
    screens(0xffffff,0xffffff);screens(0,0);CHECK(compose_frame(&window,target,area) && shows(RGB(0,0,0)));
    screens(0,0);CHECK(compose_frame(&window,target,area) && shows(RGB(0,0,0)));
    window.pixels[256u*192u+77]=0x808080;window.restart.update(window.pixels.data(),window.pixels.data()+256u*192u); // the game draws again
    CHECK(compose_frame(&window,target,area) && shows(RGB(0x20,0x40,0x60)));
    screens(0,0);CHECK(compose_frame(&window,target,area) && shows(RGB(0x20,0x40,0x60))); // dark screens alone are no reset
    // Unit Info keeps its last picture while the next page is not ready; white screens end that wait at once.
    window.selected_unit.holding_parent=true;page.frame.assign(64u*36u,0x00c08040u);
    screens(0x102030,0x405060);CHECK(compose_frame(&window,target,area) && shows(RGB(0x20,0x40,0x60)));
    screens(0xffffff,0xffffff);CHECK(compose_frame(&window,target,area) && shows(RGB(255,255,255)));
    release_backing(&window);SelectObject(target,original);DeleteObject(bitmap);DeleteDC(target);
}
// A soft reset shuts every page of ours. A page left as it was held its picture through the black after the white: the
// Item List came back for 26 pictures, half drawn (Dec 22, reset at 2314 of the way in from the roster).
static void check_reset_shuts_pages(){
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;widescreen(window);window.shop_panel=true;
    const auto open=[&](){
        window.item_cards.visible=window.selected_unit.visible=window.party_equipment.visible=window.ability_cards.visible=true;
        window.jobs_cards.visible=window.fitting_cards.visible=window.shop_cards.visible=window.bazaar_cards.visible=true;
        window.new_item.page=window.new_item.visible=window.pub_cards.visible=window.house_card.visible=window.trials_visible=true;
        window.clan_transition.visible=window.dispatch.visible=true;window.unit_view.use=true;
        window.shop.active=window.fitting.active=window.fitting.tracking=true;
        window.held_card.assign(16,1u);window.held_family=viewer_card_owner::Family::shop;
        window.last_single_box = {0, 0, 1280, 720};
        CHECK(window.has_last_picture());
    };
    // Would a page keep the last picture, if there were one? (The reset itself throws the picture away.)
    const auto keeps_a_picture = [&] {
        const auto box = window.last_single_box;
        window.last_single_box.w = 1;
        const bool keeps = still_picture(&window);
        window.last_single_box = box;
        return keeps;
    };
    const auto shut=[&](){
        return !window.item_cards.visible && !window.selected_unit.visible && !window.party_equipment.visible && !window.ability_cards.visible &&
               !window.jobs_cards.visible && !window.fitting_cards.visible && !window.shop_cards.visible && !window.bazaar_cards.visible &&
               !window.new_item.page && !window.new_item.visible && !window.pub_cards.visible && !window.house_card.visible && !window.trials_visible &&
               !window.clan_transition.visible && !window.dispatch.visible && !window.unit_view.use &&
               !window.shop.active && !window.fitting.active && !window.fitting.tracking && window.held_card.empty() &&
               !window.has_last_picture() && !keeps_a_picture();
    };
    std::vector<uint32_t> upper(256u*192u,0xffffffu),lower=upper;
    uint64_t frame=100;
    const auto show=[&](){observe_frame(&window,upper.data(),lower.data(),nullptr,0,nullptr,0,++frame);};
    // A white picture alone (a flash, a story scene) ends no battle and leaves its law card open.
    std::vector<uint8_t> ram(viewer_shop::ram_size,0);window.guest_ram=ram.data();
    const uint32_t scene=viewer_page_memory::scene_addr-viewer_shop::ram_base;
    ram[scene+2]=1;ram[scene+3]=1; // 0x01010000: a battle
    open();window.law_open=true;window.law_slide=9;show();CHECK(window.restart.on && shut() && window.law_open && window.law_slide>0);
    ram[scene+2]=ram[scene+3]=0;   // after a reset the memory names no scene
    show();CHECK(!window.law_open && window.law_slide==0);
    std::fill(upper.begin(),upper.end(),0u);lower=upper;
    open();show();CHECK(window.restart.on && shut()); // black after the white
    lower[5000]=0x00f8f8f8u;show();CHECK(!window.restart.on && shut()); // the first logo
}

// Loading a bare field must retire the old unit's panel before another click or repaint.
static void check_load_over_battle_panel() {
    const auto storage = std::make_unique<DevWindow>();
    auto* window = storage.get();
    widescreen(*window);
    window->wide_w = 342;
    window->shop_panel = true;
    window->hud.battle_open = true;
    window->fitting.tracking = true;
    window->fitting.active = true;
    window->bpage = {viewer_hud::law_slide_frames, true};
    const RECT client{0, 0, 1280, 720};
    const auto before = hud_plan(window, client);
    CHECK(before.cover.w > 0);
    viewer_battle_panel::update(window, merchant_show(window), before, client.right, client.bottom);
    CHECK(viewer_battle_panel::is_visible(window, before));

    dev_window_snapshot_loaded(window);
    const auto restored = hud_plan(window, client);
    CHECK(restored.wide.w > 0 && restored.cover.w == 0);
    CHECK(!viewer_battle_panel::is_visible(window, restored));
    CHECK(window->bpage_px.empty() && window->bpage_rect == viewer_layout::Rect{});
    CHECK(!window->bpage.redraw && window->bpage.slide == 0);

    // The tracker also serves the shop. A load outside battle must leave that owner alone.
    window->hud.battle_open = false;
    window->fitting.active = true;
    dev_window_snapshot_loaded(window);
    CHECK(window->fitting.active);
}

static void check_single(){
    HDC target=CreateCompatibleDC(nullptr);CHECK(target);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=1280;info.bmiHeader.biHeight=-800;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* data=nullptr;HBITMAP bitmap=CreateDIBSection(target,&info,DIB_RGB_COLORS,&data,nullptr,0);CHECK(bitmap && data);
    HGDIOBJ original=SelectObject(target,bitmap);CHECK(original && original!=HGDI_ERROR);
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;widescreen(window);
    CHECK(single_screen(&window) && hud_mode(&window) && !window.layout.info);
    // Warm up Windows' font cache (normal and semibold Segoe UI) before counting objects.
    window.hint_until=std::chrono::steady_clock::now()+std::chrono::hours(1);
    RECT warmup{0,0,1280,800};CHECK(compose_frame(&window,target,warmup));release_backing(&window);
    window.hint_until={};CHECK(compose_frame(&window,target,warmup));release_backing(&window);
    const DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x0000ff00);  // upper green
    std::fill(window.pixels.begin()+256*192,window.pixels.end(),0x00ff0000);    // lower red
    RECT area{0,0,1280,800};
    // The 16:9 box: 1280x720 at y 40 in this 1280x800 window; the play view 960x720 in its middle.
    CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,640,400)==RGB(255,0,0));   // main = lower screen
    CHECK(GetPixel(target,1100,100)==RGB(255,0,0));  // no pop-up while hidden
    CHECK(GetPixel(target,160,40)==RGB(255,0,0) && GetPixel(target,1119,759)==RGB(255,0,0));
    CHECK(GetPixel(target,1200,400)==RGB(0,0,0));    // right bar
    CHECK(GetPixel(target,640,20)==RGB(0,0,0));      // bar above the 16:9 box
    // I / R3: the classic view, the two DS screens side by side (1280x480 at y 120 of the box).
    window.layout.info=true;CHECK(classic_view(&window) && compose_frame(&window,target,area));
    CHECK(GetPixel(target,320,400)==RGB(0,255,0));   // upper screen at the left
    CHECK(GetPixel(target,960,400)==RGB(255,0,0));   // lower screen at the right
    CHECK(GetPixel(target,640,100)==RGB(0,0,0));
    // Startup hint: drawn over the top of the play view while active, gone after.
    window.layout.info=false;
    window.hint_until=std::chrono::steady_clock::now()+std::chrono::hours(1);
    CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,640,116)==RGB(20,24,36));  // hint box background (box y 72 + 4)
    CHECK(GetPixel(target,640,400)==RGB(255,0,0));   // rest of the play view untouched
    window.hint_until={};CHECK(compose_frame(&window,target,area));
    CHECK(GetPixel(target,640,116)==RGB(255,0,0));
    window.hint_until=std::chrono::steady_clock::now()+std::chrono::hours(1);
    for(int n=0;n<100;++n){area.right=640+n*7;area.bottom=400+n*5;CHECK(compose_frame(&window,target,area));}
    window.hint_until={};
    // Battle HUD (single-hud, pass 2) on a 4:3 frame: battlefield fills the height; the turn
    // queue (keyed game minis) stands on the lip under the height readout with
    // the gold marker; helm plate upper right; law panel place open at battle start.
    area={0,0,1280,800};
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x00ebd38a);   // cream
    for(int x:{60,200})window.pixels[4*256+x]=0x00b23028;window.pixels[40*256+20]=0x00928241;
    for(int y=92;y<192;++y)for(int x=0;x<256;++x)window.pixels[y*256+x]=viewer_strip::ground(x,y).rgb;  // the ring: on every battle page of the game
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
      {   // A turn ends: six figures at once, the last where the first stands, half there; every slot has its own match.
          auto& q=window.hud.queue;const auto kept=q;
          CHECK(q.slot.size()==viewer_hud::queue_slots && window.menu_match.size()==viewer_hud::queue_slots && hp.place.size()==viewer_hud::queue_slots);
          q.count=static_cast<int>(viewer_hud::queue_slots);q.shift=viewer_hud::mini_step;
          q.slot[2]=q.slot[3]=q.slot[4]=q.slot[1];q.slot[1].alpha=0;q.slot[5]=q.slot[0];q.slot[0].alpha=254;q.slot[5].alpha=128;
          for(uint32_t& v:q.slot[5].px)if(v)v=0xff20c040u;
          CHECK(compose_frame(&window,target,area));
          const auto sp=hud_plan(&window,inner);const auto& s=q.slot[5];
          const COLORREF mix=at(sp.place[5].x+s.ox0+1,sp.place[5].y+s.oy0+1);
          CHECK(std::abs(GetRValue(mix)-0x70)<=2 && std::abs(GetGValue(mix)-0x80)<=2 && std::abs(GetBValue(mix)-0x90)<=2); // half the unit that acted over the new one
          for(size_t i:{2u,3u,4u})CHECK(at(sp.place[i].x+q.slot[i].ox0+1,sp.place[i].y+q.slot[i].oy0+1)==RGB(0xd0,0x48,0x48));
          CHECK(sp.place[2].x==hp.place[1].x);                                               // the scroll is over: one place on
          q=kept;CHECK(compose_frame(&window,target,area));
      }
      bool gold=false;for(int x=hp.lip.x;x<hp.lip.x+hp.lip.w;++x)gold|=at(x,hp.lip.y+viewer_hud::ds_to_px(hp,1)+1)==RGB(0xf7,0xdf,0x65);
      CHECK(gold);                                                                      // marker inside the lip
      CHECK(at(hp.helm.x+viewer_hud::ds_to_px(hp,1)+1,hp.helm.y+viewer_hud::ds_to_px(hp,6))==RGB(0x14,0x4d,0x7d)); // helm plate
      // Widescreen (owner, 2026-12-06: never an older draft): the law is not readable here
      // (law.ok false), so no panel at all; the battlefield shows where the old crop was.
      CHECK(!window.law.ok);
      CHECK(at(hp.law.x+hp.law.w/2,hp.law.y+hp.law.h/2)==RGB(255,0,0));
      CHECK(at(hp.law.x+4,hp.law.y+4)==RGB(255,0,0)); }
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x00002830);   // blue info page
    window.pixels[60]=0x000082a2;window.pixels[4*256+200]=0x0000598a;
    for(int i=0;i<10;++i)window.hud.update(window.pixels.data());CHECK(window.hud.page==viewer_hud::Page::info);
    CHECK(compose_frame(&window,target,area));
    { const auto hp=hud_plan(&window,inner);
      // v0.4.3 (decision 3): a page on a 4:3 frame shows the game's own screen, no old side column or gold frame.
      CHECK(at(hp.base.main.x+hp.base.main.w/2,360)==RGB(255,0,0));
      bool old_frame=false;
      for(int y=0;y<bx.h;y+=2)for(int x=0;x<bx.w;x+=2)old_frame|=at(x,y)==RGB(200,170,90) || at(x,y)==RGB(0,0x28,0x30);
      CHECK(!old_frame); }
    std::fill(window.pixels.begin(),window.pixels.begin()+256*192,0x0000ff00);
    window.hud={};
    release_backing(&window);
    CHECK(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==before);
    SelectObject(target,original);DeleteObject(bitmap);DeleteDC(target);

    // Touch through the real window procedure on a hidden 1280x800 client.
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=window_proc;
    type.lpszClassName=L"IvaliceAuthoredSingle";CHECK(RegisterClassW(&type));
    const auto touch_=std::make_unique<DevWindow>();DevWindow& touch=*touch_;widescreen(touch);
    HWND handle=CreateWindowExW(0,type.lpszClassName,L"",WS_POPUP,0,0,1280,800,nullptr,nullptr,instance,&touch);
    CHECK(handle);touch.frames=10;
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(159,400));   // left bar
    CHECK(!dev_window_touch(&touch).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(160,40));
    auto pen=dev_window_touch(&touch);CHECK(pen.down && pen.x==0 && pen.y==0);
    SendMessageW(handle,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(1119,759));
    pen=dev_window_touch(&touch);CHECK(pen.down && pen.x==255 && pen.y==191);
    SendMessageW(handle,WM_LBUTTONUP,0,MAKELPARAM(1119,759));touch.frames=20;
    // 'I' toggles the classic view; only its right-hand (lower) screen is the stylus.
    SendMessageW(handle,WM_KEYDOWN,'I',0);CHECK(touch.layout.info);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(1000,100));
    CHECK(!dev_window_touch(&touch).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(960,400));
    pen=dev_window_touch(&touch);CHECK(pen.down && pen.x==128 && pen.y==96);
    SendMessageW(handle,WM_LBUTTONUP,0,MAKELPARAM(960,400));
    SendMessageW(handle,WM_KEYDOWN,'I',0);CHECK(!touch.layout.info);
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
    const auto stacked_=std::make_unique<DevWindow>();DevWindow& stacked=*stacked_;CHECK(!single_screen(&stacked));
    stacked.pad_buttons=viewer_pad::VIEWER_HOST_INFO;update_buttons(&stacked);CHECK(!stacked.layout.info);
}
// A late Tab release must leave R2 active, even if Alt changed the release message.
static void check_fast_forward_keys(DevWindow& window) {
    window.pad_buttons = viewer_pad::PadMap{}.apply(viewer_pad::PAD_R2);
    update_buttons(&window);
    CHECK(window.pacing.mode == ViewerPacing::Mode::fast_forward);
    SendMessageW(window.handle, WM_KEYUP, VK_TAB, 0);
    CHECK(window.pacing.mode == ViewerPacing::Mode::fast_forward);
    SendMessageW(window.handle, WM_SYSKEYUP, VK_TAB, 0);
    CHECK(window.pacing.mode == ViewerPacing::Mode::fast_forward);

    // A hidden window cannot take keyboard focus. Start the Tab hold directly.
    window.pacing.press();
    window.pad_buttons = 0;
    update_buttons(&window);
    CHECK(window.pacing.mode == ViewerPacing::Mode::fast_forward);
    SendMessageW(window.handle, WM_KEYUP, VK_TAB, 0);
    CHECK(window.pacing.mode == ViewerPacing::Mode::resume);

    window.pad_buttons = viewer_pad::PadMap{}.apply(viewer_pad::PAD_R2);
    update_buttons(&window);
    window.pacing.press();
    SendMessageW(window.handle, WM_KILLFOCUS, 0, 0);
    CHECK(window.pacing.mode == ViewerPacing::Mode::resume);
    CHECK(window.held == 0 && window.pad_buttons == 0);
}
// Menu bar and Settings > Controls on hidden windows (never shown, no game).
static void check_menu_and_controls(){
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=window_proc;
    type.lpszClassName=L"IvaliceAuthoredMenu";CHECK(RegisterClassW(&type));
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;widescreen(window);
    window.menu=build_menu();CHECK(window.menu);
    RECT frame{0,0,960,540};AdjustWindowRect(&frame,WS_OVERLAPPEDWINDOW,TRUE);
    HWND handle=CreateWindowExW(0,type.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,frame.right-frame.left,frame.bottom-frame.top,
                                nullptr,window.menu,instance,&window);
    CHECK(handle);window.handle=handle;
    check_fast_forward_keys(window);
    fit_client(handle,960,540);
    RECT client{};GetClientRect(handle,&client);
    CHECK(client.right==960 && client.bottom==540 && GetMenu(handle)==window.menu); // 16:9 picture kept exactly
    // A narrow window whose menu might wrap is corrected too.
    fit_client(handle,320,180);GetClientRect(handle,&client);CHECK(client.right==320 && client.bottom==180);
    fit_client(handle,960,540);
    // Greyed / ticked items follow the layout.
    update_menu(&window);
    CHECK(!(GetMenuState(window.menu,MENU_INFO,MF_BYCOMMAND)&MF_GRAYED));
    CHECK(!(GetMenuState(window.menu,MENU_LAW,MF_BYCOMMAND)&MF_GRAYED)); // the objective panel (J) in widescreen
    SendMessageW(handle,WM_COMMAND,MENU_INFO,0);CHECK(window.layout.info);
    update_menu(&window);CHECK(GetMenuState(window.menu,MENU_INFO,MF_BYCOMMAND)&MF_CHECKED);
    SendMessageW(handle,WM_COMMAND,MENU_INFO,0);CHECK(!window.layout.info);
    // Full screen hides the menu bar; leaving it brings the bar and the same picture size back.
    SendMessageW(handle,WM_COMMAND,MENU_FULLSCREEN,0);CHECK(window.fullscreen && GetMenu(handle)==nullptr);
    SendMessageW(handle,WM_COMMAND,MENU_FULLSCREEN,0);CHECK(!window.fullscreen && GetMenu(handle)==window.menu);
    GetClientRect(handle,&client);CHECK(client.right==960 && client.bottom==540);
    // A tap that is over before the next frame still sends the card after a broken law away; a key that is no button of the
    // game does not.
    window.law_cards.popup.player_input=false;
    SendMessageW(handle,WM_KEYDOWN,VK_ESCAPE,0);SendMessageW(handle,WM_KEYUP,VK_ESCAPE,0);
    CHECK(!window.law_cards.popup.player_input);
    SendMessageW(handle,WM_KEYDOWN,'Z',0);SendMessageW(handle,WM_KEYUP,'Z',0);
    CHECK(window.held==0 && window.law_cards.popup.player_input);
    window.law_cards.popup.player_input=false;window.frames+=10;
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
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;widescreen(window);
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
    viewer_place::Saved saved=viewer_place::read(text,"widescreen");
    CHECK(saved.ok && saved.x==40 && saved.y==60 && saved.w==320 && saved.h==180 && saved.dpi==96 && !saved.maximized);
    Placement chosen=choose_placement(&window);
    if(std::strcmp(chosen.source,"saved")==0){ // the primary monitor's work area starts near 0,0 (usual)
        CHECK(chosen.outer.x>=40 || chosen.outer.y>=60);
        if(chosen.dpi==96)CHECK(chosen.w==320 && chosen.h==180);
    }else std::fprintf(stderr,"paint test: saved place not used here (%s)\n",chosen.source);
    // A place on a monitor that is gone is ignored: the default size, on a monitor.
    std::filesystem::remove(place,ignore);
    {std::ofstream out(std::filesystem::path(place),std::ios::binary);out<<"[widescreen]\nx = -100000\ny = 50\nwidth = 320\nheight = 180\n";}
    chosen=choose_placement(&window);
    CHECK(std::strcmp(chosen.source,"default-saved-offscreen")==0 && chosen.w%16==0 && chosen.w*9==chosen.h*16);
    std::vector<MonitorArea> monitors;EnumDisplayMonitors(nullptr,nullptr,add_monitor,reinterpret_cast<LPARAM>(&monitors));
    std::vector<viewer_place::Box> works;for(const MonitorArea& m:monitors)works.push_back(m.work);
    CHECK(!monitors.empty() && viewer_place::pick_work(chosen.outer,works)>=0);
    std::fprintf(stderr,"paint test: default widescreen client=%dx%d dpi=%d at=%d,%d\n",chosen.w,chosen.h,chosen.dpi,chosen.outer.x,chosen.outer.y);
    // Other presentations keep their own sections.
    window.layout=viewer_layout::Options{};CHECK(std::strcmp(place_section(&window),"standard")==0);
    widescreen(window);CHECK(std::strcmp(place_section(&window),"widescreen")==0);
    chosen=choose_placement(&window);CHECK(chosen.w*9==chosen.h*16); // exact 16:9 by default
    // Battle in 16:9: the edge cards move outward, except in the R3 / I classic view, which shows
    // the true DS lower screen (owner, 2026-12-06).
    window.wide_w=342;window.hud.battle_open=true;
    CHECK(dev_window_wide_hud(&window));
    window.layout.info=true;CHECK(classic_view(&window) && !dev_window_wide_hud(&window));
    window.layout.info=false;CHECK(dev_window_wide_hud(&window));
    // The page of a newly available item reads the L R button at its DS place: moved to the 16:9 edge, only an empty
    // button was left of it in the window (Bazaar, 6956-6991 and 7056-7271; whole on the DS screens).
    window.hud.battle_open=false;CHECK(dev_window_wide_hud(&window));
    window.new_item.page=true;CHECK(new_item_page(&window) && !dev_window_wide_hud(&window));
    window.new_item.page=false;CHECK(dev_window_wide_hud(&window));
    // A page that cannot be drawn shows both DS screens: the item's card is on the upper one.
    window.new_item.native_pair=true;CHECK(classic_view(&window) && !dev_window_wide_hud(&window));
    window.new_item.native_pair=false;CHECK(!classic_view(&window));
    window.hud.battle_open=false;window.wide_w=256;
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
    const auto stacked_=std::make_unique<DevWindow>();DevWindow& stacked=*stacked_;stacked.dpi=144;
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
    check_notice_on_title();
    check_reset_shuts_pages();
    check_load_over_battle_panel();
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
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;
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
