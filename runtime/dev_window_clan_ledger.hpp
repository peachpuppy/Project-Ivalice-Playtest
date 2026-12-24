// Included by the Clan compositor inside viewer_clan. Every crop here is in
// original DS pixels; the final window scaling is shared with the other pages.
#pragma once

inline bool loot_ledger(const uint32_t* lower){
    auto at=[&](int x,int y){return ds_pixel(lower,x,y);};
    if(at(3,26)!=0x1c1004 || at(7,122)!=0xc7823c ||
       at(248,122)!=0xc7823c || at(4,4)!=0)return false;
    // The list can be in place while the material tabs are still sliding.
    // Only take their contents (rows 5..19) once the bottom rim is below
    // the crop. Sampling its span lets individual tab icons overlap it.
    int rim=0;
    for(int x=24;x<=232;x+=16)rim+=at(x,20)==0;
    return rim>=8;
}

inline bool ledger_type_ink(uint32_t p){
    return p==0x3c1c1c || p==0xdfd7cf;
}
inline bool ledger_selected_ink(uint32_t p){
    return p==0xff4d0c || p==0xffcf6d;
}
inline bool ledger_ground(uint32_t p){
    int r=(p>>16)&255,g=(p>>8)&255,b=p&255;
    return (r>=135 && r<=206 && g>=54 && g<=112 && b>=36 && b<=76 && r>g+60 && g>b+15) ||
           p==0xff7d4d || p==0xcf653c;
}

// Filter the ink of the live page so its old watermark and border don't move
// with individual rows. Icons use their original colours and transparency.
template<class Keep>
inline void ledger_ink(const uint32_t* lower,Rect r,int x,int y,std::vector<uint32_t>& canvas,Keep keep){
    for(int sy=0;sy<r.h;++sy)for(int sx=0;sx<r.w;++sx){
        const uint32_t pix=ds_pixel(lower,r.x+sx,r.y+sy);
        if(keep(pix))paint(canvas,x+sx,y+sy,pix);
    }
}

// A row of `room` columns that starts at DS column `first`. The old 16:9 picture left out DS column
// 128 (runtime/dev_wide_clip.hpp), so a row across the screen centre now holds one column more. This
// keeps every line break of the approved layouts.
inline int centre_room(int first,int room){return room+(first<=128 && first+room>128);}

// Rows from one line of a description to the next on the DS screen. Measured in all three languages.
constexpr int loot_line_pitch = 15;
constexpr int law_line_pitch = 16;
constexpr int law_sign_overhang = 2; // rows that a sign can be taller than the letters, above and below them
constexpr int word_space = 3; // empty columns between two words
constexpr int territory_line_pitch = 14; // the map of Clan Trials

// How many rows lower than the first line's the top of this line lies in its own row of letters. Letters with an accent
// and the apostrophe start one row higher than capitals, small letters start lower, so a line's first row of ink alone
// does not tell where its letters stand.
inline int rows_below_first_line(int first_row_of_text, int first_row_of_line, int line_pitch) {
    const int distance = first_row_of_line - first_row_of_text;
    const int line = (distance + line_pitch / 2) / line_pitch;
    return distance - line * line_pitch;
}

// Laws name elements by a coloured sign between the words. It is the only thing there besides letters and the even ground.
inline bool law_ink(uint32_t pixel) { return ledger_type_ink(pixel) || !ledger_ground(pixel); }

// line_pitch: rows from line to line on the DS screen. `overhang`: rows of ink above and below the letters.
template <class IsInk = bool (*)(uint32_t)>
inline void ledger_description(const uint32_t* lower,Rect text,int line_pitch,int x,int y,int available,
                               std::vector<uint32_t>& canvas,IsInk is_ink=ledger_type_ink,int overhang=0){
    // Adjacent letters share an outline. Spaces leave three empty columns.
    // Wrap runs of ink between those spaces, retaining every native glyph.
    struct Word { Rect src; int x,line,lower_by; };
    std::vector<Word> words;
    const auto is_sign=[&](const Rect& word){
        for(int row=word.y;row<word.y+word.h;++row)for(int column=word.x;column<word.x+word.w;++column){
            const uint32_t pixel=ds_pixel(lower,column,row);
            if(is_ink(pixel) && !ledger_type_ink(pixel))return true;
        }
        return false;
    };
    auto row_ink=[&](int row){
        for(int j=text.x;j<text.x+text.w;++j)if(ledger_type_ink(ds_pixel(lower,j,row)))return true;
        return false;
    };
    int pen=0,wide_line=0,limit=available;
    int first_row_of_text=-1;
    int lowest=0; // the largest lower_by of all words
    for(int row=text.y;row<text.y+text.h;){
        if(!row_ink(row)){++row;continue;}
        const int first=row;
        if(first_row_of_text<0)first_row_of_text=first;
        const int lower_by=rows_below_first_line(first_row_of_text,first,line_pitch);
        lowest=std::max(lowest,lower_by);
        while(row<text.y+text.h && row_ink(row))++row;
        std::array<bool,256> column_has_ink{};
        for(int j=text.x;j<text.x+text.w;++j)for(int i=first-overhang;i<row+overhang;++i)
            column_has_ink[j]=column_has_ink[j] || is_ink(ds_pixel(lower,j,i));
        int j=text.x;
        while(j<text.x+text.w){
            while(j<text.x+text.w && !column_has_ink[j])++j;
            int left=j;
            // After the digit 1 there can be an empty column inside a word.
            const auto in_word=[&](int column){
                for(int next=column;next<std::min(column+word_space,text.x+text.w);++next){
                    if(column_has_ink[next])return true;
                }
                return false;
            };
            while(j<text.x+text.w && in_word(j))++j;
            while(left<j){
                const int length=std::min(available,j-left);
                const int centre=left<=128 && left+length>128;
                if(pen && pen+word_space+length>limit+centre){
                    pen=0;++wide_line;limit=available;
                    // A sign goes to the new line with its word.
                    if(words.back().x>0 && is_sign(words.back().src)){
                        words.back().x=0;words.back().line=wide_line;
                        pen=words.back().src.w;
                    }
                }
                limit+=centre;
                if(pen)pen+=word_space;
                words.push_back({{left,first-overhang,length,row-first+2*overhang},pen,wide_line,lower_by});
                pen+=length;
                left+=length;
            }
        }
    }
    const int line_step=wide_line?std::min(16,(181-y-12-lowest)/wide_line):16;
    for(const auto& word:words){
        ledger_ink(lower,word.src,x+word.x,y-overhang+line_step*word.line+word.lower_by,canvas,is_ink);
    }
}

