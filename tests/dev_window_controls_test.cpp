// Authored text and synthetic key/pad codes only; no device, window or game input.
// Checks the player controls file parser (dev_window_controls.hpp), that the
// built-in map is exactly the v0.1 keyboard/gamepad mapping, and the
// "hold Esc to quit" timing.
// Optional argument: a controls file that must parse with no problems and
// give exactly the built-in map (used to check launcher-written defaults).
#include "dev_window_controls.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"controls check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_controls;
using namespace viewer_pad;

// The v0.1 Win32 keyboard mapping, copied verbatim (VK numbers written out).
static uint32_t v01_win32(unsigned key){
    switch(key){
    case 'A':case 'Z':return DEV_BUTTON_A;case 'B':case 'X':return DEV_BUTTON_B;
    case 0x0D:return DEV_BUTTON_START;case 0x10:return DEV_BUTTON_SELECT;
    case 0x27:return DEV_BUTTON_RIGHT;case 0x25:return DEV_BUTTON_LEFT;
    case 0x26:return DEV_BUTTON_UP;case 0x28:return DEV_BUTTON_DOWN;
    case 'Q':return DEV_BUTTON_L;case 'W':return DEV_BUTTON_R;
    case 'S':return DEV_BUTTON_X;case 'Y':return DEV_BUTTON_Y;
    default:return 0;
    }
}
// The v0.1 SDL keyboard mapping (SDL scancodes = USB HID usage ids).
static uint32_t v01_sdl(unsigned code){
    switch(code){
    case 4:case 29:return DEV_BUTTON_A;case 5:case 27:return DEV_BUTTON_B;  // A Z / B X
    case 40:return DEV_BUTTON_START;case 225:case 229:return DEV_BUTTON_SELECT;
    case 79:return DEV_BUTTON_RIGHT;case 80:return DEV_BUTTON_LEFT;case 82:return DEV_BUTTON_UP;case 81:return DEV_BUTTON_DOWN;
    case 20:return DEV_BUTTON_L;case 26:return DEV_BUTTON_R;case 22:return DEV_BUTTON_X;case 28:return DEV_BUTTON_Y; // Q W S Y
    default:return 0;
    }
}
// The v0.1 pad mapping (positions -> DS), from the old dualsense_to_ds.
static uint32_t v01_pad(uint32_t b){
    uint32_t out=0;
    if(b&PAD_UP)out|=DEV_BUTTON_UP;if(b&PAD_DOWN)out|=DEV_BUTTON_DOWN;
    if(b&PAD_LEFT)out|=DEV_BUTTON_LEFT;if(b&PAD_RIGHT)out|=DEV_BUTTON_RIGHT;
    if(b&PAD_CROSS)out|=DEV_BUTTON_A;if(b&PAD_CIRCLE)out|=DEV_BUTTON_B;
    if(b&PAD_SQUARE)out|=DEV_BUTTON_Y;if(b&PAD_TRIANGLE)out|=DEV_BUTTON_X;
    if(b&PAD_L1)out|=DEV_BUTTON_L;if(b&PAD_R1)out|=DEV_BUTTON_R;
    if(b&PAD_OPTIONS)out|=DEV_BUTTON_START;if(b&PAD_CREATE)out|=DEV_BUTTON_SELECT;
    if(b&PAD_R3)out|=VIEWER_HOST_INFO;if(b&PAD_L3)out|=VIEWER_HOST_LAW;
    if(b&PAD_R2)out|=VIEWER_HOST_FAST; // v0.4.3: R2 holds fast-forward by default
    return out;
}
static bool is_default(const Map& m){
    const auto w=m.win32_table();const auto s=m.sdl_table();
    for(unsigned k=0;k<256;++k)if(w[k]!=v01_win32(k))return false;
    for(unsigned k=0;k<512;++k)if(s[k]!=v01_sdl(k))return false;
    for(unsigned b=0;b<19;++b)if(m.pad.apply(1u<<b)!=v01_pad(1u<<b))return false;
    return true;
}

