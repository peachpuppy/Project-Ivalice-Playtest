/* Authored pixels, memory DCs and a hidden window. No game inputs.
 * Include the adapter to exercise its actual private compositor/resource path. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <chrono>
#include "../runtime/dev_window_wait_win32.hpp"
// A screen on which showing a picture waits for the next refresh. Zero: it never waits, as Windows does with GDI.
static std::chrono::microseconds authored_refresh{0};
static unsigned shown_pictures=0;
static BOOL copy_to_authored_screen(HDC to,int x,int y,int w,int h,HDC from,int from_x,int from_y,DWORD operation){
    const BOOL copied=BitBlt(to,x,y,w,h,from,from_x,from_y,operation);
    if(!WindowFromDC(to))return copied; // only from one picture in memory to another
    ++shown_pictures;
    if(authored_refresh.count()==0)return copied;
    using Clock=std::chrono::steady_clock;
    const auto refresh=std::chrono::duration_cast<Clock::duration>(authored_refresh);
    static viewer_wait::HighResolutionWait wait; // a plain sleep can be a whole refresh too long
    wait.until(Clock::time_point((Clock::now().time_since_epoch()/refresh+1)*refresh));
    return copied;
}
// Windows does not ask a hidden window to paint, and the windows of this test stay hidden.
static BOOL paint_hidden_window(HWND handle){SendMessageW(handle,WM_PAINT,0,0);return TRUE;}
#define BitBlt copy_to_authored_screen
#define UpdateWindow paint_hidden_window
#include "../runtime/dev_window_win32.cpp"
#undef UpdateWindow
#undef BitBlt
#include "message_window_memory.hpp"
#include <memory>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"window paint check failed line %d\n",__LINE__);std::exit(1);}}while(0)
// The pictures that the renderer had drawn before the press, and the first one of the new view.
static void let_view_change(DevWindow& window) {
    for (int picture = 0; picture <= viewer_layout::MapDialSwitch::drawn_ahead; ++picture) {
        viewer_view_switch::take_picture(&window);
    }
}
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
static void widescreen(DevWindow& window){window.layout=viewer_layout::parse("single-hud",true);}
// Synthetic client coordinates only. The Win32 handler removes the 16:9
// box offset before asking the live card for a stacked stylus point.
static void check_shifted_roster_touch() {
    namespace unit = viewer_selected_unit;
    const auto window = std::make_unique<DevWindow>();
    widescreen(*window);
    window->wide_w = 342;
    auto& card = window->selected_unit;
    card.visible = card.interactive = card.has_buttons = true;
    card.canvas.resize(384 * 216);
    constexpr int shift = 28;
    constexpr int extra_rows = viewer_fitting_room::equipment_slots * viewer_jobs_cards::unit_page::GearWrap::step;
    auto gear = unit::roster_gear;
    gear.x += 16;
    gear.w -= 16;
    gear.h += extra_rows;
    unit::map_roster(card.hits, window->wide_w, unit::roster_stats, shift, true, gear);
    window->unit_view.use = window->unit_view.live_card = true;
    window->unit_view.out = card.canvas;
    CHECK(menu_view(window.get()).hits == &card.hits);

    const auto check = [&](int width, int height, int top, int rows) {
        const auto box = layout_box(window.get(), width, height);
        CHECK(box.x == 0 && box.y == top && box.w == width && box.h == rows);
        const RECT area{0, 0, box.w, box.h};
        const auto tap = [&](int x, int y) {
            CHECK(viewer_pointer::menu_button_at(window.get(), area.right, area.bottom, x - box.x, y - box.y) == 0);
            return viewer_pointer::single_touch(window.get(), area.right, area.bottom, x - box.x, y - box.y);
        };
        const auto column = [&](int x) { return (x * width + 383) / 384; };
        const auto row = [&](int y) { return top + (y * rows + 215) / 216; };
        // The sixth unit's feet are clear beside the inset panel at every scale.
        const auto feet = tap(column(302), row(114));
        CHECK(feet.x == 231 && feet.y == 192 + 90);
        // Under the panel itself only row 133 remains above Abilities.
        const int x = column(gear.x);
        CHECK(tap(x - 1, row(114)).x == 236 && tap(x, row(114)).x < 0);
        CHECK(tap(x, row(133) - 1).x < 0 && tap(x, row(134)).x < 0);
        for (int y = row(133); y < row(134); ++y) {
            const auto point = tap(x, y);
            CHECK(point.x == 237 && point.y == 192 + 109);
        }
        CHECK(tap(column(327) - 1, row(133)).x == 255 && tap(column(327), row(133)).x < 0);
        CHECK(tap(column(269), row(133)).x < 0 && tap(column(279), row(133)).x == 208);
        CHECK(tap(column(267) - 1, row(143)).x == 195 && tap(column(267), row(143)).x < 0);
        if (top) CHECK(tap(x, top - 1).x < 0 && tap(x, top + rows).x < 0);
        window->unit_view.live_card = false;
        CHECK(tap(x, row(133)).x < 0);
        window->unit_view.live_card = true;
    };
    check(1152, 648, 0, 648);
    check(1280, 800, 40, 720);
    check(1616, 909, 0, 909);
}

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
    const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;widescreen(window);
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

// Loading a bare field must retire the old unit before another click or repaint.
static void check_load_in_battle() {
    const auto storage = std::make_unique<DevWindow>();
    auto* window = storage.get();
    widescreen(*window);
    window->wide_w = 342;
    window->hud.battle_open = true;
    window->fitting.tracking = true;
    window->fitting.active = true;
    window->battle_unit.is_open = true;
    window->hint_until = std::chrono::steady_clock::now() + std::chrono::hours(1);
    dev_window_snapshot_loaded(window);
    CHECK(window->hint_until <= std::chrono::steady_clock::now());
    CHECK(!window->fitting.tracking && !window->fitting.active);
    CHECK(!window->battle_unit.is_open && !window->battle_unit.is_visible());

    // The tracker also serves the shop. A load outside battle must leave that owner alone.
    window->hud.battle_open = false;
    window->fitting.active = true;
    dev_window_snapshot_loaded(window);
    CHECK(window->fitting.active);
}

// The button beside the Judge crest says L3 to every player, whether the keyboard or a pad was used last.
static void check_judge_hint_says_l3(HDC target) {
    GameMemory memory;
    memory.open({});
    const auto window = std::make_unique<DevWindow>();
    widescreen(*window);
    window->guest_ram = memory.view().p;
    window->wide_w = 342;
    window->hud.page = viewer_hud::Page::battle;
    window->hud.battle_open = true;
    window->hud.hold = viewer_hud::Tracker::gone_frames;
    window->law.ok = true;
    window->law_assets.font.chars = {'A'}; // the closed Judge hint uses its own lettering

    const RECT area{0, 0, 1280, 720};
    const viewer_layout::Rect plate = viewer_card_hint::battle_box(whole_hud_plan(window.get(), area.right, area.bottom));
    CHECK(plate.w > 0);
    constexpr uint32_t outside = 0xffffffff; // the plate's corners are round
    std::vector<uint32_t> expected(static_cast<size_t>(area.right) * area.bottom, outside);
    viewer_card_hint::draw(viewer_card_hint::Action::judge, plate, [&](viewer_layout::Rect cell, uint32_t colour) {
        for (int y = cell.y; y < cell.y + cell.h; ++y) {
            std::fill_n(expected.begin() + y * area.right + cell.x, cell.w, colour);
        }
    });
    const auto says_l3 = [&] {
        CHECK(compose_frame(window.get(), target, area));
        for (int y = plate.y; y < plate.y + plate.h; ++y) {
            for (int x = plate.x; x < plate.x + plate.w; ++x) {
                const uint32_t colour = expected[static_cast<size_t>(y) * area.right + x];
                const COLORREF wanted = RGB(colour >> 16 & 255, colour >> 8 & 255, colour & 255);
                if (colour != outside && GetPixel(target, x, y) != wanted) {
                    return false;
                }
            }
        }
        return true;
    };
    CHECK(says_l3()); // nothing was pressed yet
    window->pad_buttons = DEV_BUTTON_RIGHT;
    update_buttons(window.get());
    window->last_input_pad = true;
    CHECK(says_l3());
    record_key(window.get(), 'Z', true);
    record_key(window.get(), 'Z', false);
    CHECK(!window->last_input_pad && says_l3());
    release_backing(window.get());
}

// A window of the game sends the hint away in even steps, whole, and it comes back the same way. The Judge card, which
// passes through the hint's place, keeps all its colours meanwhile.
static void check_judge_hint_fades(HDC target) {
    using namespace viewer_make_way;
    GameMemory memory;
    memory.open({});
    const auto window = std::make_unique<DevWindow>();
    widescreen(*window);
    window->guest_ram = memory.view().p;
    window->wide_w = 342;
    window->hud.page = viewer_hud::Page::battle;
    window->hud.battle_open = true;
    window->hud.hold = viewer_hud::Tracker::gone_frames;
    window->law.ok = true;
    window->law_assets.font.chars = {'A'};

    const RECT area{0, 0, 1280, 720};
    const auto picture = [&] {
        CHECK(compose_frame(window.get(), target, area));
        const viewer_hud::Plan plan = whole_hud_plan(window.get(), area.right, area.bottom);
        const viewer_layout::Rect plate = viewer_card_hint::battle_box(plan);
        std::vector<int> greens;
        for (int y = plate.y; y < plate.y + plate.h; ++y) {
            for (int x = plate.x; x < plate.x + plate.w; ++x) {
                greens.push_back(GetGValue(GetPixel(target, x, y)));
            }
        }
        return greens;
    };
    using viewer_card_hint::Action;
    HintFade& hint = window->make_way.hint;
    const std::vector<int> whole = picture(); // the field is black, so what fades grows darker
    std::vector<std::vector<int>> steps{whole};
    for (int step = 0; step < fade_pictures; ++step) {
        hint.step(false, Action::judge);
        steps.push_back(picture());
        CHECK(steps[step + 1].size() == whole.size());
        for (size_t i = 0; i < whole.size(); ++i) {
            const int wanted = whole[i] * (fade_pictures - step - 1) / fade_pictures;
            CHECK(std::abs(steps[step + 1][i] - wanted) <= 2);
        }
    }
    for (int step = fade_pictures - 1; step >= 0; --step) {
        hint.step(true, Action::judge);
        CHECK(picture() == steps[step]);
    }

    window->law_open = true;
    window->law_slide = viewer_hud::law_slide_frames / 2;
    hint.step(false, Action::close);
    const std::vector<int> both = picture(); // the card over a hint that is on its way out
    while (hint.opacity() > 0) {
        hint.step(false, Action::close);
    }
    const std::vector<int> card = picture();
    CHECK(std::any_of(card.begin(), card.end(), [](int green) { return green > 0; }));
    bool is_hint_seen = false;
    for (size_t i = 0; i < card.size(); ++i) {
        CHECK(card[i] == 0 || both[i] == card[i]);
        is_hint_seen = is_hint_seen || both[i] != card[i];
    }
    CHECK(is_hint_seen);
    release_backing(window.get());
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
    check_judge_hint_fades(target); // makes the two pictures that see-through drawing keeps
    const DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    check_judge_hint_says_l3(target);
    check_judge_hint_fades(target);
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
    window.hud.memory={true,viewer_hud::Page::battle};
    window.hud.phase=viewer_hud::battle_phase(0x01080000u); // COMMENCE: the Judge card opens
    for(int i=0;i<3;++i)window.hud.update(window.pixels.data(),battle_lower);
    CHECK(window.hud.page==viewer_hud::Page::battle && window.hud.queue.count==2);
    // v0.4.1 ("keep it all relative"): the single-screen HUD layouts live in the window's 16:9 box
    // (1280x720 at y 40 in this 1280x800 window, black bars above and below); positions are box-relative.
    const viewer_layout::Rect bx=layout_box(&window,area.right,area.bottom);const RECT inner{0,0,bx.w,bx.h};
    CHECK(bx.x==0 && bx.y==40 && bx.w==1280 && bx.h==720);
    auto at=[&](int x,int y){return GetPixel(target,bx.x+x,bx.y+y);};
    CHECK(compose_frame(&window,target,area));
    { const auto hp=hud_plan(&window,inner.right,inner.bottom);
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
          const auto sp=hud_plan(&window,inner.right,inner.bottom);const auto& s=q.slot[5];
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
    window.hud.memory={true,viewer_hud::Page::info};
    for(int i=0;i<10;++i)window.hud.update(window.pixels.data());CHECK(window.hud.page==viewer_hud::Page::info);
    CHECK(compose_frame(&window,target,area));
    { const auto hp=hud_plan(&window,inner.right,inner.bottom);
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
    SendMessageW(handle,WM_KEYDOWN,'I',0);CHECK(!touch.layout.info);
    let_view_change(touch);CHECK(touch.layout.info);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(1000,100));
    CHECK(!dev_window_touch(&touch).down);
    SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(960,400));
    pen=dev_window_touch(&touch);CHECK(pen.down && pen.x==128 && pen.y==96);
    SendMessageW(handle,WM_LBUTTONUP,0,MAKELPARAM(960,400));
    SendMessageW(handle,WM_KEYDOWN,'I',0);let_view_change(touch);CHECK(!touch.layout.info);
    {
        // Client 1280x800, 40 rows above the card. Without wrapped names the
        // shifted sixth slot is visible at (302,104), below Equipment.
        namespace unit = viewer_selected_unit;
        auto& roster = touch.selected_unit;
        roster.visible = roster.interactive = true;
        roster.canvas.resize(384 * 216);
        unit::map_roster(roster.hits, 342, unit::roster_stats, 28);
        touch.unit_view.out = roster.canvas;
        touch.unit_view.use = touch.unit_view.live_card = true;
        touch.frames = 30;
        const auto press = [&](int client_y, int expected_y) {
            const LPARAM point = MAKELPARAM(1008, client_y);
            SendMessageW(handle, WM_LBUTTONDOWN, MK_LBUTTON, point);
            const auto sample = dev_window_touch(&touch);
            CHECK(sample.down && sample.x == 231 && sample.y == expected_y);
            SendMessageW(handle, WM_LBUTTONUP, 0, point);
            CHECK(!touch.touch.held && dev_window_touch(&touch).down);
            touch.frames += 3;
            CHECK(!dev_window_touch(&touch).down);
        };
        press(388, 80); // Sprite center.
        press(421, 90); // Feet, where the game selects the sixth unit.
        // The Abilities crest covers (269,133) even when the units move.
        const LPARAM crest = MAKELPARAM(898, 485);
        SendMessageW(handle, WM_LBUTTONDOWN, MK_LBUTTON, crest);
        CHECK(!dev_window_touch(&touch).down);
        SendMessageW(handle, WM_LBUTTONUP, 0, crest);
        touch.unit_view.clear();
        roster.visible = roster.interactive = false;
    }
    // Esc: a short press never closes; releasing cancels (hold timing: controls test).
    SendMessageW(handle,WM_KEYDOWN,VK_ESCAPE,0);CHECK(touch.quit_hold.held && !touch.closing);
    check_quit_hold(&touch);CHECK(!touch.closing);
    SendMessageW(handle,WM_KEYDOWN,VK_ESCAPE,1L<<30);CHECK(touch.quit_hold.held); // a repeat keeps the start
    SendMessageW(handle,WM_KEYUP,VK_ESCAPE,0);CHECK(!touch.quit_hold.held && !touch.closing);
    // R3 (host bit) toggles info and is removed from the game's buttons.
    const bool shown=touch.layout.info;
    touch.pad_buttons=static_cast<uint32_t>(viewer_pad::VIEWER_HOST_INFO)|static_cast<uint32_t>(DEV_BUTTON_A);update_buttons(&touch);
    let_view_change(touch);CHECK(touch.layout.info!=shown);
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
static void check_judge_shortcuts(DevWindow& window) {
    const auto page = window.hud.page;
    window.hud.page = viewer_hud::Page::battle;
    const HWND handle = window.handle;
    SendMessageW(handle, WM_KEYDOWN, 'J', 0);
    CHECK(window.law_open && window.held == 0);
    SendMessageW(handle, WM_KEYDOWN, 'J', 1L << 30); // held
    CHECK(window.law_open);
    SendMessageW(handle, WM_KEYUP, 'J', 0);
    CHECK(window.law_open);
    SendMessageW(handle, WM_KEYDOWN, 'J', 0);
    CHECK(!window.law_open);
    SendMessageW(handle, WM_KEYUP, 'J', 0);
    CHECK(!window.state_request && window.held == 0);

    window.pad_buttons = viewer_pad::PadMap{}.apply(viewer_pad::PAD_L3);
    update_buttons(&window);
    CHECK(window.law_open && !(window.held & viewer_pad::DS_BUTTON_MASK));
    update_buttons(&window);
    CHECK(window.law_open);
    window.pad_buttons = 0;
    update_buttons(&window);
    SendMessageW(handle, WM_KEYDOWN, 'J', 0);
    SendMessageW(handle, WM_KEYUP, 'J', 0);
    CHECK(!window.law_open && window.held == 0);
    window.hud.page = page;
}
// The big world map with its clan button at rest.
static void show_world_map(DevWindow& window) {
    std::vector<uint32_t> clan_sheet(256 * 192, 0x71ba82); // only the marks by which the viewer knows the sheet
    clan_sheet[42 * 256 + 123] = 0xc3d392;
    clan_sheet[21 * 256 + 226] = 0xd3c379;
    clan_sheet[21 * 256 + 62] = 0x189279;
    clan_sheet[164] = 0x283830;
    viewer_clan_page::Input world_map;
    world_map.allowed = true;
    world_map.upper = clan_sheet.data();
    world_map.spot = viewer_clan_page::Spot::world;
    for (unsigned step = 0; step < viewer_clan_page::slide_frames; ++step) {
        window.clan_page.update(world_map);
    }
    window.clan_layer = true;
    CHECK(window.clan_page.visible());
}
// J opens and closes the Judge card in a battle and the clan page on a map. F2 does nothing in either place.
static void check_card_keys(DevWindow& window) {
    const auto page = window.hud.page;
    const auto press = [&](WPARAM key) {
        SendMessageW(window.handle, WM_KEYDOWN, key, 0);
        SendMessageW(window.handle, WM_KEYUP, key, 0);
    };
    show_world_map(window);
    for (const auto place : {viewer_hud::Page::battle, viewer_hud::Page::other}) {
        window.hud.page = place;
        update_menu(&window);
        CHECK(!(GetMenuState(window.menu, MENU_LAW, MF_BYCOMMAND) & MF_GRAYED));
        const bool& is_open = place == viewer_hud::Page::battle ? window.law_open : window.clan_page.open;
        press(VK_F2);
        CHECK(!window.law_open && !window.clan_page.open);
        press('J');
        CHECK(is_open && window.law_open != window.clan_page.open);
        update_menu(&window);
        CHECK(GetMenuState(window.menu, MENU_LAW, MF_BYCOMMAND) & MF_CHECKED);
        press(VK_F2);
        CHECK(is_open);
        press('J');
        CHECK(!window.law_open && !window.clan_page.open);
        CHECK(!window.state_request && window.held == 0);
    }
    window.clan_page.reset();
    window.clan_layer = false;
    window.hud.page = viewer_hud::Page::other;
    update_menu(&window);
    CHECK(GetMenuState(window.menu, MENU_LAW, MF_BYCOMMAND) & MF_GRAYED);
    CHECK(!(GetMenuState(window.menu, MENU_LAW, MF_BYCOMMAND) & MF_CHECKED));
    window.hud.page = page;
}
// Help and the menu name the stick beside the key of the keyboard.
static void check_texts_name_the_sticks(const DevWindow& window) {
    const std::wstring help = controls_text(&window);
    CHECK(help.find(L"R3 / I: DS screens") != std::wstring::npos && help.find(L"L3 / J: Objective panel / Clan page") != std::wstring::npos);
    CHECK(help.find(L"F2") == std::wstring::npos);
    const auto item_text = [&](UINT item) {
        wchar_t text[80]{};
        GetMenuStringW(window.menu, item, text, 80, MF_BYCOMMAND);
        return std::wstring(text);
    };
    CHECK(item_text(MENU_INFO).find(L"\tR3 / I") != std::wstring::npos);
    CHECK(item_text(MENU_LAW).find(L"\tL3 / J") != std::wstring::npos);
}
// I closes the two screens that R3 has opened, once for each press.
static void check_keyboard_closes_both_screens(DevWindow& window) {
    const auto page = window.hud.page;
    window.hud.page = viewer_hud::Page::battle;
    window.law_open = true;
    window.pad_buttons = viewer_pad::PadMap{}.apply(viewer_pad::PAD_R3);
    update_buttons(&window);
    window.pad_buttons = 0;
    update_buttons(&window);
    let_view_change(window);
    CHECK(window.layout.info && window.law_open);
    update_menu(&window);
    const UINT item = GetMenuState(window.menu, MENU_LAW, MF_BYCOMMAND);
    CHECK((item & MF_GRAYED) && !(item & MF_CHECKED));
    SendMessageW(window.handle, WM_COMMAND, MENU_LAW, 0);
    CHECK(window.law_open);
    SendMessageW(window.handle, WM_KEYDOWN, 'J', 0);
    SendMessageW(window.handle, WM_KEYUP, 'J', 0);
    CHECK(window.law_open && !window.held);

    SendMessageW(window.handle, WM_KEYDOWN, 'I', 0);
    // Both screens stay visible while the renderer prepares the wide view.
    window.pad_buttons = viewer_pad::PadMap{}.apply(viewer_pad::PAD_L3);
    update_buttons(&window);
    CHECK(window.law_open && window.held == viewer_pad::VIEWER_HOST_LAW);
    let_view_change(window);
    update_buttons(&window);
    CHECK(!window.layout.info && window.law_open);
    window.pad_buttons = 0;
    update_buttons(&window);
    update_menu(&window);
    CHECK(!(GetMenuState(window.menu, MENU_LAW, MF_BYCOMMAND) & MF_GRAYED));
    CHECK(GetMenuState(window.menu, MENU_LAW, MF_BYCOMMAND) & MF_CHECKED);
    SendMessageW(window.handle, WM_COMMAND, MENU_LAW, 0);
    window.hud.page = page;
    SendMessageW(window.handle, WM_KEYDOWN, 'I', 1L << 30);
    SendMessageW(window.handle, WM_KEYUP, 'I', 0);
    CHECK(!window.layout.info && !window.law_open && window.held == 0);
}

// A background poll hides buttons from the game while still reporting a physical hold.
struct ControllerReport {
    uint32_t buttons;
    uint32_t physical() const { return buttons; }
    uint32_t poll(bool focused) const { return focused ? viewer_pad::PadMap{}.apply(physical()) : 0; }
};

// Between HID completions, changing or resetting a binding must affect the very next poll.
static void check_hid_remap_while_pending() {
    viewer_pad::HidInput input;
    viewer_controls::Map controls;
    CHECK(input.mapped(controls.pad) == 0);
    viewer_pad::DualSenseState report;
    report.layout = viewer_pad::Layout::usb;
    report.buttons = viewer_pad::PAD_CROSS | viewer_pad::PAD_R2;
    report.lx = 0;
    input.accept(report);
    constexpr uint8_t held_left = 78; // 50 below center, between press and release thresholds
    report.lx = held_left;
    input.accept(report);
    constexpr uint32_t defaults = DEV_BUTTON_LEFT | DEV_BUTTON_A | viewer_pad::VIEWER_HOST_FAST;
    CHECK(input.mapped(controls.pad) == defaults);

    // No new report. Cross moves to B and a custom R2 binding takes priority over fast-forward.
    constexpr unsigned button_b = 1;
    controls.set_pad(button_b, viewer_pad::PAD_CROSS, false);
    CHECK(input.mapped(controls.pad) == (DEV_BUTTON_LEFT | DEV_BUTTON_B | viewer_pad::VIEWER_HOST_FAST));
    controls.set_pad(button_b, viewer_pad::PAD_R2, false);
    CHECK(input.mapped(controls.pad) == (DEV_BUTTON_LEFT | DEV_BUTTON_B));
    CHECK(input.physical == report.buttons);
    CHECK(input.mapped(viewer_pad::PadMap{}) == defaults);
}

// During a slow picture several reports of a DualSense wait for us. A button that went down and up in them was pressed.
static void check_tap_between_two_polls() {
    using namespace viewer_pad;
    const PadMap map;
    DualSenseState report;
    report.layout = Layout::usb;
    HidInput input;
    report.buttons = PAD_CROSS;
    input.accept(report);
    report.buttons = 0;
    input.accept(report);
    CHECK(input.mapped(map) == DEV_BUTTON_A);
    input.end_poll();
    CHECK(input.mapped(map) == 0);
    // A button that stays down is held, not pressed again and again.
    report.buttons = PAD_CIRCLE;
    input.accept(report);
    input.end_poll();
    CHECK(input.mapped(map) == DEV_BUTTON_B);
    report.buttons = 0;
    input.accept(report);
    CHECK(input.mapped(map) == 0);
}
// The first 40 bytes of a report from a pad on a cable look like the short report of Bluetooth, with a half pressed R2
// at the place of the buttons.
static void check_cut_report() {
    using namespace viewer_pad;
    std::array<uint8_t, 64> report{};
    report[0] = 1;
    report[1] = report[2] = report[3] = report[4] = 128; // both sticks at rest
    report[6] = 0x7F;                                     // R2, analog
    report[8] = 8;                                        // no direction
    HidInput input;
    input.accept(decode_dualsense(report.data(), report.size()));
    CHECK(input.mapped(PadMap{}) == 0);
    constexpr size_t cut = 40;
    input.accept(decode_dualsense(report.data(), cut));
    CHECK(input.mapped(PadMap{}) == 0);
}
// Num8 goes down and comes back as the arrow Up, because Shift was pressed meanwhile (Shift is Select).
static void check_number_pad_with_shift(DevWindow& window) {
    constexpr LPARAM number_pad_8 = 0x48L << 16;
    constexpr LPARAM left_shift = 0x2AL << 16;
    const auto keys = window.keys;
    window.keys[VK_NUMPAD8] = DEV_BUTTON_UP;
    clear_input(&window);
    SendMessageW(window.handle, WM_KEYDOWN, VK_NUMPAD8, number_pad_8);
    CHECK(window.held == DEV_BUTTON_UP);
    SendMessageW(window.handle, WM_KEYDOWN, VK_SHIFT, left_shift);
    SendMessageW(window.handle, WM_KEYUP, VK_UP, number_pad_8);
    CHECK(window.held == DEV_BUTTON_SELECT);
    SendMessageW(window.handle, WM_KEYUP, VK_SHIFT, left_shift);
    CHECK(window.held == 0);
    // Held longer: Windows already repeats it under the other name.
    SendMessageW(window.handle, WM_KEYDOWN, VK_NUMPAD8, number_pad_8);
    SendMessageW(window.handle, WM_KEYDOWN, VK_UP, number_pad_8);
    CHECK(window.held == DEV_BUTTON_UP);
    SendMessageW(window.handle, WM_KEYUP, VK_UP, number_pad_8);
    CHECK(window.held == 0);
    // The arrow key itself is another place.
    constexpr LPARAM arrow_up = 0x148L << 16;
    SendMessageW(window.handle, WM_KEYDOWN, VK_UP, arrow_up);
    SendMessageW(window.handle, WM_KEYDOWN, VK_NUMPAD8, number_pad_8);
    SendMessageW(window.handle, WM_KEYUP, VK_NUMPAD8, number_pad_8);
    CHECK(window.held == DEV_BUTTON_UP);
    SendMessageW(window.handle, WM_KEYUP, VK_UP, arrow_up);
    CHECK(window.held == 0);
    window.keys = keys;
    clear_input(&window);
}

// Playing with the pad alone must keep the screen on, and a pad that lies on the table must not.
static unsigned idle_time_restarts = 0;
static EXECUTION_STATE WINAPI count_idle_time_restart(EXECUTION_STATE what) {
    CHECK(what == (ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED)); // without ES_CONTINUOUS: once, not for good
    ++idle_time_restarts;
    return what;
}
static void check_pad_keeps_the_screen_on(DevWindow& window) {
    using namespace std::chrono_literals;
    clear_input(&window);
    window.stay_awake = viewer_pad::StayAwake(count_idle_time_restart);
    ControllerReport reader{0};
    poll_gamepad_input(&window, reader, true);
    reader.buttons = viewer_pad::PAD_CROSS;
    poll_gamepad_input(&window, reader, false);
    CHECK(idle_time_restarts == 0);
    poll_gamepad_input(&window, reader, true);
    reader.buttons = viewer_pad::PAD_CIRCLE;
    poll_gamepad_input(&window, reader, true);
    CHECK(idle_time_restarts == 1); // not for every poll
    const auto now = std::chrono::steady_clock::now();
    window.stay_awake.pad_is_used(now + 10s);
    CHECK(idle_time_restarts == 1);
    window.stay_awake.pad_is_used(now + 21s);
    CHECK(idle_time_restarts == 2);
    window.stay_awake = viewer_pad::StayAwake();
    clear_input(&window);
}

// The mouse button is held while I or R3 changes the view. The pointer is over another place of the game now, so moving
// on must not drag the stylus there.
static void check_held_click_during_view_change(DevWindow& window) {
    clear_input(&window);
    window.touch.press(100, 250, window.frames);
    CHECK(window.touch.held);
    toggle_info(&window);
    CHECK(!window.touch.held && !dev_window_touch(&window).down);
    RECT area{};
    GetClientRect(window.handle, &area);
    SendMessageW(window.handle, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(area.right * 3 / 4, area.bottom / 2));
    CHECK(!window.touch.held && !dev_window_touch(&window).down);
    toggle_info(&window);
}

// Controls rejects stick clicks. Holding one after the dialog closes must not open a view.
static void check_stick_during_controls(DevWindow& window) {
    const auto page = window.hud.page;
    window.hud.page = viewer_hud::Page::battle;
    window.last_input_pad = false;
    clear_input(&window);
    ControllerReport reader{viewer_pad::PAD_R3 | viewer_pad::PAD_L3};
    CHECK(poll_gamepad_input(&window, reader, false) == reader.buttons);
    clear_input(&window);
    poll_gamepad_input(&window, reader, true);
    let_view_change(window);
    CHECK(!window.last_input_pad && !window.layout.info && !window.law_open);
    CHECK(!window.held);

    // Releasing L3 alone must leave the other stick blocked.
    reader.buttons = viewer_pad::PAD_R3;
    poll_gamepad_input(&window, reader, true);
    reader.buttons |= viewer_pad::PAD_L3;
    poll_gamepad_input(&window, reader, true);
    let_view_change(window);
    CHECK(window.last_input_pad && window.law_open && !window.layout.info);
    CHECK(window.held == viewer_pad::VIEWER_HOST_LAW);
    reader.buttons = 0;
    poll_gamepad_input(&window, reader, true);
    window.law_open = false;
    window.hud.page = page;
}

// A stick held through a menu must not toggle the same view twice. Movement can resume at once.
static void check_held_stick_after_menu(DevWindow& window) {
    const auto page = window.hud.page;
    window.hud.page = viewer_hud::Page::battle;
    for (const auto click : {viewer_pad::PAD_R3, viewer_pad::PAD_L3}) {
        const bool& open = click == viewer_pad::PAD_R3 ? window.layout.info : window.law_open;
        const auto report = [&](uint32_t buttons, bool focused = true) {
            ControllerReport reader{buttons};
            poll_gamepad_input(&window, reader, focused);
            let_view_change(window);
        };
        // A click can start inside the menu, before any poll records it.
        report(0);
        CHECK(!open);
        SendMessageW(window.handle, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(window.handle, WM_EXITMENULOOP, 0, 0);
        report(click | viewer_pad::PAD_RIGHT);
        CHECK(!open && window.held == DEV_BUTTON_RIGHT);
        report(0);
        report(click);
        CHECK(open && window.last_input_pad);
        SendMessageW(window.handle, WM_ENTERMENULOOP, 0, 0);
        SendMessageW(window.handle, WM_EXITMENULOOP, 0, 0);
        CHECK(!window.held && !window.pad_buttons);
        record_key(&window, 'Q', true);
        record_key(&window, 'Q', false);
        report(click);
        CHECK(open && !window.last_input_pad);
        report(click | viewer_pad::PAD_RIGHT);
        CHECK(open && window.last_input_pad && window.held == DEV_BUTTON_RIGHT);

        SendMessageW(window.handle, WM_KILLFOCUS, 0, 0);
        report(click, false);
        CHECK(!window.held && !window.pad_buttons);
        report(click);
        CHECK(open);
        clear_input(&window);
        report(0, false); // the player released the stick in the other application
        report(click);
        CHECK(!open);

        SendMessageW(window.handle, WM_KILLFOCUS, 0, 0);
        report(click); // focus returned before the first background poll
        CHECK(!open && !window.held);
        clear_input(&window);
        report(0, false);
        report(click);
        CHECK(open && window.last_input_pad);
        clear_input(&window);
        report(0);
        report(click);
        CHECK(!open);
        report(0);
    }
    window.hud.page = page;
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
    check_judge_shortcuts(window);
    check_card_keys(window);
    check_texts_name_the_sticks(window);
    {
        const auto original = window.controls;
        CHECK(controls_text(&window).find(L"Hold Tab or R2 / RT: fast-forward") != std::wstring::npos);
        window.controls.set_pad(1, viewer_pad::PAD_R2, true);
        const auto help = controls_text(&window);
        CHECK(help.find(L"Hold Tab: fast-forward") != std::wstring::npos);
        CHECK(help.find(L"Tab or R2") == std::wstring::npos);
        window.controls = original;
    }
    check_keyboard_closes_both_screens(window);
    check_held_stick_after_menu(window);
    check_stick_during_controls(window);
    check_hid_remap_while_pending();
    check_tap_between_two_polls();
    check_cut_report();
    check_number_pad_with_shift(window);
    check_pad_keeps_the_screen_on(window);
    check_held_click_during_view_change(window);
    fit_client(handle,960,540);
    RECT client{};GetClientRect(handle,&client);
    CHECK(client.right==960 && client.bottom==540 && GetMenu(handle)==window.menu); // 16:9 picture kept exactly
    // A narrow window whose menu might wrap is corrected too.
    fit_client(handle,320,180);GetClientRect(handle,&client);CHECK(client.right==320 && client.bottom==180);
    fit_client(handle,960,540);
    // Greyed / ticked items follow the layout.
    update_menu(&window);
    CHECK(!(GetMenuState(window.menu,MENU_INFO,MF_BYCOMMAND)&MF_GRAYED));
    SendMessageW(handle,WM_COMMAND,MENU_INFO,0);let_view_change(window);CHECK(window.layout.info);
    update_menu(&window);CHECK(GetMenuState(window.menu,MENU_INFO,MF_BYCOMMAND)&MF_CHECKED);
    SendMessageW(handle,WM_COMMAND,MENU_INFO,0);let_view_change(window);CHECK(!window.layout.info);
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
    Dialog::Host host;
    host.map = &window.controls;
    host.poll_pad = poll_controls_pad;
    host.path = window.controls_path;
    host.apply=apply_controls;host.context=&window;
    HWND dialog=Dialog::create(handle,host);CHECK(dialog);
    Dialog::State* s=Dialog::state(dialog);CHECK(s && s->capture_row<0);
    // Click the keyboard box of row 0 (DS A), then press K.
    SendMessageW(dialog,WM_LBUTTONDOWN,0,MAKELPARAM(s->px(200),s->px(74+10)));
    CHECK(s->capture_row==0 && s->capture_col==1);
    SendMessageW(dialog, WM_KEYDOWN, VK_TAB, 0);
    CHECK(s->capture_row == 0 && s->capture_col == 1);
    CHECK(s->status.find(L"reserved (fast-forward)") != std::wstring::npos);
    SendMessageW(dialog, WM_KEYDOWN, VK_F2, 0);
    CHECK(s->capture_row == 0 && s->capture_col == 1);
    CHECK(s->status.find(L"reserved (no action)") != std::wstring::npos);
    SendMessageW(dialog,WM_KEYDOWN,'K',0);
    CHECK(s->capture_row<0 && window.keys['K']==DEV_BUTTON_A && window.keys['Z']==0 && s->dirty());
    // Ctrl+click adds: A gets Space as well.
    SendMessageW(dialog,WM_LBUTTONDOWN,MK_CONTROL,MAKELPARAM(s->px(200),s->px(74+10)));
    SendMessageW(dialog,WM_KEYDOWN,VK_SPACE,0);
    CHECK(window.keys['K']==DEV_BUTTON_A && window.keys[VK_SPACE]==DEV_BUTTON_A);
    // Gamepad box of row 1 (DS B): L3 and R3 refused, then L2 taken.
    SendMessageW(dialog,WM_LBUTTONDOWN,0,MAKELPARAM(s->px(400),s->px(74+26+10)));
    CHECK(s->capture_row==1 && s->capture_col==2);
    Dialog::pad(dialog,viewer_pad::PAD_L3);
    CHECK(s->capture_row==1 && s->status.find(L"objective panel or Clan page")!=std::wstring::npos);
    // Use the capture timer to reject R3, then keep it held past the end of capture.
    s->host.poll_pad = [](void* context) {
        ControllerReport reader{viewer_pad::PAD_R3};
        return poll_gamepad_input(static_cast<DevWindow*>(context), reader, false);
    };
    SendMessageW(dialog, WM_TIMER, Dialog::TIMER, 0);
    CHECK(s->capture_row == 1 && s->status.find(L"used by the game window") != std::wstring::npos);
    Dialog::pad(dialog,viewer_pad::PAD_L2);
    CHECK(s->capture_row<0 && window.controls.pad.pad[1]==viewer_pad::PAD_L2);
    clear_input(&window);
    ControllerReport held_right{viewer_pad::PAD_R3};
    poll_gamepad_input(&window, held_right, true);
    CHECK(!window.layout.info && !window.held);
    s->host.poll_pad = poll_controls_pad;
    SendMessageW(dialog, WM_TIMER, Dialog::TIMER, 0);
    CHECK(!window.stick_clicks_until_release);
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
// Without a switch no picture waits for the next one: what the game has drawn is painted in the same turn, so a button
// is answered as early as before.
static void check_no_picture_waits(DevWindow& window,uint64_t& frame){
    std::vector<uint32_t> screen(256*192);
    for(uint32_t picture=1;picture<=30;++picture){
        std::fill(screen.begin(),screen.end(),picture);
        const auto shown_before=shown_pictures;
        CHECK(dev_window_present(&window,screen.data(),screen.data(),++frame));
        CHECK(window.pixels[0]==picture && window.pixels[256*192]==picture && window.frames==frame);
        CHECK(shown_pictures==shown_before+1);
    }
}
// A picture that is left out counts for the switch as well: the renderer has made it. The view changes with the third
// picture after every press, whichever of them the screen shows. The second one can be a mixture of both views (here:
// drawn for no page, page 0), and nothing of it may be seen.
static void check_switches_on_slow_screen(DevWindow& window,uint64_t& frame){
    constexpr int unit_info=1,no_page=0;
    std::vector<uint32_t> screen(256*192);
    const auto show=[&](uint32_t colour,int page){
        std::fill(screen.begin(),screen.end(),colour);
        dev_window_presented_frame(&window,page,0);
        CHECK(dev_window_present(&window,screen.data(),screen.data(),++frame));
    };
    const uint64_t left_out_before=window.slow_screen.left_out();
    for(uint32_t press=1;press<=20;++press){
        const uint32_t colour=press*0x100;
        const bool standard=window.layout.info;
        show(colour,unit_info);
        window.map_dial.toggle(window.layout.info);
        show(colour+1,unit_info);
        CHECK(window.layout.info==standard && window.pixels[0]==colour+1);
        show(colour+2,no_page);
        CHECK(window.layout.info==standard && window.pixels[0]==colour+1 && window.frame_presented==unit_info);
        show(colour+3,no_page);
        CHECK(window.layout.info!=standard && window.pixels[0]==colour+3 && window.frame_presented==no_page);
    }
    CHECK(window.slow_screen.found() && window.slow_screen.left_out()>left_out_before+10);
}
// A screen of 40 Hz: pictures are left out, or the game would run at two thirds of its speed.
static void check_slow_screen(){
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=window_proc;
    type.lpszClassName=L"IvaliceAuthoredScreen";CHECK(RegisterClassW(&type));
    const auto window_=std::make_unique<DevWindow>();DevWindow* window=window_.get();
    HWND handle=CreateWindowExW(0,type.lpszClassName,L"",WS_POPUP,0,0,256,428,
        nullptr,nullptr,instance,window);
    CHECK(handle);window->handle=handle;
    const std::vector<uint32_t> screen(256*192,0x00123456);
    uint64_t frame=0;
    const auto shown_of=[&](unsigned frames,std::chrono::microseconds refresh){
        authored_refresh=refresh;
        shown_pictures=0;
        const auto begin=std::chrono::steady_clock::now();
        for(unsigned i=0;i<frames;++i)CHECK(dev_window_present(window,screen.data(),screen.data(),++frame));
        const std::chrono::duration<double> used=std::chrono::steady_clock::now()-begin;
        std::printf("%u frames, refresh %.1f ms: %u shown in %.2f s\n",frames,static_cast<double>(refresh.count())/1000,
                    shown_pictures,used.count());
        return shown_pictures;
    };
    constexpr std::chrono::microseconds hz_60{16667},hz_40{25000};
    CHECK(shown_of(60,hz_60)==60 && !window->slow_screen.found());
    check_no_picture_waits(*window,frame);
    const unsigned at_40_hz=shown_of(150,hz_40);
    CHECK(window->slow_screen.found() && at_40_hz>=50 && at_40_hz<=125);
    // A run that records test pictures draws them all.
    window->captures.pending={frame+1000};
    CHECK(shown_of(20,hz_40)==20);
    window->captures.pending.clear();
    check_switches_on_slow_screen(*window,frame);
    shown_of(60,std::chrono::microseconds(0)); // the limit is off
    CHECK(!window->slow_screen.found() && shown_of(30,std::chrono::microseconds(0))==30);
    DestroyWindow(handle);release_backing(window);
}
int main(){
    check_shifted_roster_touch();
    check_dpi_and_place();
    check_menu_and_controls();
    check_notice_on_title();
    check_reset_shuts_pages();
    check_load_in_battle();
    check_single();
    check_stylus();
    check_pixel_coverage();
    check_viewer_pacing();
    check_slow_screen();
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
