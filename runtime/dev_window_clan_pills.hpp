#pragma once

// A DS footer meets the side of the screen. Complete its missing cap using
// the opposite cap at the same pixel size. Keep the game's own glyphs.
// `from`: the first row to look for the pill (v0.4.3: Clan Territory's sits higher, at row 112).
inline void clan_back_pill(const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits,int from=168){
    int top=from;
    while(top<192 && (lower[top*256+250]&0xffffffu)!=0x652c0cu)++top;
    if(top==192)return;
    int first=250;
    while(first>216 && (lower[top*256+first-1]&0xffffffu)==0x652c0cu)--first;
    if(first<229 || first>234)return;
    const int source_left=first-7;
    constexpr int dest_x=331,dest_y=182,w=39;
    constexpr int inset[]={7,5,4,3,2,1,1,0,0,0,0,0,0,1,1,2,3,4,5,7};
    for(int j=0;j<20;++j){
        const int edge=inset[j],sy=top+j,touch_y=std::min(sy,191);
        for(int i=edge;i<w-edge;++i){
            const int rim_distance=std::min(i,w-1-i);
            uint32_t color;
            if(sy<192){
                // Only reflect the rim. The letter and arrow are asymmetric.
                const int sx=(i>=w-1-edge-3)?source_left+rim_distance:std::min(source_left+i,255);
                color=lower[sy*256+sx];
            }else{
                // The native screen can end before the bottom shadow rows.
                color=(rim_distance==edge || j==19 || (j==18 && rim_distance==edge+1))?0:
                      (j==18 || rim_distance==edge+1)?0xae5d14:0xe7a634;
            }
            canvas[(dest_y+j)*width+dest_x+i]=color;
        }
        const int count=std::min(w-edge,256-source_left)-edge;
        hits.map({source_left+edge,touch_y,count,1},dest_x+edge,dest_y+j);
        const int tip=w-2*edge-count;
        if(tip>0)hits.map({256-tip,touch_y,tip,1},dest_x+edge+count,dest_y+j);
    }
}

inline void clan_sort_pill(const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits){
    int top=168;
    while(top<192 && (lower[top*256]&0xffffffu)!=0x652c0cu)++top;
    if(top+13>=192 || (lower[(top+1)*256]&0xffffffu)!=0xffcf55u)return;
    // The sort key changes the ink inside this bar. Its continuous top
    // outline after the Y glyph tells us where this particular control ends.
    // An accent on the last letters stands in that row (French).
    int end=24;
    for(int x=24;x<164;++x){
        const uint32_t v=lower[top*256+x]&0xffffffu;
        if(v==0x652c0cu)end=x+1;
        else if(v!=0x3c1c1cu && v!=0xdfd7cfu)break;
    }
    if(end<=24 || end==164)return;
    const int last=end+4;
    constexpr int dest_x=16,dest_y=185,cap=6;
    constexpr int inset[]={5,3,2,1,1,0,0,0,0,1,1,2,3,5};
    for(int j=0;j<14;++j){
        const int sy=top+j,edge=inset[j],right=last-edge;
        for(int i=edge;i<cap;++i){
            canvas[(dest_y+j)*width+dest_x+i]=lower[sy*256+last-i];
        }
        hits.map({0,sy,cap-edge,1},dest_x+edge,dest_y+j);
        copy(lower,{{0,sy,right+1,1},dest_x+cap,dest_y+j},canvas);
        hits.map({0,sy,right+1,1},dest_x+cap,dest_y+j);
    }
}
