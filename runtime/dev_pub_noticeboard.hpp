// Included inside viewer_pub_cards, after the shared pixel and list helpers.
struct BoardData {
    const uint32_t* upper=nullptr;
    const viewer_law::Font* font=nullptr;
    const viewer_clan::QuestCatalog* catalog=nullptr;
    dev_quest_numbers::ListInView list{}; // the quests in view
    std::string clan_name{};                // for the texts that name the clan
};

// Input uses the game's font codes (1 = space, 0 = paragraph break). Build
// whole lines first, adding an ellipsis only if actual readable words remain.
inline std::vector<std::string> excerpt_lines(const viewer_law::Font& font,const std::string& text,
                                              int pixels,int max_lines,bool complete=true){
    std::vector<std::string> lines;
    if(pixels<=0 || max_lines<=0 || !font.ok())return lines;
    const auto measured=[&](const std::string& s){return viewer_clan::quest_run_width(font,s,0,s.size());};
    size_t pos=0;
    bool truncated=false;
    while(pos<text.size()){
        bool paragraph=false;
        while(pos<text.size() && static_cast<unsigned char>(text[pos])<=1){
            paragraph|=text[pos]==0;++pos;
        }
        if(pos==text.size())break;
        const size_t start=pos;
        while(pos<text.size() && static_cast<unsigned char>(text[pos])>1)++pos;
        const std::string word=text.substr(start,pos-start);
        if(measured(word)>pixels){truncated=true;break;}
        if(!lines.empty() && !paragraph){
            const std::string extended=lines.back()+char(1)+word;
            if(measured(extended)<=pixels){lines.back()=extended;continue;}
        }
        if(static_cast<int>(lines.size())==max_lines){truncated=true;break;}
        lines.push_back(word);
    }
    // With an old catalogue or unresolved substitution, a prefix can still
    // prove overflow. If it fits, the true ending is unknown: show metadata.
    if(!truncated && !complete)return {};
    if(truncated){
        const int dot=font.index('.');
        if(dot>=0 && dot<191){
            const std::string dots(3,static_cast<char>(dot+1));
            if(measured(dots)<=pixels){
                if(lines.empty())lines.emplace_back();
                auto& last=lines.back();
                const auto drop_full_stop = [&] {
                    last.resize(viewer_clan::before_full_stop(last, 0, last.size(), dots[0]));
                };
                drop_full_stop();
                while(!last.empty() && measured(last)+measured(dots)>pixels){
                    const size_t space=last.rfind(char(1));
                    if(space==std::string::npos)last.clear();else last.resize(space);
                    drop_full_stop();
                }
                last+=dots;
            }
        }
    }
    return lines;
}

inline bool clan_ledger(const uint32_t* top){
    if(!top)return false;
    const auto at=[&](int x,int y){return top[y*256+x]&0xffffff;};
    // The clan sheet's green ledger and gold money field must both be present.
    if(at(24,120)!=0xc3d392 || at(99,137)!=0xc3d392 || at(105,156)!=0x71ba82 ||
       at(182,156)!=0xd3c379)return false;
    int label=0,gil=0;
    for(int y=122;y<137;++y)for(int x=22;x<99;++x)label+=at(x,y)==0x206949;
    for(int y=157;y<166;++y)for(int x=235;x<249;++x)gil+=at(x,y)==0x188259;
    return label>=20 && gil>=12;
}
// Store only the original two ink strips. A notice may replace the upper clan
// sheet. The last roster snapshot is usable only until that accept question ends.
struct Ledger {
    static constexpr int quests_w=122,gil_w=87; // eight digits and the longest unit, the Spanish "guiles": columns 168 to 254
    std::array<uint32_t,quests_w*16> quests{};
    std::array<uint32_t,gil_w*16> gil{};
    bool valid=false;
    void read(const uint32_t* top){
        valid=clan_ledger(top);
        if(!valid)return;
        for(int y=0;y<16;++y){
            std::copy_n(top+(121+y)*256+22,quests_w,quests.data()+y*quests_w);
            std::copy_n(top+(154+y)*256+168,gil_w,gil.data()+y*gil_w);
        }
    }
};
constexpr int question_steps=6; // the DS question box opens and closes in six pictures
// `open` of question_steps: like the question box it grows from its middle and has its words when it is whole.
inline void draw_ledger(const Ledger& value,Canvas& c,bool on_notice,int dy0=0,int open=question_steps){
    if(!value.valid || open<=0)return;
    // The right margin of the notice is clear between its native text (ends at
    // x235) and scroll rail (starts at x364). Keep Yes/No and the footer free.
    // Under the list the strip stands between the Sort button (up to column 125 in French) and Back (from 352).
    const int full_w=on_notice?126:212,full_h=on_notice?39:18,w=full_w*open/question_steps,h=full_h*open/question_steps;
    const int x=(on_notice?237:133)+(full_w-w)/2,y=(on_notice?87:196)+dy0+(full_h-h)/2;
    rounded(c,x,y,w,h,4,0x321e19);rounded(c,x+1,y+1,w-2,h-2,3,0x976140);
    rounded(c,x+2,y+2,w-4,h-4,2,0x683727);
    if(open<question_steps)return;
    const auto paint=[&](const uint32_t* src,int size,int first,int last,int dx,int dy,bool money){ // columns first to last of src
        for(int j=0;j<16;++j)for(int i=first;i<last;++i){
            const auto v=src[j*size+i]&0xffffff;
            const bool main=money?(v==0x491810 || v==0x188259):(v==0x206949 || v==0x002849);
            if(main || (!money && v==0x209279))
                picture_limits::set_page_pixel(c,dx+i,dy+j,main?0xffe6a5:0xcba368);
        }
    };
    constexpr int words=88; // the label ends at column 81 at most, 15/15 begins at 93
    paint(value.quests.data(),value.quests_w,0,words,x+2,y+1,false);
    paint(value.quests.data(),value.quests_w,words,value.quests_w,on_notice?x+2:x-4,y+1,false);
    if(on_notice)band(c,x+4,y+19,w-8,1,0xb3774f);else band(c,x+120,y+3,1,12,0xb3774f);
    paint(value.gil.data(),value.gil_w,0,value.gil_w,on_notice?x+36:x+122,on_notice?y+20:y+1,true);
}

