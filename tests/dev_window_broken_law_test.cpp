// The Judge card after a broken law (dev_window_broken_law.hpp): authored pages only.
#include "dev_window_broken_law.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(c) do{if(!(c)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#c);std::exit(1);}}while(0)
using namespace viewer_broken;
using Screen=std::vector<uint32_t>;

static Screen page(int dy=0){ // the page after a broken law, `dy` rows off
    Screen s(256*192,page_colour);const Painter p{s.data(),256,192};
    p.box(0,dy,256,16,bar_colour);p.box(0,16+dy,256,2,bar_edge_colour);
    for(int i=0;i<cell_count;++i){
        const int l=first_cell_x+ds_cell_pitch*i;
        draw_cell(p,l,33+dy);p.box(l-6,30+dy,4,50,stone_colour);p.box(l-2,30+dy,2,50,dark_colour);p.box(l+32,30+dy,2,50,dark_colour);
    }
    p.box(0,18+dy,26,14,tab_colour); // the round tab over the first arch, down to row 31
    return s;
}
static Screen law(){Screen s(256*192,0xdbc371);const Painter p{s.data(),256,192};p.box(0,0,256,16,viewer_law::bar_colour);p.box(0,16,256,2,viewer_law::bar_edge_colour);return s;}
static void figure(Screen& s,int i,uint32_t colour){ // a body with a spot in a colour of the compartment, and bars down to row 75
    const Painter p{s.data(),256,192};const int l=first_cell_x+ds_cell_pitch*i;
    const uint32_t spot=s[60*256+l+12];p.box(l+8,50,14,22,colour);p.put(l+12,60,spot);
    for(const int x:{1,11,20,30})p.box(l+x,32,1,44,0x9af3db);
}
static void box(Screen& s){Painter{s.data(),256,192}.box(8,68,240,30,0x79bab2);} // Weak / Immune over the page
static uint32_t at(const Page& p,int i,int x,int y){return p.cells[static_cast<size_t>(i)].pixels[static_cast<size_t>(y-ds_cell_y)*cell_width+x];}

