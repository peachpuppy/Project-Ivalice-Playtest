#pragma once
/* Original Windows gamepad polling for the development viewer.
 *
 * Uses only Windows system DLLs, loaded at run time from System32, so the
 * executable links nothing new and runs unchanged where one is missing:
 *   XInput  (xinput1_4.dll, else xinput9_1_0.dll)  Xbox-style pads
 *   HID     (hid.dll + setupapi.dll)               Sony DualSense / Edge
 * Everything runs on the viewer thread. Each poll is a few non-blocking
 * calls; device enumeration happens only at start, after Windows reports a
 * device change, and every 10 s while no DualSense is open. */
#include <windows.h>
#include <setupapi.h>
#include <xinput.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <memory>
#include <string>
#include <vector>
#include "dev_window_gamepad.hpp"

namespace viewer_pad {

static_assert(XINPUT_GAMEPAD_DPAD_UP==XI_DPAD_UP && XINPUT_GAMEPAD_DPAD_RIGHT==XI_DPAD_RIGHT &&
              XINPUT_GAMEPAD_START==XI_START && XINPUT_GAMEPAD_BACK==XI_BACK &&
              XINPUT_GAMEPAD_LEFT_SHOULDER==XI_LEFT_SHOULDER && XINPUT_GAMEPAD_RIGHT_SHOULDER==XI_RIGHT_SHOULDER &&
              XINPUT_GAMEPAD_A==XI_A && XINPUT_GAMEPAD_B==XI_B && XINPUT_GAMEPAD_X==XI_X && XINPUT_GAMEPAD_Y==XI_Y,
              "portable XInput constants must match <xinput.h>");

class Win32Gamepads {
public:
    using Clock=std::chrono::steady_clock;
    Win32Gamepads()=default;
    Win32Gamepads(const Win32Gamepads&)=delete;
    Win32Gamepads& operator=(const Win32Gamepads&)=delete;
    ~Win32Gamepads(){close();}

