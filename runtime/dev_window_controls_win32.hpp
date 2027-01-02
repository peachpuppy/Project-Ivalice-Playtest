#pragma once
/* Original Windows "Controls" window for the development viewer (Settings >
 * Controls...). Lists the 12 DS buttons with their keyboard keys and gamepad
 * buttons, then the two save-state keys (keyboard only). Click a box, then press the new key or pad button: the change
 * applies at once. Ctrl+click adds a key/button instead of replacing. Reset
 * to defaults restores the built-in map; Save writes the controls file named
 * by IVALICE_DEV_CONTROLS, keeping its comments (viewer_controls::save_file).
 *
 * A plain window drawn with GDI plus three standard buttons: user32/gdi32
 * only, no resource script, no common-controls library. The viewer runs it
 * modally on the viewer thread, so the game waits while it is open.
 * Sizes follow the DPI of the monitor it is on (WM_DPICHANGED included). */
#include <windows.h>
#include <algorithm>
#include <string>
#include "dev_window_dpi_win32.hpp"
#include "dev_window_controls.hpp"

namespace viewer_controls {

inline std::wstring widen(const std::string& text){
    std::wstring out;out.reserve(text.size());
    for(unsigned char c:text)out+=static_cast<wchar_t>(c); // names and messages are ASCII
    return out;
}

class Win32ControlsDialog {
public:
    // What the dialog edits, and how the viewer applies a change at once.
    struct Host {
        Map* map=nullptr;
        uint32_t (*poll_pad)(void*) = nullptr; // physical buttons, with viewer shortcuts suspended
        PathString path;              // empty: no controls file (Save disabled)
        void (*apply)(void*)=nullptr; // rebuild the viewer's key table and pad map
        void* context=nullptr;
    };
    enum {ID_RESET=1,ID_SAVE=2,ID_CLOSE=3,TIMER=1};
    struct State {
        Host host;
        Map saved;                    // the map as last loaded or saved (unsaved = differs)
        HWND owner=nullptr,reset=nullptr,save=nullptr,close=nullptr;
        HFONT font=nullptr,bold=nullptr;
        int scale=96;                 // dots per inch
        int capture_row=-1,capture_col=0; // col 1 = keyboard, 2 = gamepad
        bool capture_add=false;
        uint32_t pad_baseline=0;      // pad buttons already held when the capture started
        std::wstring status;
        bool done=false;
        int px(int v) const{return MulDiv(v,scale,96);}
        bool dirty() const{return !(*host.map==saved);}
    };
    static State* state(HWND dialog){return reinterpret_cast<State*>(GetWindowLongPtrW(dialog,GWLP_USERDATA));}

