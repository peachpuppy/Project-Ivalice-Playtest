// Included inside viewer_clan. All cartridge text comes from the player's local catalogue.
struct QuestCatalog {
    enum class End { unknown,complete,incomplete };
    struct Entry {
        bool primer;
        uint64_t key;
        std::string title, body;
        End end = End::unknown;
        dev_quest_numbers::Listed id{};
    };
    std::vector<Entry> entries;
    bool load(const char* path){
        entries.clear();
        if(!path || !*path)return false;
        FILE* f=nullptr;
#ifdef _MSC_VER
        if(fopen_s(&f,path,"rb")!=0)return false;
#else
        f=std::fopen(path,"rb");
#endif
        if(!f)return false;
        if(std::fseek(f,0,SEEK_END)!=0){std::fclose(f);return false;}
        const long n=std::ftell(f);
        if(n<8 || n>2*1024*1024 || std::fseek(f,0,SEEK_SET)!=0){std::fclose(f);return false;}
        std::vector<unsigned char> bytes(static_cast<size_t>(n));
        const bool read=std::fread(bytes.data(),1,bytes.size(),f)==bytes.size();
        std::fclose(f);
        if(!read || std::memcmp(bytes.data(),"IVQC",4)!=0 || bytes[5] || bytes[4]<1 || bytes[4]>4)return false;
        const bool completeness=bytes[4]>=2;
        const bool numbered = bytes[4] >= 3; // older files know the entries by their titles alone
        // 4: with a mark for the clan's name (dev_clan_name.hpp). Older files end such a text before the name.
        const int most_flags = numbered ? 7 : completeness ? 3 : 1;
        const size_t head_bytes = numbered ? 15 : 13;
        const auto word=[&](size_t i){return unsigned(bytes[i])+(unsigned(bytes[i+1])<<8);};
        std::vector<Entry> parsed;
        size_t pos=8;
        for(unsigned i=0;i<word(6);++i){
            if(bytes.size()-pos<head_bytes || bytes[pos]>most_flags)return false;
            uint64_t key=0;
            for(unsigned b=0;b<8;++b)key|=uint64_t(bytes[pos+1+b])<<(8*b);
            const size_t sizes = pos + head_bytes - 4;
            const size_t title_size=word(sizes),body_size=word(sizes+2);
            if(!title_size || title_size+body_size>bytes.size()-pos-head_bytes)return false;
            const char* text=reinterpret_cast<const char*>(bytes.data()+pos+head_bytes);
            const End end=completeness?((bytes[pos]&2)?End::incomplete:End::complete):End::unknown;
            parsed.push_back({(bytes[pos]&1)!=0,key,std::string(text,title_size),std::string(text+title_size,body_size),end});
            if (numbered) {
                using Kind = dev_quest_numbers::Kind;
                const Kind kind = !(bytes[pos] & 1) ? Kind::quest : bytes[pos] & 4 ? Kind::rumor : Kind::notice;
                parsed.back().id = {kind, static_cast<int>(word(pos + 9))};
            }
            pos+=head_bytes+title_size+body_size;
        }
        if(pos!=bytes.size())return false;
        entries.swap(parsed);
        return true;
    }
    // The entry with this title. If several have it, `listed` says which one: the game's number at the cursor. A number
    // whose entry has another title is not believed.
    const Entry* lookup(bool primer, uint64_t key, dev_quest_numbers::Listed listed = {}) const {
        const Entry* result = nullptr;
        bool is_unique = true;
        for (const auto& entry : entries) {
            if (entry.key != key || entry.primer != primer) continue;
            const bool is_listed = listed.is_known() && entry.id.number == listed.number && entry.id.kind == listed.kind;
            if (is_listed) return &entry;
            if (result && (entry.title != result->title || entry.body != result->body || entry.end != result->end)) {
                is_unique = false;
            }
            result = &entry;
        }
        return is_unique ? result : nullptr;
    }
};

