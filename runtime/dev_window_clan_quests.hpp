// Included inside viewer_clan. All cartridge text comes from the player's local catalogue.
struct QuestCatalog {
    enum class End { unknown,complete,incomplete };
    struct Entry { bool primer; uint64_t key; std::string title,body; End end=End::unknown; };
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
        if(!read || std::memcmp(bytes.data(),"IVQC",4)!=0 || bytes[5] || (bytes[4]!=1 && bytes[4]!=2))return false;
        const bool completeness=bytes[4]==2;
        const auto word=[&](size_t i){return unsigned(bytes[i])+(unsigned(bytes[i+1])<<8);};
        std::vector<Entry> parsed;
        size_t pos=8;
        for(unsigned i=0;i<word(6);++i){
            if(bytes.size()-pos<13 || bytes[pos]>(completeness?3:1))return false;
            uint64_t key=0;
            for(unsigned b=0;b<8;++b)key|=uint64_t(bytes[pos+1+b])<<(8*b);
            const size_t title_size=word(pos+9),body_size=word(pos+11);
            if(!title_size || title_size+body_size>bytes.size()-pos-13)return false;
            const char* text=reinterpret_cast<const char*>(bytes.data()+pos+13);
            const End end=completeness?((bytes[pos]&2)?End::incomplete:End::complete):End::unknown;
            parsed.push_back({(bytes[pos]&1)!=0,key,std::string(text,title_size),std::string(text+title_size,body_size),end});
            pos+=13+title_size+body_size;
        }
        if(pos!=bytes.size())return false;
        entries.swap(parsed);
        return true;
    }
    const Entry* lookup(bool primer,uint64_t key) const{
        const Entry* result=nullptr;
        for(const auto& e:entries)if(e.key==key && e.primer==primer){
            if(result && (e.title!=result->title || e.body!=result->body || e.end!=result->end))return nullptr;
            result=&e;
        }
        return result;
    }
};

inline bool quests_page(const uint32_t* lower){
    const auto eq=[&](int x,int y,uint32_t rgb){return viewer_hud::close_to(lower[y*256+x],rgb,6);};
    return eq(1,38,0x1c1004) && eq(2,54,0xc7823c) && eq(148,33,0x4d1c1c);
}
inline bool quests_primer(const uint32_t* lower){
    // QUEST / RANK / DAYS are permanent headings, including on an empty Dispatched tab.
    for(int y=32;y<40;++y)for(int x=148;x<202;++x)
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
inline int quest_row(const uint32_t* lower){
    for(int row=0;row<7;++row){
        int bright=0;
        for(int x=12;x<234;++x)
            if((lower[(51+row*16)*256+x]&0xffffffu)==0xff7d4du)++bright;
        if(bright>40)return row;
    }
    return -1;
}
inline int quest_run_width(const viewer_law::Font& font,const std::string& s,size_t start,size_t end){
    int pixels=0;
    for(size_t i=start;i<end;++i)pixels+=font.advance(static_cast<unsigned char>(s[i])-1);
    return pixels;
}
inline void quest_run(std::vector<uint32_t>& canvas,const viewer_law::Font& font,int x,int y,
                      const std::string& text,size_t start,size_t end,int right,uint32_t ink){
    const uint32_t colors[]={0,0xead29a,0xd6b980,ink};
    for(int shade=1;shade<=3;++shade){
        int pen=x;
        for(size_t i=start;i<end && pen<right;++i){
            const int glyph=static_cast<unsigned char>(text[i])-1;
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
inline void quest_excerpt(std::vector<uint32_t>& canvas,const viewer_law::Font& font,
                          const std::string& text,int x,int y,int right,int bottom,uint32_t ink){
    const int dot=font.index('.');
    const std::string ellipsis=dot>=0 && dot<191?std::string(3,static_cast<char>(dot+1)):"";
    size_t pos=0;
    while(pos<text.size() && y+16<=bottom){
        while(pos<text.size() && text[pos]==1)++pos;
        if(pos==text.size())break;
        if(!text[pos]){++pos;y+=4;continue;}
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
    put_ink(145,270,65,false);
    put_ink(232,337,23,true);
    hits.map({0,5,87,19},178,23);
    hits.map({140,5,70,19},265,23);
    hits.map({230,5,26,19},335,23);
}
inline void draw_quests(const uint32_t*,const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits,
                        const DrawData& data){
    const bool primer=quests_primer(lower);
    label(canvas,data,21,23,primer?"Clan Primer":"Quest List",0x532b23,0x8b4630,0xffdda2);
    quest_tabs(lower,canvas,hits);
    card(canvas,12,48,199,131);
    band(canvas,16,51,191,124,0x985234);
    band(canvas,16,51,191,14,0x4d1c1c);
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
    if(!primer)content({147,30,56,13},149,52,false,true);
    const int selected=quest_row(lower);
    for(int row=0;row<7;++row){
        const int sy=44+row*16,dy=64+row*16;
        if(row==selected){
            band(canvas,17,dy+2,188,12,0xcf653c);
            band(canvas,19,dy+3,184,10,0xff7d4d);
        }
        if(primer){
            content({5,sy,193,16},15,dy,true,false);
            hits.map({5,sy,193,16},15,dy);
        }else{
            content({5,sy,140,16},15,dy,false,false);
            content({147,sy,56,16},149,dy,false,false);
            hits.map({5,sy,134,16},15,dy);
            hits.map({147,sy,56,16},149,dy);
        }
    }
    // Preserve per-state scrolling controls in the narrow right margin of the list.
    for(int sy=44;sy<156;++sy)for(int sx=243;sx<251;++sx){
        const uint32_t c=lower[sy*256+sx]&0xffffffu;
        if(c==0 || c==0xffffffu || c==0xffffe7u)canvas[(sy+20)*width+sx-42]=c;
    }
    hits.map({243,44,8,112},201,64);
    clan_sort_pill(lower,canvas,hits);
    clan_back_pill(lower,canvas,hits);

    if(selected<0)return;
    const int sy=44+16*selected;
    const int text_x=primer?32:4;
    const QuestCatalog::Entry* entry=nullptr;
    if(data.catalog){
        // Notice rows also contain an icon. During the selection transition it can
        // move a few pixels with the lettering. Never show an unchecked article.
        entry=data.catalog->lookup(primer,quest_title_key(lower,sy,text_x,primer?223:145));
    }
    if(!entry || !data.assets || !data.assets->font.ok()){
        // Even without a catalogue, retain the live title at its full size. The
        // widest Primer headings wrap at an empty column instead of clipping.
        int first=primer?222:144,last=-1;
        bool occupied[256]{};
        for(int x=text_x;x<(primer?223:145);++x)for(int j=0;j<16;++j){
            const uint32_t v=lower[(sy+j)*256+x]&0xffffffu;
            if(v==0xdfd7cfu || v==0x3c1c1cu){
                occupied[x]=true;first=std::min(first,x);last=std::max(last,x);
            }
        }
        if(last>=first){
            int split=std::min(first+149,last+1);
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
    quest_excerpt(canvas,font,entry->body,219,body_y,369,179,0x573b2e);
}