static void check_defaults(){
    const Map m;
    CHECK(is_default(m));
    CHECK(m.describe_keys(0)=="Z, A");
    // Every single position bit and every pair, against the old function.
    for(unsigned a=0;a<19;++a)for(unsigned b=0;b<19;++b)CHECK(m.pad.apply((1u<<a)|(1u<<b))==v01_pad((1u<<a)|(1u<<b)));
    // The refactored pad decoders with the default map still give v0.1 bits.
    uint32_t stick=0;
    CHECK(xinput_to_ds(XI_A|XI_Y|XI_START,0,0,stick)==(DEV_BUTTON_A|DEV_BUTTON_X|DEV_BUTTON_START));
    CHECK(xinput_to_ds(0,0,0,stick,PadMap{},255,255)==VIEWER_HOST_FAST); // no game button; R2 = host fast-forward
    CHECK(xinput_to_ds(0,0,0,stick,PadMap{},255,0)==0); // L2 unbound by default
    // An empty file, comments only, and sections only: still the defaults.
    for(const char* text:{"","# nothing\n; nothing\n","[keyboard]\n[pad]\n","\xEF\xBB\xBF# Notepad BOM\r\n"}){
        const Parsed p=parse(text);
        CHECK(p.errors.empty() && p.applied==0 && is_default(p.map));
    }
}

static void check_remap(){
    const Parsed p=parse(
        "# swap confirm and back, Space for Start\r\n"
        "A = X\n"
        "b = z ; lower case is fine\n"
        "Start = Space, Enter\n"
        "Select = none\n"
        "pad.A = East\n"
        "PAD.B = south, LB\n"
        "pad.L = L2\n"
        "pad.R = RT\n"
        "pad.Up = DUp, North\n");
    CHECK(p.errors.empty());
    CHECK(p.applied==9);
    const auto w=p.map.win32_table();
    CHECK(w['X']==DEV_BUTTON_A && w['Z']==DEV_BUTTON_B);
    CHECK(w['A']==0 && w['B']==0);           // A replaces its whole list
    CHECK(w[0x20]==DEV_BUTTON_START && w[0x0D]==DEV_BUTTON_START);
    CHECK(w[0x10]==0);                       // Select = none
    CHECK(w['Q']==DEV_BUTTON_L && w['S']==DEV_BUTTON_X); // untouched buttons keep defaults
    const auto s=p.map.sdl_table();
    CHECK(s[27]==DEV_BUTTON_A && s[44]==DEV_BUTTON_START && s[225]==0 && s[229]==0);
    CHECK(p.map.pad.apply(PAD_CIRCLE)==DEV_BUTTON_A);
    CHECK(p.map.pad.apply(PAD_CROSS)==DEV_BUTTON_B && p.map.pad.apply(PAD_L1)==DEV_BUTTON_B);
    CHECK(p.map.pad.apply(PAD_L2)==DEV_BUTTON_L && p.map.pad.apply(PAD_R2)==DEV_BUTTON_R);
    // North now presses both Up and X (allowed); L3/R3 stay viewer buttons.
    CHECK(p.map.pad.apply(PAD_TRIANGLE)==(DEV_BUTTON_UP|DEV_BUTTON_X));
    CHECK(p.map.pad.apply(PAD_R3)==VIEWER_HOST_INFO && p.map.pad.apply(PAD_L3)==VIEWER_HOST_LAW);
    uint32_t stick=0;
    CHECK(xinput_to_ds(XI_B,0,0,stick,p.map.pad)==DEV_BUTTON_A);
    CHECK(xinput_to_ds(0,0,0,stick,p.map.pad,200,0)==DEV_BUTTON_L);
    CHECK(xinput_to_ds(0,0,0,stick,p.map.pad,30,0)==0); // at XInput's threshold: not pressed
    // Aliases.
    const Parsed q=parse("A = Return, Control, PgDn\npad.Start = Menu\npad.Select = Share\n");
    CHECK(q.errors.empty());
    const auto wq=q.map.win32_table();
    CHECK(wq[0x0D]==(DEV_BUTTON_A|DEV_BUTTON_START) && wq[0x11]==DEV_BUTTON_A && wq[0x22]==DEV_BUTTON_A);
    CHECK(!q.notes.empty()); // Enter on A and Start: reported as a note, not an error
}

