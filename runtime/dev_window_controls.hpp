#pragma once
/* Original, portable player controls for the development viewers:
 *   - an optional controls file (IVALICE_DEV_CONTROLS=<path>) that remaps the
 *     keyboard keys and gamepad buttons of each of the 12 DS buttons;
 *   - "hold Esc to quit" timing (a single press no longer ends the session).
 * Pure parsing and table building; the Win32 and SDL viewers only translate
 * their native key codes through the tables built here. Nothing in this file
 * is used by headless runs, which never create a viewer.
 *
 * File format (plain text, UTF-8; see docs/CONTROLS.md):
 *   # comment            (a '#' or ';' starts a comment anywhere on a line)
 *   [any section]        ignored, so INI editors are happy
 *   A = Z, A             DS button = keyboard keys, comma separated
 *   pad.A = South        DS button = gamepad buttons, by position
 *   Select = none        "none" leaves that DS button without keys/buttons
 * Names are case-insensitive. A line replaces the default list of that one
 * DS button; buttons the file does not mention keep their defaults. A line
 * with any unknown name is rejected as a whole (that button keeps its
 * default) and reported. No file means exactly the built-in mapping.
 *
 * DS buttons: A B X Y L R Start Select Up Down Left Right.
 * Keys: A-Z, 0-9, F1-F9, F12, Up Down Left Right, Enter, Space, Backspace,
 *       Shift, Ctrl, Insert Delete Home End PageUp PageDown, Num0-Num9,
 *       Comma Period Slash Semicolon Quote LeftBracket RightBracket Minus
 *       Equals Backslash Backquote.
 *   Reserved for the viewer (not allowed): Esc (hold to quit), Tab (fast-
 *   forward), I (both DS screens), J (objective panel or Clan page), F11
 *   (full screen), and F2, which does nothing. F10 and Alt are left to
 *   Windows' own menu handling.
 * Pad (by position; Xbox and PlayStation names both work):
 *   South/Cross, East/Circle, West/Square, North/Triangle, L1/LB, R1/RB,
 *   L2/LT, R2/RT, Start/Options/Menu, Select/Back/Create/Share/View,
 *   DUp DDown DLeft DRight (or Up Down Left Right).
 *   Reserved: L3 (as J) and R3 (as I). The left stick always also moves
 *   the D-pad.
 * Save states (keyboard only): SaveState = F5, LoadState = F8 by default;
 *   "SaveState = F6" rebinds, "none" turns the key off. The menu bar's
 *   State menu always works. Lines are written only when they differ from
 *   the defaults, so older files read unchanged. */
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "dev_input.h"
#include "dev_window_gamepad.hpp"

