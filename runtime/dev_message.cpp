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

struct Page {viewer_notice::Text title,text,help;int margin=0,gap=0;};
// The largest letters with which the whole message fits.
Page page(const std::string& title,const std::string& message,int w,int h){
    Page p;
    for(int size=viewer_notice::letter_size(h);;size-=2){
        const int small=std::max(14,size);
        p.margin=small*2;p.gap=small;
        const int room=std::max(1,w-2*p.margin);
        p.title=viewer_notice::text(title,small,room);
        p.text=viewer_notice::text(message,small,room);
        p.help=viewer_notice::text(close_help,small,room);
        if(small==14 || 2*p.margin+p.title.h()+p.text.h()+p.help.h()+2*p.gap<=h)return p;
    }
}
void letters(SDL_Renderer* renderer,const viewer_notice::Text& text,int x,int y,uint32_t rgb){
    std::vector<SDL_Rect> runs;
    text.draw(text.w,false,[&](int dx,int dy,int w,int h){runs.push_back({x+dx,y+dy,w,h});});
    SDL_SetRenderDrawColor(renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);
    if(!runs.empty())SDL_RenderFillRects(renderer,runs.data(),static_cast<int>(runs.size()));
}
void draw(SDL_Renderer* renderer,const std::string& title,const std::string& message){
    int w=0,h=0;
    if(SDL_GetRendererOutputSize(renderer,&w,&h)!=0 || w<=0 || h<=0)return;
    auto fill=[&](const SDL_Rect& r,uint32_t rgb){
        SDL_SetRenderDrawColor(renderer,(rgb>>16)&255,(rgb>>8)&255,rgb&255,255);SDL_RenderFillRect(renderer,&r);
    };
    // The game window's message box, as large as the window.
    fill({0,0,w,h},viewer_notice::frame_rgb);
    fill({2,2,w-4,h-4},viewer_notice::paper_rgb);
    const Page p=page(title,message,w,h);
    letters(renderer,p.title,p.margin,p.margin,viewer_notice::frame_rgb);
    letters(renderer,p.text,p.margin,p.margin+p.title.h()+p.gap,viewer_notice::ink_rgb);
    letters(renderer,p.help,w-p.margin-p.help.w,h-p.margin-p.help.h(),viewer_notice::frame_rgb);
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
    for(bool open=true;open;){
        draw(renderer,title,message);SDL_RenderPresent(renderer);
        SDL_Event event{};
        if(!SDL_WaitEventTimeout(&event,100))continue;
        do{
            if(event.type==SDL_QUIT || (event.type==SDL_WINDOWEVENT && event.window.event==SDL_WINDOWEVENT_CLOSE))open=false;
            else if(event.type==SDL_CONTROLLERDEVICEADDED){
                if(SDL_GameController* pad=SDL_GameControllerOpen(event.cdevice.which))pads.push_back(pad);
            }else if(SDL_GetTicks()-opened>=500 && closes(event))open=false; // a button still held from before does not count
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
    for(int c=std::getchar();c!=EOF && text.size()<8192;c=std::getchar())text+=static_cast<char>(c);
    while(!text.empty() && (text.back()=='\n' || text.back()=='\r'))text.pop_back();
    const size_t end=text.find('\n');
    if(text.empty() || end==std::string::npos){
        std::fprintf(stderr,"usage: ivalice_message < FILE (first line: title, then the message)\n");return 1;
    }
    return show(text.substr(0,end),text.substr(end+1));
}
#endif
