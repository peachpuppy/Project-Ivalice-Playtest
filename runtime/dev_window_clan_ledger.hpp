// Included by the Clan compositor inside viewer_clan. Every crop here is in
// original DS pixels; the final window scaling is shared with the other pages.
#pragma once

inline bool loot_ledger(const uint32_t* lower){
    auto at=[&](int x,int y){return lower[y*256+x]&0xffffffu;};
    if(at(3,26)!=0x1c1004 || at(7,122)!=0xc7823c ||
       at(248,122)!=0xc7823c || at(4,4)!=0)return false;
    // The list can be in place while the material tabs are still sliding.
    // Only take their contents (rows 5..19) once the bottom rim is below
    // the crop. Sampling its span lets individual tab icons overlap it.
    int rim=0;
    for(int x=24;x<=232;x+=16)rim+=at(x,20)==0;
    return rim>=8;
}

inline bool ledger_page(const uint32_t* lower){
    auto at=[&](int x,int y){return lower[y*256+x]&0xffffffu;};
    return loot_ledger(lower) ||
        (at(44,4)==0x3c2814 && at(45,5)==0xcb823c && at(209,11)==0xcb823c &&
         at(45,105)==0xc36538 && at(248,122)==0x963c2c);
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
        const uint32_t pix=lower[(r.y+sy)*256+r.x+sx]&0xffffffu;
        if(keep(pix))canvas[(y+sy)*width+x+sx]=pix;
    }
}

inline void ledger_description(const uint32_t* lower,Rect text,int x,int y,int available,std::vector<uint32_t>& canvas){
    // Adjacent letters share an outline. Spaces leave three empty columns.
    // Wrap runs of ink between those spaces, retaining every native glyph.
    struct Word { Rect src; int x,line; };
    std::vector<Word> words;
    auto row_ink=[&](int row){
        for(int j=text.x;j<text.x+text.w;++j)if(ledger_type_ink(lower[row*256+j]&0xffffffu))return true;
        return false;
    };
    int pen=0,line=0;
    for(int row=text.y;row<text.y+text.h;){
        if(!row_ink(row)){++row;continue;}
        const int first=row;
        while(row<text.y+text.h && row_ink(row))++row;
        std::array<bool,256> ink{};
        for(int j=text.x;j<text.x+text.w;++j)for(int i=first;i<row;++i)
            ink[j]=ink[j] || ledger_type_ink(lower[i*256+j]&0xffffffu);
        int j=text.x;
        while(j<text.x+text.w){
            while(j<text.x+text.w && !ink[j])++j;
            int left=j;
            while(j<text.x+text.w && ink[j])++j;
            while(left<j){
                const int length=std::min(available,j-left);
                if(pen && pen+3+length>available){pen=0;++line;}
                if(pen)pen+=3;
                words.push_back({{left,first,length,row-first},pen,line});
                pen+=length;
                left+=length;
            }
        }
    }
    const int pitch=line?std::min(16,(181-y-12)/line):16;
    for(const auto& word:words)ledger_ink(lower,word.src,x+word.x,y+pitch*word.line,canvas,ledger_type_ink);
}