// The band of the headings, at rest: rows 31 to 40 in English, 33 to 38 in French, 34 to 39 in Spanish. A window that still
// slides shows it on other rows, among them another language's: each language has only its own, and the two narrow bands
// must start and end there.
inline bool quests_page(const uint32_t* lower,dev_game_language::Language language=dev_game_language::Language::english){
    const auto eq=[&](int x,int y,uint32_t rgb){return viewer_hud::close_to(lower[y*256+x],rgb,6);};
    if(!eq(1,38,0x1c1004) || !eq(2,54,0xc7823c))return false;
    if(language==dev_game_language::Language::english)return eq(148,33,0x4d1c1c);
    const int top=language==dev_game_language::Language::french?33:34;
    return eq(148,top,0x4d1c1c) && eq(148,top+5,0x4d1c1c) && !eq(148,top-1,0x4d1c1c) && !eq(148,top+6,0x4d1c1c);
}
inline bool quests_primer(const uint32_t* lower){
    // QUEST / RANK / DAYS are permanent headings, including on an empty Dispatched tab.
    for(int y=32;y<40;++y)for(int x=149;x<203;++x)
        if((lower[y*256+x]&0xffffffu)==0xc78665)return false;
    return true;
}
inline uint64_t quest_title_key(const uint32_t* lower,int y,int x0,int x1){
    int left=x1,right=x0-1;
    for(int j=0;j<16;++j)for(int x=x0;x<x1;++x){
        if((lower[(y+j)*256+x]&0xffffffu)==0xdfd7cfu){
            left=std::min(left,x);right=std::max(right,x);
        }
    }
    if(left>right)return 0;
    uint64_t key=UINT64_C(14695981039346656037);
    for(int j=0;j<16;++j)for(int x=left;x<=right;++x){
        const bool ink=(lower[(y+j)*256+x]&0xffffffu)==0xdfd7cfu;
        key=(key^uint64_t(ink))*UINT64_C(1099511628211);
    }
    return key;
}
// The row at the cursor. The longest title leaves only some 34 columns of its lit band to see. Other rows have none.
inline int quest_row(const uint32_t* lower){
    constexpr int fewest_lit_columns = 16;
    for(int row=0;row<7;++row){
        int bright=0;
        for(int x=12;x<234;++x)
            if((lower[(51+row*16)*256+x]&0xffffffu)==0xff7d4du)++bright;
        if (bright >= fewest_lit_columns) return row;
    }
    return -1;
}
// The catalogue's space before a closing mark ("bien !"): looks like any space, but the line does not end there.
constexpr unsigned char kept_space = 0xff;
inline int quest_glyph(char code) {
    const auto value = static_cast<unsigned char>(code);
    return value == kept_space ? 0 : value - 1; // glyph 0 is the space
}
inline int quest_run_width(const viewer_law::Font& font,const std::string& s,size_t start,size_t end){
    int pixels=0;
    for(size_t i=start;i<end;++i)pixels+=font.advance(quest_glyph(s[i]));
    return pixels;
}
inline void quest_run(std::vector<uint32_t>& canvas,const viewer_law::Font& font,int x,int y,
                      const std::string& text,size_t start,size_t end,int right,uint32_t ink){
    const uint32_t colors[]={0,0xead29a,0xd6b980,ink};
    for(int shade=1;shade<=3;++shade){
        int pen=x;
        for(size_t i=start;i<end && pen<right;++i){
            const int glyph=quest_glyph(text[i]);
            for(int j=0;j<16;++j)for(int k=0;k<16 && pen+k<right;++k)
                if(font.level(glyph,k,j)==shade)canvas[(y+j)*width+pen+k]=colors[shade];
            pen+=font.advance(glyph);
        }
    }
}
inline bool quest_panel_pixel(uint32_t color){
    const int r=int(color>>16),g=int(color>>8)&255,b=int(color)&255;
    return (r>=141 && r<=196 && g>=60 && g<=105 && b>=34 && b<=76 && r>g+60 && g>b+18) ||
           color==0xff7d4du || color==0xcf653cu;
}
// The end of the text before the three dots of a shortened one: without a full stop, which would look like a fourth dot.
inline size_t before_full_stop(const std::string& text, size_t start, size_t end, char full_stop) {
    while (end > start && text[end - 1] == full_stop) --end;
    return end;
}
inline void quest_excerpt(std::vector<uint32_t>& canvas,const viewer_law::Font& font,
                          const std::string& text,int x,int y,int right,int bottom,uint32_t ink){
    const int dot=font.index('.');
    const std::string ellipsis=dot>=0 && dot<191?std::string(3,static_cast<char>(dot+1)):"";
    size_t pos=0;
    while(pos<text.size() && y+16<=bottom){
        while(pos<text.size() && text[pos]==1)++pos;
        if(pos==text.size())break;
        if (!text[pos]) { // a new paragraph: four rows further down, or less if its line would not fit any more
            ++pos;
            y += std::min(4, bottom - 16 - y);
            continue;
        }
        const size_t start=pos;
        const bool last_line=y+29>bottom;
        // Reserve the ellipsis only when the rest won't fit on this final line.
        const bool continued=last_line && (text.find(char(0),pos)!=std::string::npos ||
                                           quest_run_width(font,text,pos,text.size())>right-x);
        const int limit=right-x-(continued?quest_run_width(font,ellipsis,0,ellipsis.size()):0);
        size_t end=pos;
        while(pos<text.size() && text[pos]){
            size_t next=pos;
            while(next<text.size() && static_cast<unsigned char>(text[next])>1)++next;
            if(quest_run_width(font,text,start,next)>limit){
                if(end==start){
                    do{++end;}while(end<next && quest_run_width(font,text,start,end+1)<=limit);
                    pos=end;
                }
                break;
            }
            end=next;pos=next;
            while(pos<text.size() && text[pos]==1)++pos;
        }
        if (continued && !ellipsis.empty()) end = before_full_stop(text, start, end, ellipsis[0]);
        quest_run(canvas,font,x,y,text,start,end,right,ink);
        if(continued){
            quest_run(canvas,font,x+quest_run_width(font,text,start,end),y,ellipsis,0,ellipsis.size(),right,ink);
            break;
        }
        y+=13;
    }
}
inline void quest_tabs(const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits){
    // Copy just the two cross buttons and the live tab lettering. The game
    // lights the selected word itself, including when cycling to another tab.
    const auto put_ink=[&](int sx,int dx,int count,bool button){
        for(int y=7;y<=21;++y)for(int i=0;i<count;++i){
            const uint32_t v=lower[y*256+sx+i]&0xffffffu;
            const bool ink=button?
                (v==0 || v==0x455545 || v==0xae5d14 || v==0xe7a634 ||
                 v==0xf76524 || v==0xffcf55 || v==0xffffef):
                (v==0x3c1c1c || v==0xdfd7cf || v==0x1c0c0c || v==0x6d6965);
            if(ink)canvas[(y+18)*width+dx+i]=v;
        }
    };
    rounded(canvas,175,23,188,19,4,0xb1784c);
    rounded(canvas,176,24,186,17,3,0x955035);
    band(canvas,264,27,1,11,0xb1784c);
    put_ink(0,178,22,true);
    put_ink(22,200,65,false);
    put_ink(146,270,65,false);
    put_ink(233,337,23,true);
    hits.map({0,5,87,19},178,23);
    hits.map({140,5,70,19},265,23);
    hits.map({230,5,26,19},335,23);
}
// A title of the Clan Primer that is longer than our list ends with the game's three dots. Only Spanish has such titles.
// The whole title stands beside the list while its row is selected.
constexpr uint32_t title_ink = 0xdfd7cf, title_outline = 0x3c1c1c;
constexpr int title_first = 5;    // columns of the DS screen: the first one of a row,
constexpr int title_last = 196;   // the last one that is inside our list,
constexpr int title_limit = 236;  // and the first one behind the longest title
constexpr int dots_width = 7;     // three dots with their outline
inline bool title_has(const uint32_t* lower, int row_y, int x, uint32_t colour) {
    for (int y = row_y; y < row_y + 16; ++y) {
        if ((lower[y * 256 + x] & 0xffffffu) == colour) return true;
    }
    return false;
}
// The column in which the dots begin, or 0 if the title fits. The dots begin right behind a whole letter.
inline int title_dots(const uint32_t* lower, int row_y) {
    bool is_too_long = false;
    for (int x = title_last + 1; x < title_limit; ++x) {
        is_too_long |= title_has(lower, row_y, x, title_ink) || title_has(lower, row_y, x, title_outline);
    }
    if (!is_too_long) return 0;
    int x = title_last + 1 - dots_width;
    while (x > title_first && title_has(lower, row_y, x, title_ink)) --x; // back to the gap before a cut letter
    while (x > title_first && !title_has(lower, row_y, x - 1, title_ink)) --x; // no space before the dots
    return x;
}
inline void draw_dots(std::vector<uint32_t>& canvas, int x, int row_y) {
    band(canvas, x, row_y + 9, dots_width, 4, title_outline);
    for (int dot = 0; dot < 3; ++dot) band(canvas, x + 1 + 2 * dot, row_y + 10, 1, 2, title_ink);
}
// The card of the list. The Quest List has the game's signs and its scroll bar, which need six columns more.
constexpr int list_first_row = 44, list_row_height = 16; // on the DS screen
constexpr int list_rows_down = 20;                       // the way from there to our rows
struct ListCard { int width, ground, pill; };
constexpr ListCard primer_card{199, 191, 188}, quest_card{205, 197, 183};

