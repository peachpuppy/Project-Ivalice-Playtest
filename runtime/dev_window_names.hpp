#pragma once
/* The name label under the turn queue (Widescreen, owner, Dec 21: choice A): level and job of the unit the DS
 * upper screen has in its ring, the orange status under it, the L / R badges and the unit's place in the turn
 * order. While the player looks at another unit (L / R, aiming), the queue follows: that unit gets a second
 * marker in the bubble's colour, and from the fifth place on the small figures scroll, as the DS strip does.
 *
 *      _ACTOR_ u2 u3 u4____        the queue and its lip (dev_window_hud.hpp)
 *   [L] | Lv.03 Warrior | [R] 02   row 38
 *       | 01/01 HP Critical |
 *
 * Pure presentation: words, badges and figures are the live upper screen's (dev_window_strip.hpp). Shared by
 * the Windows and the SDL window. Not a touch area (the upper screen never was one). */
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>
#include "dev_video_resume.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_roster.hpp"
#include "dev_window_strip.hpp"

namespace viewer_names {

using viewer_roster::Canvas;
using viewer_strip::Bits;
using viewer_strip::Tab;
constexpr int label_x=2,label_y=39,label_h=17,label_rows=2*label_h+1; // card pixels (384 x 216)
constexpr viewer_layout::Rect label_part{0,label_y-3,viewer_roster::grid_w/2,label_rows+4};
// The queue's windows (viewer_hud::mini_box, actor_box).
constexpr int small_w=viewer_hud::mini_step,small_h=viewer_hud::mini_box[0].y1-viewer_hud::mini_box[0].y0,small_ground=viewer_hud::mini_box[0].ground-viewer_hud::mini_box[0].y0;
constexpr int actor_w=viewer_hud::actor_box.x1-viewer_hud::actor_box.x0,actor_h=viewer_hud::actor_box.y1-viewer_hud::actor_box.y0,actor_ground=viewer_hud::actor_box.ground-viewer_hud::actor_box.y0;
constexpr int steps=10;        // frames per place: the DS strip scrolls as long
constexpr int coming=6;        // frames in which the last figure fades in at a turn's end: the ring's unit grows as long

inline int tab_width(const Tab& t){return 4+t.level.w+(t.icon.empty()?0:3+t.icon.w)+5+t.job.w+4;}
// One row: level, (picture), job. `tail`: column of the point at the top edge (-1: none).
inline void draw_tab(Canvas& c,const Tab& t,int x,int y,int tail,int wide=0){
    const int w=std::max(wide,tab_width(t));
    c.rect(x+1,y,w-2,1,t.line);c.rect(x,y+1,w,label_h-2,t.line);c.rect(x+1,y+label_h-1,w-2,1,t.line);
    c.rect(x+1,y+1,w-2,label_h-3,t.fill);
    if(tail>=0){
        const int cx=std::clamp(tail,x+4,x+w-5);
        for(int i=0;i<3;++i){c.rect(cx-i,y-2+i,2*i+1,1,t.fill);c.put(cx-i-1,y-2+i,t.line);c.put(cx+i+1,y-2+i,t.line);}
        c.put(cx,y-3,t.line);
    }
    int at=x+4;
    c.bits(t.level,at,y+3);at+=t.level.w;
    if(!t.icon.empty()){at+=3;c.bits(t.icon,at,y+(label_h-t.icon.h)/2);at+=t.icon.w;}
    c.bits(t.job,at+5,y+1+std::clamp(t.job.y-105,0,std::max(0,label_h-3-t.job.h)));
}

struct Names {
    Tab name,status;
    Bits left,right;                  // the L / R badges
    int place=1;                      // of the unit in the ring, 1 = acting
    std::vector<uint32_t> last;       // the strip's rows of the previous frame
    std::array<Bits,10> digit;        // the game's own figures, taken from numbers seen whole
    std::map<int,viewer_hud::Sprite> figures; // the small ones by place, as the queue draws them
    viewer_hud::Sprite actor;
    std::vector<viewer_hud::Sprite> free; // small figures seen standing free, in this battle
    std::vector<int> centers;         // of the previous frame
    bool waiting=true;                // the DS shows no name: the next one waits for its figure in the queue
    // The queue as a tape of the places whose figures are known (1 = the acting unit), in order: a jump to a far
    // unit runs over those alone, never over a hole. `scroll`: the first small figure, `mark`: the marker; each a
    // place and the steps already gone towards the next one on the tape.
    struct At {int place=1,part=0;bool operator==(const At&) const=default;};
    At scroll{2,0},mark;
    int pace_scroll=0,pace_mark=0;    // steps in the last frame, below 0: towards place 1
    bool away=false;                  // the marker is a whole place or more from the named unit: no name under another one
    bool mine=false;                  // the queue holds figures put there by this code
    bool standing=false,resting=false; // a doubled figure in the ring; and nothing on the strip moves
    bool changed=false;                // the queue needs a new picture
    // The next turn: the DS strip slides one place on, three pixels a frame, then its new unit grows in the ring.
    // The queue slides in the same frames: all but the last figure are known, and that one fades in once the strip
    // has it whole. `moved`: the strip has slid without the queue; it follows when the new figures are known.
    bool moved=false;
    int turning=0,arrived=0;           // frames of the slide begun, and of the last figure's coming (0: none)
    viewer_hud::Sprite acted,called;   // the unit whose turn is over; the new acting unit's small figure
    viewer_strip::Strip strip;
    uint64_t serial=0,taken=0;
    int placed=-1,placed_for=0;       // while units are placed: the place shown, and for how many frames
    Canvas canvas;