    void open(){
        if(opened_)return;
        opened_=true;
        xinput_=load(L"xinput1_4.dll");
        if(!xinput_)xinput_=load(L"xinput9_1_0.dll");
        if(xinput_)get_state_=reinterpret_cast<GetState>(GetProcAddress(xinput_,"XInputGetState"));
        hid_=load(L"hid.dll");setupapi_=load(L"setupapi.dll");
        if(hid_ && setupapi_){
            hid_guid_=reinterpret_cast<HidGuid>(GetProcAddress(hid_,"HidD_GetHidGuid"));
            attributes_=reinterpret_cast<HidAttributes>(GetProcAddress(hid_,"HidD_GetAttributes"));
            class_devs_=reinterpret_cast<decltype(&SetupDiGetClassDevsW)>(GetProcAddress(setupapi_,"SetupDiGetClassDevsW"));
            enum_interfaces_=reinterpret_cast<decltype(&SetupDiEnumDeviceInterfaces)>(GetProcAddress(setupapi_,"SetupDiEnumDeviceInterfaces"));
            interface_detail_=reinterpret_cast<decltype(&SetupDiGetDeviceInterfaceDetailW)>(GetProcAddress(setupapi_,"SetupDiGetDeviceInterfaceDetailW"));
            destroy_list_=reinterpret_cast<decltype(&SetupDiDestroyDeviceInfoList)>(GetProcAddress(setupapi_,"SetupDiDestroyDeviceInfoList"));
        }
        const bool hid_ready=hid_available();
        std::fprintf(stderr,"DEV_WINDOW_CONTROLLER ready xinput=%s dualsense_hid=%s\n",
                     get_state_?"available":"unavailable",hid_ready?"available":"unavailable");
        if(hid_ready)scan();
        next_fallback_=Clock::now()+std::chrono::seconds(10);
    }
    // WM_DEVICECHANGE: a Bluetooth HID interface can appear shortly after the
    // notification, so look now-ish and once more a little later.
    void device_change(){
        const auto now=Clock::now();
        scan_at_[0]=now+std::chrono::milliseconds(300);
        scan_at_[1]=now+std::chrono::seconds(2);
    }
    // Physical pad buttons -> DS buttons (default: the built-in mapping).
    void set_map(const PadMap& map){map_=map;}
    // PAD_* position bits held at the last poll, on any pad (Controls window).
    uint32_t physical() const{return physical_;}
    // Returns DS button bits; zero while the viewer is not focused.
    uint32_t poll(bool focused){
        if(!opened_)return 0;
        const auto now=Clock::now();
        if(hid_available()){
            bool due=false;
            for(auto& at:scan_at_)if(at!=Clock::time_point{} && now>=at){at={};due=true;}
            if(devices_.empty() && now>=next_fallback_){due=true;next_fallback_=now+std::chrono::seconds(10);}
            if(due)scan();
        }
        uint32_t out=0,physical=0;
        if(get_state_){
            for(DWORD index=0;index<4;++index){
                Slot& slot=slots_[index];
                if(!slot.connected && now<slot.retry)continue;
                XINPUT_STATE state{};
                if(get_state_(index,&state)==ERROR_SUCCESS){
                    if(!slot.connected){
                        slot.connected=true;
                        std::fprintf(stderr,"DEV_WINDOW_CONTROLLER connected=xinput slot=%lu\n",static_cast<unsigned long>(index));
                    }
                    physical|=xinput_physical(state.Gamepad.wButtons,state.Gamepad.bLeftTrigger,state.Gamepad.bRightTrigger);
                    out|=xinput_to_ds(state.Gamepad.wButtons,state.Gamepad.sThumbLX,state.Gamepad.sThumbLY,slot.stick,
                                     map_,state.Gamepad.bLeftTrigger,state.Gamepad.bRightTrigger);
                }else{
                    if(slot.connected)std::fprintf(stderr,"DEV_WINDOW_CONTROLLER disconnected=xinput slot=%lu\n",static_cast<unsigned long>(index));
                    slot.connected=false;slot.stick=0;
                    slot.retry=now+std::chrono::milliseconds(1500); // empty slots are slow to query
                }
            }
        }
        for(size_t i=0;i<devices_.size();){
            Hid& device=*devices_[i];
            if(!drain(device)){
                close_device(device,GetLastError());
                devices_.erase(devices_.begin()+static_cast<std::ptrdiff_t>(i));
                device_change(); // a reconnecting pad shows up again shortly
                continue;
            }
            out|=device.buttons;physical|=device.physical;
            ++i;
        }
        physical_=physical;
        return focused?out:0;
    }
    void close(){
        for(auto& device:devices_)close_device(*device,0);
        devices_.clear();
        for(HMODULE* module:{&xinput_,&hid_,&setupapi_})if(*module){FreeLibrary(*module);*module=nullptr;}
        get_state_=nullptr;hid_guid_=nullptr;attributes_=nullptr;
        class_devs_=nullptr;enum_interfaces_=nullptr;interface_detail_=nullptr;destroy_list_=nullptr;
        opened_=false;
    }

private:
    struct HiddAttributes {ULONG Size;USHORT VendorID,ProductID,VersionNumber;};
    using GetState=DWORD (WINAPI*)(DWORD,XINPUT_STATE*);
    using HidGuid=void (WINAPI*)(GUID*);
    using HidAttributes=BOOLEAN (WINAPI*)(HANDLE,HiddAttributes*);
    struct Slot {bool connected=false;uint32_t stick=0;Clock::time_point retry{};};
    struct Hid {
        HANDLE file=INVALID_HANDLE_VALUE,event=nullptr;
        OVERLAPPED overlapped{};
        bool pending=false,crc_seen=false,announced=false;
        uint32_t buttons=0,stick=0,physical=0;
        USHORT product=0;
        std::wstring path;
        std::array<uint8_t,1024> buffer{}; // >= any DualSense input report
    };

    static HMODULE load(const wchar_t* name){return LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);}
    bool hid_available() const{
        return hid_guid_ && attributes_ && class_devs_ && enum_interfaces_ && interface_detail_ && destroy_list_;
    }
    static bool sony_gamepad(USHORT vendor,USHORT product){
        return vendor==0x054c && (product==0x0ce6 || product==0x0df2);
    }

