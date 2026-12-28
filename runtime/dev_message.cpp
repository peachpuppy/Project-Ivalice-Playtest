/* Project Ivalice message window (Linux/SteamOS).
 *
 * The Linux launcher (tools/linux_launcher.py) shows its messages with this
 * small program, for example that the save folder cannot be written. A game
 * started from Steam has no terminal, so text printed there is never seen.
 *
 * The first line of standard input is the title, the rest is the message. It
 * can be closed with a gamepad: SDL's own message box needs a mouse or a
 * keyboard, which a handheld in Gaming Mode does not have at hand.
 * Exit code 0: shown and closed. 2: no window could be opened.
 *
 * Setup builds it together with the game. It contains no game code and reads
 * no files.
 *
 * Copyright (C) 2026 Project Ivalice contributors. SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "dev_window_notice.hpp"
#include <SDL.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
constexpr int client_w=960,client_h=540;
constexpr const char* close_help="Close: A, B or Enter";
constexpr int minimum_size = 14;

struct Page {
    viewer_notice::Text title, text, help;
    int margin = 0, gap = 0;
    int index = 0, count = 1;
};

// At the smallest font the title and close hint stay in place. Only the message turns pages.
void split_message(Page& layout, int room, int height, int requested) {
    const int lines = static_cast<int>(layout.text.lines.size());
    const auto hint = [&](int number, int total) {
        const auto label = "Up/Down: " + std::to_string(number) + "/" + std::to_string(total) + "    " + close_help;
        return viewer_notice::text(label, minimum_size, room);
    };
    // Reserve the same space on each page even if the page number gains a digit.
    const int fixed = 2 * (layout.margin + layout.gap) + layout.title.h() + hint(lines, lines).h();
    const int capacity = std::max(1, (height - fixed) / layout.text.line_h);
    layout.count = 1 + (lines - 1) / capacity;
    layout.index = std::clamp(requested, 0, layout.count - 1);
    layout.help = hint(layout.index + 1, layout.count);
    const int first = layout.index * capacity;
    const int end = std::min(lines, first + capacity);
    auto& body = layout.text.lines;
    body.resize(static_cast<size_t>(end));
    body.erase(body.begin(), body.begin() + first);
}

// The largest letters with which the whole message fits.
Page page(const std::string& title,const std::string& message,int w,int h,int requested=0){
    Page p;
    for(int size=viewer_notice::letter_size(h);;size-=2){
        const int small=std::max(minimum_size,size);
        p.margin=small*2;p.gap=small;
        const int room=std::max(1,w-2*p.margin);
        p.title=viewer_notice::text(title,small,room);
        p.text=viewer_notice::text(message,small,room);
        p.help=viewer_notice::text(close_help,small,room);
        if(2*p.margin+p.title.h()+p.text.h()+p.help.h()+2*p.gap<=h)return p;
        if (small == minimum_size) {
            split_message(p, room, h, requested);
            return p;
        }
    }
}
void letters(SDL_Renderer* renderer,const viewer_notice::Text& text,int x,int y,uint32_t rgb){
    std::vector<SDL_Rect> runs;
    text.draw(text.w,false,[&](int dx,int dy,int w,int h){runs.push_back({x+dx,y+dy,w,h});});
    SDL_SetRenderDrawColor(renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);
    if(!runs.empty())SDL_RenderFillRects(renderer,runs.data(),static_cast<int>(runs.size()));
}
void draw(SDL_Renderer* renderer,const std::string& title,const std::string& message,Page& current){
    int w=0,h=0;
    if(SDL_GetRendererOutputSize(renderer,&w,&h)!=0 || w<=0 || h<=0)return;
    auto fill=[&](const SDL_Rect& r,uint32_t rgb){
        SDL_SetRenderDrawColor(renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);SDL_RenderFillRect(renderer,&r);
    };
    // The game window's message box, as large as the window.
    fill({0,0,w,h},viewer_notice::frame_rgb);
    fill({2,2,w-4,h-4},viewer_notice::paper_rgb);
    current = page(title, message, w, h, current.index);
    const Page& p = current;
    letters(renderer,p.title,p.margin,p.margin,viewer_notice::frame_rgb);
    letters(renderer,p.text,p.margin,p.margin+p.title.h()+p.gap,viewer_notice::ink_rgb);
    letters(renderer,p.help,w-p.margin-p.help.w,h-p.margin-p.help.h(),viewer_notice::frame_rgb);
}
void turn_page(Page& current, const SDL_Event& event) {
    if (current.count == 1) return;
    int direction = 0;
    if (event.type == SDL_CONTROLLERBUTTONDOWN) {
        if (event.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP) direction = -1;
        if (event.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) direction = 1;
    } else if (event.type == SDL_KEYDOWN && !event.key.repeat) {
        if (event.key.keysym.scancode == SDL_SCANCODE_UP) direction = -1;
        if (event.key.keysym.scancode == SDL_SCANCODE_DOWN) direction = 1;
    }
    current.index = std::clamp(current.index + direction, 0, current.count - 1);
}
// True for the events that close the message: the confirm and back buttons, their keys, a click.
bool closes(const SDL_Event& event){
    switch(event.type){
    case SDL_CONTROLLERBUTTONDOWN:
        return event.cbutton.button==SDL_CONTROLLER_BUTTON_A || event.cbutton.button==SDL_CONTROLLER_BUTTON_B ||
               event.cbutton.button==SDL_CONTROLLER_BUTTON_START;
    case SDL_MOUSEBUTTONDOWN:return event.button.button==SDL_BUTTON_LEFT;
    case SDL_KEYDOWN:
        switch(event.key.repeat?SDL_SCANCODE_UNKNOWN:event.key.keysym.scancode){
        case SDL_SCANCODE_RETURN:case SDL_SCANCODE_KP_ENTER:case SDL_SCANCODE_ESCAPE:case SDL_SCANCODE_SPACE:
        case SDL_SCANCODE_Z:case SDL_SCANCODE_A:case SDL_SCANCODE_X:case SDL_SCANCODE_B:return true;
        default:return false;
        }
    default:return false;
    }
}
int show(const std::string& title,const std::string& message){
    // As in the game window: Steam's virtual gamepad counts, unless the player chose otherwise.
    SDL_setenv("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD","1",0);
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)!=0){std::fprintf(stderr,"MESSAGE no display: %s\n",SDL_GetError());return 2;}
    SDL_Window* window=SDL_CreateWindow(title.c_str(),SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,client_w,client_h,
                                        SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer* renderer=window?SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED):nullptr;
    if(window && !renderer)renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
    if(!renderer){
        std::fprintf(stderr,"MESSAGE no window: %s\n",SDL_GetError());
        if(window)SDL_DestroyWindow(window);
        SDL_Quit();return 2;
    }
    std::vector<SDL_GameController*> pads;
    const Uint32 opened=SDL_GetTicks();
    std::fprintf(stderr,"MESSAGE shown\n");
    Page current;
    for(bool open=true;open;){
        draw(renderer,title,message,current);SDL_RenderPresent(renderer);
        SDL_Event event{};
        if(!SDL_WaitEventTimeout(&event,100))continue;
        do{
            if(event.type==SDL_QUIT || (event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_CLOSE))open=false;
            else if(event.type==SDL_CONTROLLERDEVICEADDED){
                if(SDL_GameController* pad=SDL_GameControllerOpen(event.cdevice.which))pads.push_back(pad);
            } else if (SDL_GetTicks() - opened >= 500) {
                if (closes(event)) open = false;
                else turn_page(current, event);
            }
        }while(SDL_PollEvent(&event));
    }
    for(SDL_GameController* pad:pads)SDL_GameControllerClose(pad);
    SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);SDL_Quit();
    return 0;
}
} // namespace

#ifndef IVALICE_MESSAGE_TEST
int main(int,char**){
    std::string text;
    // The save path can appear again in the operating system's error and in the log path.
    // Let the launcher try its fallback instead of displaying an incomplete warning.
    constexpr size_t input_limit = 64 * 1024;
    for (int letter = std::getchar(); letter != EOF; letter = std::getchar()) {
        if (text.size() == input_limit) return 2;
        text += static_cast<char>(letter);
    }
    while(!text.empty() && (text.back()=='\n' || text.back()=='\r'))text.pop_back();
    const size_t end=text.find('\n');
    if(text.empty() || end==std::string::npos){
        std::fprintf(stderr,"usage: ivalice_message < FILE (first line: title, then the message)\n");return 1;
    }
    return show(text.substr(0,end),text.substr(end+1));
}
#endif
