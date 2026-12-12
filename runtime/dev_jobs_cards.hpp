#pragma once
#include "dev_fitting_cards.hpp"
#include "dev_jobs_backdrop.hpp"

namespace viewer_jobs_cards {
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_fitting_room::Tracker;
using viewer_jobs::UnitMenuPage;
using viewer_shop::px;
constexpr int width=viewer_clan::width,height=viewer_clan::height;
constexpr Rect back_button{245,194,48,16},help_button{298,194,76,16};

inline void box(Canvas& c,int x,int y,int w,int h,uint32_t rim,uint32_t light,uint32_t fill){
    viewer_clan::rounded(c,x+1,y+2,w,h,3,0x0c1826);
    viewer_clan::rounded(c,x,y,w,h,3,rim);
    viewer_clan::rounded(c,x+1,y+1,w-2,h-2,2,light);
    viewer_clan::rounded(c,x+2,y+2,w-4,h-4,2,fill);
}
inline void text(Canvas& c,const DrawData& d,int x,int y,const std::string& s,uint32_t ink=0xcfe7df,uint32_t edge=0x182038){
    viewer_clan::label(c,d,x,y,s,edge,edge,ink);
}
inline void right(Canvas& c,const DrawData& d,int x,int y,const std::string& s,uint32_t color){
    text(c,d,x-viewer_shop_cards::advance(d,s),y,s,color);
}
inline void meter(Canvas& c,int x,int y,int w,int value,int capacity,uint32_t color){
    viewer_clan::rounded(c,x,y,w,5,2,0x142434);
    viewer_clan::band(c,x+1,y+1,w-2,3,0x1c455d);
    if(capacity>0 && value>0)
        viewer_clan::band(c,x+1,y+1,std::clamp((value*(w-2)+capacity-1)/capacity,1,w-2),3,color);
}
// Wider native equipment and ability names already have a compact version on the upper page.
// Keep the game's entire original lettering when its larger UI font would overflow the card.
inline void page_name(Canvas& c,const DrawData& d,const uint32_t* upper,Rect original,
                      int x,int y,int end,const char* name){
    if(!name[0])return;
    if(viewer_shop_cards::advance(d,name)<=end-x){text(c,d,x,y,name);return;}
    original.w=std::min(original.w,end-x);
    viewer_shop_cards::ink(upper,c,original,x,y+3,[](uint32_t v){return v==0xcbe3db || v==0x182038;});
}
inline void details(Canvas& c,const DrawData& d,const Tracker& t,const uint32_t* upper,
                    const viewer_shop::IconMemory& icons,bool job_preview=true){
    const auto& unit=t.unit;
    box(c,151,5,228,204,0x073455,0x55bfdb,0x004979);
    viewer_clan::rounded(c,155,9,220,24,2,0x003051);
    std::string numbered=(unit.unit_number<10?"0":"")+std::to_string(unit.unit_number)+" "+t.name;
    std::string level="Lv. "+std::to_string(unit.level),exp="EXP. "+std::to_string(unit.exp);
    // The second line is available for unusually long names or jobs.
    int job_x=std::max(216,163+viewer_shop_cards::advance(d,numbered));
    bool wrap=job_x+viewer_shop_cards::advance(d,t.job_name)>270;
    if(viewer_shop_cards::advance(d,numbered)<=111)text(c,d,159,wrap?6:9,numbered);
    else viewer_shop_cards::ink(upper,c,{0,0,118,13},159,8,[](uint32_t p){
        return p==0x28b2e3 || p==0xcbe3db || p==0x182038;
    });
    page_name(c,d,upper,{18,16,103,12},wrap?159:job_x,wrap?18:9,272,t.job_name);
    text(c,d,275,9,level,0xf3c773);right(c,d,370,9,exp,0xf3c773);
    meter(c,324,25,44,unit.exp,100,0xf3aa32);
    for(int i=0;i<8;++i){
        auto stat=viewer_fitting_room::page_stats[i];int y=35+12*i;
        text(c,d,159,y,viewer_shop::stat_label[stat]);
        int native=t.digits.read(upper,i),value=native>=0?native:t.value(stat);
        if(value>=0)right(c,d,227,y,std::to_string(value),0x61fbfb);
        int change=job_preview?t.job_change.of(stat):0;
        if(change)text(c,d,231,y,(change>0?"+":"")+std::to_string(change),change>0?0x28d3e3:0xeb8271,0x081828);
    }
    const auto& a=*d.assets;
    box(c,254,35,121,99,0x0c3469,0x557de7,0x3071db);
    auto sprite=[&](const viewer_shop::PageSprite& s,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,s,x,y);};
    sprite(viewer_shop::sprite_equipment_1,257,37);sprite(viewer_shop::sprite_equipment_2,289,37);
    for(int i=0;i<viewer_fitting_room::equipment_slots;++i){
        const auto& it=t.equipment[i];int sy=15+i*16,y=48+i*16;
        if(!it.ok){sprite(viewer_shop::sprite_empty_slot,256,y);continue;}
        int pal=icons.known(it.id)?icons.get(it.id):viewer_shop::nearest_palette(upper,a.icons,it.id,138,sy);
        if(pal>=0 && a.icons.ok())viewer_shop::Canvas{c.data(),width,height}.item_icon(256,y,a.icons,it.id,pal);
        else viewer_shop_cards::ink(upper,c,{138,sy+(i==0?3:0),16,i==0?13:16},256,y+(i==0?3:0),
                                   [](uint32_t v){return v!=0x3071db && v!=0x1859ba;});
        page_name(c,d,upper,{154,sy,100,14},274,y-1,374,it.name);
    }
    if(!job_preview)return; // The parent has its own ability, effect and footer layout.
    const viewer_shop::PageSprite* tags[]={&viewer_shop::sprite_tag_a,&viewer_shop::sprite_tag_a,
                                           &viewer_shop::sprite_tag_r,&viewer_shop::sprite_tag_p};
    std::array<int,4> compact_width{};
    for(int i=0;i<4;++i)if(t.ability_line[i][0]){
        for(int x=0;x<100;++x)for(int j=0;j<12;++j){
            auto p=px(upper,154+x,105+16*i+j);
            if(p==0xcbe3db || p==0x182038)compact_width[i]=std::max(compact_width[i],x+1);
        }
    }
    bool stacked=compact_width[0]+compact_width[2]>181 || compact_width[1]+compact_width[3]>181;
    box(c,155,137,220,(t.effect_lines || stacked)?70:56,0x00656d,0x53cecb,0x08b2b2);
    sprite(viewer_shop::sprite_abilities_1,159,139);sprite(viewer_shop::sprite_abilities_2,191,139);
    for(int i=0;i<4;++i){
        int line=i%2;
        int split=std::clamp(271,176+compact_width[line],std::max(176+compact_width[line],357-compact_width[line+2]));
        // When two native names together exceed a single row, use the original
        // page's four rows; each gets the full native text width and its own tag.
        int x=stacked?189:i<2?159:split,y=stacked?148+14*i:152+17*line;
        sprite(*tags[i],x,y);
        page_name(c,d,upper,{154,105+16*i,100,12},x+17,y-1,stacked?320:i>=2?374:split,t.ability_line[i].data());
    }
    // Equipped effects occupy the last lines below P on the native page.
    // Keep their full native wording and inline symbols. MVP moves beside the roster when needed.
    if(t.effect_lines)
        viewer_shop_cards::ink(upper,c,{137,169,117,22},stacked?8:162,stacked?109:184,[](uint32_t v){return v!=0x08b2b2;});
    viewer_shop_cards::ink(upper,c,{98,176,26,8},t.effect_lines?8:159,t.effect_lines?114:197,
                           [&](uint32_t v){return v!=px(upper,94,175);});
}
inline void vitals(Canvas& c,const DrawData& d,const viewer_fitting_room::Unit& u,int end=146){
    box(c,46,153,end-46,51,0x112738,0x32698a,0x144d7d);
    text(c,d,77,156,"HP",0x96cdf3);
    right(c,d,end-3,156,viewer_fitting_cards::health(u.hp,u.max_hp),0xffffef);
    meter(c,81,171,end-87,u.hp,u.max_hp,0x3ccad9);
    text(c,d,77,177,"MP",0xf39c8d);
    right(c,d,end-3,177,viewer_fitting_cards::health(u.mp,u.max_mp),0xffffef);
    meter(c,81,192,end-87,u.mp,u.max_mp,0xef8445);
}