    void scan(){
        GUID guid{};hid_guid_(&guid);
        HDEVINFO set=class_devs_(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
        if(set==INVALID_HANDLE_VALUE)return;
        std::vector<uint8_t> storage;
        for(DWORD index=0;;++index){
            SP_DEVICE_INTERFACE_DATA item{};item.cbSize=sizeof(item);
            if(!enum_interfaces_(set,nullptr,&guid,index,&item))break;
            DWORD size=0;
            interface_detail_(set,&item,nullptr,0,&size,nullptr);
            if(size<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))continue;
            storage.assign(size,0);
            auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.data());
            detail->cbSize=sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            if(!interface_detail_(set,&item,detail,size,nullptr,nullptr))continue;
            std::wstring path=detail->DevicePath;
            std::wstring lower=path;
            for(auto& c:lower)c=static_cast<wchar_t>(std::towlower(c));
            // Sony's vendor id appears in both USB ("vid_054c") and Bluetooth
            // ("vid&0002054c") paths; skip opening unrelated HID devices.
            if(lower.find(L"054c")==std::wstring::npos)continue;
            bool known=false;
            for(const auto& device:devices_)if(device->path==path)known=true;
            if(!known)open_device(path);
        }
        destroy_list_(set);
    }
    void open_device(const std::wstring& path){
        HANDLE probe=CreateFileW(path.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if(probe==INVALID_HANDLE_VALUE)return;
        HiddAttributes attributes{};attributes.Size=sizeof(attributes);
        const bool match=attributes_(probe,&attributes) && sony_gamepad(attributes.VendorID,attributes.ProductID);
        CloseHandle(probe);
        if(!match)return;
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(file==INVALID_HANDLE_VALUE)
            file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                             nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(file==INVALID_HANDLE_VALUE){
            std::fprintf(stderr,"DEV_WINDOW_CONTROLLER dualsense_open_failed error=%lu\n",GetLastError());
            return;
        }
        auto device=std::make_unique<Hid>();
        device->file=file;device->path=path;device->product=attributes.ProductID;
        device->event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!device->event){CloseHandle(file);return;}
        device->overlapped.hEvent=device->event;
        devices_.push_back(std::move(device));
    }
    // Consume every completed report without waiting; keep the newest state.
    bool drain(Hid& device){
        for(unsigned n=0;n<64;++n){
            DWORD got=0;
            if(!device.pending){
                ResetEvent(device.event);
                if(ReadFile(device.file,device.buffer.data(),static_cast<DWORD>(device.buffer.size()),&got,&device.overlapped)){
                    // Completed at once. An overlapped handle still signals
                    // the event; the next ReadFile resets it.
                    accept(device,got);
                    continue;
                }
                if(GetLastError()!=ERROR_IO_PENDING)return false;
                device.pending=true;
            }
            if(!GetOverlappedResult(device.file,&device.overlapped,&got,FALSE))
                return GetLastError()==ERROR_IO_INCOMPLETE;
            device.pending=false;
            accept(device,got);
        }
        return true;
    }
    void accept(Hid& device,DWORD length){
        const DualSenseState state=decode_dualsense(device.buffer.data(),length);
        if(state.layout==Layout::none)return;
        if(state.layout==Layout::bluetooth){
            // Some Bluetooth stacks may not pass the checksum through. Enforce
            // it once this pad has proven to deliver valid checksums.
            if(state.crc_ok)device.crc_seen=true;
            else if(device.crc_seen)return;
        }
        if(!device.announced){
            device.announced=true;
            const char* transport=state.layout==Layout::usb?"usb":state.layout==Layout::bluetooth?"bluetooth":"bluetooth-simple";
            std::fprintf(stderr,"DEV_WINDOW_CONTROLLER connected=dualsense product=%04x transport=%s\n",
                         static_cast<unsigned>(device.product),transport);
        }
        device.buttons=dualsense_to_ds(state,device.stick,map_);device.physical=state.buttons;
    }
    // `error` is the Windows error that ended reading, or 0 on a normal close.
    static void close_device(Hid& device,DWORD error){
        if(device.file!=INVALID_HANDLE_VALUE){
            if(device.pending){
                // The read buffer must outlive the cancelled request.
                DWORD got=0;
                CancelIoEx(device.file,&device.overlapped);
                GetOverlappedResult(device.file,&device.overlapped,&got,TRUE);
                device.pending=false;
            }
            CloseHandle(device.file);device.file=INVALID_HANDLE_VALUE;
        }
        if(device.event){CloseHandle(device.event);device.event=nullptr;}
        if(device.announced)std::fprintf(stderr,"DEV_WINDOW_CONTROLLER disconnected=dualsense error=%lu\n",error);
        device.announced=false;device.buttons=0;device.physical=0;
    }

    bool opened_=false;
    PadMap map_{};
    uint32_t physical_=0;
    HMODULE xinput_=nullptr,hid_=nullptr,setupapi_=nullptr;
    GetState get_state_=nullptr;
    HidGuid hid_guid_=nullptr;
    HidAttributes attributes_=nullptr;
    decltype(&SetupDiGetClassDevsW) class_devs_=nullptr;
    decltype(&SetupDiEnumDeviceInterfaces) enum_interfaces_=nullptr;
    decltype(&SetupDiGetDeviceInterfaceDetailW) interface_detail_=nullptr;
    decltype(&SetupDiDestroyDeviceInfoList) destroy_list_=nullptr;
    std::array<Slot,4> slots_{};
    std::vector<std::unique_ptr<Hid>> devices_;
    std::array<Clock::time_point,2> scan_at_{};
    Clock::time_point next_fallback_{};
};

} // namespace viewer_pad