    void reset(){const auto keep=digit;*this=Names{};digit=keep;}
    // A new turn: the DS writes the next name into its bubble in the strip's first moving frame, over the unit that
    // leaves. Here the bubble stays as well, and the words change when the new figure is the clearer one of the two,
    // so no name stands under another unit. Its width goes over in steps, and is never too small for its words.
    bool holding=false;
    Tab held,held_status;             // the words of the unit that still stands in the queue
    int wide=0,aim=0;                 // the bubble's width (0: not shown), and the one it goes to
    static constexpr int half=5;      // the slide's frame from which the new figure is the clearer one
    const Tab& words() const{return holding?held:name;}
    const Tab& below() const{return holding?held_status:status;}
    bool visible() const{return (holding || (name.shown && !waiting)) && !away;}
    int bubble() const{return std::max(wide,tab_width(words()));}
    // The keys come out from the edge (L) and from behind the bubble (R) and go back the same way: the room beside the
    // bubble opens in the bubble's steps, and its words and the number are never pushed aside in one picture.
    // (The DS takes a key away for three frames when the player goes from one menu to the next: it stays here.)
    struct Key {Bits face;int open=0,away=0;}; // the last badge seen; the columns it and its gap take now; frames without it
    Key key_l,key_r;
    bool badges_pending_after_load = false;
    uint64_t last_actor_frame = 0;
    uint64_t last_strip_key = 0;

    static bool is_actor_view(const viewer_hud::Tracker& hud) {
        return hud.memory.known && hud.memory.page == viewer_hud::Page::battle &&
               hud.page == viewer_hud::Page::battle && hud.phase.turns &&
               !hud.fading && !hud.leaving && !hud.deploy && !hud.inspect;
    }

    void record_turn(uint64_t frame, const viewer_hud::Tracker& hud) {
        const bool observed = is_actor_view(hud) && strip.ok && standing && place == 1 && !mine && !turning;
        // The queue can be one pose behind the upper screen. Only trust it when the previous
        // frame was an acting turn and its strip is exactly the source of the visible figures.
        const bool confirmed = observed && last_actor_frame && frame == last_actor_frame + 1 &&
                               hud.queue.count > 0 && hud.queue.key == last_strip_key &&
                               resting && visible() && !holding;
        video_resume::turn_strip.settled_frame = confirmed ? frame : 0;
        last_actor_frame = observed ? frame : 0;
        last_strip_key = hud.strip;
    }