static bool mentions(const Parsed& p,int line,const char* text){
    for(const Message& m:p.errors)if(m.line==line && m.text.find(text)!=std::string::npos)return true;
    return false;
}
static void check_errors(){
    const Parsed p=parse(
        "A = Z, Bogus\n"        // 1 unknown key: the whole line is rejected
        "Turbo = T\n"           // 2 unknown DS button
        "just some words\n"     // 3 no '='
        "B = Esc\n"             // 4 reserved viewer key
        "X = Tab\n"             // 5 reserved
        "Y =\n"                 // 6 empty value
        "pad.A = Hat\n"         // 7 unknown pad button
        "pad.B = R3\n"          // 8 reserved pad button
        "L = I\n"               // 9 reserved (info)
        "R = F10\n"             // 10 Windows menu key
        "Start = 1\n");         // 11 valid: applied
    CHECK(p.errors.size()==10);
    CHECK(mentions(p,1,"unknown key \"Bogus\""));
    CHECK(mentions(p,2,"unknown DS button \"Turbo\""));
    CHECK(mentions(p,3,"not \"button = keys\""));
    CHECK(mentions(p,4,"used by the viewer (hold to quit)"));
    CHECK(mentions(p,5,"fast-forward"));
    CHECK(mentions(p,6,"no value"));
    CHECK(mentions(p,7,"unknown gamepad button \"Hat\""));
    CHECK(mentions(p,8,"both DS screens"));
    CHECK(mentions(p,9,"both DS screens"));
    CHECK(mentions(p,10,"Windows menu key"));
    CHECK(p.applied==1);
    // Every rejected button keeps exactly its default.
    Map expected;expected.keys[3]={find_key("1")};
    const auto w=p.map.win32_table(),e=expected.win32_table();
    for(unsigned k=0;k<256;++k)CHECK(w[k]==e[k]);
    for(unsigned b=0;b<19;++b)CHECK(p.map.pad.apply(1u<<b)==v01_pad(1u<<b));
    // Invalid duplicates leave the last valid keyboard and pad assignments intact.
    const Parsed rejected = parse("A = C\npad.A = L2\nA =\nA = J\nA = Z, Bogus\npad.A = R3\npad.A = South, Hat\n");
    CHECK(rejected.applied == 2 && rejected.errors.size() == 5);
    CHECK(rejected.map == parse("A = C\npad.A = L2\n").map);
    for (int line = 3; line <= 7; ++line) CHECK(mentions(rejected, line, "line ignored"));

    // A repeated button: the later line wins, with a note.
    const Parsed d=parse("A = C\nA = V\n");
    CHECK(d.errors.empty() && d.map.win32_table()['V']==DEV_BUTTON_A && d.map.win32_table()['C']==0 && d.notes.size()==1);
}

static void check_panel_key() {
    constexpr unsigned win_f2 = 0x71; // VK_F2
    CHECK(reserved_vk('J') && std::string(reserved_vk('J')) == "objective panel or Clan page");
    CHECK(find_key_vk('J') < 0 && find_key("j") < 0);
    CHECK(reserved_vk(win_f2) && std::string(reserved_vk(win_f2)) == "no action");
    CHECK(reserved_vk(win_f2) && find_key_vk(win_f2) < 0 && find_key("f2") < 0); // F2 does nothing, but stays reserved

    // A file that gives J to a button: the line counts as a mistake and the button keeps its default. The other lines
    // of the file still count.
    const Parsed file = parse("A = C, J\nSaveState = j\nLoadState = F7\n");
    CHECK(file.errors.size() == 2 && mentions(file, 1, "objective panel") && mentions(file, 2, "Clan page"));
    CHECK(file.map.describe_keys(0) == Map{}.describe_keys(0));
    CHECK(file.map.describe_keys(ROW_SAVE_STATE) == "F5" && file.map.describe_keys(ROW_LOAD_STATE) == "F7");
    const Parsed sticks = parse("pad.A = L3\npad.B = R3\n");
    CHECK(mentions(sticks, 1, "objective panel or Clan page") && mentions(sticks, 2, "both DS screens"));
}

