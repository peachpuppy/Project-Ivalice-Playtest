/* Authored text only, SDL's dummy video driver: the launcher's message window. */
#define IVALICE_MESSAGE_TEST
#include "../runtime/dev_message.cpp"
#define CHECK(x) do {if(!(x)) {std::fprintf(stderr,"message check failed line %d: %s\n",__LINE__,SDL_GetError());std::exit(1);}} while(0)

namespace {
const std::string title = "Project Ivalice v" IVALICE_VERSION_TEXT;
const std::string message="Your save file is damaged or is not a game save, so the game was not started. The file was not changed.\n\n"
    "Check for a backup here:\n/home/a-player-with-a-long-name/.local/share/project-ivalice/saves/backups\n\n"
    "If you find one, rename the damaged current.bin in the \"saves\" folder, "
    "copy the newest backup there and name the copy current.bin.\n"
    "If no backup exists, keep the damaged file. Check any original export.\n\n"
    "Details are in:\n/home/a-player-with-a-long-name/Games/project-ivalice-linux/last-session.txt";

void check_page(){
    // An ordinary warning still fits on one page with the original close hint.
    for(const auto& [w,h]:{std::pair<int,int>{960,540},{1280,800},{1920,1200},{1920,1080},{640,480}}){
        const Page p=page(title,message,w,h);
        CHECK(p.index == 0 && p.count == 1);
        CHECK(p.help.lines.size() == 1 && p.help.lines.front() == close_help);
        CHECK(p.text.w<=w-2*p.margin && p.title.w<=w-2*p.margin && p.help.w<=w-2*p.margin);
        CHECK(2*p.margin+p.title.h()+p.text.h()+p.help.h()+2*p.gap<=h);
        std::string joined;for(const auto& line:p.text.lines)joined+=line;
        std::string want=message,have=joined;
        for(std::string* s:{&want,&have})s->erase(std::remove_if(s->begin(),s->end(),[](char c){return c==' ' || c=='\n';}),s->end());
        CHECK(want==have);
    }
}

// A save warning can repeat a deep path in the reason and the log location.
std::string long_warning() {
    std::string folder = "/home/player";
    constexpr int component_length = 180;
    for (int i = 0; i < 16; ++i) {
        folder += "/" + std::string(component_length, 'W');
    }
    return "Could not write to the save folder:\n" + folder + "/saves\n\nReason: Permission denied: " +
           folder + "/saves/current.bin\n\nKeep the game folder.\n\nDetails are in:\n" + folder + "/last-session.txt";
}

void check_pages() {
    const auto warning = long_warning();
    for (const auto& [width, height] : {std::pair<int, int>{640, 480}, {960, 540}}) {
        const auto first = page(title, warning, width, height);
        CHECK(first.count > 1 && first.index == 0);
        const int room = width - 2 * first.margin;
        std::vector<std::string> received;
        for (int index = 0; index < first.count; ++index) {
            const auto current = page(title, warning, width, height, index);
            CHECK(current.index == index && current.count == first.count);
            CHECK(current.text.w <= room && current.help.w <= room && !current.text.lines.empty());
            const int bottom = current.margin + current.title.h() + current.gap + current.text.h();
            CHECK(bottom + current.gap <= height - current.margin - current.help.h());
            const auto number = std::to_string(index + 1) + "/" + std::to_string(first.count);
            CHECK(current.help.lines.front().find(number) != std::string::npos);
            received.insert(received.end(), current.text.lines.begin(), current.text.lines.end());
        }
        CHECK(received == viewer_notice::wrap(warning, first.text.scale, room));
        std::string joined;
        for (const auto& line : received) joined += line;
        CHECK(joined.ends_with("/last-session.txt"));
        CHECK(page(title, warning, width, height, first.count).index == first.count - 1);
        CHECK(page(title, message, width, height, first.count).index == 0);
    }
}

void check_page_controls() {
    Page current = page(title, long_warning(), 640, 480);
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    event.key.keysym.scancode = SDL_SCANCODE_DOWN;
    turn_page(current, event);
    CHECK(!closes(event) && current.index == 1);
    event.key.repeat = 1;
    turn_page(current, event);
    CHECK(current.index == 1);
    event.key.repeat = 0;
    event.key.keysym.scancode = SDL_SCANCODE_UP;
    turn_page(current, event);
    turn_page(current, event);
    CHECK(current.index == 0);
    event = {};
    event.type = SDL_CONTROLLERBUTTONDOWN;
    event.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_DOWN;
    for (int i = 0; i < current.count; ++i) turn_page(current, event);
    CHECK(!closes(event) && current.index == current.count - 1);
    event.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_UP;
    turn_page(current, event);
    CHECK(current.index == current.count - 2);
    event.cbutton.button = SDL_CONTROLLER_BUTTON_B;
    CHECK(closes(event));
}

void check_picture(){
    CHECK(SDL_Init(SDL_INIT_VIDEO)==0);
    SDL_Window* window=SDL_CreateWindow("t",0,0,client_w,client_h,0);CHECK(window);
    SDL_Renderer* renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);CHECK(renderer);
    Page current;
    draw(renderer,title,message,current);
    std::vector<uint32_t> shot(static_cast<size_t>(client_w)*client_h);
    CHECK(SDL_RenderReadPixels(renderer,nullptr,SDL_PIXELFORMAT_RGB888,shot.data(),client_w*4)==0);
    auto at=[&](int x,int y){return shot[static_cast<size_t>(y)*client_w+static_cast<size_t>(x)]&0xffffffu;};
    CHECK(at(0,0)==viewer_notice::frame_rgb && at(1,1)==viewer_notice::frame_rgb && at(2,2)==viewer_notice::paper_rgb);
    CHECK(at(client_w-1,client_h-1)==viewer_notice::frame_rgb && at(client_w-3,client_h-3)==viewer_notice::paper_rgb);
    // Every letter of the message is drawn, and nothing in a third colour.
    int ink=0,want=0;
    for(const uint32_t v:shot){
        ink+=(v&0xffffffu)==viewer_notice::ink_rgb;
        CHECK((v&0xffffffu)==viewer_notice::ink_rgb || (v&0xffffffu)==viewer_notice::paper_rgb || (v&0xffffffu)==viewer_notice::frame_rgb);
    }
    const Page p=page(title,message,client_w,client_h);
    p.text.draw(p.text.w,false,[&](int,int,int w,int h){want+=w*h;});
    CHECK(ink==want && ink>0);
    const auto warning = long_warning();
    current.index = page(title, warning, client_w, client_h).count - 1;
    draw(renderer, title, warning, current);
    CHECK(current.index > 0 && current.index == current.count - 1);
    CHECK(SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_RGB888, shot.data(), client_w * 4) == 0);
    int expected_ink = 0;
    current.text.draw(current.text.w, false, [&](int, int, int w, int h) { expected_ink += w * h; });
    const auto actual_ink = std::count_if(shot.begin(), shot.end(), [](uint32_t pixel) {
        return (pixel & 0xffffffu) == viewer_notice::ink_rgb;
    });
    CHECK(expected_ink > 0 && actual_ink == expected_ink);
    SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);SDL_Quit();
}
void check_buttons(){
    SDL_Event e{};e.type=SDL_CONTROLLERBUTTONDOWN;
    for(const int b:{SDL_CONTROLLER_BUTTON_A,SDL_CONTROLLER_BUTTON_B,SDL_CONTROLLER_BUTTON_START}){e.cbutton.button=static_cast<Uint8>(b);CHECK(closes(e));}
    e.cbutton.button=SDL_CONTROLLER_BUTTON_DPAD_UP;CHECK(!closes(e));
    e={};e.type=SDL_KEYDOWN;e.key.keysym.scancode=SDL_SCANCODE_RETURN;CHECK(closes(e));
    e.key.repeat=1;CHECK(!closes(e));
    e.key.repeat=0;e.key.keysym.scancode=SDL_SCANCODE_F1;CHECK(!closes(e));
    e={};e.type=SDL_MOUSEMOTION;CHECK(!closes(e));
}
// The whole window: opens, ignores a button held from before, closes with a later one.
void check_show(){
    const auto press=[](Uint32 interval,void*)->Uint32{
        SDL_Event e{};e.type=SDL_KEYDOWN;e.key.keysym.scancode=SDL_SCANCODE_RETURN;SDL_PushEvent(&e);return interval;
    };
    CHECK(SDL_InitSubSystem(SDL_INIT_TIMER)==0);
    const Uint32 start=SDL_GetTicks();
    const SDL_TimerID timer=SDL_AddTimer(50,press,nullptr);CHECK(timer!=0);
    CHECK(show(title,message)==0);
    CHECK(SDL_GetTicks()-start>=500 || SDL_WasInit(0)==0);
}
} // namespace
int main(){
    check_pages();
    check_page_controls();
    check_page();check_buttons();check_picture();check_show();
    std::puts("Launcher message window: PASS");
}