// The tab bar is a little see-through: its reds change with the room behind it, and are no part of the words and arrows.
inline bool bar_tone(uint32_t v){
    const uint32_t r=v>>16&255,g=v>>8&255,b=v&255;
    return v==outside || (r>=0x60 && r<0x9c && g>=0x24 && g<0x54 && b>=0x18 && b<0x3c);
}
// Words and arrows of the tab bar at their settled places on the board. On the DS the bar comes down over the screen's upper
// edge, the words 10 rows and the arrows 7 rows below its own. Words and arrows come in the same picture, the first one with
// whole words. Up to three rows are missing at the top of the arrows there, on the DS as well: an arrow that was read whole
// before stays whole, so only the very first one of a session is cut, for that one picture. A piece stays as it was read
// until the next time.
struct Tabs {
    struct Piece {Rect r;int x,ink;}; // its place on the DS, the card's column, its first row with ink
    static constexpr int first_word=10;
    static constexpr std::array<Piece,5> pieces{{{{2,7,19,15},18,7},{{24,7,46,15},43,10},{{86,7,44,15},93,10},
                                                 {{150,7,50,15},151,10},{{235,7,19,15},205,7}}};
    Canvas layer;std::array<bool,5> known{},whole{}; // whole: read with all its rows, also on an earlier visit (arrows only)
    void clear_all(){known={};}
    void read(const Src& s,Off o){
        if(!o.on || o.dx || o.dy<-first_word)return;
        if(layer.empty())layer.assign(static_cast<size_t>(width)*height,clear);
        for(size_t i=0;i<pieces.size();++i){
            const auto& p=pieces[i];
            known[i]=true;
            const bool all=p.ink+o.dy>=0;
            if(!all && whole[i])continue;
            if(p.ink<first_word)whole[i]=all;
            band(layer,p.x,36,p.r.w,p.r.h,clear);
            ink(s,layer,{p.r.x,p.r.y+o.dy,p.r.w,p.r.h},p.x,36,[](uint32_t v){return !bar_tone(v);});
        }
    }
    void draw(Canvas& c,int dy) const{
        for(size_t i=0;i<pieces.size();++i)if(known[i])
            for(int y=36;y<36+pieces[i].r.h;++y)for(int x=pieces[i].x;x<pieces[i].x+pieces[i].r.w;++x){
                const auto v=layer[static_cast<size_t>(y)*width+x];
                if(v!=clear && y+dy>=0 && y+dy<height)c[static_cast<size_t>(y+dy)*width+x]=v;
            }
    }
};