inline void draw_ledger(const uint32_t*,const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits,const DrawData& data){
    const bool loot=loot_ledger(lower);
    const char* title=loot?"Loot":data.home_row==5?"Clan Privileges":data.home_row==6?"Laws":"";
    if(*title)label(canvas,data,21,23,title,0x532b23,0x8b4630,0xffdda2);
    const auto on_list=[](uint32_t pix){return !ledger_ground(pix);};
    const auto list_type=[](uint32_t pix){return ledger_type_ink(pix) || ledger_selected_ink(pix);};
    // Use the full width that an item name actually needs, while fitting the
    // original HELD/RANK glyphs and all quantities alongside it.
    int cut=112;
    if(loot)for(int sy=37;sy<119;++sy)for(int sx=cut;sx<176;++sx)
        if(ledger_type_ink(lower[sy*256+sx]&0xffffffu))cut=sx+1;
    const int tail=loot?cut+11:0;
    const int split=loot?tail+75:176;
    card(canvas,13,48,split-13,130);
    band(canvas,16,50,split-19,125,0xa15b3d);
    band(canvas,16,68,split-19,1,0xd09462);

    int selected=-1,source_x=0,source_y=0,source_w=0;
    const int first=loot?37:7,step=16,rows=loot?5:6;
    if(loot){
        // Both tab controls, their material indicators and the live category
        // wording are kept together on the same header scanlines.
        for(int sy=5;sy<=19;++sy)for(int sx=0;sx<256;++sx){
            const uint32_t p=lower[sy*256+sx]&0xffffffu;
            const int r=(p>>16)&255,g=(p>>8)&255,b=p&255;
            if(r>=115 && r<=164 && g>=44 && g<=82 && b>=24 && b<=49)continue;
            canvas[(21+sy)*width+113+sx]=p;
        }
        // Selected material tiles protrude above the native tab strip.
        for(int sx=20;sx<236;++sx)if((lower[4*256+sx]&0xffffffu)!=0)
            for(int sy=1;sy<=4;++sy)canvas[(21+sy)*width+113+sx]=lower[sy*256+sx];
        hits.map({0,0,256,22},113,21);
        const auto heading=[](uint32_t p){return p==0xc78665;};
        ledger_ink(lower,{15,25,36,10},21,54,canvas,heading);
        ledger_ink(lower,{174,25,59,10},tail,54,canvas,heading);
    }else if(*title){
        label(canvas,data,20,51,data.home_row==5?"Privilege":"Law",0x532b23,0x8b4630,0xffdda2);
    }
    for(int i=0;i<rows;++i){
        const int sy=first+i*step,dy=73+i*step;
        const int bx=loot?8:49;
        bool active=false;
        for(int y=sy;y<sy+16 && !active;++y)for(int x=bx;x<bx+10;++x)
            if(ledger_selected_ink(lower[y*256+x]&0xffffffu) || (loot && (lower[y*256+x]&0xffffffu)==0xff7d4d)){active=true;break;}
        if(active){
            band(canvas,18,dy+2,split-23,11,0xc66743);
            band(canvas,20,dy+1,split-27,13,0xc66743);
            selected=i; source_x=loot?36:59;source_y=sy;source_w=loot?cut-source_x:145;
        }
        if(loot){
            ledger_ink(lower,{6,sy,30,16},18,dy,canvas,on_list);
            ledger_ink(lower,{36,sy,cut-36,16},48,dy,canvas,list_type);
            ledger_ink(lower,{174,sy,66,16},tail,dy,canvas,on_list);
            hits.map({6,sy,cut-6,16},18,dy);
            hits.map({174,sy,66,16},tail,dy);
        }else{
            ledger_ink(lower,{49,sy,10,16},19,dy,canvas,on_list);
            ledger_ink(lower,{59,sy,145,16},29,dy,canvas,list_type);
            hits.map({49,sy,155,16},19,dy);
        }
    }
    // A live scrollbar can appear when more entries exist than fit the list.
    if(loot){
        ledger_ink(lower,{240,37,7,82},split-9,73,canvas,on_list);
        hits.map({240,37,7,82},split-9,73);
    }else{
        ledger_ink(lower,{204,7,4,96},split-7,73,canvas,on_list);
        hits.map({204,7,4,96},split-7,73);
    }
    const int right=split+9;
    int name_x=right;
    if(!loot && data.assets && data.assets->judge.ok()){
        const auto& judge=data.assets->judge;
        for(int y=0;y<judge.h;++y)for(int x=0;x<judge.w;++x){
            int c=judge.at(x,y);
            if(c)canvas[(50+y)*width+right+x]=judge.rgb[static_cast<size_t>(c)];
        }
        name_x+=judge.w+4;
    }
    if(selected>=0){
        int extent=0;
        for(int y=source_y;y<source_y+16;++y)for(int x=0;x<source_w;++x)
            if(list_type(lower[y*256+source_x+x]&0xffffffu))extent=std::max(extent,x+1);
        if(loot){
            ledger_ink(lower,{21,source_y,15,16},right,58,canvas,on_list);
            name_x+=19;
        }
        const bool below=name_x+extent>369;
        if(!*title)ledger_ink(lower,{source_x,source_y,extent,16},21,24,canvas,list_type);
        const int tx=below?right:name_x;
        int top=below?(loot?76:89):60;
        for(int left=0;left<extent;){
            int stop=std::min(extent,left+369-tx);
            if(stop<extent){
                int cut_at=stop;
                while(cut_at>left){
                    bool gap=true;
                    for(int y=0;y<16 && gap;++y)gap=!list_type(lower[(source_y+y)*256+source_x+cut_at-1]&0xffffffu);
                    if(gap)break;
                    --cut_at;
                }
                if(cut_at>left)stop=cut_at;
            }
            for(int y=0;y<16;++y)for(int x=left;x<stop;++x){
                const uint32_t p=lower[(source_y+y)*256+source_x+x]&0xffffffu;
                if(list_type(p))canvas[(top+y)*width+tx+x-left]=(p==0xdfd7cf || p==0xffcf6d)?0x315a50:0xf0dca4;
            }
            left=stop;top+=15;
        }
        const int rule=std::max(91,top+2);
        band(canvas,right,rule,369-right,1,0xc49d62);
        ledger_description(lower,loot?Rect{6,129,243,48}:Rect{5,115,245,49},right,rule+7,369-right,canvas);
    }else{
        ledger_description(lower,loot?Rect{6,129,243,48}:Rect{5,115,245,49},right,62,369-right,canvas);
    }
    clan_back_pill(lower,canvas,hits);
}
