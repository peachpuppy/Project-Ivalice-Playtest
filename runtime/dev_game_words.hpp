#pragma once
#include "dev_message_text.hpp"
#include <string>
#include <vector>

// The fixed words on our own pages in the player's language. English keeps the words the pages were drawn with.
// French and Spanish show the game's own word for the same thing. No game text stands here: only its group and number.
// The words come from the player's own asset file (tools/make_widescreen_assets.py), so all of them are there on every
// page. With an older file they are read from the text groups that the game has loaded: a page can need a word whose
// group is not there ("None" on the Items page before the first visit to a shop).
// Where the DS page has the word only as a picture (column heads, Lv., HP), it is written here in our letters, spelled
// as on that picture (owner, Dec 22). Three words are on no DS page: "Select", "was" and "Judge"; they are translated here.
namespace viewer_words {
using Ram=viewer_shop::Ram;
using dev_game_language::Language;
enum Word {system,save,load,config,back,help,close_help,item_list,item_info,hp,mp,
           attack,defense,magick,resistance,move,jump,evasion,speed,
           level,exp,unit_menu,jobs,name,price,worn,held,total,rank,grade,bazaar,
           equipment,abilities,gil,buy,sell,fitting_room,original,item,effects,mvp,
           quest_list,quest_report,territory,primer,loot,privileges,laws,clan_info,rewards,name_character,
           nothing,ap,sort_by,
           auction_records,played,bonuses,first,second,third,coins_1,coins_2,coins_3,coins_5,passes,
           delete_letter,done,select,was,quick_save,judge,count};
// spanish / french: the word on the DS page's picture; none = the word of the text group (0: there is none).
// "" = nothing is written there.
struct Place {uint16_t group,number;const char* english;const char* spanish=nullptr;const char* french=nullptr;};
constexpr Place places[count]={
    {9,28,"System"},{9,29,"Save"},{9,30,"Load"},{9,32,"CONFIG MENU"},{9,183,"Back"},{9,19,"Help"},
    {9,19,"Close Help"}, // the game has no such words: its Help again, on the same button
    {9,151,"Item List"},{9,155,"Item Info"},{9,129,"HP","VT"},{9,130,"MP"}, // the Spanish unit page has another HP than the text file
    {9,131,"Attack","Atq. f\xED" "sico"},{9,132,"Defense","Def. f\xED" "sica"},{9,133,"Magick"},{9,134,"Resistance","Def. m\xE1" "gica"},
    {9,135,"Move"},{9,136,"Jump"},{9,137,"Evasion"},{9,138,"Speed"},
    {0,0,"Lv.","Nv.","Niv."},{0,0,"EXP.","Exp.","Exp."},{0,0,"UNIT MENU","MEN\xDA","MENU"},{0,0,"JOBS","OFICIOS","CLASSES"},
    {0,0,"ITEM","Nombre","NOM"},{0,0,"PRICE","Precio","PRIX"},{0,0,"EQUIPPED","En uso","\xC9QUIP."},{0,0,"HELD","Tienes","STOCK"},
    {0,0,"TOTAL","Total","TOTAL"},{0,0,"RANK","CLASE","RANG"},{0,0,"GRADE","Categor\xED" "a","QUALIT\xC9"},{24,110,"BAZAAR"},
    {0,0,"EQUIPMENT","EQUIPO","\xC9QUIPEMENT"},{0,0,"ABILITIES","HABILIDADES","COMP\xC9TENCES"},{18,14,"Gil"},
    {24,107,"Buy"},{24,108,"Sell"},{24,109,"Fitting Room"},{9,158,"Original Equipment"},
    {0,0,"ITEM","OBJETO","OBJET"},{9,171,"EFFECTS"},{0,0,"MVP","AS","AS"},
    {17,71,"Quest List"},{17,72,"Quest Report"},{17,73,"Clan Territory"},{17,74,"Clan Primer"},{17,75,"Loot"},
    {17,76,"Clan Privileges"},{17,77,"Laws"},{9,27,"Clan Info"},{17,61,"Rewards"},{9,125,"Name your character."},
    {24,0,"None"},{0,0,"AP","","PA"}, // Spanish has no short word for AP, and its DS pages show the number without one
    {0,0,"SORT BY","ORDENACI\xD3N","CLASSER PAR"},
    {16,6,"AUCTION RECORDS"},{7,128,"Played"},{7,129,"Bonuses"},{7,130,"1st"},{7,131,"2nd"},{7,132,"3rd"},
    {7,133,"1-Coin Tokens"},{7,134,"2-Coin Tokens"},{7,135,"3-Coin Tokens"},{7,136,"5-Coin Tokens"},{7,137,"Passes"},
    {0,0,"Delete","Borrar","Effacer"},{0,0,"Done","Aceptar","Valider"},
    {0,0,"Select","Elegir","Choisir"},{0,0,"was ","antes: ","avant : "}, // the item worn until now stands behind it
    {9,113,"Quick Save"},{0,0,"Judge","Juez","Juge"}};

// Read again every picture while their group is loaded, and kept while it is not. The title's Language menu changes the
// language first and loads the texts later: a word read only once would stay in the old language (Load, Dec 22).
struct Store {
    static constexpr int cap=40;
    // The words of the asset file, one list for each language. An entry is the group and the number (two bytes each,
    // the lower byte first) and the word in the panels' own letters.
    std::vector<std::string> spanish_file,french_file;
    Language language=Language::english;
    uint32_t charset=0;
    int wait=0;
    bool known[count]{};
    char text[count][cap]{};
    const char* operator[](Word w)const{return say(w,places[w].english);}
    // english: the page's own spelling (one page has "Held", another "HELD").
    const char* say(Word w,const char* english)const{
        const char* drawn=language==Language::spanish?places[w].spanish:language==Language::french?places[w].french:nullptr;
        return drawn?drawn:known[w]?text[w]:english;
    }
    void update(Ram r){
        const Language now=dev_game_language::read(r.p);
        if(now!=language)change(now);
        if(language==Language::english)return;
        int group=-1,found=-1; // found: is the list of letters there? (asked once, and only when a group is)
        uint32_t data=0;
        for(int w=0;w<count;++w){
            if(!places[w].group)continue;
            if(places[w].group!=group){group=places[w].group;data=viewer_message::group_data(r,group);}
            if(!data)continue;
            if(found<0)found=letters(r);
            if(!found)return;
            char fresh[cap];
            if(read(r,data,places[w].number,fresh)){std::memcpy(text[w],fresh,cap);known[w]=true;}
        }
    }
private:
    void change(Language now){
        language=now;
        charset=0;
        wait=0;
        std::fill(std::begin(known),std::end(known),false);
        if(now==Language::english)return;
        for(const std::string& entry:now==Language::spanish?spanish_file:french_file)take(entry);
    }
    void take(const std::string& entry){
        constexpr size_t head=4;
        if(entry.size()<=head || entry.size()-head>=cap)return;
        const auto number=[&](size_t at){
            return static_cast<uint8_t>(entry[at])+256*static_cast<uint8_t>(entry[at+1]);
        };
        for(int w=0;w<count;++w){
            if(places[w].group!=number(0) || places[w].number!=number(2))continue;
            std::memcpy(text[w],entry.c_str()+head,entry.size()-head+1);
            known[w]=true;
        }
    }
    // The game's list of letters. Finding it is a search through the whole memory: after a failure not every picture.
    bool letters(Ram r){
        if(viewer_shop::charset_ok(r,charset))return true;
        if(wait>0){--wait;return false;}
        charset=viewer_shop::find_charset(r);
        wait=60;
        return charset!=0;
    }
    bool read(Ram r,uint32_t data,int number,char (&out)[cap])const{
        if(number>=r.u16(data))return false;
        const uint32_t entry=data+2+10u*static_cast<uint32_t>(number),length=r.u32(entry),at=data+r.u32(entry+4);
        if(length<2 || length>cap || !r.ok(at,length))return false;
        uint32_t from=0;
        while(from+2<length && r.u8(at+from)>=0xc0)from+=2; // the button's picture in front: a control code of two bytes
        int n=0;
        for(uint32_t i=from;i<length && r.u8(at+i);++i){
            const uint8_t b=r.u8(at+i);
            if(n && b>=0xc0){ // the coin's picture behind a word: the page draws its own
                uint32_t rest=i;
                while(rest+2<length && r.u8(at+rest)>=0xc0)rest+=2;
                if(r.u8(at+rest))return false;
                break;
            }
            const char c=b<0xc0?viewer_shop::charset_char(r,charset,b):'?';
            if(c=='?')return false; // a control code or an unknown letter: not a plain word
            out[n++]=c;
        }
        while(n && out[n-1]==' ')--n;
        if(!n || n>=cap)return false;
        out[n]=0;
        return true;
    }
};
} // namespace viewer_words