    // Run before the window matches its optional sprite pack against the queue.
    bool restore_turn(uint64_t frame, const uint32_t* upper, viewer_hud::Tracker& hud) {
        const auto pose = video_resume::turn_strip.take(frame, upper, viewer_strip::art_y0);
        if (pose.empty() || !is_actor_view(hud)) {
            return false;
        }
        // A failed crop may have stamped the new key on the previous figures.
        viewer_hud::Queue fresh;
        if (!viewer_hud::snapshot(pose.data(), fresh, viewer_hud::strip_key(pose.data()))) {
            return false;
        }
        hud.queue = std::move(fresh);
        ++hud.version;
        reset();
        read(pose.data());
        // This pose was already on screen. Its name stays visible while the next step settles.
        waiting = !name.shown;
        last.assign(pose.begin() + viewer_strip::art_y0 * viewer_strip::screen_w, pose.end());
        return true;
    }

    // Keep the figures and words through Unit Info. The restored badges belong to a different moment.
    void align_badges_after_load() {
        badges_pending_after_load = true;
        last_actor_frame = 0;
    }

    int label_right() const{return tab_left()+bubble()+3+key_r.open+(place>0?16:0);}
    // Where the label covers a picture of w x h: nothing under it takes a touch, the Judge card stands below it.
    viewer_layout::Rect cover(int w,int h) const{
        if(!visible())return {};
        const viewer_layout::Rect a=viewer_layout::fit_aspect(0,0,w,h,16,9);
        const int rows=below().shown?label_rows:label_h,x1=std::max(label_right(),below().shown?tab_left()+tab_width(below()):0);
        const int t=a.y+label_y*a.h/viewer_roster::grid_h;
        return {a.x,t,x1*a.w/viewer_roster::grid_w,a.y+(label_y+rows)*a.h/viewer_roster::grid_h-t};
    }