static void check_fast_forward_hint() {
    const std::string both = "Hold Tab or R2 / RT: fast-forward";
    const std::string keyboard = "Hold Tab: fast-forward";
    Map map;
    CHECK(map.fast_forward_hint() == both);
    map.set_pad(1, PAD_R2, true);
    CHECK(map.pad.apply(PAD_R2) == DEV_BUTTON_B && map.fast_forward_hint() == keyboard);
    map.set_pad(1, PAD_CIRCLE, false);
    CHECK(map.pad.apply(PAD_R2) == VIEWER_HOST_FAST && map.fast_forward_hint() == both);

    const auto remap = parse("pad.L = RT\nA = Tab\n");
    CHECK(remap.errors.size() == 1 && mentions(remap, 2, "fast-forward"));
    CHECK(remap.map.pad.apply(PAD_R2) == DEV_BUTTON_L && remap.map.fast_forward_hint() == keyboard);
    CHECK(find_key_vk(0x09) < 0 && find_key("Tab") < 0);
}

static void check_quit_hold(){
    using Clock=std::chrono::steady_clock;
    QuitHold<Clock> h;
    const Clock::time_point t0{};
    CHECK(!h.due(t0) && h.progress(t0)==0.0);
    h.press(t0);
    CHECK(!h.due(t0+std::chrono::milliseconds(1499)));
    h.press(t0+std::chrono::milliseconds(1000)); // key repeat: the start stays
    CHECK(h.due(t0+std::chrono::milliseconds(1500)));
    CHECK(h.progress(t0+std::chrono::milliseconds(750))>0.49 && h.progress(t0+std::chrono::milliseconds(750))<0.51);
    h.release();                                   // released early: cancelled
    CHECK(!h.due(t0+std::chrono::seconds(5)));
    h.press(t0+std::chrono::seconds(5));           // a new press starts over
    CHECK(!h.due(t0+std::chrono::milliseconds(6000)) && h.due(t0+std::chrono::milliseconds(6500)));
    CHECK(std::string(quit_hold_text())=="Keep holding Esc to quit");
}

// Controls window helpers: assigning moves a key/button away from other DS buttons.
static void check_assign(){
    Map m;
    CHECK(find_key_vk('K')>=0 && find_key_vk(0x1B)<0 && find_key_vk('I')<0 && find_key_vk(0x14)<0); // CapsLock: not in the table
    CHECK(reserved_vk(0x09) && reserved_vk(0x12) && reserved_vk(0x79) && !reserved_vk('K'));
    CHECK(m.set_key(0,find_key_vk('K'),false)==0);           // A = K
    CHECK(m.win32_table()['K']==DEV_BUTTON_A && m.win32_table()['Z']==0 && m.win32_table()['A']==0);
    CHECK(m.set_key(0,find_key_vk('X'),true)==DEV_BUTTON_B);  // add X to A: taken from B
    CHECK(m.describe_keys(0)=="K, X" && m.describe_keys(1)=="B");
    CHECK(m.set_pad(1,PAD_CROSS,false)==DEV_BUTTON_A);        // pad B = South: taken from A
    CHECK(m.describe_pad(1)=="South" && m.describe_pad(0)=="none");
    CHECK(m.set_pad(9,PAD_L2,true)==0 && m.describe_pad(9)=="L1, L2");
    CHECK(!(m==Map{}));
    CHECK(describe_pad(PAD_TRIANGLE|PAD_CROSS)=="South, North" && pad_name(PAD_R3)==nullptr);
}