// The parts of a quest's row, and how far each one moves: to the left, or to the right if `by` is above zero. The places
// are the same in all three languages.
struct ListPart { int first, end, by; };
constexpr ListPart quest_titles{5, 146, 10}, quest_ranks{148, 176, -13}, quest_days{176, 206, -17};
constexpr ListPart quest_birds{211, 225, -26};
constexpr ListPart ranks_heading{148, 176, -15}, days_heading{176, 206, -17};
constexpr Rect quest_bar{240, 44, viewer_scroll_bar::arrow_columns, 112};
constexpr int quest_bar_by = -40;
static_assert(viewer_scroll_bar::canvas_width == width);

// The signs of the quest in the row from `row_y` on. The tick: completed before. The bird behind the days: dark if a party
// can be sent out for the quest, golden while one is on its way. Nothing else ever stands in the bird's place.
inline void draw_quest_signs(const uint32_t* lower, std::vector<uint32_t>& canvas, int row_y) {
    const auto copy = [&](Rect sign, int by, auto is_sign) {
        for (int y = row_y + sign.y; y < row_y + sign.y + sign.h; ++y) {
            for (int x = sign.x; x < sign.x + sign.w; ++x) {
                const uint32_t pixel = lower[y * 256 + x] & 0xffffffu;
                if (is_sign(pixel)) canvas[(y + list_rows_down) * width + x + by] = pixel;
            }
        }
    };
    constexpr Rect bird{quest_birds.first, -1, quest_birds.end - quest_birds.first, 16};
    copy(viewer_quest_signs::tick, quest_titles.by, viewer_quest_signs::is_tick);
    copy(bird, quest_birds.by, [](uint32_t pixel) { return !quest_panel_pixel(pixel); });
}
inline void draw_quest_bar(const uint32_t* lower, std::vector<uint32_t>& canvas, Layout& hits) {
    const auto pixel_at = [&](int x, int y) { return lower[y * 256 + x] & 0xffffffu; };
    if (!viewer_scroll_bar::has_bar(pixel_at, quest_bar)) return;
    const int x = quest_bar.x + quest_bar_by, y = quest_bar.y + list_rows_down;
    viewer_scroll_bar::draw(pixel_at, quest_bar, canvas, x, y, quest_bar.h, viewer_scroll_bar::brown);
    hits.map(quest_bar, x, y);
}

