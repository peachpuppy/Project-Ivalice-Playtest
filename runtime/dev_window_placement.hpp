#pragma once
/* Original, portable placement rules for the development game window:
 * its first size and place, and the remembered one (window.ini).
 *
 * Pure functions on whole numbers and text. The Win32 viewer supplies the
 * monitors' work areas, their DPI and the window frame size, all in physical
 * pixels (the viewer is per-monitor DPI aware). Presentation only: nothing
 * here reads or writes guest state, so the game's instructions, saves and
 * screens are the same whatever the window size.
 *
 * A client "shape" is width = a*k, height = b*k + band for a whole k, so the
 * picture keeps its exact proportions: 16:9 is {16,9,0} (1280x720 is k=80),
 * the single-screen 16:10 view is {16,10,0}, and the original stacked
 * two-screen window is {2,3,band}: two 4:3 screens above each other under a
 * help band of `band` pixels. */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace viewer_place {

struct Box {
    int x=0,y=0,w=0,h=0;
    int right() const{return x+w;}
    int bottom() const{return y+h;}
    bool operator==(const Box& o) const{return x==o.x && y==o.y && w==o.w && h==o.h;}
};

struct Shape {int a=16,b=9,band=0;};
inline Shape wide_shape(){return {16,9,0};}
inline Shape single_shape(){return {16,10,0};}
inline Shape stacked_shape(int band){return {2,3,band};}
// Smallest sensible client: 320x180 (16:9), 320x200 (16:10), 128x192 stacked.
inline int min_k(const Shape& s){return s.a==2?64:20;}

// The help band of the stacked window: 44 pixels at 100% scaling.
inline int stacked_band(int dpi){return (44*std::max(dpi,96)+48)/96;}

// Largest client of `s` whose window (client plus nc_w x nc_h of frame,
// caption and menu bar) fits `percent` of a work_w x work_h work area.
inline void largest_client(int work_w,int work_h,int nc_w,int nc_h,const Shape& s,int percent,int& w,int& h){
    const int room_w=work_w*percent/100-nc_w,room_h=work_h*percent/100-nc_h-s.band;
    int k=std::min(room_w/s.a,room_h/s.b);
    k=std::max(k,min_k(s));
    w=s.a*k;h=s.b*k+s.band;
}
// A w x h window centred in `work` (top-left kept inside it if too big).
inline Box centred(const Box& work,int w,int h){
    Box out{work.x+(work.w-w)/2,work.y+(work.h-h)/2,w,h};
    out.x=std::max(out.x,work.x);out.y=std::max(out.y,work.y);
    return out;
}

// Client size after the DPI changes from `from` to `to` (moving to another
// monitor, or a changed Windows scaling). An exact shape stays exact (its k
// is scaled); any other size (the player resized freely) scales as it is.
inline void scale_client(int w,int h,int from,int to,const Shape& was,const Shape& now,int& out_w,int& out_h){
    if(from<=0 || to<=0 || from==to){out_w=w;out_h=h;return;}
    if(w>0 && w%was.a==0 && h-was.band==was.b*(w/was.a)){
        const int k=std::max(min_k(now),(w/was.a*to+from/2)/from);
        out_w=now.a*k;out_h=now.b*k+now.band;return;
    }
    out_w=std::max(1,(w*to+from/2)/from);
    out_h=std::max(1,((h-was.band)*to+from/2)/from+now.band);
}

// Index of the work area that shows a saved window well enough to use it,
// or -1. The top strip (title bar) must be on that work area for at least
// 100 pixels (or the whole width of a narrower window), so the player can
// always grab it; among several, the one holding most of the window wins.
inline int pick_work(const Box& outer,const std::vector<Box>& works){
    if(outer.w<=0 || outer.h<=0)return -1;
    const int strip=std::min(outer.h,32);
    int best=-1;long long best_area=-1;
    for(size_t i=0;i<works.size();++i){
        const Box& m=works[i];
        const int sx=std::max(outer.x,m.x),sr=std::min(outer.right(),m.right());
        const int sy=std::max(outer.y,m.y),sb=std::min(outer.y+strip,m.bottom());
        if(sr-sx<std::min(outer.w,100) || sb-sy<strip)continue;
        const long long area=static_cast<long long>(std::max(0,std::min(outer.right(),m.right())-sx))*
                             std::max(0,std::min(outer.bottom(),m.bottom())-sy);
        if(area>best_area){best_area=area;best=static_cast<int>(i);}
    }
    return best;
}
// Moves (never resizes) `outer` so it lies inside `work` where it fits.
inline Box keep_inside(Box outer,const Box& work){
    outer.x=std::max(work.x,std::min(outer.x,work.right()-outer.w));
    outer.y=std::max(work.y,std::min(outer.y,work.bottom()-outer.h));
    return outer;
}

// ---------------------------------------------------------------- window.ini
// One section per presentation ([widescreen], [single], [standard]), because
// each has its own picture shape:
//   x, y           window's top-left corner on the desktop (physical pixels)
//   width, height  picture (client) size in physical pixels
//   dpi            the monitor's DPI when saved (96 = 100%, 144 = 150%)
//   maximized      1 or 0
struct Saved {
    bool ok=false;
    int x=0,y=0,w=0,h=0,dpi=96;
    bool maximized=false;
};

inline std::string trim(const std::string& s){
    size_t a=0,b=s.size();
    while(a<b && (s[a]==' ' || s[a]=='\t' || s[a]=='\r' || s[a]=='\n'))++a;
    while(b>a && (s[b-1]==' ' || s[b-1]=='\t' || s[b-1]=='\r' || s[b-1]=='\n'))--b;
    return s.substr(a,b-a);
}
inline std::string lower(std::string s){for(char& c:s)if(c>='A' && c<='Z')c=static_cast<char>(c-'A'+'a');return s;}
inline bool whole(const std::string& text,int& out){
    if(text.empty() || text.size()>7)return false;
    size_t i=text[0]=='-'?1:0;if(i==text.size())return false;
    for(size_t j=i;j<text.size();++j)if(text[j]<'0' || text[j]>'9')return false;
    out=std::atoi(text.c_str());return true;
}
inline std::vector<std::string> lines(const std::string& text){
    std::vector<std::string> out;size_t at=0;
    while(at<text.size()){
        size_t end=text.find('\n',at);if(end==std::string::npos)end=text.size();
        std::string line=text.substr(at,end-at);if(!line.empty() && line.back()=='\r')line.pop_back();
        out.push_back(line);at=end+1;
    }
    return out;
}
inline std::string section_of(const std::string& line){
    const std::string t=trim(line);
    if(t.size()<2 || t.front()!='[' || t.back()!=']')return {};
    return lower(trim(t.substr(1,t.size()-2)));
}

// The values of `section`. ok only when all of x, y, width and height are
// present and sensible; anything odd means "use the default placement".
inline Saved read(const std::string& text,const std::string& section){
    Saved s;bool inside=false,have[4]{};
    for(const std::string& line:lines(text)){
        const std::string head=section_of(line);
        if(!head.empty()){inside=head==lower(section);continue;}
        if(!inside)continue;
        std::string t=trim(line);
        if(t.empty() || t[0]=='#' || t[0]==';')continue;
        const size_t eq=t.find('=');if(eq==std::string::npos)continue;
        const std::string key=lower(trim(t.substr(0,eq)));int v=0;
        if(!whole(trim(t.substr(eq+1)),v))continue;
        if(key=="x"){s.x=v;have[0]=true;}
        else if(key=="y"){s.y=v;have[1]=true;}
        else if(key=="width"){s.w=v;have[2]=true;}
        else if(key=="height"){s.h=v;have[3]=true;}
        else if(key=="dpi")s.dpi=v;
        else if(key=="maximized")s.maximized=v!=0;
    }
    s.ok=have[0] && have[1] && have[2] && have[3] && s.w>=64 && s.h>=64 && s.w<=16384 && s.h<=16384 &&
         s.dpi>=48 && s.dpi<=960;
    return s;
}

inline const char* header(){
    return "# Project Ivalice: where the game window was when it last closed.\n"
           "# Written by the game; delete this file for the default size and place.\n";
}
// `text` with `section` replaced by `s` (written last); the comments before
// the first section and the other sections are kept as they were.
inline std::string rtrim(std::string s){
    while(!s.empty() && (s.back()=='\n' || s.back()==' ' || s.back()=='\t'))s.pop_back();
    return s;
}
inline std::string write(const std::string& text,const std::string& section,const Saved& s){
    std::string pre,current;std::vector<std::string> blocks;bool in=false,skip=false;
    for(const std::string& line:lines(text)){
        const std::string head=section_of(line);
        if(!head.empty()){
            if(in && !skip)blocks.push_back(current);
            current.clear();in=true;skip=head==lower(section);
        }
        if(!in)pre+=line+"\n";
        else if(!skip)current+=line+"\n";
    }
    if(in && !skip)blocks.push_back(current);
    std::string out=rtrim(trim(pre).empty()?std::string(header()):pre)+"\n";
    for(const std::string& b:blocks)out+="\n"+rtrim(b)+"\n";
    char body[256];
    std::snprintf(body,sizeof(body),"\n[%s]\nx = %d\ny = %d\nwidth = %d\nheight = %d\ndpi = %d\nmaximized = %d\n",
                  section.c_str(),s.x,s.y,s.w,s.h,s.dpi,s.maximized?1:0);
    return out+body;
}

} // namespace viewer_place