// Saving keeps comments, unknown lines, line endings and the byte order mark.
static void check_rewrite(){
    const std::string canonical=
        "\xEF\xBB\xBF# my controls\r\n[keyboard]\r\nA = Z, A   # confirm\r\nB = X, B\r\nX = S\r\nY = Y\r\nL = Q\r\nR = W\r\n"
        "Start = Enter\r\nSelect = Shift\r\nUp = Up\r\nDown = Down\r\nLeft = Left\r\nRight = Right\r\n\r\n; pads\r\n"
        "pad.A = South\r\npad.B = East\r\npad.X = North\r\npad.Y = West\r\npad.L = L1\r\npad.R = R1\r\npad.Start = Start\r\n"
        "pad.Select = Select\r\npad.Up = DUp\r\npad.Down = DDown\r\npad.Left = DLeft\r\npad.Right = DRight\r\n";
    CHECK(rewrite(canonical,parse(canonical).map)==canonical); // untouched map: byte-identical file
    Map m;m.set_key(0,find_key("Space"),false);m.set_pad(8,PAD_L2,false);
    const std::string changed=rewrite(canonical,m);
    CHECK(changed.find("A = Space   # confirm\r\n")!=std::string::npos);
    CHECK(changed.find("pad.R = L2\r\n")!=std::string::npos);
    CHECK(changed.find("# my controls\r\n")!=std::string::npos && changed.compare(0,3,"\xEF\xBB\xBF")==0);
    const Parsed back=parse(changed);
    CHECK(back.errors.empty() && back.map==m);
    // Missing and broken lines: fixed in place / appended; other lines untouched.
    const std::string partial="# keep me\nB = Bogus ; was wrong\nTurbo = T\n";
    const std::string fixed=rewrite(partial,m);
    CHECK(fixed.compare(0,10,"# keep me\n")==0 && fixed.find("B = X, B ; was wrong\n")!=std::string::npos);
    CHECK(fixed.find("Turbo = T\n")!=std::string::npos && fixed.find("# Added by the Controls window\n")!=std::string::npos);
    const Parsed fixed_back=parse(fixed);
    CHECK(fixed_back.errors.size()==1 && fixed_back.map==m); // only the unknown "Turbo" line remains a problem
    // A brand-new file holds all 24 lines and reads back to the map.
    const std::string fresh=rewrite("",m);
    CHECK(parse(fresh).errors.empty() && parse(fresh).map==m && parse(fresh).applied==24);
    // Save through a temporary file and rename, then load it again.
    const std::filesystem::path path=std::filesystem::temp_directory_path()/"ivalice-controls-test.ini";
    std::error_code ignore;std::filesystem::remove(path,ignore);
    const PathString native=path.native();
    std::string error;
    CHECK(save_file(native,m,&error));
    std::string text;CHECK(read_file(native,text) && parse(text).map==m);
    CHECK(save_file(native,Map{},&error));
    std::filesystem::path temp=path;temp+=".tmp";
    CHECK(read_file(native,text) && parse(text).map==Map{} && !std::filesystem::exists(temp));
    std::filesystem::remove(path,ignore);
}