// The words on the parchment, drawn at its settled place: the board pastes them where the panel stands, so they come and go
// with it. `row` is the selected row, `sy` its place on the DS and `dy` the panel's way to go, in DS pixels.
struct Note {
    Canvas layer;int row=-1;
};
inline void draw_note(const Src& s,Canvas& c,int row,int sy,int dy,const BoardData& data){
    c.assign(static_cast<size_t>(width)*height,clear);
    const uint64_t key=viewer_clan::quest_title_key(s.p,sy,12,149);
    const auto* entry=key && data.catalog?data.catalog->lookup(false,key,data.list.at(row)):nullptr;
    const auto paper_ink=[&](Rect src,int x,int y,bool heading){
        for(int j=0;j<src.h;++j)for(int i=0;i<src.w;++i){
            const auto v=s.at(src.x+i,src.y+j);
            if(heading?v==heading_ink:(v==0xdfd7cf || v==0xffffe7 || v==0x6d6965))
                picture_limits::set_page_pixel(c,x+i,y+j,heading?0x75462c:0x512e27);
        }
    };
    band(c,237,157,127,1,0xc49d66);
    for(const auto& col:std::array<std::pair<Rect,int>,3>{{
        {{149,30+dy,28,10},238},{{206,30+dy,32,10},273},{{177,30+dy,29,10},323}}})
        paper_ink(col.first,col.second,158,true);
    paper_ink({151,sy,25,16},238,165,false);paper_ink({210,sy,28,16},278,165,false);
    paper_ink({178,sy,27,16},323,165,false);
    if(!entry || !data.font || !data.font->ok()){
        // Preserve even an ambiguous or uncatalogued title in its entirety.
        // Its native line can exceed the parchment by a handful of pixels.
        int left=12,right=149;
        auto empty=[&](int x){
            for(int j=0;j<16;++j){const auto v=s.at(x,sy+j);
                if(v==0xdfd7cf || v==0xffffe7 || v==0x6d6965)return false;}
            return true;
        };
        while(left<right && empty(left))++left;
        while(right>left && empty(right-1))--right;
        const int room=viewer_clan::centre_room(left,126); // the same break as before the centre fix
        int split=std::min(left+room,right);
        if(split<right){while(split>left && !empty(split))--split;if(split==left)split=std::min(left+room,right);}
        paper_ink({left,sy,split-left,16},238,47,false);
        if(split<right)paper_ink({split,sy,right-split,16},238,61,false);
        return;
    }
    const auto& font=*data.font;
    auto lines=excerpt_lines(font,entry->title,125,2);
    int y=41;
    for(const auto& line:lines){viewer_clan::quest_run(c,font,239,y,line,0,line.size(),365,0x512e27);y+=13;}
    band(c,239,y+3,124,1,0xc5a36c);y+=6;
    // Only record zero is present here. Paragraph breaks in that record appear
    // on the same scrollable original notice, including its signature.
    const dev_clan_name::Text article = dev_clan_name::put_into(entry->body, data.clan_name);
    const bool is_complete = article.is_whole && entry->end == viewer_clan::QuestCatalog::End::complete;
    for (const auto& line : excerpt_lines(font, article.words, 125, (156 - y - 16) / 13 + 1, is_complete)) {
        viewer_clan::quest_run(c,font,239,y,line,0,line.size(),365,0x512e27);y+=13;
    }
}

// ---- The rows of the list ----
// A column of the DS's list and the first one of it on our card. The places are the same in all three languages.
struct ListColumn {
    int ds_x, columns, x;
};
constexpr std::array<ListColumn, 4> list_headings{{{10, 45, 18}, {149, 28, 133}, {177, 29, 158}, {206, 32, 183}}};
constexpr ListColumn quest_titles{12, 137, 20};
constexpr std::array<ListColumn, 3> quest_numbers{{{153, 22, 138}, {178, 27, 162}, {210, 28, 187}}}; // rank, days, fee
constexpr int list_down = 21; // from a row of the DS's list to ours
constexpr Rect ds_quest_bar{240, 44, viewer_scroll_bar::arrow_columns, 112};
constexpr int quest_bar_x = 214;
static_assert(viewer_scroll_bar::canvas_width == width);

// `pan` is the way that the list still has to go on the DS. Ours goes `dx` and `dy` at the same time.
inline void draw_quest_row(const Src& s, Canvas& canvas, int ds_y, bool is_selected, Off pan, int dx, int dy) {
    constexpr int footer_y = 172; // what is below lies behind the DS's footers, and below our picture
    const int y = ds_y + list_down + dy;
    if (is_selected) {
        rounded(canvas, 16 + dx, y + 1, 198, 14, 3, pill_rim);
        rounded(canvas, 17 + dx, y + 2, 196, 12, 3, pill);
    }
    const int rows = std::min(row_step, footer_y - ds_y - pan.dy);
    if (rows <= 0) {
        return;
    }
    const auto copy = [&](ListColumn column) {
        ink(s, canvas, {column.ds_x + pan.dx, ds_y + pan.dy, column.columns, rows}, column.x + dx, y, letter);
    };
    copy(quest_titles);
    for (const ListColumn& number : quest_numbers) {
        copy(number);
    }
    constexpr Rect tick = viewer_quest_signs::tick;
    const Rect ds_tick{tick.x + pan.dx, ds_y + tick.y + pan.dy, tick.w, tick.h};
    const int title_by = quest_titles.x - quest_titles.ds_x;
    ink(s, canvas, ds_tick, tick.x + title_by + dx, y + tick.y, viewer_quest_signs::is_tick);
}

