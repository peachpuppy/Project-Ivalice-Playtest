#include "dev_auction_bidding.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace viewer_auction_bidding;
static void check(bool good,int line){
    if(!good){std::fprintf(stderr,"Auction bidding card check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

// The words PASS and Retire in the three languages, at the columns measured on the DS, stand whole in the middle of their
// buttons. The colon that Spanish has before the word is left out.
static void test_button_words_in_every_language() {
    constexpr uint32_t ground = 0xaaa2c3, surround = 0x69519a, board_ground = 0x493879, ink = 0x000000, brown = 0x381818;
    struct Words {
        int key, pass, pass_width, retire, retire_width;
        bool colon;
    };
    for (const Words& word : {Words{216, 213, 22, 184, 26, false}, Words{218, 210, 31, 184, 50, false},
                              Words{218, 213, 26, 190, 45, true}}) {
        Canvas arena(256 * 192, 0x204060), board(256 * 192, board_ground);
        const auto fill = [&](int x, int y, int columns, int rows, uint32_t colour) {
            for (int j = 0; j < rows; ++j) {
                std::fill_n(board.begin() + (y + j) * 256 + x, columns, colour);
            }
        };
        fill(200, 10, 48, 50, surround);
        fill(word.key - 1, 10, 18, 50, ground);
        fill(word.key, 20, 17, 11, ink);
        fill(word.pass, 33, word.pass_width, 9, ink);
        fill(word.retire, 179, word.retire_width, 10, brown);
        if (word.colon) {
            fill(184, 181, 3, 8, brown);
        }
        Card card;
        card.draw(arena.data(), board.data());
        const auto extent = [&](Rect in, uint32_t colour) {
            int first = viewer_clan::width, last = -1;
            for (int y = in.y; y < in.y + in.h; ++y) {
                for (int x = in.x; x < in.x + in.w; ++x) {
                    if (card.canvas[y * viewer_clan::width + x] == colour) {
                        first = std::min(first, x);
                        last = std::max(last, x);
                    }
                }
            }
            return Rect{first, 0, last - first + 1, 0};
        };
        const auto in_the_middle = [](Rect shown, Rect slot, int columns) {
            return shown.w == columns && shown.x == slot.x + (slot.w - columns) / 2;
        };
        CHECK(in_the_middle(extent({pass_slot.x, 190, pass_slot.w, 11}, ink), pass_slot, 17));
        CHECK(in_the_middle(extent({pass_slot.x, 201, pass_slot.w, 10}, ink), pass_slot, word.pass_width));
        CHECK(in_the_middle(extent({retire_slot.x, 201, retire_slot.w, 10}, brown), retire_slot, word.retire_width));
    }
}

int main(){
    test_button_words_in_every_language();
    constexpr int native_w=256,wide_w=viewer_clan::width;
    Canvas upper(native_w*192,0x204060),lower(native_w*192,0x493879);
    // Authored markers near all corners of the full animated plane (including
    // a marker at the furthest right of the timer and a cleared roster lane).
    upper[0]=0x245786;upper[255]=0x171934;upper[191*256]=0x1000ef;
    upper.back()=0xff0030;
    for(int i=0;i<4;++i){
        const auto coin=drawing::tokens[i],key=drawing::faces[i];
        lower[(coin.y+2)*256+coin.x+3]=0x55aaff+i;
        lower[(key.y+3)*256+key.x+1]=0x665533+i;
    }
    for(int row=0;row<4;++row){
        const int sy=81+row*16;
        lower[(sy+3)*256+17]=drawing::cream;
        lower[(sy+4)*256+144]=drawing::orange;
    }
    Card card;
    CHECK(card.canvas.empty() && card.key_at(319,8)==0);
    card.draw(upper.data(),lower.data());
    CHECK(card.canvas.size()==wide_w*viewer_clan::height && card.hits.pieces.empty());
    for(int y=0;y<192;++y)for(int x=0;x<256;++x)
        CHECK(card.canvas[(19+y)*wide_w+4+x]==upper[y*256+x]);
    CHECK(card.canvas[(32-1+3)*wide_w+271]==drawing::cream);
    CHECK(card.canvas[(32+11+2)*wide_w+274]==0xffdc9a);
    CHECK(card.canvas[(32+4*26+11+2)*wide_w+274]!=0xffdc9a);
    for(unsigned i=0;i<4;++i){
        const auto s=face_slots[i];
        CHECK(card.key_at(s.x+s.w/2,s.y+s.h/2)==native_positions[i]);
    }
    CHECK(card.key_at(284,201)==DEV_BUTTON_R && card.key_at(340,199)==DEV_BUTTON_START);
    CHECK(card.key_at(85,100)==0 && card.key_at(377,191)==0);
    FaceKeys pad{DEV_BUTTON_X,0,DEV_BUTTON_B,DEV_BUTTON_A};
    card.draw(upper.data(),lower.data(),pad,true);
    for(unsigned i=0;i<4;++i){
        const auto s=face_slots[i];
        CHECK(card.key_at(s.x+11,s.y+6)==pad[i]);
        if(!pad[i])continue;
        const int k=drawing::token_index(pad[i]);
        const auto coin=drawing::tokens[k];
        const int x=s.x+(s.w-coin.w)/2+3,y=s.y+(s.h-coin.h)/2+2;
        CHECK(card.canvas[y*wide_w+x]==static_cast<uint32_t>(0x55aaff+k));
    }
    FaceKeys duplicate{DEV_BUTTON_X,DEV_BUTTON_Y,DEV_BUTTON_Y,0};
    card.draw(upper.data(),lower.data(),duplicate,true);
    CHECK(card.key_at(285,14)==DEV_BUTTON_Y && card.key_at(350,14)==DEV_BUTTON_Y && card.key_at(319,26)==0);
    // The game has already darkened the source. Only the reconstructed chrome
    // and the redrawn numeric ink should receive the lower screen's fade.
    for(auto& p:lower)p=drawing::shade(p,8);
    for(auto& p:upper)p=drawing::shade(p,3);
    card.draw_transition(upper.data(),lower.data(),3,8,pad,true);
    CHECK(card.canvas[19*wide_w+4]==upper.front());
    CHECK(card.canvas[(32+11+2)*wide_w+274]==drawing::shade(0xffdc9a,8));
    CHECK(card.key_at(319,8)==0 && card.key_at(284,201)==0);
    card.draw_transition(upper.data(),lower.data(),3,0);
    CHECK(card.canvas[19*wide_w+4]==upper.front() && card.canvas[7*wide_w+200]==0);
    card.draw_transition(upper.data(),lower.data(),-1,8);
    CHECK(card.canvas.empty() && card.key_at(319,8)==0);
    card.draw(upper.data(),lower.data());
    std::fill(lower.begin(),lower.end(),0);
    lower[112*256+85]=0xffe169;
    card.draw_modal(lower.data());
    CHECK(card.canvas[(12+112)*wide_w+64+85]==0xffe169);
    CHECK(std::count(card.canvas.begin(),card.canvas.end(),0xffe169u)==1);
    CHECK(card.canvas.front()==0 && card.canvas.back()==0);
    CHECK(card.key_at(319,8)==0 && card.key_at(284,201)==0 && card.hits.pieces.empty());

    // v0.4.3 gap 8, the lot preview: the DS lower screen (Take Part / Skip over the area map) in
    // the arena, this round's board read from the DS upper screen beside it, no Retire button.
    Canvas lot(native_w*192,0x8a5030),board(native_w*192,0x493879);
    lot[0]=0x123456;lot.back()=0x654321;
    for(int i=0;i<4;++i){
        const auto coin=drawing::tokens[i];
        board[(coin.y+2)*256+coin.x+3]=0x55aaff+i;
    }
    for(int row=0;row<4;++row){
        const int sy=81+row*16;
        board[(sy+3)*256+17]=drawing::cream;
        board[(sy+4)*256+144]=drawing::orange;
    }
    board[(179+4)*256+150]=0xabcdef; // START / Retire ink: must not be copied in the preview
    Card live;live.draw(lot.data(),board.data());
    card.draw_preview(lot.data(),board.data(),16);
    CHECK(card.canvas.size()==wide_w*viewer_clan::height);
    for(int y=0;y<192;++y)for(int x=0;x<256;++x)
        CHECK(card.canvas[(19+y)*wide_w+4+x]==lot[y*256+x]);
    CHECK(card.canvas[(32-1+3)*wide_w+271]==drawing::cream);       // a clan row
    CHECK(card.canvas[(32+11+2)*wide_w+274]==0xffdc9a);             // its token count
    CHECK(std::count(card.canvas.begin(),card.canvas.end(),0xabcdefu)==0);
    CHECK(std::count(live.canvas.begin(),live.canvas.end(),0xabcdefu)==1);
    // Retire's place is plain card paper; PASS keeps its button.
    const auto& rs=retire_slot;
    CHECK(card.canvas[(rs.y+rs.h/2)*wide_w+rs.x+rs.w/2]!=live.canvas[(rs.y+rs.h/2)*wide_w+rs.x+rs.w/2]);
    CHECK(card.canvas[(rs.y+rs.h/2)*wide_w+rs.x+rs.w/2]==0xe8cc90); // the card's inner paper
    CHECK(card.canvas[(pass_slot.y+2)*wide_w+pass_slot.x+pass_slot.w/2]==live.canvas[(pass_slot.y+2)*wide_w+pass_slot.x+pass_slot.w/2]);
    // No live token, PASS or Retire buttons; taps on the arena reach the lower screen.
    for(unsigned i=0;i<4;++i)CHECK(card.key_at(face_slots[i].x+face_slots[i].w/2,face_slots[i].y+8)==0);
    CHECK(card.key_at(284,201)==0 && card.key_at(340,199)==0);
    CHECK(card.hits.pieces.size()==1);
    const auto tap=viewer_clan::touch(card.hits,wide_w,viewer_clan::height,4+120,19+90);
    CHECK(tap.x==120 && tap.y==192+90);
    CHECK(viewer_clan::touch(card.hits,wide_w,viewer_clan::height,300,100).x<0); // the board is not a stylus area
    // Fading in or out: the board's chrome follows the board's light; no taps until it is lit.
    std::vector<uint32_t> dim(board);for(auto& v:dim)v=drawing::shade(v,6);
    card.draw_preview(lot.data(),dim.data(),6);
    CHECK(card.hits.pieces.empty() && card.canvas[(19)*wide_w+4]==lot.front());
    CHECK(card.canvas[(32+11+2)*wide_w+274]==drawing::shade(0xffdc9a,6));
    card.draw_preview(lot.data(),board.data(),0);
    CHECK(card.canvas[7*wide_w+200]==0 && card.canvas[19*wide_w+4]==lot.front());
    card.draw_preview(nullptr,board.data(),16);
    CHECK(card.canvas.empty() && card.hits.pieces.empty());

    // v0.4.7: a round the player sits out. The DS upper screen in the arena, the board beside it.
    std::fill(board.begin()+179*256,board.begin()+190*256,0x493879);
    for(int row=4;row<6;++row){ // six clans
        const int sy=81+row*16;
        board[(sy+3)*256+17]=drawing::cream;board[(sy+4)*256+144]=drawing::orange;
    }
    board[(81+3)*256+15+100]=drawing::cream;                       // the end of the longest clan name
    card.draw_watch(lot.data(),board.data(),16);
    for(int y=0;y<192;++y)for(int x=0;x<256;++x)
        CHECK(card.canvas[(19+y)*wide_w+4+x]==lot[y*256+x]);
    for(int row=0;row<6;++row){
        CHECK(card.canvas[(32+row*26-1+3)*wide_w+271]==drawing::cream);
        CHECK(card.canvas[(32+row*26+11+2)*wide_w+274]==0xffdc9a);
    }
    CHECK(card.canvas[(32-1+3)*wide_w+269+100]==drawing::cream);
    CHECK(card.canvas[(rs.y+rs.h/2)*wide_w+rs.x+rs.w/2]==0xe8cc90); // no Retire on the DS board either
    CHECK(card.key_at(284,201)==0 && card.key_at(340,199)==0);
    // Numbers are read from this picture's board, never kept.
    board[(81+4)*256+144]=0x200830;board[(81+4)*256+146]=drawing::orange;
    card.draw_watch(lot.data(),board.data(),16);
    CHECK(card.canvas[(32+11+2)*wide_w+274]!=0xffdc9a && card.canvas[(32+11+2)*wide_w+276]==0xffdc9a);
    // A tap reaches the same button on the DS board, and nothing else.
    const auto at=[&](int x,int y){return viewer_clan::touch(card.hits,wide_w,viewer_clan::height,x,y);};
    for(unsigned i=0;i<4;++i){
        const auto t=at(face_slots[i].x+11,face_slots[i].y+8);
        CHECK(drawing::faces[drawing::token_index(native_positions[i])].contains(t.x,t.y-192));
    }
    CHECK(at(pass_slot.x+pass_slot.w/2,pass_slot.y+12).x>=212 && at(pass_slot.x+pass_slot.w/2,pass_slot.y+12).y<192+44);
    CHECK(at(120,100).x<0 && at(300,100).x<0 && at(340,201).x<0);
    // Passed in the middle: Retire stays as long as the DS board has it.
    for(int y=180;y<188;++y)for(int x=140;x<150;++x)board[y*256+x]=0xabcdef;
    card.draw_watch(lot.data(),board.data(),16);
    CHECK(std::count(card.canvas.begin(),card.canvas.end(),0xabcdefu)==80);
    CHECK(at(340,201).x>=136 && at(340,201).y>=192+177);
    // Fading: chrome and numbers at the game's light, no targets.
    dim=board;for(auto& v:dim)v=drawing::shade(v,6);
    card.draw_watch(lot.data(),dim.data(),6);
    CHECK(card.hits.pieces.empty() && card.canvas[(32+26+11+2)*wide_w+274]==drawing::shade(0xffdc9a,6));
    // The longest area name (114 pixels from x 8) is whole, beside ROUND n/3 and TOKEN LIST.
    for(int y=11;y<23;++y)for(int x:{13,53,62,87})board[y*256+x]=drawing::orange;
    for(int x=8;x<122;++x)board[30*256+x]=drawing::cream;
    for(int x=20;x<83;++x)board[70*256+x]=drawing::orange;
    card.draw(upper.data(),board.data());
    int name=0,round=0,list=0;
    for(int x=6;x<259;++x){
        name+=card.canvas[8*wide_w+x]==drawing::cream;
        round+=card.canvas[6*wide_w+x]==0xffdb8b && x<77;
        list+=card.canvas[9*wide_w+x]==0xffdb8b && x>=196;
    }
    CHECK(name==114 && round==4 && list==63);
    // The longest French name ends with its outline in column 110; it still stands beside the whole round number.
    std::fill_n(board.begin()+30*256+8,120,0x301869);
    board[30*256+110]=drawing::outline;
    card.draw(upper.data(),board.data());
    CHECK(card.canvas[8*wide_w+196]==drawing::outline);
}