// Save-state keys (F5 / F8 by default, keyboard only): separate from the DS buttons,
// rebindable, and absent from files that do not change them.
static void check_states(){
    const Map m;
    const auto w=m.win32_actions();
    unsigned count=0;for(uint8_t v:w)count+=v!=0;
    CHECK(w[0x74]==1 && w[0x77]==2 && count==2); // VK_F5, VK_F8
    const auto s=m.sdl_actions();CHECK(s[62]==1 && s[65]==2); // SDL F5, F8
    CHECK(is_default(m)); // the DS buttons are exactly v0.1
    const Parsed p=parse("SaveState = F6\nLoadState = none\npad.SaveState = South\n");
    CHECK(p.errors.size()==1 && p.applied==2 && is_default(p.map));
    CHECK(p.map.win32_actions()[0x75]==1 && p.map.win32_actions()[0x74]==0 && p.map.keys[ROW_LOAD_STATE].empty());
    Map c;c.set_key(ROW_SAVE_STATE,find_key("F6"),false);
    const std::string out=rewrite("A = Z, A\n",c);
    CHECK(out.find("SaveState = F6\n")!=std::string::npos && out.find("LoadState")==std::string::npos && parse(out).map==c);
    CHECK(rewrite("A = Z, A\n",Map{}).find("State")==std::string::npos); // defaults add no lines
    Map d;const uint32_t moved=d.set_key(ROW_LOAD_STATE,find_key("Q"),false);
    CHECK(moved==(1u<<9) && d.win32_table()['Q']==0 && d.win32_actions()['Q']==2); // Q leaves DS L
}

static void check_exclusive_state_keys() {
    // Manual edits can collide with an omitted default. Never guess between saving and loading.
    const auto shared = parse("LoadState = F5\n");
    CHECK(shared.errors.size() == 1 && mentions(shared, 1, "SaveState and LoadState"));
    CHECK(shared.map.describe_keys(ROW_SAVE_STATE) == "none" && shared.map.describe_keys(ROW_LOAD_STATE) == "none");
    CHECK(shared.map.win32_actions()[0x74] == 0 && shared.map.sdl_actions()[62] == 0);
    CHECK(parse(rewrite("", shared.map)).map == shared.map);

    const auto partial = parse("SaveState = F6, Ctrl\nLoadState = Control, F7\n");
    CHECK(partial.errors.size() == 1 && mentions(partial, 2, "Ctrl"));
    CHECK(partial.map.describe_keys(ROW_SAVE_STATE) == "F6" && partial.map.describe_keys(ROW_LOAD_STATE) == "F7");
    CHECK(!partial.map.win32_actions()[0x11] && !partial.map.sdl_actions()[224] && !partial.map.sdl_actions()[228]);
    for (const char* swap : {"SaveState = F8\nLoadState = F5\n", "LoadState = F5\nSaveState = F8\n"}) {
        const auto parsed = parse(swap);
        CHECK(parsed.errors.empty() && parsed.notes.empty());
        CHECK(parsed.map.win32_actions()[0x74] == 2 && parsed.map.win32_actions()[0x77] == 1);
        CHECK(parsed.map.sdl_actions()[62] == 2 && parsed.map.sdl_actions()[65] == 1);
    }

    // The dialog explicitly moves a key, including when adding a second key to a row.
    Map dialog;
    CHECK(dialog.set_key(ROW_LOAD_STATE, find_key("F5"), true) == (1u << ROW_SAVE_STATE));
    CHECK(dialog.describe_keys(ROW_SAVE_STATE) == "none" && dialog.describe_keys(ROW_LOAD_STATE) == "F8, F5");
    CHECK(parse(rewrite("", dialog)).map == dialog);
}

int main(int argc,char** argv){
    check_defaults();
    check_remap();
    check_errors();
    check_panel_key();
    check_fast_forward_hint();
    check_quit_hold();
    check_assign();
    check_rewrite();
    check_states();
    check_exclusive_state_keys();
    if(argc>1){
        std::ifstream in(argv[1],std::ios::binary);
        CHECK(in.good());
        std::stringstream text;text<<in.rdbuf();
        const Parsed p=parse(text.str());
        for(const Message& m:p.errors)std::fprintf(stderr,"line %d: %s\n",m.line,m.text.c_str());
        CHECK(p.errors.empty() && is_default(p.map));
        std::printf("controls file %s: %d lines, built-in map\n",argv[1],p.applied);
    }
    std::printf("dev_window_controls: PASS\n");
    return 0;
}