static void popup(const Screen& bare,const Screen& one,const Screen& two,const Screen& six){
    // Frames the card is open for `n` frames of a page.
    const auto run=[](Popup& u,Page& p,const Screen& s,int n,bool busy=false,bool message=false,bool pressed=false){
        int open=0;for(int i=0;i<n;++i){p.update(s.data());if(pressed && i==0)u.player_input=true;open+=u.step(p,busy,message);}return open;};
    const auto begin=[&](Popup& u,Page& p){run(u,p,law(),5);CHECK(run(u,p,bare,30)==0);};
    {   // At the violation: the words, the message box, then the card with the figure at rest; once.
        Popup u;static Page p;begin(u,p);
        CHECK(run(u,p,one,200)==0 && run(u,p,one,120,false,true)==0);
        CHECK(u.step(p,false,false));
        CHECK(run(u,p,one,300)==Popup::stay_at_violation-1);
        // Knocked out later: from the first sight of the figure.
        p.update(two.data());CHECK(u.step(p,false,false));
        CHECK(run(u,p,two,300)==Popup::stay_pictures-1 && run(u,p,two,300)==0);
        CHECK(run(u,p,one,50)==0 && run(u,p,one,50)==0);        // the DS takes one away: nothing to announce
        run(u,p,law(),5);CHECK(run(u,p,bare,200)==0);           // the next battle
    }
    const auto later=[&](Popup& u,Page& p){begin(u,p);run(u,p,bare,5,false,true);CHECK(run(u,p,bare,5)==0);};
    {   // The word swings away (5321) with a piece up for six frames, the box follows 45 frames later; A closes it, still held.
        Popup u;static Page p;begin(u,p);
        CHECK(run(u,p,one,166)==0 && run(u,p,one,6,true)==0 && run(u,p,one,45)==0);
        CHECK(run(u,p,one,121,false,true)==0 && run(u,p,one,9,false,true,true)==0);
        CHECK(u.step(p,false,false) && run(u,p,one,300)==Popup::stay_at_violation-1);
    }
    {   // The law page was never read before the law breaks: still not over the words. In a loaded save the next one is shown.
        Popup u;static Page p;CHECK(run(u,p,bare,43)==0 && run(u,p,one,200)==0 && run(u,p,one,120,false,true)==0);
        CHECK(run(u,p,one,300)==Popup::stay_at_violation);
        Popup v;static Page q;CHECK(run(v,q,bare,50)==0 && run(v,q,bare,40,true)==0 && run(v,q,one,300)==Popup::stay_pictures);
    }
    {   // Nobody behind bars at the violation: no card. Several at once or close together: one opening.
        Popup u;static Page p;later(u,p);
        CHECK(run(u,p,six,300)==Popup::stay_pictures && run(u,p,six,300)==0);
        Popup v;static Page q;later(v,q);
        CHECK(run(v,q,one,80)==80 && run(v,q,two,300)==Popup::stay_with_new_one-1 && run(v,q,two,300)==0);
    }
    {   // Something to read comes up, or the player presses a button: it leaves and does not come back.
        Popup u;static Page p;later(u,p);
        CHECK(run(u,p,one,40)==40 && run(u,p,one,1,true)==0 && run(u,p,one,300)==0);
        CHECK(run(u,p,two,40)==40 && run(u,p,two,1,false,true)==0 && run(u,p,two,300)==0);
        Popup v;static Page q;later(v,q);
        CHECK(run(v,q,one,40)==40 && run(v,q,one,1,false,false,true)==0 && run(v,q,one,300)==0);
    }
    {   // A click or touch does the same, once. A click from before does not count.
        Popup u;static Page p;later(u,p);u.player_input=true;run(u,p,bare,1);
        CHECK(run(u,p,one,40)==40);u.player_input=true;CHECK(run(u,p,one,300)==0 && !u.player_input);
    }
    {   // A figure is hidden for a moment, or leaves for good: nobody new. Only one that goes in after that is.
        Popup u;static Page p;later(u,p);run(u,p,two,300);
        CHECK(run(u,p,one,20)==0 && run(u,p,two,300)==0);
        CHECK(run(u,p,bare,59)==0 && run(u,p,two,300)==0);
        CHECK(run(u,p,one,200)==0 && run(u,p,two,300)==Popup::stay_pictures);
    }
    {   // Something is up already: it waits a moment, not longer.
        Popup u;static Page p;later(u,p);
        CHECK(run(u,p,one,30,true)==0 && run(u,p,one,300)==Popup::stay_at_violation);
        CHECK(run(u,p,two,200,true)==0 && run(u,p,two,300)==0);
        Popup v;static Page q;begin(v,q);                               // a turn begins right after the violation
        CHECK(run(v,q,one,100)==0 && run(v,q,one,20,true)==0 && run(v,q,one,300)==0);
        Popup w;static Page r;run(w,r,law(),5);CHECK(run(w,r,bare,10,true)==0); // the attack's card still leaves as the law breaks
        CHECK(run(w,r,one,200)==0 && run(w,r,one,120,false,true)==0 && run(w,r,one,300)==Popup::stay_at_violation);
    }
    {   // A save loaded in between: whoever is behind bars there is not new, the next one is.
        Popup u;static Page p;
        CHECK(run(u,p,one,300)==0);
        CHECK(run(u,p,two,1)==1);
    }
    // The message box; a menu's or the water's colour is not enough, nor a short run of its own.
    Screen lower(256*192,0x75beef);CHECK(!has_message_box(lower.data()) && !has_message_box(nullptr));
    const Painter p{lower.data(),256,192};
    p.box(60,60,30,60,0x247d86);CHECK(!has_message_box(lower.data()));
    p.box(20,67,200,7,0x247d86);CHECK(!has_message_box(lower.data()));
    p.box(20,67,200,50,0x247d86);CHECK(has_message_box(lower.data()));
    // The game's menus and cards count, the scene's own moved parts do not.
    viewer_hud::UiLayout ui;CHECK(!has_game_pieces(ui));
    ui.n=1;ui.g[0].scene=true;CHECK(!has_game_pieces(ui));
    ui.n=2;ui.g[1]={235,0,254,18,43,false};CHECK(has_game_pieces(ui)); // Back
    ui.g[1]={0,92,100,189,-43,false};CHECK(has_game_pieces(ui));       // the attacker's card
}