    // The Judge card opens below the label when the two would meet.
    static void make_room(viewer_hud::Plan& p){
        const viewer_layout::Rect& a=p.panels[0];
        for(viewer_layout::Rect* r:{&p.law_home,&p.law})
            if(a.w>0 && r->w>0 && r->x<a.x+a.w && a.x<r->x+r->w && r->y<a.y+a.h && a.y<r->y+r->h)r->y=a.y+a.h+viewer_hud::ds_to_px(p,2);
    }
    // A figure that touches its neighbour or the edge of the DS screen is shown as it was seen standing free.
    void mend(viewer_hud::Sprite& s){
        constexpr size_t most=48;
        if(s.empty())return;
        if(s.whole){
            for(const auto& f:free)if(f.w==s.w && f.h==s.h){ // the ring's figure halved can be off by a pixel or two: one picture for both
                int off=0;for(size_t i=0;i<s.px.size() && off<=4;++i)off+=f.px[i]!=s.px[i];
                if(off<=4){s=f;return;}
            }
            if(free.size()>=most)free.erase(free.begin());
            free.push_back(s);
            for(auto& [at,k]:figures)if(!k.whole && &k!=&s){(void)at;mend(k);changed=true;}
            return;
        }
        const viewer_hud::Sprite* best=nullptr;int most_equal=0;
        for(const auto& f:free){
            if(f.w!=s.w || f.h!=s.h)continue;
            int all=0,equal=0;
            for(int y=0;y<f.h;++y)for(int x=0;x<f.w;++x)if(const uint32_t v=f.get(x,y)){++all;equal+=s.get(x,y)==v;}
            if(equal*100>=80*all && equal>most_equal){most_equal=equal;best=&f;}
        }
        if(!best)return;
        viewer_hud::Sprite r=*best; // and the picture a status puts above it
        for(int y=0;y<r.oy0;++y)for(int x=s.left;x<s.w-s.left;++x)if(const uint32_t v=s.get(x,y)){
            r.px[static_cast<size_t>(y)*viewer_hud::sprite_max+static_cast<size_t>(x)]=v;r.ox0=std::min(r.ox0,x);r.ox1=std::max(r.ox1,x);s.oy0=std::min(s.oy0,y);}
        r.oy0=std::min(r.oy0,s.oy0);s=r;
    }
    // After Tracker::update(). `on`: a battle page in 16:9; `placing`: units are still being placed, also while the
    // strip leaves after "Begin Battle" (the badge is gone then): that strip is no turn order.
    void update(const uint32_t* upper,viewer_hud::Tracker& hud,bool on,bool placing){
        using namespace viewer_strip;
        if(on && placing){if(hud.queue.count>0){hud.queue=viewer_hud::Queue{};++hud.version;}mine=false;on=false;}
        if(placing && upper){ // the figures stand free there: learn them for the battle, once the strip rests
            const int at=viewer_strip::marks_left(upper);
            if(at!=placed){placed=at;placed_for=0;}
            else if(++placed_for==2*steps && at<marks_left_max){const Strip s=read_strip(upper);if(s.ok)learn(s,at+1);}
        }
        // Unit Info lies over the battle: no turn passes there. The words wait for the way back, where the DS brings the
        // whole page out of the dark at once; in full light they are read again.
        if(!on && upper && hud.page==viewer_hud::Page::info && hud.battle_open && (name.shown || mine)){if(turning>0)settle(hud);return;}
        if(!on || !upper){if(name.shown || mine || !figures.empty()){release(hud);reset();}return;}
        if(hud.fading || hud.leaving>0){if(turning>0)slide(hud);return;} // the strip goes dark: name and queue stay as they were and go
                                                        // dark with it; a slide under way goes on with what is known
        const uint32_t* from=upper+art_y0*screen_w;
        const size_t n=static_cast<size_t>((screen_h-art_y0)*screen_w);
        const bool same=last.size()==n && std::equal(from,from+n,last.begin());
        // Only a changed strip needs reading again.
        if(!same){last.assign(from,from+n);read(upper);}
        else if(standing && !resting){resting=true;if(const int m=viewer_strip::marks_left(upper);m<marks_left_max)learn(strip,m+1);take(strip);} // the same picture twice
        follow(hud);
        widen();
    }
    // `cx`: where the marker over the label stands, in card pixels.
    const Canvas& draw(int cx){
        std::fill(canvas.px.begin(),canvas.px.end(),viewer_roster::clear);
        if(!visible())return canvas;
        const int y=label_y;int x=tab_left();
        const auto key=[&](const Key& k,int end){if(k.open>0)canvas.bits(k.face,end-3-k.face.w,y+(label_h-k.face.h)/2);};
        key(key_l,x);key(key_r,x+bubble()+3+key_r.open); // the bubble lies over them
        if(below().shown)draw_tab(canvas,below(),x,y+label_h+1,-1);
        draw_tab(canvas,words(),x,y,cx,bubble());
        draw_number(x+bubble()+3+key_r.open,y+4);
        return canvas;
    }
private:
    int tab_left() const{return label_x+key_l.open;}
    static constexpr int stride=5;    // columns a frame
    static void draw_out(Key& k,const Bits& now,bool at_once){
        if(now.empty())++k.away;else{k.face=now;k.away=0;}
        const int to=now.empty() && (at_once || k.away>4)?0:k.face.empty()?0:k.face.w+3;
        if(at_once)k.open=to;else if(!now.empty() || to==0)k.open+=std::clamp(to-k.open,-stride,stride);
    }
    void widen(){
        if(!visible()){wide=0;return;}
        const bool restored = badges_pending_after_load && strip.ok;
        const bool show_at_once = wide == 0 || restored;
        draw_out(key_l, left, show_at_once);
        draw_out(key_r, right, show_at_once);
        if (restored) {
            badges_pending_after_load = false;
        }
        if(name.shown || wide==0)aim=holding?std::max(tab_width(held),tab_width(name)):tab_width(name); // room for the longer words first
        if(wide==0)wide=aim;
        const int d=aim-wide,frames_left=std::max(1,half+1-turning),step=holding?(std::abs(d)+frames_left-1)/frames_left:stride; // ready when the words change
        wide=std::max(wide+std::clamp(d,-step,step),tab_width(words()));
    }
    void release(viewer_hud::Tracker& hud){
        if(turning>0)settle(hud); // the page goes: no slide stays standing
        if(mine){hud.queue.key=0;hud.queue.shift=0;hud.queue.browse=-1;mine=false;}
    }
    // The figures 0..9 of the place number, learned where the marks give the place.
    static constexpr int digit_w=8,digit_h=8,digit_x=120,digit_y=176; // the first one's cell on the page
    void learn(const viewer_strip::Strip& s,int at){
        const Bits& number=s.number;
        if(number.empty() || number.h!=digit_h || at>99)return;
        for(int y=digit_y;y<digit_y+digit_h;++y)for(int x=digit_x;x<digit_x+2*digit_w;++x) // a big figure stands over it
            if(s.art[static_cast<size_t>((y-viewer_strip::art_y0)*viewer_strip::screen_w+x)])return;
        for(int k=0;k<2;++k){
            Bits& d=digit[static_cast<size_t>(k==0?at/10:at%10)];
            if(!d.empty())continue;
            Bits b;b.w=digit_w;b.h=digit_h;b.px.assign(static_cast<size_t>(digit_w*digit_h),0u);int count=0;
            for(int y=0;y<digit_h;++y)for(int x=0;x<digit_w;++x){
                const int nx=digit_x+digit_w*k+x-number.x;
                if(nx>=0 && nx<number.w)if(const uint32_t v=number.get(nx,y)){b.px[static_cast<size_t>(y*digit_w+x)]=v;++count;}
            }
            if(count>=7)d=b;
        }
    }
    void draw_number(int x,int y){
        if(place<1 || place>99)return;
        const std::array<const Bits*,2> d{&digit[static_cast<size_t>(place/10)],&digit[static_cast<size_t>(place%10)]};
        if(d[0]->empty() || d[1]->empty())return;
        for(int pass=0;pass<2;++pass)for(int k=0;k<2;++k)for(int j=0;j<digit_h;++j)for(int i=0;i<digit_w;++i)if(const uint32_t v=d[static_cast<size_t>(k)]->get(i,j)){
            if(pass==1)canvas.put(x+digit_w*k+i,y+j,v);
            else canvas.rect(x+digit_w*k+i-1,y+j-1,3,3,0x182038); // the game's own dark outline colour
        }
    }
    // A small figure of the queue from one place of the strip (`center`: its DS column).
    static viewer_hud::Sprite window(const std::vector<uint32_t>& art,const std::vector<int>& middle,int center){
        viewer_hud::Sprite s;
        viewer_hud::cut(art,middle,viewer_hud::Box{center-15,178-small_ground,center+17,178-small_ground+small_h,178},s);
        return s;
    }
    // A small figure at the acting unit's size: every pixel doubled, as the DS draws it in the ring.
    static viewer_hud::Sprite doubled(const viewer_hud::Sprite& a){
        viewer_hud::Sprite s;s.left=viewer_hud::reach_actor;s.w=actor_w+2*s.left;s.whole=a.whole;s.h=actor_h;s.ground=actor_ground;s.ox0=s.w;s.oy0=s.h;
        for(int y=0;y<s.h;++y)for(int x=0;x<s.w;++x){
            const int ax=(x-s.left+1000)/2-500+a.left,ay=small_ground+(y>=actor_ground?(y-actor_ground)/2:-((actor_ground-y+1)/2));
            const uint32_t v=ax>=0 && ax<a.w && ay>=0 && ay<a.h?a.get(ax,ay):0u;
            if(!v)continue;
            s.px[static_cast<size_t>(y)*viewer_hud::sprite_max+static_cast<size_t>(x)]=v;
            s.ox0=std::min(s.ox0,x);s.ox1=std::max(s.ox1,x);s.oy0=std::min(s.oy0,y);
        }
        if(s.ox1<0){s.ox0=0;s.oy0=0;}
        return s;
    }
    void read(const uint32_t* upper){
        using namespace viewer_strip;
        strip=read_strip(upper);const Strip& s=strip;
        resting=standing=false;
        const bool stood=visible();
        if(stood && !holding){held=name;held_status=status;}
        if(!s.ok){name.shown=status.shown=false;waiting=true;holding=turning>0 && (holding || stood);centers.clear();return;}
        const bool other=!(name.job==s.tab.job && name.level==s.tab.level && name.fill==s.tab.fill);
        name=s.tab;status=s.status;left=s.badge_l;right=s.badge_r;
        if(name.shown)tone={name.line,name.fill,name.shade};
        const int before=place,marks=viewer_strip::marks_left(upper);
        if(marks<marks_left_max)place=marks+1;
        else place=by_digits(s.number,before);
        // At rest: a doubled figure in the ring, and nothing moved farther than a figure sways.
        bool rest=false;std::vector<int> now;
        for(const Unit& u:s.units){now.push_back(u.center);rest|=u.big && std::abs(u.center-2*viewer_roster::ds_ring)<=28;}
        standing=rest;rest=rest && now.size()==centers.size();
        for(size_t i=0;rest && i<now.size();++i)rest=std::abs(now[i]-centers[i])<=8;
        if(before==1 && place==1 && marks==0 && slides(now))begin();
        centers=std::move(now);
        // The next turn: its name may stand there while its figure is still on the way.
        if(!name.shown || (other && before==1 && place==1 && turning<=half))waiting=true;
        // (A big figure on its way out can hide the DS bubble for a frame: the words held stay for the slide.)
        holding=waiting && place==1 && ((name.shown && (holding || (stood && before==1))) || (turning>0 && (holding || stood)));
        resting=rest;moved=(moved || !standing) && place==1 && !mine && turning==0;
        if(rest){if(marks<marks_left_max)learn(s,place);take(s);}
        else if(marks<marks_left_max)pass(s);
    }
    // While the DS strip runs past, every other frame stands exactly on its places: the figures not known yet are
    // taken there, so the queue can run over them too. The ring's own one is a neighbour two frames earlier or later.
    void pass(const viewer_strip::Strip& s){
        using viewer_roster::ds_slot;
        int on=0;
        for(const viewer_strip::Unit& u:s.units){
            bool at=false;for(size_t k=1;k<8;++k)at|=std::abs(u.center-2*ds_slot[k])<=6;
            if(at)++on;else if(u.center>2*ds_slot[1] && u.center<2*ds_slot[7] && !u.big)return; // between two places
        }
        if(on<4)return;
        for(int k=-3;k<=3;++k)if(k!=0 && place+k>=2 && !figures.count(place+k)){
            const auto at=[&](const viewer_strip::Unit& u){return !u.hidden && std::abs(u.center-2*ds_slot[static_cast<size_t>(4+k)])<=6;};
            if(std::any_of(s.units.begin(),s.units.end(),at)){mend(figures[place+k]=window(s.art,s.middle,ds_slot[static_cast<size_t>(4+k)]));changed=true;}
        }
    }
    int by_digits(const Bits& number,int before) const{ // past the marks' edge the number itself decides
        if(number.empty() || number.h!=digit_h)return before;
        int v=0;
        for(int k=0;k<2;++k){
            int found=-1;
            for(int n=0;n<10 && found<0;++n){
                const Bits& d=digit[static_cast<size_t>(n)];if(d.empty())continue;
                bool ok=true;
                for(int y=0;ok && y<digit_h;++y)for(int x=0;ok && x<digit_w;++x){
                    const int nx=digit_x+digit_w*k+x-number.x;
                    ok=(d.get(x,y)!=0)==(nx>=0 && nx<number.w && number.get(nx,y)!=0);
                }
                if(ok)found=n;
            }
            if(found<0)return std::max(before,viewer_strip::marks_left_max+1);
            v=v*10+found;
        }
        return v;
    }
    // The figures of a resting strip. The acting unit's own turn needs none of this: the tracker cuts that queue.
    void take(const viewer_strip::Strip& s){
        using namespace viewer_strip;
        if(place==1)return;
        for(int k=-3;k<=3;++k)if(k!=0 && place+k>=2)mend(figures[place+k]=window(s.art,s.middle,viewer_roster::ds_slot[static_cast<size_t>(4+k)]));
        if(place<=4){auto a=window(s.art,s.middle,viewer_roster::ds_slot[static_cast<size_t>(5-place)]);mend(a);actor=doubled(a);}
        for(const Unit& u:s.units){ // the ring's figure at its small size, standing where a small one stands
            if(!u.big || std::abs(u.center-2*viewer_roster::ds_ring)>28)continue;
            if(u.hidden && figures.count(place))continue; // a badge lies over it: the whole one from before
            std::vector<uint32_t> one(s.art.size(),0u);
            for(int y=0;y<u.px.h;++y)for(int x=0;x<u.px.w;++x)if(const uint32_t v=u.px.get(x,y)){
                const int dx=u.px.x+2*x-128,dy=u.px.y+2*y-170;
                const int tx=128+(dx>=0?dx/2:-((1-dx)/2)),ty=178+(dy>=0?dy/2:-((1-dy)/2));
                if(tx>=0 && tx<screen_w && ty>=art_y0 && ty<art_y1)one[static_cast<size_t>((ty-art_y0)*screen_w+tx)]=v;
            }
            mend(figures[place]=window(one,{},viewer_roster::ds_ring));
        }
        changed=true;
    }
    // One place takes as long as on the DS; a far jump runs as fast as there (a place in two frames), faster and
    // slower by one step a frame.
    static void glide(int& v,int to,int& pace){
        const int d=to-v,away=std::abs(d);
        if(d==0){pace=0;return;}
        const int now=std::min({away<=steps?1:std::min(steps/2,1+(away-1)/8),(pace!=0 && (pace>0)==(d>0)?std::abs(pace):0)+1,away});
        pace=d>0?now:-now;v+=pace;
    }
    // The first frame of a turn's end: the unit in the ring has left it and those behind have come 5 and 3 pixels nearer.
    bool slides(const std::vector<int>& now) const{
        if(mine || turning>0 || actor.empty() || centers.size()<2 || now.size()<centers.size())return false;
        const auto went=[&](size_t i,int from,int to){const int d=centers[i]-now[i];return d>=from && d<=to;}; // half pixels
        if(std::abs(centers[0]-2*viewer_roster::ds_ring)>28 || !went(0,20,40) || !went(1,6,14))return false;
        for(size_t i=2;i<centers.size();++i)if(!went(i,2,10))return false;
        const auto it=figures.find(2);return it!=figures.end() && !it->second.empty();
    }
    // The figures known from before move up: the next unit at the size of the acting one, the others one place on.
    void begin(){
        acted=actor;called=figures[2];actor=doubled(called);turning=1;arrived=0;
        std::map<int,viewer_hud::Sprite> on;
        for(int k:{3,4})if(const auto it=figures.find(k);it!=figures.end())on[k-1]=it->second;
        figures=std::move(on);scroll={2,0};mark={};pace_scroll=pace_mark=0;
    }
    // The new turn's queue as far as it is known, every figure whole and in its place.
    void settle(viewer_hud::Tracker& hud){
        viewer_hud::Queue q;q.slot[0]=actor;q.count=1;
        for(int k=2;k<=4;++k)if(const auto it=figures.find(k);it!=figures.end())q.slot[static_cast<size_t>(q.count++)]=it->second;
        turning=0;show(hud,q);
    }
    void show(viewer_hud::Tracker& hud,viewer_hud::Queue& q){
        changed=false;q.key=serial=(serial+1)|(uint64_t{1}<<63);hud.queue=q;++hud.version;mine=true;
    }
    void slide(viewer_hud::Tracker& hud){
        const int t=std::min(turning,steps);
        const auto last_figure=figures.find(4);
        if(t==steps && last_figure!=figures.end()){
            arrived=last_figure->second.empty()?coming:std::min(coming,arrived+1);
        }
        if(t==1 && name.shown && !waiting){waiting=holding=true;held=name;held_status=status;} // the same words again (two of a kind)
        if(t>=half && name.shown)waiting=holding=false;
        if((arrived==coming && resting) || place>1 || turning>120){settle(hud);return;}
        viewer_hud::Queue q;q.slot[0]=actor;q.count=static_cast<int>(viewer_hud::queue_slots);q.shift=small_w*t/steps;
        if(t<steps){ // the one that acted lies over the new one
            q.slot[0].alpha=std::min(254,2*255*t/steps);
            q.slot[5]=acted;q.slot[5].alpha=255*(steps-t)/steps;
        }
        q.slot[1]=called;q.slot[1].alpha=std::clamp(255*(2*steps-3*t)/(2*steps),0,255);
        for(int k=2;k<=4;++k){
            if(const auto it=figures.find(k);it!=figures.end())q.slot[static_cast<size_t>(k)]=it->second;
        }
        q.slot[4].alpha=255*arrived/coming;
        ++turning;show(hud,q);
    }
    void follow(viewer_hud::Tracker& hud){
        if(!hud.inspect && hud.queue.count>0 && !(mine && hud.queue.key==serial) && hud.queue.key!=taken){ // the acting unit's own picture
            if(moved && resting && place==1 && !mine && turning==0 && !actor.empty())if(const auto it=figures.find(2);it!=figures.end() && !it->second.empty()){acted=actor;called=it->second;turning=1;arrived=0;}
            moved=false;taken=hud.queue.key;actor=hud.queue.slot[0];
            for(int k=1;k<=3;++k){
                if(k>=hud.queue.count){figures[k+1]=viewer_hud::Sprite{};continue;}
                viewer_hud::Sprite& q=hud.queue.slot[static_cast<size_t>(k)];
                const bool cut=!q.whole;mend(q);if(cut && q.whole)++hud.version;
                figures[k+1]=q;
            }
            if(scroll.place<=2 && scroll.part==0)figures.erase(figures.upper_bound(4),figures.end());
            changed=true;
        }
        if(turning>0){slide(hud);return;}
        if(place==1 && resting && !hud.inspect && hud.queue.count>0 && (mine || hud.queue.key==hud.strip))waiting=holding=false;
        if(place>1 && resting)waiting=holding=false;
        const int first=std::max(0,place-4);
        bool known=!actor.empty();
        for(int k=2;k<=4;++k)known=known && figures.count(first+k)>0;
        std::vector<int> tape{1};
        for(const auto& s:figures)tape.push_back(s.first);
        const auto where=[&](At p){ // on the tape, in steps
            const auto it=std::lower_bound(tape.begin(),tape.end(),p.place);
            const int i=static_cast<int>(std::min<ptrdiff_t>(it-tape.begin(),static_cast<ptrdiff_t>(tape.size())-1));
            return i*steps+(i+1<static_cast<int>(tape.size())?p.part:0);
        };
        const auto spot=[&](int v){return At{tape[static_cast<size_t>(v/steps)],v%steps};};
        {
            const At a=scroll,b=mark;
            int s=where(scroll),m=where(mark);
            // A wanted figure is not known: the step begun is finished, the queue waits on a whole place.
            const auto whole=[](int v,int pace){return v%steps==0?v:pace<0?v-v%steps:v-v%steps+steps;};
            glide(s,known?where({first+2,0}):whole(s,pace_scroll),pace_scroll);glide(m,known?where({place,0}):whole(m,pace_mark),pace_mark);
            scroll=spot(s);mark=spot(m);
            changed|=!(a==scroll) || !(b==mark);
        }
        const int at_scroll=std::max(0,where(scroll)-steps),at_mark=where(mark);
        away=std::abs(at_mark-where({place,0}))>=steps;
        if(actor.empty() || (place==1 && at_scroll==0 && at_mark==0)){
            if(mine){ // back on the acting unit: the tracker's queue again
                for(int k=1;k<hud.queue.count;++k)if(const auto it=figures.find(k+1);it!=figures.end())hud.queue.slot[static_cast<size_t>(k)]=it->second;
                mine=false;hud.queue.shift=0;hud.queue.browse=-1;hud.queue.key=0;++hud.version;taken=0;
            }
            changed=false;return;
        }
        if(!changed && mine && hud.queue.key==serial)return;
        changed=false;
        viewer_hud::Queue q;q.slot[0]=actor;q.count=1;
        const int from=at_scroll/steps,part=at_scroll%steps,sub=small_w*part/steps;
        q.shift=sub;
        for(int k=0;k<(sub>0?4:3);++k){
            const size_t i=static_cast<size_t>(1+from+k);if(i>=tape.size())break;
            viewer_hud::Sprite& to=q.slot[static_cast<size_t>(q.count++)];to=figures.at(tape[i]);
            // The one leaving is gone after two thirds of the way, the one arriving begins after one third.
            if(sub>0 && (k==0 || k==3))to.alpha=std::clamp(255*(k==0?2*steps-3*part:3*part-steps)/(2*steps),0,255);
        }
        const int centre=(actor.ox0+actor.ox1+1)/2,first_small=actor_w+small_w/2,at=at_mark-at_scroll;
        q.browse=at_mark==0?-1:at<=0?centre:at<steps?centre+(first_small-centre)*at/steps:first_small+(at-steps)*small_w/steps;
        q.tone=tone;q.key=serial=(serial+1)|(uint64_t{1}<<63);
        hud.queue=q;++hud.version;mine=true;
    }
    std::array<uint32_t,3> tone{};
};

} // namespace viewer_names