namespace viewer_controls {

// ---------------------------------------------------------------- hold Esc
// Esc must be held this long to end the session; releasing earlier cancels.
// Closing the window (X button / Alt+F4) still ends it at once.
template<class Clock=std::chrono::steady_clock>
struct QuitHold {
    static constexpr std::chrono::milliseconds hold{1500};
    bool held=false;
    typename Clock::time_point since{};
    void press(typename Clock::time_point now){if(!held){held=true;since=now;}} // key repeats keep the start
    void release(){held=false;}
    bool due(typename Clock::time_point now) const{return held && now-since>=hold;}
    // 0..1 for the on-screen bar.
    double progress(typename Clock::time_point now) const{
        if(!held)return 0.0;
        const double f=std::chrono::duration<double>(now-since).count()/std::chrono::duration<double>(hold).count();
        return f<0.0?0.0:f>1.0?1.0:f;
    }
};
inline const char* quit_hold_text(){return "Keep holding Esc to quit";}

// ---------------------------------------------------------------- names
struct KeyName {const char* name;uint8_t vk;uint16_t sdl1,sdl2;}; // Win32 virtual key; SDL scancode(s) (0 = none)
// Win32 VK values and SDL scancodes (USB HID usage ids) are fixed numbers,
// written out here so this header stays portable and testable anywhere.
inline const std::vector<KeyName>& key_names(){
    static const std::vector<KeyName> table=[]{
        std::vector<KeyName> t;
        static const char* letters[26]={"A","B","C","D","E","F","G","H","I","J","K","L","M","N","O","P","Q","R","S","T","U","V","W","X","Y","Z"};
        for(unsigned i=0;i<26;++i)t.push_back({letters[i],static_cast<uint8_t>('A'+i),static_cast<uint16_t>(4+i),0});
        static const char* digits[10]={"0","1","2","3","4","5","6","7","8","9"};
        for(unsigned i=0;i<10;++i)t.push_back({digits[i],static_cast<uint8_t>('0'+i),static_cast<uint16_t>(i==0?39:29+i),0});
        static const char* numpad[10]={"Num0","Num1","Num2","Num3","Num4","Num5","Num6","Num7","Num8","Num9"};
        for(unsigned i=0;i<10;++i)t.push_back({numpad[i],static_cast<uint8_t>(0x60+i),static_cast<uint16_t>(i==0?98:88+i),0});
        static const char* fkeys[12]={"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12"};
        for(unsigned i=0;i<12;++i)t.push_back({fkeys[i],static_cast<uint8_t>(0x70+i),static_cast<uint16_t>(58+i),0});
        const KeyName rest[]={
            {"Up",0x26,82,0},{"Down",0x28,81,0},{"Left",0x25,80,0},{"Right",0x27,79,0},
            {"Enter",0x0D,40,0},{"Space",0x20,44,0},{"Backspace",0x08,42,0},
            {"Shift",0x10,225,229},{"Ctrl",0x11,224,228},
            {"Insert",0x2D,73,0},{"Delete",0x2E,76,0},{"Home",0x24,74,0},{"End",0x23,77,0},
            {"PageUp",0x21,75,0},{"PageDown",0x22,78,0},
            {"Comma",0xBC,54,0},{"Period",0xBE,55,0},{"Slash",0xBF,56,0},{"Semicolon",0xBA,51,0},
            {"Quote",0xDE,52,0},{"LeftBracket",0xDB,47,0},{"RightBracket",0xDD,48,0},{"Minus",0xBD,45,0},
            {"Equals",0xBB,46,0},{"Backslash",0xDC,49,0},{"Backquote",0xC0,53,0},
        };
        for(const KeyName& k:rest)t.push_back(k);
        return t;
    }();
    return table;
}
inline bool same_name(const std::string& a,const char* b){
    size_t i=0;
    for(;i<a.size() && b[i];++i){
        char x=a[i],y=b[i];
        if(x>='a' && x<='z')x=static_cast<char>(x-'a'+'A');
        if(y>='a' && y<='z')y=static_cast<char>(y-'a'+'A');
        if(x!=y)return false;
    }
    return i==a.size() && !b[i];
}
// Viewer keys: a DS button cannot use them. Returns the viewer's use, or null.
inline const char* reserved_key(const std::string& name){
    static const char* const table[][2]={{"Esc","hold to quit"},{"Escape","hold to quit"},{"Tab","fast-forward"},
        {"I","both DS screens"},{"J","objective panel or Clan page"},{"F2","no action"},{"F11","full screen"},
        {"F10","Windows menu key"},{"Alt","Windows menu key"}};
    for(const auto& r:table)if(same_name(name,r[0]))return r[1];
    return nullptr;
}
inline int find_key(const std::string& name){
    if(reserved_key(name))return -1;
    const auto& t=key_names();
    for(size_t i=0;i<t.size();++i)if(same_name(name,t[i].name))return static_cast<int>(i);
    static const char* const alias[][2]={{"Return","Enter"},{"Control","Ctrl"},{"Del","Delete"},{"Ins","Insert"},
        {"PgUp","PageUp"},{"PgDn","PageDown"},{"Apostrophe","Quote"},{"Grave","Backquote"},{"Plus","Equals"}};
    for(const auto& a:alias)if(same_name(name,a[0]))return find_key(a[1]);
    return -1;
}
struct PadName {const char* name;uint32_t bit;};
inline uint32_t find_pad(const std::string& name){
    static const PadName table[]={
        {"South",viewer_pad::PAD_CROSS},{"Cross",viewer_pad::PAD_CROSS},
        {"East",viewer_pad::PAD_CIRCLE},{"Circle",viewer_pad::PAD_CIRCLE},
        {"West",viewer_pad::PAD_SQUARE},{"Square",viewer_pad::PAD_SQUARE},
        {"North",viewer_pad::PAD_TRIANGLE},{"Triangle",viewer_pad::PAD_TRIANGLE},
        {"L1",viewer_pad::PAD_L1},{"LB",viewer_pad::PAD_L1},{"R1",viewer_pad::PAD_R1},{"RB",viewer_pad::PAD_R1},
        {"L2",viewer_pad::PAD_L2},{"LT",viewer_pad::PAD_L2},{"R2",viewer_pad::PAD_R2},{"RT",viewer_pad::PAD_R2},
        {"Start",viewer_pad::PAD_OPTIONS},{"Options",viewer_pad::PAD_OPTIONS},{"Menu",viewer_pad::PAD_OPTIONS},
        {"Select",viewer_pad::PAD_CREATE},{"Back",viewer_pad::PAD_CREATE},{"Create",viewer_pad::PAD_CREATE},
        {"Share",viewer_pad::PAD_CREATE},{"View",viewer_pad::PAD_CREATE},
        {"DUp",viewer_pad::PAD_UP},{"Up",viewer_pad::PAD_UP},{"DDown",viewer_pad::PAD_DOWN},{"Down",viewer_pad::PAD_DOWN},
        {"DLeft",viewer_pad::PAD_LEFT},{"Left",viewer_pad::PAD_LEFT},{"DRight",viewer_pad::PAD_RIGHT},{"Right",viewer_pad::PAD_RIGHT},
    };
    for(const PadName& p:table)if(same_name(name,p.name))return p.bit;
    return 0;
}
// DS button names in DEV_BUTTON_* bit order (bit i = 1u<<i).
inline const char* ds_name(unsigned bit){
    static const char* const names[12]={"A","B","Select","Start","Right","Left","Up","Down","R","L","X","Y"};
    return bit<12?names[bit]:"?";
}
inline int find_ds(const std::string& name){
    for(unsigned bit=0;bit<12;++bit)if(same_name(name,ds_name(bit)))return static_cast<int>(bit);
    return -1;
}
// Keyboard rows of Map::keys: the 12 DS buttons, then two viewer actions
// (player save states). Actions have keys only, no gamepad buttons.
constexpr unsigned KEY_ROWS=14,ROW_SAVE_STATE=12,ROW_LOAD_STATE=13;
inline const char* row_name(unsigned row){ // as written in the file
    return row<12?ds_name(row):row==ROW_SAVE_STATE?"SaveState":row==ROW_LOAD_STATE?"LoadState":"?";
}
inline std::string row_label(unsigned row){ // as shown to the player
    return row<12?std::string("DS ")+ds_name(row):row==ROW_SAVE_STATE?std::string("Save state"):std::string("Load state");
}
inline int find_row(const std::string& name){
    const int ds=find_ds(name);if(ds>=0)return ds;
    for(unsigned row=12;row<KEY_ROWS;++row)if(same_name(name,row_name(row)))return static_cast<int>(row);
    return -1;
}

// Canonical name of one pad position bit (what the file and the dialog show).
inline const char* pad_name(uint32_t bit){
    switch(bit){
    case viewer_pad::PAD_CROSS:return "South";case viewer_pad::PAD_CIRCLE:return "East";
    case viewer_pad::PAD_SQUARE:return "West";case viewer_pad::PAD_TRIANGLE:return "North";
    case viewer_pad::PAD_L1:return "L1";case viewer_pad::PAD_R1:return "R1";
    case viewer_pad::PAD_L2:return "L2";case viewer_pad::PAD_R2:return "R2";
    case viewer_pad::PAD_OPTIONS:return "Start";case viewer_pad::PAD_CREATE:return "Select";
    case viewer_pad::PAD_UP:return "DUp";case viewer_pad::PAD_DOWN:return "DDown";
    case viewer_pad::PAD_LEFT:return "DLeft";case viewer_pad::PAD_RIGHT:return "DRight";
    default:return nullptr; // L3/R3 (viewer), PS, touchpad, mute: not assignable
    }
}
inline std::string describe_pad(uint32_t mask){
    // Display order: face buttons, shoulders, Start/Select, D-pad.
    static const uint32_t order[]={viewer_pad::PAD_CROSS,viewer_pad::PAD_CIRCLE,viewer_pad::PAD_SQUARE,viewer_pad::PAD_TRIANGLE,
        viewer_pad::PAD_L1,viewer_pad::PAD_R1,viewer_pad::PAD_L2,viewer_pad::PAD_R2,viewer_pad::PAD_OPTIONS,viewer_pad::PAD_CREATE,
        viewer_pad::PAD_UP,viewer_pad::PAD_DOWN,viewer_pad::PAD_LEFT,viewer_pad::PAD_RIGHT};
    std::string out;
    for(uint32_t bit:order)if(mask&bit){if(!out.empty())out+=", ";out+=pad_name(bit);}
    return out.empty()?"none":out;
}
// Win32 virtual key -> key_names() index (-1: not usable). Reserved keys
// (reserved_vk) are reported by the caller before this lookup.
inline int find_key_vk(unsigned vk){
    const auto& t=key_names();
    for(size_t i=0;i<t.size();++i)if(t[i].vk==vk && !reserved_key(t[i].name))return static_cast<int>(i);
    return -1;
}
// Viewer keys by Win32 virtual key (Esc, Tab, I, J, F2, F10, F11, Alt).
inline const char* reserved_vk(unsigned vk){
    switch(vk){
    case 0x1B:return "hold to quit";case 0x09:return "fast-forward";case 'I':return "both DS screens";
    case 'J':return reserved_key("J");case 0x71:return reserved_key("F2");case 0x7A:return "full screen";
    case 0x79:case 0x12:return "Windows menu key";
    default:return nullptr;
    }
}

// ---------------------------------------------------------------- the map
struct Map {
    std::array<std::vector<int>,KEY_ROWS> keys; // key_names() indices per DS button, then the actions
    viewer_pad::PadMap pad;
    Map(){
        // Today's built-in keyboard mapping (unchanged from v0.1), then save/load state.
        const char* const defaults[KEY_ROWS]={"Z,A","X,B","Shift","Enter","Right","Left","Up","Down","W","Q","S","Y","F5","F8"};
        for(unsigned bit=0;bit<KEY_ROWS;++bit){
            std::string list=defaults[bit],item;
            for(size_t i=0;i<=list.size();++i){
                if(i==list.size() || list[i]==','){keys[bit].push_back(find_key(item));item.clear();}
                else item+=list[i];
            }
        }
    }
    // Win32 virtual key (0..255) -> DS button bits.
    std::array<uint32_t,256> win32_table() const{
        std::array<uint32_t,256> t{};
        for(unsigned bit=0;bit<12;++bit)for(int k:keys[bit])t[key_names()[static_cast<size_t>(k)].vk]|=1u<<bit;
        return t;
    }
    // Win32 virtual key -> viewer action (0 none, else row-11: 1 save state, 2 load state).
    std::array<uint8_t,256> win32_actions() const{
        std::array<uint8_t,256> t{};
        for(unsigned row=12;row<KEY_ROWS;++row)for(int k:keys[row])t[key_names()[static_cast<size_t>(k)].vk]=static_cast<uint8_t>(row-11);
        return t;
    }
    // SDL scancode -> viewer action, as above.
    std::array<uint8_t,512> sdl_actions() const{
        std::array<uint8_t,512> t{};
        for(unsigned row=12;row<KEY_ROWS;++row)for(int k:keys[row]){
            const KeyName& n=key_names()[static_cast<size_t>(k)];
            if(n.sdl1)t[n.sdl1]=static_cast<uint8_t>(row-11);
            if(n.sdl2)t[n.sdl2]=static_cast<uint8_t>(row-11);
        }
        return t;
    }
    bool default_keys(unsigned row) const{return keys[row]==Map{}.keys[row];}
    // SDL scancode (0..511) -> DS button bits.
    std::array<uint32_t,512> sdl_table() const{
        std::array<uint32_t,512> t{};
        for(unsigned bit=0;bit<12;++bit)for(int k:keys[bit]){
            const KeyName& n=key_names()[static_cast<size_t>(k)];
            if(n.sdl1)t[n.sdl1]|=1u<<bit;
            if(n.sdl2)t[n.sdl2]|=1u<<bit;
        }
        return t;
    }
    std::string describe_keys(unsigned bit) const{
        std::string out;
        for(int k:keys[bit]){if(!out.empty())out+=", ";out+=key_names()[static_cast<size_t>(k)].name;}
        return out.empty()?"none":out;
    }
    std::string describe_pad(unsigned bit) const{return viewer_controls::describe_pad(pad.pad[bit]);}
    const char* fast_forward_hint() const {
        const bool trigger = (pad.apply(viewer_pad::PAD_R2) & viewer_pad::VIEWER_HOST_FAST) != 0;
        return trigger ? "Hold Tab or R2 / RT: fast-forward" : "Hold Tab: fast-forward";
    }
    // Controls window: give `key` to DS button `bit` (replacing its list, or
    // adding with `add`). The key is taken away from any other DS button so
    // one key never presses two buttons by accident. Returns the DS bits it
    // was taken from.
    uint32_t set_key(unsigned bit,int key,bool add){
        uint32_t moved=0;
        for(unsigned other=0;other<KEY_ROWS;++other){
            auto& list=keys[other];
            for(size_t i=0;i<list.size();)if(list[i]==key){if(other!=bit)moved|=1u<<other;list.erase(list.begin()+static_cast<std::ptrdiff_t>(i));}else ++i;
        }
        if(!add)keys[bit].clear();
        keys[bit].push_back(key);
        return moved;
    }
    // The same for one pad position bit.
    uint32_t set_pad(unsigned bit,uint32_t pad_bit,bool add){
        uint32_t moved=0;
        for(unsigned other=0;other<12;++other)if(other!=bit && (pad.pad[other]&pad_bit)){moved|=1u<<other;pad.pad[other]&=~pad_bit;}
        pad.pad[bit]=(add?pad.pad[bit]:0u)|pad_bit;
        return moved;
    }
    bool operator==(const Map& other) const{
        for(unsigned bit=0;bit<12;++bit)if(keys[bit]!=other.keys[bit] || pad.pad[bit]!=other.pad.pad[bit])return false;
        for(unsigned row=12;row<KEY_ROWS;++row)if(keys[row]!=other.keys[row])return false;
        return true;
    }
};

struct Message {int line;std::string text;};
struct Parsed {Map map;std::vector<Message> errors,notes;int applied=0;};

inline std::string trim(const std::string& s){
    size_t a=0,b=s.size();
    while(a<b && (s[a]==' ' || s[a]=='\t' || s[a]=='\r'))++a;
    while(b>a && (s[b-1]==' ' || s[b-1]=='\t' || s[b-1]=='\r'))--b;
    return s.substr(a,b-a);
}
inline std::vector<std::string> split_list(const std::string& value){
    std::vector<std::string> out;std::string item;
    for(size_t i=0;i<=value.size();++i){
        if(i==value.size() || value[i]==','){out.push_back(trim(item));item.clear();}
        else item+=value[i];
    }
    return out;
}

inline Parsed parse(const std::string& text){
    Parsed result;
    std::array<int,KEY_ROWS> key_line{};std::array<int,12> pad_line{}; // where each row was last set (duplicate notes)
    size_t start=0;int number=0;
    if(text.size()>=3 && static_cast<unsigned char>(text[0])==0xEF && static_cast<unsigned char>(text[1])==0xBB &&
       static_cast<unsigned char>(text[2])==0xBF)start=3; // UTF-8 byte order mark (Notepad)
    while(start<=text.size()){
        size_t end=text.find('\n',start);if(end==std::string::npos)end=text.size();
        std::string line=text.substr(start,end-start);start=end+1;++number;
        const size_t comment=line.find_first_of("#;");
        if(comment!=std::string::npos)line.resize(comment);
        line=trim(line);
        if(line.empty() || line[0]=='[')continue;
        auto fail=[&](const std::string& why){result.errors.push_back({number,why});};
        const size_t eq=line.find('=');
        if(eq==std::string::npos){fail("\""+line+"\" is not \"button = keys\"; line ignored");continue;}
        std::string name=trim(line.substr(0,eq));const std::string value=trim(line.substr(eq+1));
        bool pad=false;
        if(name.size()>4 && same_name(name.substr(0,4),"pad.")){pad=true;name=trim(name.substr(4));}
        const int ds=find_row(name);
        if(ds<0){fail("unknown DS button \""+name+"\" (use A B X Y L R Start Select Up Down Left Right, SaveState or LoadState); line ignored");continue;}
        const unsigned bit=static_cast<unsigned>(ds);
        const std::string who=std::string(pad?"pad.":"")+row_name(bit);
        if(pad && bit>=12){fail(who+": save states use keyboard keys only (Windows also has the State menu); line ignored");continue;}
        if(value.empty()){fail(who+" has no value (write \"none\" to leave it unbound); line ignored");continue;}
        const std::vector<std::string> items=split_list(value);
        const bool none=items.size()==1 && same_name(items[0],"none");
        bool ok=true;
        if(pad){
            uint32_t mask=0;
            for(const std::string& item:items){
                if(none)break;
                if(same_name(item,"L3") || same_name(item,"R3")){
                    const char* use = reserved_key(same_name(item,"L3") ? "J" : "I");
                    fail(who+": "+item+" is used by the viewer ("+use+"); line ignored");
                    ok=false;break;
                }
                const uint32_t b=find_pad(item);
                if(!b){fail(who+": unknown gamepad button \""+item+"\"; line ignored");ok=false;break;}
                mask|=b;
            }
            if(!ok)continue;
            if(pad_line[bit])result.notes.push_back({number,who+" was already set on line "+std::to_string(pad_line[bit])+"; this line wins"});
            pad_line[bit]=number;result.map.pad.pad[bit]=mask;++result.applied;
        }else{
            std::vector<int> list;
            for(const std::string& item:items){
                if(none)break;
                if(const char* use=reserved_key(item)){fail(who+": "+item+" is used by the viewer ("+use+"); line ignored");ok=false;break;}
                const int k=find_key(item);
                if(k<0){fail(who+": unknown key \""+item+"\"; line ignored");ok=false;break;}
                bool seen=false;for(int have:list)seen|=have==k;
                if(!seen)list.push_back(k);
            }
            if(!ok)continue;
            if(key_line[bit])result.notes.push_back({number,who+" was already set on line "+std::to_string(key_line[bit])+"; this line wins"});
            key_line[bit]=number;result.map.keys[bit]=list;++result.applied;
        }
    }
    // Resolve conflicts after all lines so an F5/F8 swap works in either order.
    // A manual edit can collide with an omitted default. Neither action is safe to guess.
    auto& save_keys = result.map.keys[ROW_SAVE_STATE];
    auto& load_keys = result.map.keys[ROW_LOAD_STATE];
    const auto requested_saves = save_keys;
    for (int key : requested_saves) {
        if (std::erase(load_keys, key) == 0) continue;
        std::erase(save_keys, key);
        const int line = (std::max)(key_line[ROW_SAVE_STATE], key_line[ROW_LOAD_STATE]);
        const std::string name = key_names()[key].name;
        result.errors.push_back({line, name + " assigned to SaveState and LoadState. Both disabled on this key."});
    }

    // A key or pad button on two DS buttons presses both; say so (allowed).
    const auto& names=key_names();
    for(size_t k=0;k<names.size();++k){
        std::string on;int count=0;
        for(unsigned bit=0;bit<KEY_ROWS;++bit)for(int have:result.map.keys[bit])if(have==static_cast<int>(k)){on+=on.empty()?"":" and ";on+=row_name(bit);++count;}
        if(count>1)result.notes.push_back({0,std::string("key ")+names[k].name+" presses "+on+" together"});
    }
    return result;
}

// ---------------------------------------------------------------- saving
// The controls file with `map` written into it, keeping everything else:
// comments, blank lines, section lines, unknown lines, line endings and a
// byte order mark. Every line that sets a DS button gets the new value (its
// trailing comment kept); DS buttons with no line are appended at the end.
// rewrite(text, parse(text).map) == text for a file of canonical lines.
inline std::string rewrite(const std::string& original,const Map& map){
    std::string text=original,out;
    const bool bom=text.size()>=3 && static_cast<unsigned char>(text[0])==0xEF && static_cast<unsigned char>(text[1])==0xBB &&
                   static_cast<unsigned char>(text[2])==0xBF;
    if(bom){out=text.substr(0,3);text.erase(0,3);}
    const std::string eol=text.find("\r\n")!=std::string::npos?"\r\n":"\n";
    auto value=[&](bool pad,unsigned bit){return pad?map.describe_pad(bit):map.describe_keys(bit);};
    std::array<bool,KEY_ROWS+12> written{}; // keyboard rows 0..13, pad KEY_ROWS..KEY_ROWS+11
    size_t start=0;
    while(start<text.size()){
        size_t end=text.find('\n',start);const bool last=end==std::string::npos;if(last)end=text.size();
        std::string line=text.substr(start,end-start);start=end+1;
        const bool cr=!line.empty() && line.back()=='\r';if(cr)line.pop_back();
        const size_t comment=line.find_first_of("#;");
        const std::string head=comment==std::string::npos?line:line.substr(0,comment);
        const size_t eq=head.find('=');
        if(eq!=std::string::npos && !trim(head).empty() && trim(head)[0]!='['){
            std::string name=trim(head.substr(0,eq));bool pad=false;
            if(name.size()>4 && same_name(name.substr(0,4),"pad.")){pad=true;name=trim(name.substr(4));}
            const int ds=find_row(name);
            if(ds>=0 && !(pad && ds>=12)){
                const unsigned bit=static_cast<unsigned>(ds);
                const size_t lead=head.find_first_not_of(" \t");
                std::string rebuilt=head.substr(0,lead)+trim(head.substr(0,eq))+" = "+value(pad,bit);
                if(comment!=std::string::npos){
                    const size_t content=head.find_last_not_of(" \t");
                    const std::string gap=content==std::string::npos?std::string():head.substr(content+1);
                    rebuilt+=(gap.empty()?std::string(" "):gap)+line.substr(comment);
                }
                line=rebuilt;written[(pad?KEY_ROWS:0u)+bit]=true;
            }
        }
        out+=line;
        if(!last)out+=cr?"\r\n":"\n";
    }
    bool header=false;
    // DS buttons (keyboard, then pad), then save-state keys only when changed from the defaults.
    for(unsigned i=0;i<26;++i){
        const bool is_pad=i>=12 && i<24;const unsigned row=i<12?i:i<24?i-12:i-12;
        if(written[(is_pad?KEY_ROWS:0u)+row] || (row>=12 && map.default_keys(row)))continue;
        if(!header){
            if(!out.empty() && out.back()!='\n')out+=eol;
            out+=std::string(original.empty()?"# Project Ivalice controls (see docs/CONTROLS.md)":"# Added by the Controls window")+eol;
            header=true;
        }
        out+=std::string(is_pad?"pad.":"")+row_name(row)+" = "+value(is_pad,row)+eol;
    }
    return out;
}

#ifdef _WIN32
using PathString=std::wstring;
#else
using PathString=std::string;
#endif
inline bool read_file(const PathString& path,std::string& text){
    text.clear();
#ifdef _WIN32
    FILE* file=nullptr;if(_wfopen_s(&file,path.c_str(),L"rb")!=0)file=nullptr;
#else
    FILE* file=std::fopen(path.c_str(),"rb");
#endif
    if(!file)return false;
    char buffer[4096];size_t got=0;
    while((got=std::fread(buffer,1,sizeof(buffer),file))>0 && text.size()<(1u<<20))text.append(buffer,got);
    std::fclose(file);return true;
}
// Writes the map into the file at `path` (comments kept, see rewrite) through
// a temporary file and a rename, so a crash never leaves half a file.
inline bool save_file(const PathString& path,const Map& map,std::string* error=nullptr){
    std::string original;read_file(path,original); // a missing file is written fresh
    const std::string text=rewrite(original,map);
    std::error_code code;
    const std::filesystem::path target(path);
    std::filesystem::path temp(path);temp+=".tmp";
    bool ok=false;
    {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        ok=out.good() && out.write(text.data(),static_cast<std::streamsize>(text.size())).good() && out.flush().good();
    }
    if(!ok){if(error)*error="cannot write the file";std::filesystem::remove(temp,code);return false;}
    std::filesystem::rename(temp,target,code);
    if(code){if(error)*error=code.message();std::error_code ignore;std::filesystem::remove(temp,ignore);return false;}
    return true;
}

// ---------------------------------------------------------------- loading
// Reads IVALICE_DEV_CONTROLS (unset or empty = built-in mapping) and reports
// on stderr. Problems never stop the game: the defaults are kept. `path_out`
// receives the file path (empty without the variable) for the Controls window.
inline Map load_from_environment(PathString* path_out=nullptr){
    std::string text;bool have_file=false;
    if(path_out)path_out->clear();
#ifdef _WIN32
    wchar_t* path=nullptr;size_t length=0;
    if(_wdupenv_s(&path,&length,L"IVALICE_DEV_CONTROLS")!=0 || !path || !path[0]){
        std::free(path);std::fprintf(stderr,"DEV_WINDOW_CONTROLS source=default\n");return Map{};}
    FILE* file=nullptr;
    if(_wfopen_s(&file,path,L"rb")!=0)file=nullptr;
    const std::wstring shown=path;std::free(path);
    if(path_out)*path_out=shown;
    #define IVALICE_CONTROLS_PATH_FORMAT "%ls"
    const wchar_t* shown_path=shown.c_str();
#else
    const char* path=std::getenv("IVALICE_DEV_CONTROLS");
    if(!path || !path[0]){std::fprintf(stderr,"DEV_WINDOW_CONTROLS source=default\n");return Map{};}
    if(path_out)*path_out=path;
    FILE* file=std::fopen(path,"rb");
    #define IVALICE_CONTROLS_PATH_FORMAT "%s"
    const char* shown_path=path;
#endif
    if(file){
        char buffer[4096];size_t got=0;
        while((got=std::fread(buffer,1,sizeof(buffer),file))>0 && text.size()<(1u<<20))text.append(buffer,got);
        std::fclose(file);have_file=true;
    }
    if(!have_file){
        std::fprintf(stderr,"IVALICE_DEV_CONTROLS: cannot read " IVALICE_CONTROLS_PATH_FORMAT "; using the built-in controls\n",shown_path);
        std::fprintf(stderr,"DEV_WINDOW_CONTROLS source=default file=unreadable\n");
        return Map{};
    }
    const Parsed parsed=parse(text);
    for(const Message& m:parsed.errors)
        std::fprintf(stderr,"IVALICE_DEV_CONTROLS: " IVALICE_CONTROLS_PATH_FORMAT " line %d: %s\n",shown_path,m.line,m.text.c_str());
    for(const Message& m:parsed.notes){
        if(m.line)std::fprintf(stderr,"IVALICE_DEV_CONTROLS: note, line %d: %s\n",m.line,m.text.c_str());
        else std::fprintf(stderr,"IVALICE_DEV_CONTROLS: note: %s\n",m.text.c_str());
    }
    std::fprintf(stderr,"DEV_WINDOW_CONTROLS source=file lines_applied=%d problems=%zu\n",parsed.applied,parsed.errors.size());
    #undef IVALICE_CONTROLS_PATH_FORMAT
    return parsed.map;
}

} // namespace viewer_controls