int main(){
    // Only the page at rest and in full light counts.
    const Screen bare=page();
    CHECK(is_settled(bare.data()) && !is_settled(nullptr) && !is_law_page(bare.data()));
    for(const int dy:{-1,1,2,-3})CHECK(!is_settled(page(dy).data()));
    Screen dim=bare;for(uint32_t& v:dim)v=(v>>1)&0x7f7f7fu;CHECK(!is_settled(dim.data()));
    CHECK(is_law_page(law().data()) && !is_settled(law().data()));

    static Page p;
    CHECK(!p.update(law().data()) && !p.broken);           // the law still stands
    CHECK(!p.update(page(2).data()) && !p.broken);         // on its way in
    CHECK(p.update(bare.data()) && p.broken && p.count()==0 && !p.update(bare.data()));
    // Figures: every pixel that is not the empty compartment's, in the game's order.
    Screen one=bare;figure(one,0,0xcb6900);
    CHECK(p.update(one.data()) && p.count()==1 && at(p,0,9,55)==0xcb6900 && at(p,0,1,40)==0x9af3db && at(p,0,12,60)==card_clear && at(p,0,3,40)==card_clear);
    Screen two=one;figure(two,1,0x5992d3);
    CHECK(p.update(two.data()) && p.count()==2 && at(p,1,9,55)==0x5992d3 && !p.cells[2].filled);
    CHECK(!p.update(dim.data()) && p.count()==2);           // dimmed: what was read stays
    // A new one drops in from above, over the bar's words and the arch, before it stands: whole on its way.
    Screen drop=two;Painter{drop.data(),256,192}.box(first_cell_x+ds_cell_pitch*2+8,0,14,26,0x51cb20);
    CHECK(p.update(drop.data()) && p.count()==3 && at(p,2,9,5)==0x51cb20 && at(p,2,9,25)==0x51cb20 && at(p,2,9,27)==card_clear);
    CHECK(p.update(two.data()) && p.count()==2);
    // A save loaded in the middle of it: one behind bars, the next dropping. Both are read at once, and nothing of the page.
    Screen mid=one;Painter{mid.data(),256,192}.box(first_cell_x+ds_cell_pitch*1+8,4,14,22,0x51cb20);
    static Page loaded;
    CHECK(loaded.update(mid.data()) && loaded.count()==2 && at(loaded,0,9,55)==0xcb6900 && at(loaded,1,9,5)==0x51cb20 && at(loaded,1,3,5)==card_clear);
    CHECK(loaded.update(one.data()) && loaded.count()==1 && loaded.update(two.data()) && loaded.count()==2 && at(loaded,1,9,5)==card_clear);
    // Other words in the bar are the page's own after a moment, not a figure.
    Screen words=two;Painter{words.data(),256,192}.box(60,3,20,9,0xaaba9a);
    for(int i=0;i<40;++i)p.update(words.data());
    CHECK(p.count()==2 && at(p,1,12,5)==card_clear);
    for(int i=0;i<40;++i)p.update(two.data());
    CHECK(p.count()==2);
    // The Weak / Immune box over the lower rows: they stay as they were, and nothing of the box is read.
    Screen covered=two;box(covered);
    CHECK(!p.update(covered.data()) && at(p,0,9,70)==0xcb6900 && at(p,0,1,74)==0x9af3db && !p.cells[3].filled);
    Screen moved=one;figure(moved,0,0xd31010);box(moved);   // a new pose and one member back, still under the box
    CHECK(p.update(moved.data()) && p.count()==1 && at(p,0,9,55)==0xd31010 && at(p,0,1,74)==0x9af3db && !p.cells[1].filled);
    Screen up=bare;figure(up,0,0xd31010);
    CHECK(p.update(up.data()) && at(p,0,9,70)==0xd31010);   // whole again once the box has gone
    CHECK(p.update(bare.data()) && p.broken && p.count()==0);
    // Six members, also without ever having seen an empty compartment.
    Screen six=bare;for(int i=0;i<cell_count;++i)figure(six,i,0xeb8a00u+static_cast<uint32_t>(i));
    CHECK(p.update(six.data()) && p.count()==6 && at(p,5,9,55)==0xeb8a05);
    static Page fresh;CHECK(fresh.update(six.data()) && fresh.count()==6 && at(fresh,5,9,55)==0xeb8a05 && at(fresh,5,3,40)==card_clear);
    // The next battle's law page: nothing left over.
    CHECK(p.update(law().data()) && !p.broken && p.count()==0);

    // The card that no longer fits leaves before the other one comes, one step at a time.
    Cards c;unsigned slide=0;
    for(int i=0;i<12;++i)c.step(slide,true,10);
    CHECK(slide==10 && !c.shown);
    c.page.update(one.data());
    unsigned last=slide;bool was=c.shown;int away=0;
    for(int i=0;i<25;++i){
        c.step(slide,true,10);
        CHECK(slide+1>=last && slide<=last+1);
        if(c.shown!=was){CHECK(last==0);++away;}
        last=slide;was=c.shown;
    }
    CHECK(slide==10 && c.shown && away==1);
    for(int i=0;i<10;++i)c.step(slide,false,10);
    CHECK(slide==0);
    c.page.update(law().data());c.step(slide,false,10);CHECK(!c.shown);

    popup(bare,one,two,six);

    // The card: the law card's corners and frame, six compartments, the figures whole in theirs.
    static Page q;q.update(six.data());
    for(const int w:{222,240,256}){
        Screen out(static_cast<size_t>(w)*card_height,1);
        render(q,"",Font{},out.data(),w,card_height);
        const auto px=[&](int x,int y){return out[static_cast<size_t>(y)*w+x];};
        CHECK(px(0,0)==card_clear && px(w-1,0)==card_clear && px(0,card_height-1)==card_clear && px(w-1,card_height-1)==card_clear);
        CHECK(px(100,0)==dark_colour && px(0,40)==dark_colour && px(w-1,40)==dark_colour && px(100,card_height-1)==dark_colour && px(100,8)==bar_colour && px(100,16)==bar_edge_colour);
        int seen=0,first=w,end=0;
        for(int i=0;i<cell_count;++i){
            int n=0;for(int y=0;y<card_height;++y)for(int x=0;x<w;++x)if(px(x,y)==0xeb8a00u+static_cast<uint32_t>(i)){++n;first=std::min(first,x);end=std::max(end,x);}
            seen+=n==12*22-1; // two bars stand before it
        }
        CHECK(seen==cell_count && first>=8 && end<=w-8);
        int bars=0;for(int x=0;x<w;++x){bars+=px(x,40)==0x9af3db;if(px(x,40)==0x9af3db)CHECK(px(x,31)==0x9af3db && px(x,74)==0x9af3db);}
        CHECK(bars==cell_count*4);
    }
    std::printf("dev_window_broken_law: page, compartments, box, change of cards, drawing PASS\n");
}