inline void draw_quests(const uint32_t*,const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits,
                        const DrawData& data){
    const bool primer=quests_primer(lower);
    label(canvas,data,21,23,data.word(primer?viewer_words::primer:viewer_words::quest_list),0x532b23,0x8b4630,0xffdda2);
    quest_tabs(lower,canvas,hits);
    const ListCard list_card = primer ? primer_card : quest_card;
    card(canvas,12,48,list_card.width,131);
    band(canvas,16,51,list_card.ground,124,0x985234);
    band(canvas,16,51,list_card.ground,14,0x4d1c1c);
    // Paint only the native lettering and item ink, leaving the DS crest/frame behind.
    const auto content=[&](Rect src,int dx,int dy,bool icons,bool heading){
        for(int j=0;j<src.h;++j)for(int i=0;i<src.w;++i){
            const int sx=src.x+i;
            const uint32_t v=lower[(src.y+j)*256+sx]&0xffffffu;
            const bool letter=heading?(v==0xc78665u || v==0x963c2cu):
                (v==0x3c1c1cu || v==0xdfd7cfu || v==0xffffe7u || v==0xffffffu);
            const bool icon=icons && sx>=8 && sx<33 &&
                !quest_panel_pixel(v) && v!=0x4d1c1cu && v!=0x965234u;
            if(letter || icon)canvas[(dy+j)*width+dx+i]=v;
        }
    };
    content({8,30,137,13},18,52,false,true);
    const auto quest_part = [&](const ListPart& part, int ds_y, int rows, int y, bool is_heading) {
        content({part.first, ds_y, part.end - part.first, rows}, part.first + part.by, y, false, is_heading);
    };
    if (!primer) {
        quest_part(ranks_heading, 30, 13, 52, true);
        quest_part(days_heading, 30, 13, 52, true);
    }
    const bool is_rumors = primer && data.list.kind == dev_quest_numbers::Kind::rumor;
    const int selected=quest_row(lower);
    for(int row=0;row<7;++row){
        const int sy = list_first_row + row * list_row_height, dy = sy + list_rows_down;
        if(row==selected){
            band(canvas,17,dy+2,list_card.pill,12,0xcf653c);
            band(canvas,19,dy+3,list_card.pill-4,10,0xff7d4d);
        }
        if(primer){
            const int dots = title_dots(lower, sy);
            const int end = dots ? dots : title_last + 1;
            content({title_first, sy, end - title_first, 16}, 15, dy, !is_rumors, false);
            if (dots) draw_dots(canvas, 15 + dots - title_first, dy);
            hits.map({5,sy,193,16},15,dy);
        }else{
            for (const ListPart& part : {quest_titles, quest_ranks, quest_days, quest_birds}) {
                hits.map({part.first, sy, part.end - part.first, list_row_height}, part.first + part.by, dy);
            }
            for (const ListPart& part : {quest_titles, quest_ranks, quest_days}) {
                quest_part(part, sy, list_row_height, dy, false);
            }
            draw_quest_signs(lower, canvas, sy);
        }
    }
    if (primer) {
        hits.map({244, 44, 8, 112}, 201, 64);
    } else {
        draw_quest_bar(lower, canvas, hits);
    }
    clan_sort_pill(lower,canvas,hits);
    clan_back_pill(lower,canvas,hits);

    if(selected<0)return;
    const int sy=44+16*selected;
    // A notice has an icon before its title, a rumor has none.
    const int text_x = !primer ? 4 : is_rumors ? 12 : 32;
    const QuestCatalog::Entry* entry=nullptr;
    if(data.catalog){
        // Notice rows also contain an icon. During the selection transition it can
        // move a few pixels with the lettering. Never show an unchecked article.
        entry=data.catalog->lookup(primer,quest_title_key(lower,sy,text_x,primer?224:146),data.list.at(selected));
    }
    if(!entry || !data.assets || !data.assets->font.ok()){
        // Even without a catalogue, retain the live title at its full size. The
        // widest Primer headings wrap at an empty column instead of clipping.
        int first=primer?223:145,last=-1;
        bool occupied[256]{};
        for(int x=text_x;x<(primer?224:146);++x)for(int j=0;j<16;++j){
            const uint32_t v=lower[(sy+j)*256+x]&0xffffffu;
            if(v==0xdfd7cfu || v==0x3c1c1cu){
                occupied[x]=true;first=std::min(first,x);last=std::max(last,x);
            }
        }
        if(last>=first){
            int split=std::min(first+centre_room(first,149),last+1);
            if(split<=last){
                while(split>first && occupied[split])--split;
                if(split==first)return;
            }
            content({first,sy,split-first,16},220,50,false,false);
            if(split<=last)content({split,sy,last+1-split,16},220,64,false,false);
        }
        return;
    }
    const auto& font=data.assets->font;
    const int body_y=quest_run_width(font,entry->title,0,entry->title.size())>148?85:72;
    quest_excerpt(canvas,font,entry->title,219,48,369,body_y-3,0x7e3827);
    band(canvas,220,body_y-7,148,1,0xc3a268);
    band(canvas,220,body_y-6,148,1,0xf7e1a4);
    const dev_clan_name::Text article = dev_clan_name::put_into(entry->body, data.clan_name);
    quest_excerpt(canvas, font, article.words, 219, body_y, 369, 179, 0x573b2e);
}