    // Creates the (not yet shown) dialog over `owner`.
    static HWND create(HWND owner,const Host& host){
        HINSTANCE instance=GetModuleHandleW(nullptr);
        WNDCLASSW type{};type.lpfnWndProc=proc;type.hInstance=instance;
        type.lpszClassName=L"IvaliceControlsWindow";type.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        type.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
        if(!RegisterClassW(&type) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
        auto* s=new State;s->host=host;s->saved=*host.map;s->owner=owner;
        s->scale=(std::max)(96,owner?viewer_dpi::for_window(owner):viewer_dpi::system_dpi()); // the game window's monitor
        RECT frame{0,0,s->px(width),s->px(height)};
        const DWORD style=WS_POPUP|WS_CAPTION|WS_SYSMENU;
        frame=viewer_dpi::frame_for(frame,style,false,s->scale);
        RECT over{};if(!owner || !GetWindowRect(owner,&over))SystemParametersInfoW(SPI_GETWORKAREA,0,&over,0);
        const int w=frame.right-frame.left,h=frame.bottom-frame.top;
        HWND dialog=CreateWindowExW(WS_EX_DLGMODALFRAME,type.lpszClassName,L"Controls",style,
            over.left+((over.right-over.left)-w)/2,over.top+((over.bottom-over.top)-h)/2,w,h,owner,nullptr,instance,s);
        if(!dialog){delete s;return nullptr;}
        return dialog;
    }
    // Shows the dialog and runs it until it closes; the owner is disabled meanwhile.
    static void run_modal(HWND owner,HWND dialog){
        if(!dialog)return;
        if(owner)EnableWindow(owner,FALSE);
        ShowWindow(dialog,SW_SHOW);SetForegroundWindow(dialog);SetFocus(dialog);
        MSG message{};bool quit=false;WPARAM quit_code=0;
        while(IsWindow(dialog)){
            const BOOL got=GetMessageW(&message,nullptr,0,0);
            if(got==0){quit=true;quit_code=message.wParam;break;}
            if(got<0)break;
            TranslateMessage(&message);DispatchMessageW(&message);
        }
        if(IsWindow(dialog))DestroyWindow(dialog);
        if(owner){EnableWindow(owner,TRUE);SetForegroundWindow(owner);}
        if(quit)PostQuitMessage(static_cast<int>(quit_code));
    }
    // Ends a capture with key `vk` (as WM_KEYDOWN would). Returns true if handled.
    static bool key(HWND dialog,unsigned vk){
        State* s=state(dialog);
        if(!s || s->capture_row<0)return false;
        if(vk==VK_ESCAPE){cancel(dialog,L"Cancelled.");return true;}
        if(s->capture_col!=1)return true; // waiting for a pad button
        if(const char* use=reserved_vk(vk)){
            set_status(dialog,L"That key is reserved ("+widen(use)+L"). Press another key, or Esc to cancel.");
            return true;
        }
        const int k=find_key_vk(vk);
        if(k<0){set_status(dialog,L"That key cannot be used. Press another key, or Esc to cancel.");return true;}
        const unsigned bit=display_bit(s->capture_row); // rows are drawn in reading order, not bit order
        const uint32_t moved=s->host.map->set_key(bit,k,s->capture_add);
        finish(dialog,bit,widen(key_names()[static_cast<size_t>(k)].name),moved);
        return true;
    }
    // Ends a pad capture with pad position bit `bit` (as the poll would).
    static void pad(HWND dialog,uint32_t pad_bit){
        State* s=state(dialog);
        if(!s || s->capture_row<0 || s->capture_col!=2)return;
        if(pad_bit==viewer_pad::PAD_L3 || pad_bit==viewer_pad::PAD_R3){
            const auto use = widen(reserved_key(pad_bit == viewer_pad::PAD_L3 ? "J" : "I"));
            set_status(dialog, L"That button is used by the game window (" + use + L"). Press another, or Esc to cancel.");
            return;
        }
        const char* name=pad_name(pad_bit);
        if(!name){set_status(dialog,L"That button cannot be used. Press another, or Esc to cancel.");return;}
        const unsigned bit=display_bit(s->capture_row);
        const uint32_t moved=s->host.map->set_pad(bit,pad_bit,s->capture_add);
        finish(dialog,bit,widen(name),moved);
    }
    static void begin(HWND dialog,int row,int col,bool add){
        State* s=state(dialog);if(!s || row<0 || row>=static_cast<int>(KEY_ROWS) || (col!=1 && col!=2))return;
        if(col==2 && row>=12){set_status(dialog,L"Save states use keyboard keys only (the State menu also works).");return;}
        s->capture_row=row;s->capture_col=col;s->capture_add=add;
        if (col == 2 && s->host.poll_pad) {
            s->pad_baseline = s->host.poll_pad(s->host.context);
        }
        set_status(dialog,std::wstring(col==1?L"Press a key":L"Press a gamepad button")+L" for "+widen(row_label(display_bit(row)))+
                   (add?L" (adding)":L"")+L". Esc cancels.");
        SetFocus(dialog);
    }
    static void reset(HWND dialog){
        State* s=state(dialog);if(!s)return;
        *s->host.map=Map{};apply(s);s->capture_row=-1;
        set_status(dialog,s->dirty()?L"Defaults restored. Save keeps them for next time.":L"Defaults restored.");
    }
    static bool save(HWND dialog){
        State* s=state(dialog);if(!s || s->host.path.empty())return false;
        std::string error;
        if(!save_file(s->host.path,*s->host.map,&error)){
            set_status(dialog,L"Could not save: "+widen(error));return false;
        }
        s->saved=*s->host.map;
        std::fprintf(stderr,"DEV_WINDOW_CONTROLS saved\n");
        set_status(dialog,L"Saved to "+std::wstring(s->host.path.begin(),s->host.path.end()));
        return true;
    }

    // Rows in reading order (DS bit numbers): A B X Y L R Start Select Up Down Left Right,
    // then Save state and Load state (rows 12 and 13 of Map::keys).
    static unsigned display_bit(int row){
        static const unsigned order[KEY_ROWS]={0,1,10,11,9,8,3,2,6,7,5,4,ROW_SAVE_STATE,ROW_LOAD_STATE};
        return order[row<0?0:row>=static_cast<int>(KEY_ROWS)?KEY_ROWS-1:row];
    }

private:
    static constexpr int width=560,height=486+2*26,top=74,row_h=26,col0=16,col1=130,col2=350,col_w1=212,col_w2=194;
    static void apply(State* s){if(s->host.apply)s->host.apply(s->host.context);}
    static void set_status(HWND dialog,const std::wstring& text){
        State* s=state(dialog);if(!s)return;s->status=text;InvalidateRect(dialog,nullptr,TRUE);
    }
    static void cancel(HWND dialog,const wchar_t* why){
        State* s=state(dialog);if(!s)return;s->capture_row=-1;set_status(dialog,why);
    }
    static void finish(HWND dialog,unsigned bit,const std::wstring& what,uint32_t moved){
        State* s=state(dialog);
        apply(s);s->capture_row=-1;
        std::wstring text=widen(row_label(bit))+L": "+what+L".";
        for(unsigned other=0;other<KEY_ROWS;++other)if(moved&(1u<<other))text+=L" Removed from "+widen(row_label(other))+L".";
        if(!s->host.path.empty())text+=L" Not saved yet.";
        set_status(dialog,text);
    }
    static RECT cell(const State* s,int row,int col){
        const int x=col==0?col0:col==1?col1:col2,w=col==0?col1-col0-8:col==1?col_w1:col_w2;
        const int y=top+row*row_h;
        return {s->px(x),s->px(y),s->px(x+w),s->px(y+row_h-4)};
    }
    static void paint(HWND dialog,HDC dc){
        State* s=state(dialog);
        RECT client{};GetClientRect(dialog,&client);
        SetBkMode(dc,TRANSPARENT);
        HGDIOBJ old=SelectObject(dc,s->font);
        RECT intro{s->px(16),s->px(10),client.right-s->px(16),s->px(52)};
        SetTextColor(dc,GetSysColor(COLOR_WINDOWTEXT));
        DrawTextW(dc,L"Click a box, then press the new key or gamepad button. Ctrl+click adds one instead of replacing. "
                     L"Changes work at once; Save keeps them for next time.",-1,&intro,DT_WORDBREAK);
        SelectObject(dc,s->bold);
        const wchar_t* heads[3]={L"DS button",L"Keyboard",L"Gamepad"};
        for(int col=0;col<3;++col){RECT r=cell(s,-1,col);r.top+=s->px(4);DrawTextW(dc,heads[col],-1,&r,DT_SINGLELINE|DT_VCENTER);}
        for(int row=0;row<static_cast<int>(KEY_ROWS);++row){
            const unsigned bit=display_bit(row);
            SelectObject(dc,s->bold);
            RECT name=cell(s,row,0);DrawTextW(dc,widen(bit<12?std::string(ds_name(bit)):row_label(bit)).c_str(),-1,&name,DT_SINGLELINE|DT_VCENTER);
            SelectObject(dc,s->font);
            if(bit>=12){ // save states: keyboard only
                RECT note=cell(s,row,2);note.left+=s->px(6);SetTextColor(dc,GetSysColor(COLOR_GRAYTEXT));
                DrawTextW(dc,L"(keyboard only)",-1,&note,DT_SINGLELINE|DT_VCENTER);
            }
            for(int col=1;col<(bit>=12?2:3);++col){
                RECT box=cell(s,row,col);
                const bool active=s->capture_row==row && s->capture_col==col;
                HBRUSH fill=CreateSolidBrush(active?RGB(250,236,196):GetSysColor(COLOR_WINDOW));
                FillRect(dc,&box,fill);DeleteObject(fill);
                HBRUSH edge=CreateSolidBrush(active?RGB(200,150,40):GetSysColor(COLOR_BTNSHADOW));
                FrameRect(dc,&box,edge);DeleteObject(edge);
                RECT text=box;text.left+=s->px(6);text.right-=s->px(4);
                const std::wstring value=active?std::wstring(col==1?L"press a key...":L"press a pad button...")
                                               :widen(col==1?s->host.map->describe_keys(bit):s->host.map->describe_pad(bit));
                SetTextColor(dc,GetSysColor(COLOR_WINDOWTEXT));
                DrawTextW(dc,value.c_str(),-1,&text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
            }
        }
        RECT status{s->px(16),s->px(top+static_cast<int>(KEY_ROWS)*row_h+4),client.right-s->px(16),s->px(top+static_cast<int>(KEY_ROWS)*row_h+44)};
        const std::wstring note=s->status.empty()
            ?(s->host.path.empty()?std::wstring(L"No controls file is set (IVALICE_DEV_CONTROLS), so changes last until the game closes."):std::wstring())
            :s->status;
        SetTextColor(dc,RGB(90,70,20));
        DrawTextW(dc,note.c_str(),-1,&status,DT_WORDBREAK|DT_END_ELLIPSIS);
        SelectObject(dc,old);
    }
    static bool ask_close(HWND dialog){
        State* s=state(dialog);
        if(s->dirty() && !s->host.path.empty()){
            const int answer=MessageBoxW(dialog,L"Save the changed controls for next time?",L"Controls",MB_YESNOCANCEL|MB_ICONQUESTION);
            if(answer==IDCANCEL)return false;
            if(answer==IDYES && !save(dialog))return false;
        }
        return true;
    }
    // Fonts and button places for the current scale (created, or after a DPI change).
    static void scale_children(HWND,State* s){
        if(s->font)DeleteObject(s->font);
        if(s->bold)DeleteObject(s->bold);
        s->font=CreateFontW(-s->px(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
        s->bold=CreateFontW(-s->px(14),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
        const int y=s->px(height-44),h=s->px(30);
        auto place=[&](HWND b,int x,int bw){
            if(!b)return;
            SetWindowPos(b,nullptr,s->px(x),y,s->px(bw),h,SWP_NOZORDER|SWP_NOACTIVATE);
            if(s->font)SendMessageW(b,WM_SETFONT,reinterpret_cast<WPARAM>(s->font),TRUE);
        };
        place(s->reset,16,150);
        place(s->save,width-16-100-8-100,100);
        place(s->close,width-16-100,100);
    }
    static LRESULT CALLBACK proc(HWND dialog,UINT message,WPARAM w,LPARAM l){
        if(message==WM_NCCREATE){
            SetWindowLongPtrW(dialog,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        }
        State* s=state(dialog);
        if(!s)return DefWindowProcW(dialog,message,w,l);
        switch(message){
        case WM_CREATE:{
            auto button=[&](const wchar_t* text,int id){
                return CreateWindowW(L"BUTTON",text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,0,0,1,1,
                                     dialog,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            };
            s->reset=button(L"Reset to defaults",ID_RESET);
            s->save=button(L"Save",ID_SAVE);
            s->close=button(L"Close",ID_CLOSE);
            const int actual=viewer_dpi::for_window(dialog);
            if(actual>=96 && actual!=s->scale){ // opened on a monitor with other scaling
                s->scale=actual;RECT frame=viewer_dpi::frame_for(RECT{0,0,s->px(width),s->px(height)},WS_POPUP|WS_CAPTION|WS_SYSMENU,false,actual);
                SetWindowPos(dialog,nullptr,0,0,frame.right-frame.left,frame.bottom-frame.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
            }
            scale_children(dialog,s);
            if(s->host.path.empty() && s->save)EnableWindow(s->save,FALSE);
            SetTimer(dialog,TIMER,16,nullptr);
            return 0;
        }
        case WM_PAINT:{
            PAINTSTRUCT ps{};HDC dc=BeginPaint(dialog,&ps);paint(dialog,dc);EndPaint(dialog,&ps);return 0;
        }
        case WM_DPICHANGED:{ // moved to a monitor with other scaling: same layout, new size
            const int dpi=static_cast<int>(HIWORD(w));
            if(dpi>=96)s->scale=dpi;
            const RECT* to=reinterpret_cast<const RECT*>(l);
            if(to)SetWindowPos(dialog,nullptr,to->left,to->top,to->right-to->left,to->bottom-to->top,SWP_NOZORDER|SWP_NOACTIVATE);
            scale_children(dialog,s);InvalidateRect(dialog,nullptr,TRUE);
            return 0;
        }
        case WM_PRINTCLIENT:{ // PrintWindow / offscreen pictures
            RECT client{};GetClientRect(dialog,&client);
            FillRect(reinterpret_cast<HDC>(w),&client,GetSysColorBrush(COLOR_BTNFACE));
            paint(dialog,reinterpret_cast<HDC>(w));return 0;
        }
        case WM_LBUTTONDOWN:{
            const POINT at{static_cast<short>(LOWORD(l)),static_cast<short>(HIWORD(l))};
            for(int row=0;row<static_cast<int>(KEY_ROWS);++row)for(int col=1;col<(row>=12?2:3);++col){
                const RECT box=cell(s,row,col);
                if(PtInRect(&box,at)){begin(dialog,row,col,(w&MK_CONTROL)!=0);InvalidateRect(dialog,nullptr,TRUE);return 0;}
            }
            if(s->capture_row>=0)cancel(dialog,L"Cancelled.");
            SetFocus(dialog);
            return 0;
        }
        case WM_TIMER:
            if (w == TIMER && s->host.poll_pad) {
                // A stick may also be pressed while choosing a row or after capture ends.
                const uint32_t held = s->host.poll_pad(s->host.context);
                if (s->capture_row < 0 || s->capture_col != 2) return 0;
                const uint32_t fresh=held&~s->pad_baseline;
                s->pad_baseline&=held; // a button let go counts again next time
                if(fresh){uint32_t bit=1;while(!(fresh&bit))bit<<=1;pad(dialog,bit);}
            }
            return 0;
        case WM_KEYDOWN:case WM_SYSKEYDOWN:
            if(key(dialog,static_cast<unsigned>(w)))return 0;
            if(w==VK_ESCAPE){PostMessageW(dialog,WM_CLOSE,0,0);return 0;}
            break;
        case WM_SYSCHAR:case WM_CHAR:
            if(s->capture_row>=0)return 0; // no beep / menu while capturing
            break;
        case WM_COMMAND:
            switch(LOWORD(w)){
            case ID_RESET:reset(dialog);break;
            case ID_SAVE:save(dialog);break;
            case ID_CLOSE:PostMessageW(dialog,WM_CLOSE,0,0);break;
            default:break;
            }
            SetFocus(dialog); // keys come back to the table, not the button
            return 0;
        case WM_CLOSE:
            if(!ask_close(dialog))return 0;
            if(s->owner)EnableWindow(s->owner,TRUE); // before destroying: Windows reactivates the owner
            DestroyWindow(dialog);return 0;
        case WM_NCDESTROY:{
            KillTimer(dialog,TIMER);
            if(s->font)DeleteObject(s->font);
            if(s->bold)DeleteObject(s->bold);
            SetWindowLongPtrW(dialog,GWLP_USERDATA,0);delete s;
            return DefWindowProcW(dialog,message,w,l);
        }
        default:break;
        }
        return DefWindowProcW(dialog,message,w,l);
    }
};

} // namespace viewer_controls