inline bool list_ink(uint32_t v){
    return v==0xcfe7df || v==0x1c243c || v==0x65716d || v==0x0c101c || v==0xcfe700 || v==0x1c2400;
}
inline bool cursor_ink(uint32_t v){
    return v==0xdf4500 || v==0xff8600 || v==0xffcf55 || v==0xffffa6 ||
           v==0x002445 || v==0x00456d || v==0x00345d;
}
inline void list(Canvas& c,const DrawData& d,Layout& hits,const uint32_t* lower,
                 const viewer_jobs::UnitMenuState& page,bool input){
    box(c,4,8,143,103,0x123449,0x68c3ce,0x2486a6);
    viewer_clan::rounded(c,8,12,10,10,5,0x0c3445);
    viewer_clan::rounded(c,9,13,8,8,4,0x5edbd3);viewer_clan::rounded(c,10,14,6,6,3,0x2cefb6);
    text(c,d,22,9,"JOBS",0x9affdf,0x123449);
    int rows=std::clamp(page.length-page.first,0,5);
    for(int i=0;i<rows;++i){
        int y=28+15*i,sy=54+16*i;
        if(page.row==page.first+i){
            viewer_clan::rounded(c,9,y+1,127,14,4,0x0cc7b6);
            viewer_clan::rounded(c,10,y+2,125,12,3,0x2cefb6);
        }
        viewer_shop_cards::ink(lower,c,{71,sy+4,10,9},12,y+3,cursor_ink);
        int end=82;
        for(int x=82;x<174;++x)for(int j=0;j<15;++j)
            if(list_ink(px(lower,x,sy+j)))end=std::max(end,x+1);
        viewer_shop_cards::ink(lower,c,{82,sy,end-82,15},24,y,list_ink);
        int filled=0;
        for(int x=175;x<237;++x){
            auto p=px(lower,x,sy+6);filled+=p==0x2cb696 || p==0xfff7b6;
        }
        int bar_x=std::max(91,27+end-82);meter(c,bar_x,y+5,132-bar_x,filled,62,0x2cb696);
        if(input)hits.map({83,sy,127,15},9,y);
    }
    viewer_clan::band(c,139,32,3,63,0x003451);
    int thumb=std::max(4,63*rows/std::max(1,page.length));
    int travel=(63-thumb)*page.first/std::max(1,page.length-rows);
    viewer_clan::band(c,139,32+travel,3,thumb,0x00d7df);
    for(int i=0;i<3;++i){
        viewer_clan::band(c,140-i,28+i,2*i+1,1,0xffa62c);
        viewer_clan::band(c,138+i,97+i,5-2*i,1,0xffa62c);
    }
    if(input){hits.map({246,51,10,10},135,24);hits.map({246,122,10,10},135,94);}
}
// The owner is established from the unit and Jobs step. This checks only that the
// visible rows have landed before sampling their names, mastery bars and cursor.
inline bool list_landed(const uint32_t* lower){
    // The right rim is already present one frame before landing, when the job
    // labels and cursor are still ten pixels to the right. Check both edges;
    // this part of the left rim remains exposed under the native Help window.
    return px(lower,66,128)==0x0c1424 && px(lower,67,128)==0x55c7d7 &&
           px(lower,245,135)==0x2486a6 && px(lower,245,136)==0x14559e;
}
inline bool list_sliding(const uint32_t* lower){
    for(int x=65;x<256;x+=2)
        if(px(lower,x,38)==0x0c1424 && px(lower,x,39)==0x55c7d7 && px(lower,x,40)==0x2486a6)return true;
    return false;
}