// The game draws a bar only when the list has more quests than the page can show. Without `hits` it takes no touch.
inline void draw_quest_bar(const Src& s, Canvas& canvas, Layout* hits, Off pan, int dx, int dy) {
    const auto pixel_at = [&](int x, int y) { return s.at(x + pan.dx, y + pan.dy); };
    if (!viewer_scroll_bar::has_bar(pixel_at, ds_quest_bar)) {
        return;
    }
    const int x = quest_bar_x + dx, y = ds_quest_bar.y + list_down + dy;
    viewer_scroll_bar::draw(pixel_at, ds_quest_bar, canvas, x, y, ds_quest_bar.h, viewer_scroll_bar::brown);
    if (hits) {
        hits->map(ds_quest_bar, x, y);
    }
}

// `takes_touch`: the page is at rest.
inline void draw_quest_list(const Src& s, Canvas& canvas, Layout& hits, int selected, Off pan, bool takes_touch) {
    constexpr int ds_heading_y = 30, our_heading_y = 52, heading_rows = 10; // room for the accents too
    const int dx = pan.cx(), dy = pan.rise();
    for (const ListColumn& word : list_headings) {
        const Rect place{word.ds_x + pan.dx, ds_heading_y + pan.dy, word.columns, heading_rows};
        ink(s, canvas, place, word.x + dx, our_heading_y + dy, [](uint32_t pixel) { return pixel == heading_ink; });
    }
    for (int row = 0; row < list_rows; ++row) {
        const int ds_y = row_top + row * row_step;
        draw_quest_row(s, canvas, ds_y, row == selected, pan, dx, dy);
        if (takes_touch) {
            constexpr int pill_columns = 198, ds_pill_x = 5;
            hits.map({ds_pill_x, ds_y, pill_columns, row_step}, 16, ds_y + list_down);
        }
    }
    draw_quest_bar(s, canvas, takes_touch ? &hits : nullptr, pan, dx, dy);
}

inline void draw_board(const Src& s,Canvas& c,Layout& hits,int row,Off tabs,Off pan,const BoardData& data,Note& note,Tabs& words,const Ledger& ledger){
    c.assign(static_cast<size_t>(width)*height,clear);hits.pieces.clear();
    const int dx=pan.cx(),dy=pan.rise();
    const bool rest=tabs.rest() && pan.rest();
    if(pan.on){
        rounded(c,5+dx,23+dy,374,170,5,0x2d1d1a);
        rounded(c,6+dx,24+dy,372,168,4,0x845033);
        rounded(c,7+dx,25+dy,370,166,4,0xc08b55);
        rounded(c,8+dx,26+dy,368,164,3,0x71442f);
        rounded(c,10+dx,28+dy,364,160,2,0x9c603e);
        rounded(c,12+dx,31+dy,217,154,3,0x49221d);
        rounded(c,13+dx,32+dy,215,152,2,0xc0875a);
        rounded(c,14+dx,33+dy,213,150,2,panel_ink);
        rounded(c,16+dx,35+dy,209,16,2,0x682c25);
        band(c,16+dx,50+dy,209,14,0x53251f);
        band(c,16+dx,63+dy,209,1,0xc5824d);
        rounded(c,234+dx,31+dy,137,151,3,0x572f23);
        rounded(c,233+dx,30+dy,137,151,3,0xb9864e);
        rounded(c,234+dx,31+dy,135,149,2,0xebd29a);
        band(c,237+dx,34+dy,128,1,0xf5e1b2);
        for(int i=0;i<6;++i)band(c,363+i+dx,178-i+dy,6-i,1,0xb7905c);
        draw_quest_list(s,c,hits,row,pan,rest);
    }
    if(pan.on && row>=0 && row<list_rows){
        // The selected row is read as soon as it is whole on the lower screen. Before that the note read last still holds.
        const int sy=row_top+row*row_step+pan.dy;
        if(!pan.dx && sy>=0 && sy+row_step<=192){draw_note(s,note.layer,row,sy,pan.dy,data);note.row=row;}
        if(note.row==row)for(int y=std::max(30,-dy);y<182 && y+dy<height;++y)for(int x=std::max(233,-dx);x<370 && x+dx<width;++x)
            if(const auto v=note.layer[static_cast<size_t>(y)*width+x];v!=clear)
                picture_limits::set_page_pixel(c,x+dx,y+dy,v);
    }
    // On the DS the tabs have a bar of their own, coming down from the top; here they stand in the panel and travel with it.
    if(pan.on){
        words.read(s,tabs);words.draw(c,dy);
        if(rest)for(const auto& p:Tabs::pieces)hits.map(p.r,p.x,36);
    }
    if(pan.on)draw_ledger(ledger,c,false,dy);
    footers(s.p,c,rest?&hits:nullptr);
}
