// Included inside viewer_pub_cards, after the shared pixel and list helpers.
struct BoardData {
    const uint32_t* upper=nullptr;
    const viewer_law::Font* font=nullptr;
    const viewer_clan::QuestCatalog* catalog=nullptr;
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
                while(!last.empty() && measured(last)+measured(dots)>pixels){
                    const size_t space=last.rfind(char(1));
                    if(space==std::string::npos)last.clear();else last.resize(space);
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
    std::array<uint32_t,122*16> quests{};
    std::array<uint32_t,68*16> gil{};
    bool valid=false;
    void read(const uint32_t* top){
        valid=clan_ledger(top);
        if(!valid)return;
        for(int y=0;y<16;++y){
            std::copy_n(top+(121+y)*256+22,122,quests.data()+y*122);
            std::copy_n(top+(154+y)*256+182,68,gil.data()+y*68);
        }
    }
};
inline void draw_ledger(const Ledger& value,Canvas& c,bool on_notice){
    if(!value.valid)return;
    // The right margin of the notice is clear between its native text (ends at
    // x235) and scroll rail (starts at x364). Keep Yes/No and the footer free.
    const int x=on_notice?237:123,y=on_notice?87:196,w=on_notice?126:199,h=on_notice?39:18;
    rounded(c,x,y,w,h,4,0x321e19);rounded(c,x+1,y+1,w-2,h-2,3,0x976140);
    rounded(c,x+2,y+2,w-4,h-4,2,0x683727);
    const auto paint=[&](const uint32_t* src,int size,int dx,int dy,bool money){
        for(int j=0;j<16;++j)for(int i=0;i<size;++i){
            const auto v=src[j*size+i]&0xffffff;
            const bool main=money?(v==0x491810 || v==0x188259):(v==0x206949 || v==0x002849);
            if(main || (!money && v==0x209279))c[(dy+j)*width+dx+i]=main?0xffe6a5:0xcba368;
        }
    };
    paint(value.quests.data(),122,x+2,y+1,false);
    if(on_notice)band(c,x+4,y+19,w-8,1,0xb3774f);else band(c,x+127,y+3,1,12,0xb3774f);
    paint(value.gil.data(),68,on_notice?x+52:x+130,on_notice?y+20:y+1,true);
}

inline void board_tabs(const Src& s,Canvas& c,Layout& hits,Off o,bool targets){
    const int y=36+o.cy();
    for(const auto& tab:std::array<std::pair<Rect,int>,5>{{
        {{2,7,19,15},18},{{24,7,19,15},43},{{86,7,30,15},93},
        {{149,7,28,15},151},{{234,7,19,15},205}}}){
        const auto r=tab.first;
        ink(s,c,{r.x,r.y+o.dy,r.w,r.h},tab.second,y,[](uint32_t v){return !bar_pixel(v);});
        if(targets)hits.map(r,tab.second,y);
    }
}

// The top of this Pub room is unlit, with only a small roof tip. The
// bartender's lit face and speech box can occupy the same region before the
// roster opens. Never use those pixels to repair the outgoing DS tab strip.
inline bool room_sky(const Src& s){
    int bright=0;
    for(int y=0;y<=24;y+=2)for(int x=s.left();x<s.right();x+=2)
        if(((s.at(x,y)>>16)&255)>128 && ++bright>8)return false;
    return true;
}
inline bool same_sky(const Src& s,const Canvas& previous,Off tabs){
    if(previous.size()!=static_cast<size_t>(width)*32)return false;
    // Compare the exposed rows immediately above/below the moving tab. The
    // covered rectangle itself cannot identify which background belongs here.
    int inspected=0,mismatched=0;
    for(int sy:{5+tabs.dy,23+tabs.dy}){
        if(sy<0 || sy>=27)continue;
        int y=(sy*height+191)/192;
        for(int x=46;x<339;x+=4){
            const auto now=s.at(x*s.stride/width-s.side,sy);
            mismatched+=previous[y*width+x]!=now;++inspected;
        }
    }
    return inspected>0 && mismatched<=2;
}
inline void draw_board(const Src& s,const uint32_t* lower,Canvas& c,Layout& hits,int row,
                       Off tabs,Off pan,const BoardData& data,const Canvas& room_strip){
    c.assign(static_cast<size_t>(width)*height,clear);hits.pieces.clear();
    // Restore precisely the band occupied by the old DS tabs from this visit's
    // preceding room frame. If entered mid-visit, a slim wooden rail covers it.
    if(tabs.on){
        const bool use_room=same_sky(s,room_strip,tabs);
        for(int y=0;y<32;++y){
            const int native_y=y*192/height;
            if(native_y<6+tabs.dy || native_y>22+tabs.dy)continue;
            for(int x=0;x<width;++x){
                const int native_x=x*s.stride/width-s.side;
                if(native_x < -3 || native_x>260)continue;
                c[y*width+x]=use_room?room_strip[y*width+x]:0x71442f;
            }
        }
    }
    const int dx=pan.cx(),dy=pan.cy();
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
        const auto copy=[&](Rect r,int x,int y,bool heading){
            ink(s,c,{r.x+pan.dx,r.y+pan.dy,r.w,r.h},x+dx,y+dy,[&](uint32_t v){
                return heading?v==heading_ink:letter(v);
            });
        };
        if(!pan.blank){
            for(const auto& col:std::array<std::pair<Rect,int>,4>{{
                {{14,31,30,10},19},{{148,31,28,10},135},{{177,31,26,10},163},{{211,31,26,10},191}}})
                copy(col.first,col.second,53,true);
            for(int i=0;i<list_rows;++i){
                const int sy=row_top+i*row_step,y=65+i*16;
                if(i==row){
                    rounded(c,16+dx,y+1+dy,202,14,3,pill_rim);
                    rounded(c,17+dx,y+2+dy,200,12,3,pill);
                }
                const int h=std::min(16,172-sy-pan.dy);
                if(h<=0)continue;
                copy({12,sy,136,h},18,y,false);
                copy({152,sy,22,h},140,y,false);copy({177,sy,27,h},165,y,false);
                copy({209,sy,28,h},191,y,false);
                if(rest)hits.map({5,sy,203,16},16,y);
            }
            const auto rail=scroll_state(s,pan);
            band(c,221+dx,68+dy,2,107,track);
            if(rail.top>=0){
                auto pos=[](int y){return 68+(y-track_top)*107/(track_bottom-track_top+1);};
                band(c,221+dx,pos(rail.top)+dy,2,std::max(1,pos(rail.bottom+1)-pos(rail.top)),thumb);
            }
            if(rail.up)band(c,220+dx,66+dy,4,1,arrow);
            if(rail.down)band(c,220+dx,176+dy,4,1,arrow);
            if(rest){
                if(rail.up)hits.map({239,43,8,10},218,62);
                if(rail.down)hits.map({239,147,8,10},218,171);
            }
        }
    }
    if(tabs.on)board_tabs(s,c,hits,tabs,rest);
    if(!rest){
        if(pan.on && pan.dy>0)footer_holes(s,c,190,height);
        return;
    }
    Ledger ledger;ledger.read(data.upper);draw_ledger(ledger,c,false);
    if(row<0 || row>=list_rows || !lower)return;
    const int sy=row_top+row*row_step;
    const uint64_t key=viewer_clan::quest_title_key(lower,sy,12,148);
    const auto* entry=key && data.catalog?data.catalog->lookup(false,key):nullptr;
    const auto paper_ink=[&](Rect src,int x,int y,bool heading){
        for(int j=0;j<src.h;++j)for(int i=0;i<src.w;++i){
            const auto v=s.at(src.x+i,src.y+j);
            if(heading?v==heading_ink:(v==0xdfd7cf || v==0xffffe7 || v==0x6d6965))
                c[(y+j)*width+x+i]=heading?0x75462c:0x512e27;
        }
    };
    band(c,237,157,127,1,0xc49d66);
    for(const auto& col:std::array<std::pair<Rect,int>,3>{{
        {{148,31,28,10},238},{{211,31,26,10},279},{{177,31,26,10},324}}})
        paper_ink(col.first,col.second,159,true);
    paper_ink({150,sy,25,16},238,165,false);paper_ink({209,sy,28,16},278,165,false);
    paper_ink({177,sy,27,16},323,165,false);
    if(!entry || !data.font || !data.font->ok()){
        // Preserve even an ambiguous or uncatalogued title in its entirety.
        // Its native line can exceed the parchment by a handful of pixels.
        int left=12,right=148;
        auto empty=[&](int x){
            for(int j=0;j<16;++j){const auto v=s.at(x,sy+j);
                if(v==0xdfd7cf || v==0xffffe7 || v==0x6d6965)return false;}
            return true;
        };
        while(left<right && empty(left))++left;
        while(right>left && empty(right-1))--right;
        int split=std::min(left+126,right);
        if(split<right){while(split>left && !empty(split))--split;if(split==left)split=std::min(left+126,right);}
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
    for(const auto& line:excerpt_lines(font,entry->body,125,(156-y-16)/13+1,
                                       entry->end==viewer_clan::QuestCatalog::End::complete)){
        viewer_clan::quest_run(c,font,239,y,line,0,line.size(),365,0x512e27);y+=13;
    }
}