enum class Overlay {none,help,confirm};
struct Dialog {Overlay kind=Overlay::none;bool ready=false;};
inline Dialog dialog(const viewer_shop::Ram& r){
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(manager%4 || !r.ok(manager,4))return {};
    Dialog found;
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x324) && r.u32(node+0x274)==node){
            auto mode=r.u32(node+0x270),phase=r.u32(node+0x288);
            int choices=r.u8(node+0x318),a=r.u16(node+0x320),b=r.u16(node+0x322);
            if(!choices && a==0xffff && b==0xffff && (mode==0x1066 || mode==0x1067) && node!=active)
                found={Overlay::help,mode==0x1066 && phase==2};
            if(choices==2 && a==16 && b==17 && (mode==0x66 || mode==0x70 || mode==0x76))
                found={Overlay::confirm,mode==0x76 && phase==7 && node==active && r.u16(node+0x31c)<2};
        }
        previous=node;node=r.u32(node+4);
    }
    return found;
}
inline bool dialog_ink(uint32_t p){
    return p==0xcfe7df || p==0x1c243c || p==0xff4d0c || p==0xffcf6d || p==0xfff7b6 || p==0xff8600 || p==0xdf4500 ||
           p==0xffcf55 || p==0xffffa6 || p==0x002445 || p==0x00456d || p==0x00345d;
}
// The native confirmation draws two lines of warning above its two answers.
// Reflow the visible words at their original size, including the game's text reveal.
inline void confirm_warning(Canvas& c,const uint32_t* lower,Rect src,int dx,int dy,int w,int answers){
    constexpr int line_h=16,word_gap=3;
    const auto letter=[](uint32_t p){return p==0xcfe7df || p==0x1c243c;};
    const int first=std::max(0,answers-2*line_h);
    int used=0,out_row=0,margin=-1;
    for(int y=first;y<answers;y+=line_h){
        const int h=std::min(line_h,answers-y);
        const auto occupied=[&](int x){
            for(int j=0;j<h;++j)if(letter(px(lower,src.x+x,src.y+y+j)))return true;
            return false;
        };
        int previous_end=-1;
        for(int x=0;x<src.w;){
            while(x<src.w && !occupied(x))++x;
            if(x==src.w)break;
            int begin=x,end=++x;
            while(x<src.w && x-end<word_gap){
                if(occupied(x))end=x+1;
                ++x;
            }
            if(margin<0)margin=begin;
            const int word=end-begin;
            int gap=used?(previous_end<0?word_gap:begin-previous_end):0;
            if(out_row==0 && used && used+gap+word>w*4/5){out_row=1;used=gap=0;}
            viewer_shop_cards::ink(lower,c,{src.x+begin,src.y+y,word,h},dx+margin+used+gap,dy+first+out_row*line_h,letter);
            used+=gap+word;previous_end=end;
        }
    }
}
inline void draw_dialog(Canvas& c,Layout& hits,const uint32_t* lower,Rect src,Dialog message){
    // Preserve the game's actual formatted description, selection, text reveal and
    // open/close motion. The same translation maps a pointer back into the real dialog.
    // Help sits over the job list. The "Proceed?" question sits bottom-right (owner choice B, Dec 8):
    // every stat and its +1/+5 change and HP/MP stay visible; it covers the ability list and Back.
    const bool confirm=message.kind==Overlay::confirm;
    // The settled question shares the inset of the details panel; the vitals card ends at x 146.
    constexpr int confirm_width=219;
    const int w=confirm?std::min(src.w,confirm_width):src.w;
    int dx=confirm?std::max(3,375-w):std::max(3,7+(250-src.w)/2);
    int dy=confirm?std::max(3,209-src.h):std::max(3,7+(54-src.h)/2);
    box(c,dx-2,dy-2,w+4,src.h+4,0x123449,0x75dfd7,0x247d86);
    constexpr int row_h=16;
    const int answers=std::max(0,src.h-2*row_h-2);
    if(src.w>w){
        confirm_warning(c,lower,src,dx,dy,w,answers);
        viewer_shop_cards::ink(lower,c,{src.x,src.y+answers,w,src.h-answers},dx,dy+answers,dialog_ink);
    }else viewer_shop_cards::ink(lower,c,src,dx,dy,dialog_ink);
    if(message.kind==Overlay::confirm && message.ready && src.h>=60){
        for(int i=0;i<2;++i)hits.map({src.x+4,src.y+answers+row_h*i,w-8,row_h},dx+4,dy+answers+row_h*i);
    }
}
inline void help_pill(Canvas& c,const DrawData& d,const uint32_t* lower,bool open){
    viewer_shop_cards::button_body(c,help_button.x,help_button.y,help_button.w);
    const char* label=open?"Close Help":"Help";
    const int group=16+viewer_shop_cards::advance(d,label);
    int x=help_button.x+(help_button.w-group)/2;
    viewer_shop_cards::ink(lower,c,{166,177,12,13},x,195,[](uint32_t v){
        return v==0 || v==0x6d6d5d || v==0xaeae96 || v==0xffffef;
    });
    viewer_clan::label(c,d,x+16,194,label,0xe7a634,0xcf8e3c,0x382818);
}
inline void back_pill(Canvas& c,const DrawData& d,Rect b=back_button){
    viewer_shop_cards::button_body(c,b.x,b.y,b.w);
    viewer_clan::rounded(c,b.x+5,b.y+2,12,12,5,0x241914);
    viewer_clan::rounded(c,b.x+6,b.y+3,10,10,4,0xffffef);
    viewer_clan::label(c,d,b.x+7,b.y,"B",0xffffef,0x998d68,0x201810);
    viewer_clan::label(c,d,b.x+20,b.y,"Back",0xe7a634,0xcf8e3c,0x382818);
}
struct State {
    Canvas canvas,list_pixels;
    Layout hits;
    viewer_jobs::RosterBackdrop backdrop;
    uint32_t record=0;
    int list_job=-1; // The equipped job owns the gold label in a cached list.
    viewer_jobs_portrait::Portrait face{};
    const viewer_jobs_portrait::Portrait* face_source=nullptr;
    int prior_choice=-1;
    bool visible=false,can_help=false,can_back=false,changing_job=false;
    void update_list_job(int job){
        if(job!=list_job){list_pixels.clear();list_job=job;}
    }
    void reset(){visible=can_help=can_back=changing_job=false;prior_choice=-1;record=0;hits.pieces.clear();list_pixels.clear();face={};face_source=nullptr;backdrop.reset();}
    uint32_t key_at(int x,int y)const{
        if(!visible)return 0;
        if(can_help && help_button.contains(x,y))return DEV_BUTTON_Y;
        if(can_back && back_button.contains(x,y))return DEV_BUTTON_B;
        return 0;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,const Tracker& t,
                const viewer_law::Assets& assets,const viewer_shop::IconMemory& icons,const uint8_t* ram){
        const bool was_visible=visible;
        hits.pieces.clear();visible=can_help=can_back=false;
        if(!ram || !lower || !upper || !t.active || !t.unit_menu || !t.unit.ok || !t.unit.roster ||
           !assets.font.ok() || !assets.page_art.ok()){reset();return;}
        if(record!=t.unit.record){reset();record=t.unit.record;}
        if(!wide || stride<256){wide=lower;stride=256;}
        const auto& page=t.menu_state;
        if(t.step!=viewer_fitting_room::Step::change_job){
            if(was_visible && t.step==viewer_fitting_room::Step::choose_unit && !t.set_abilities && list_sliding(lower)){
                visible=true;return; // The retiring Jobs widget is still travelling off the parent; no old targets.
            }
            list_pixels.clear();changing_job=false;prior_choice=-1;face={};face_source=nullptr;
            // Unit Menu's own task tab, before Change Jobs starts drawing over the roster.
            // The footer is a live controller resource, also checked in read_unit_menu.
            const viewer_shop::Ram r{ram};
            if(t.step==viewer_fitting_room::Step::choose_unit && !t.set_abilities && r.u32(0x021310a8)>=6){
                const auto footer=r.u32(0x02130fc8+5*4);
                if(footer%4==0 && r.ok(footer,0x80) && r.u32(footer)==0x020deb14 && r.u32(footer+0x7c)==0x23)
                    backdrop.capture(wide,stride);
            }
            return;
        }
        const auto modal=dialog(viewer_shop::Ram{ram});
        const bool focused=page.page==UnitMenuPage::jobs;
        const bool landed=list_landed(lower);
        update_list_job(t.unit.job);
        if(page.page==UnitMenuPage::job_confirmation)prior_choice=page.choice;
        if((focused && landed) || (changing_job && list_sliding(lower))){changing_job=false;prior_choice=-1;}
        if(prior_choice==0 && modal.kind==Overlay::none && !focused && !landed)changing_job=true;
        // Let the original stage show the full character animation after Yes.
        if(changing_job)return;
        const auto* current=assets.jobs_portraits.match(lower);
        if(current && current!=face_source){face=*current;face_source=current;}
        if(face.pixels.empty())return; // Older Setup cache or unknown face: retain the original working layout.
        visible=true;backdrop.draw(canvas,wide,stride);
        const DrawData d{&assets};
        details(canvas,d,t,upper,icons);vitals(canvas,d,t.unit);
        viewer_shop::Canvas painter{canvas.data(),width,height};
        viewer_jobs_portrait::Catalog::draw(face,painter,0,height);
        if(modal.kind!=Overlay::confirm){
            if(focused && landed){
                list(canvas,d,hits,lower,page,modal.kind==Overlay::none);
                if(modal.kind==Overlay::none){
                    list_pixels.resize(147*106);
                    for(int y=0;y<106;++y)std::copy_n(canvas.data()+(7+y)*width+3,147,list_pixels.data()+147*y);
                }
            }
            if(!list_pixels.empty() && (!landed || !focused)){
                for(int y=0;y<106;++y)std::copy_n(list_pixels.data()+147*y,147,canvas.data()+(7+y)*width+3);
            }
            if(focused && landed){
                help_pill(canvas,d,lower,modal.kind==Overlay::help);
                can_help=modal.kind==Overlay::none || modal.ready;
            }
        }
        // The "Proceed?" box covers the Back pill, so it is neither drawn nor tappable then (B on the pad still works).
        if(focused && landed && modal.kind!=Overlay::confirm){
            back_pill(canvas,d);
            can_back=modal.kind==Overlay::none || modal.ready;
        }
        if(modal.kind!=Overlay::none){
            auto area=viewer_item_cards::message_box(lower);
            if(area.w)draw_dialog(canvas,hits,lower,area,modal);
        }
    }
};
}