inline void draw_ledger(const uint32_t*,const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits,const DrawData& data){
    const bool loot=loot_ledger(lower);
    const char* title=loot?data.word(viewer_words::loot):data.home_row==5?data.word(viewer_words::privileges):
                      data.home_row==6?data.word(viewer_words::laws):"";
    if(*title)label(canvas,data,21,23,title,0x532b23,0x8b4630,0xffdda2);
    constexpr Rect law_text{8,117,241,46}; // inside the rim of its box
    const auto draw_description=[&](int x,int y){
        if(loot)ledger_description(lower,{6,129,244,48},loot_line_pitch,x,y,369-x,canvas,ledger_type_ink,0);
        else ledger_description(lower,law_text,law_line_pitch,x,y,369-x,canvas,law_ink,law_sign_overhang);
    };
    // Laws and Clan Privileges: columns of the list, counted from its window.
    const int list_x=data.laws.box.x;
    const int mark_x=list_x+5,name_x_on_ds=list_x+15,bar_x=list_x+data.laws.box.w-13;
    const int name_w=data.laws.has_bar()?bar_x-name_x_on_ds:data.laws.box.w-22;
    const auto on_list=[](uint32_t pix){return !ledger_ground(pix);};
    const auto list_type=[](uint32_t pix){return ledger_type_ink(pix) || ledger_selected_ink(pix);};
    const auto on_name=[&](uint32_t pix){return list_type(pix) || (!loot && !ledger_ground(pix));};
    // Use the full width that an item name actually needs, while fitting the
    // original HELD/RANK glyphs and all quantities alongside it.
    int cut=112;
    if(loot)for(int sy=37;sy<119;++sy)for(int sx=cut;sx<177;++sx)
        if(ledger_type_ink(ds_pixel(lower,sx,sy)))cut=sx+1;
    // A name across the screen centre ends one column later than it did; the amounts stay put.
    const int tail=loot?cut+11-(cut>128):0;
    // The game makes the list as wide as its names need it: 168 columns without the bar, 178 with it, 194 in Spanish.
    // Our card follows. With the bar it is two columns wider, and the names stand near its left side: the longest name
    // ends two columns before the arrows of the bar.
    // Loot's list keeps its place on the DS; its card is three columns wider with the bar, for the tips of the arrows.
    constexpr Rect loot_bar{238,37,viewer_law_list::bar_columns,82};
    constexpr int widest_row_of_arrow=43;
    const bool loot_has_bar=viewer_law_list::is_bar_pixel(ds_pixel(lower,loot_bar.x,widest_row_of_arrow));
    const int split=loot?tail+(loot_has_bar?78:75):data.laws.box.w+(data.laws.has_bar()?12:10);
    constexpr int law_mark_x=17,law_name_x=27;
    card(canvas,13,48,split-13,130);
    band(canvas,16,50,split-19,125,0xa15b3d);
    band(canvas,16,68,split-19,1,0xd09462);

    int selected=-1,source_x=0,source_y=0,source_w=0;
    const int first=loot?37:7,step=16,rows=loot?5:6;
    if(loot){
        // Both tab controls, their material indicators and the live category
        // wording are kept together on the same header scanlines.
        for(int sy=5;sy<=19;++sy)for(int sx=0;sx<256;++sx){
            const uint32_t p=ds_pixel(lower,sx,sy);
            const int r=(p>>16)&255,g=(p>>8)&255,b=p&255;
            if(r>=115 && r<=164 && g>=44 && g<=82 && b>=24 && b<=49)continue;
            paint(canvas,113+sx,21+sy,p);
        }
        // Selected material tiles protrude above the native tab strip.
        for(int sx=20;sx<237;++sx)if(ds_pixel(lower,sx,4)!=0)
            for(int sy=1;sy<=4;++sy)paint(canvas,113+sx,21+sy,lower[sy*256+sx]);
        hits.map({0,0,256,22},113,21);
        const auto heading=[](uint32_t p){return p==0xc78665;};
        ledger_ink(lower,{15,25,36,10},21,54,canvas,heading);
        ledger_ink(lower,{175,25,59,10},tail,54,canvas,heading);
    }else if(*title){
        label(canvas,data,20,51,data.home_row==5?data.word(viewer_words::privileges,"Privilege"):data.word(viewer_words::laws,"Law"),0x532b23,0x8b4630,0xffdda2);
    }
    for(int i=0;i<rows;++i){
        const int sy=first+i*step,dy=73+i*step;
        const int bx=loot?8:mark_x;
        bool active=false;
        for(int y=sy;y<sy+16 && !active;++y)for(int x=bx;x<bx+10;++x)
            if(ledger_selected_ink(ds_pixel(lower,x,y)) || (loot && ds_pixel(lower,x,y)==0xff7d4d)){active=true;break;}
        if(active){
            const int left=loot?18:law_mark_x;
            band(canvas,left,dy+2,split-5-left,11,0xc66743);
            band(canvas,left+2,dy+1,split-9-left,13,0xc66743);
            selected=i; source_x=loot?36:name_x_on_ds;source_y=sy;source_w=loot?cut-source_x:name_w;
        }
        if(loot){
            ledger_ink(lower,{6,sy,30,16},18,dy,canvas,on_list);
            ledger_ink(lower,{36,sy,cut-36,16},48,dy,canvas,list_type);
            ledger_ink(lower,{175,sy,66,16},tail,dy,canvas,on_list);
            hits.map({6,sy,cut-6,16},18,dy);
            hits.map({175,sy,66,16},tail,dy);
        }else{
            ledger_ink(lower,{mark_x,sy,10,16},law_mark_x,dy,canvas,on_list);
            ledger_ink(lower,{name_x_on_ds,sy,name_w,16},law_name_x,dy,canvas,on_list);
            hits.map({mark_x,sy,10+name_w,16},law_mark_x,dy);
        }
    }
    // A live scrollbar can appear when more entries exist than fit the list.
    if(loot?loot_has_bar:data.laws.has_bar()){
        const Rect bar=loot?loot_bar:Rect{bar_x,first,viewer_law_list::bar_columns,viewer_law_list::bar_rows};
        ledger_ink(lower,bar,split-15,73,canvas,viewer_law_list::is_bar_pixel);
        hits.map(bar,split-15,73);
    }
    const int right=split+(loot?9:7);
    int name_x=right;
    if(!loot && data.assets && data.assets->judge.ok()){
        const auto& judge=data.assets->judge;
        for(int y=0;y<judge.h;++y)for(int x=0;x<judge.w;++x){
            int c=judge.at(x,y);
            if(c)paint(canvas,right+x,50+y,judge.rgb[static_cast<size_t>(c)]);
        }
        name_x+=judge.w+4;
    }
    if(selected>=0){
        int extent=0;
        for(int y=source_y;y<source_y+16;++y)for(int x=0;x<source_w;++x)
            if(on_name(ds_pixel(lower,source_x+x,y)))extent=std::max(extent,x+1);
        if(loot){
            ledger_ink(lower,{21,source_y,15,16},right,58,canvas,on_list);
            name_x+=19;
        }
        const bool below=name_x+extent-(source_x+extent>128)>369;
        if(!*title)ledger_ink(lower,{source_x,source_y,extent,16},21,24,canvas,on_name);
        const int tx=below?right:name_x;
        int top=below?(loot?76:89):60;
        for(int left=0;left<extent;){
            int stop=std::min(extent,left+centre_room(source_x+left,369-tx));
            if(stop<extent){
                int cut_at=stop;
                while(cut_at>left){
                    bool gap=true;
                    for(int y=0;y<16 && gap;++y)gap=!on_name(ds_pixel(lower,source_x+cut_at-1,source_y+y));
                    if(gap)break;
                    --cut_at;
                }
                if(cut_at>left)stop=cut_at;
            }
            for(int y=0;y<16;++y)for(int x=left;x<stop;++x){
                const uint32_t p=ds_pixel(lower,source_x+x,source_y+y);
                if(on_name(p))paint(canvas,tx+x-left,top+y,!list_type(p)?p:(p==0xdfd7cf || p==0xffcf6d)?0x315a50:0xf0dca4);
            }
            left=stop;top+=15;
        }
        const int rule=std::max(91,top+2);
        band(canvas,right,rule,369-right,1,0xc49d62);
        draw_description(right,rule+7);
    }else{
        draw_description(right,62);
    }
    clan_back_pill(lower,canvas,hits);
}
