/* Authored text only, SDL's dummy video driver: the launcher's message window. */
#define IVALICE_MESSAGE_TEST
#include "../runtime/dev_message.cpp"
#define CHECK(x) do {if(!(x)) {std::fprintf(stderr,"message check failed line %d: %s\n",__LINE__,SDL_GetError());std::exit(1);}} while(0)

namespace {
const std::string title="Project Ivalice v0.4.8";
const std::string message="Your save file is damaged or is not a game save, so the game was not started. The file was not changed.\n\n"
    "Copies of earlier saves are in:\n/home/a-player-with-a-long-name/.local/share/project-ivalice/saves/backups\n\n"
    "To use one, rename the damaged current.bin in the \"saves\" folder, copy the newest backup there and name the copy current.bin.\n\n"
    "Details are in:\n/home/a-player-with-a-long-name/Games/project-ivalice-linux/last-session.txt";

void check_page(){
    // The longest message, whole at every usual size.
    for(const auto& [w,h]:{std::pair<int,int>{960,540},{1280,800},{1920,1200},{1920,1080},{640,480}}){
        const Page p=page(title,message,w,h);
        CHECK(p.text.w<=w-2*p.margin && p.title.w<=w-2*p.margin && p.help.w<=w-2*p.margin);
        CHECK(2*p.margin+p.title.h()+p.text.h()+p.help.h()+2*p.gap<=h);
        std::string joined;for(const auto& line:p.text.lines)joined+=line;
        std::string want=message,have=joined;
        for(std::string* s:{&want,&have})s->erase(std::remove_if(s->begin(),s->end(),[](char c){return c==' ' || c=='\n';}),s->end());
        CHECK(want==have);
    }
}
void check_picture(){
    CHECK(SDL_Init(SDL_INIT_VIDEO)==0);
    SDL_Window* window=SDL_CreateWindow("t",0,0,client_w,client_h,0);CHECK(window);
    SDL_Renderer* renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);CHECK(renderer);
    draw(renderer,title,message);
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
    check_page();check_buttons();check_picture();check_show();
    std::puts("Launcher message window: PASS");
}
