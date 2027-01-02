// Authored synthetic controller reports only; no device, driver or capture.
#include "dev_window_gamepad.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"gamepad check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_pad;

// Field values shared by every layout; only their byte positions differ.
struct Fields {uint8_t lx=128,ly=128,rx=128,ry=128,b0=8,b1=0,b2=0;};
static std::vector<uint8_t> usb(const Fields& f){
    std::vector<uint8_t> r(64,0);
    r[0]=0x01;r[1]=f.lx;r[2]=f.ly;r[3]=f.rx;r[4]=f.ry;r[5]=0x11;r[6]=0x22;r[7]=0x5a;
    r[8]=f.b0;r[9]=f.b1;r[10]=f.b2;r[11]=0xff;
    return r;
}
static std::vector<uint8_t> bluetooth(const Fields& f){
    std::vector<uint8_t> r(78,0);
    r[0]=0x31;r[1]=0x10;r[2]=f.lx;r[3]=f.ly;r[4]=f.rx;r[5]=f.ry;r[6]=0x11;r[7]=0x22;r[8]=0x5a;
    r[9]=f.b0;r[10]=f.b1;r[11]=f.b2;r[12]=0xff;
    const uint32_t crc=dualsense_bt_crc(r.data());
    for(unsigned i=0;i<4;++i)r[74+i]=static_cast<uint8_t>(crc>>(8*i));
    return r;
}
static std::vector<uint8_t> simple(const Fields& f,size_t length){
    std::vector<uint8_t> r(length,0);
    r[0]=0x01;r[1]=f.lx;r[2]=f.ly;r[3]=f.rx;r[4]=f.ry;r[5]=f.b0;r[6]=f.b1;r[7]=f.b2;r[8]=0x33;r[9]=0x44;
    return r;
}
static uint32_t map(const std::vector<uint8_t>& report,uint32_t& stick){
    return dualsense_to_ds(decode_dualsense(report.data(),report.size()),stick);
}

static void check_crc(){
    const char* text="123456789";
    CHECK(~crc32(reinterpret_cast<const uint8_t*>(text),9)==0xcbf43926u); // standard CRC-32 check value
}

static void check_layouts(){
    Fields f;f.b0=0x20|0;f.b1=0x01|0x20;f.b2=0x01; // Cross, hat up, L1, Options, PS
    const uint32_t expected_pad=PAD_UP|PAD_CROSS|PAD_L1|PAD_OPTIONS|PAD_PS;
    const auto a=usb(f),b=bluetooth(f),c=simple(f,10),d=simple(f,78);
    DualSenseState s=decode_dualsense(a.data(),a.size());
    CHECK(s.layout==Layout::usb && s.buttons==expected_pad && s.lx==128);
    s=decode_dualsense(b.data(),b.size());
    CHECK(s.layout==Layout::bluetooth && s.crc_ok && s.buttons==expected_pad);
    s=decode_dualsense(c.data(),c.size());
    CHECK(s.layout==Layout::bluetooth_simple && s.buttons==expected_pad);
    s=decode_dualsense(d.data(),d.size()); // Windows pads short reports to the longest one
    CHECK(s.layout==Layout::bluetooth_simple && s.buttons==expected_pad);
    for(const auto* report:{&a,&b,&c,&d}){
        uint32_t stick=0;
        CHECK(map(*report,stick)==(DEV_BUTTON_UP|DEV_BUTTON_A|DEV_BUTTON_L|DEV_BUTTON_START));
    }
    // Each byte really comes from its documented offset: move only the sticks.
    Fields g;g.lx=0;g.ly=255;
    for(const auto& report:{usb(g),bluetooth(g),simple(g,10)}){
        uint32_t stick=0;
        CHECK(map(report,stick)==(DEV_BUTTON_LEFT|DEV_BUTTON_DOWN) && stick==(DEV_BUTTON_LEFT|DEV_BUTTON_DOWN));
    }
    // A damaged Bluetooth report is flagged; the device layer drops it once
    // the pad has proven to send valid checksums.
    auto damaged=bluetooth(f);damaged[9]^=0x40;
    s=decode_dualsense(damaged.data(),damaged.size());
    CHECK(s.layout==Layout::bluetooth && !s.crc_ok);
    // Unknown, truncated and short reports are ignored.
    auto other=usb(f);other[0]=0x05;
    CHECK(decode_dualsense(other.data(),other.size()).layout==Layout::none);
    CHECK(decode_dualsense(b.data(),40).layout==Layout::none);
    CHECK(decode_dualsense(a.data(),9).layout==Layout::none);
    CHECK(decode_dualsense(nullptr,64).layout==Layout::none);
    uint32_t stick=DEV_BUTTON_LEFT;
    CHECK(dualsense_to_ds(DualSenseState{},stick)==0 && stick==0);
}

static void check_buttons(){
    struct Row {uint8_t b0,b1,b2;uint32_t ds;};
    const Row rows[]={
        {0x08|0x10,0,0,DEV_BUTTON_Y},       // Square
        {0x08|0x20,0,0,DEV_BUTTON_A},       // Cross
        {0x08|0x40,0,0,DEV_BUTTON_B},       // Circle
        {0x08|0x80,0,0,DEV_BUTTON_X},       // Triangle
        {0x08,0x01,0,DEV_BUTTON_L},         // L1
        {0x08,0x02,0,DEV_BUTTON_R},         // R1
        {0x08,0x10,0,DEV_BUTTON_SELECT},    // Create
        {0x08,0x20,0,DEV_BUTTON_START},     // Options
        {0x08,0x04,0x07,0},                 // L2, PS, touchpad, mute: unmapped
        {0x08,0x08,0,VIEWER_HOST_FAST},     // R2: hold to fast-forward (host only)
        {0x08,0x40,0,VIEWER_HOST_LAW},      // L3: viewer law panel toggle (host only)
        {0x08,0x80,0,VIEWER_HOST_INFO},     // R3: viewer info toggle (host only)
        {0,0,0,DEV_BUTTON_UP},
        {1,0,0,DEV_BUTTON_UP|DEV_BUTTON_RIGHT},
        {2,0,0,DEV_BUTTON_RIGHT},
        {3,0,0,DEV_BUTTON_DOWN|DEV_BUTTON_RIGHT},
        {4,0,0,DEV_BUTTON_DOWN},
        {5,0,0,DEV_BUTTON_DOWN|DEV_BUTTON_LEFT},
        {6,0,0,DEV_BUTTON_LEFT},
        {7,0,0,DEV_BUTTON_UP|DEV_BUTTON_LEFT},
        {8,0,0,0},{15,0,0,0},               // released hat
    };
    for(const Row& row:rows){
        Fields f;f.b0=row.b0;f.b1=row.b1;f.b2=row.b2;
        for(const auto& report:{usb(f),bluetooth(f),simple(f,10)}){
            uint32_t stick=0;CHECK(map(report,stick)==row.ds);
        }
    }
}

static void check_fast_forward(){
    uint32_t stick=0;
    // Default: R2 / RT is the host-only fast-forward hold and never a DS button.
    CHECK(PadMap{}.apply(PAD_R2)==VIEWER_HOST_FAST);
    CHECK((PadMap{}.apply(PAD_R2)&DS_BUTTON_MASK)==0);
    CHECK(xinput_to_ds(0,0,0,stick,PadMap{},0,200)==VIEWER_HOST_FAST);   // right trigger past XInput's threshold
    CHECK(xinput_to_ds(0,0,0,stick,PadMap{},0,20)==0);                   // light touch: nothing
    CHECK(xinput_to_ds(0,0,0,stick,PadMap{},200,0)==0);                  // L2 stays free
    // A player who maps R2 to a DS button gets that button and no fast-forward.
    PadMap mapped;mapped.pad[0]=PAD_CROSS|PAD_R2;
    CHECK(mapped.apply(PAD_R2)==DEV_BUTTON_A);
}

// Pressing another button alongside R2 must not change which action owns the trigger.
static void check_overlapping_trigger_bindings() {
    PadMap bindings;
    const uint32_t held = PAD_CROSS | PAD_R2 | PAD_R3;
    const uint32_t confirm = DEV_BUTTON_A;
    CHECK(bindings.apply(held) == (confirm | VIEWER_HOST_FAST | VIEWER_HOST_INFO));

    // Bind at the last DS slot to catch a scan that stops at the first active button.
    constexpr size_t y_slot = 11;
    bindings.pad[y_slot] |= PAD_R2;
    CHECK(bindings.apply(held) == (confirm | DEV_BUTTON_Y | VIEWER_HOST_INFO));
    CHECK(bindings.apply(PAD_R2 | PAD_SQUARE) == DEV_BUTTON_Y);
    CHECK(bindings.apply(PAD_R2) == DEV_BUTTON_Y);
    CHECK(bindings.apply(PAD_SQUARE) == DEV_BUTTON_Y);
    CHECK(bindings.apply(0) == 0);
}

// A missing report releases both controller shortcuts and the stick's previous direction.
static void check_disconnected_controller() {
    DualSenseState controller;
    controller.layout = Layout::usb;
    controller.buttons = PAD_CROSS | PAD_R2;
    controller.lx = 0;
    uint32_t stick = 0;
    CHECK(dualsense_to_ds(controller, stick) == (DEV_BUTTON_LEFT | DEV_BUTTON_A | VIEWER_HOST_FAST));

    controller.layout = Layout::none;
    CHECK(dualsense_to_ds(controller, stick) == 0);
    CHECK(stick == 0);

    // This deflection can maintain an existing hold but cannot start a new one.
    constexpr uint8_t slightly_left = 128 - 50;
    controller.layout = Layout::usb;
    controller.buttons = 0;
    controller.lx = slightly_left;
    CHECK(dualsense_to_ds(controller, stick) == 0);
}

static void check_stick(){
    CHECK(stick_dpad(0,0,0)==0);
    CHECK(stick_dpad(-63,63,0)==0);                        // below engage threshold
    CHECK(stick_dpad(-64,64,0)==(DEV_BUTTON_LEFT|DEV_BUTTON_DOWN));
    CHECK(stick_dpad(127,-128,0)==(DEV_BUTTON_RIGHT|DEV_BUTTON_UP));
    CHECK(stick_dpad(-50,0,DEV_BUTTON_LEFT)==DEV_BUTTON_LEFT); // held until below release
    CHECK(stick_dpad(-43,0,DEV_BUTTON_LEFT)==0);
    CHECK(stick_dpad(-50,0,0)==0);
    CHECK(stick_dpad(50,0,DEV_BUTTON_LEFT)==0);               // other side needs full engage
    // Sequence through the DualSense path keeps per-pad hysteresis.
    Fields f;uint32_t stick=0;
    f.lx=128-70;CHECK(map(usb(f),stick)==DEV_BUTTON_LEFT);
    f.lx=128-50;CHECK(map(usb(f),stick)==DEV_BUTTON_LEFT);
    f.lx=128-30;CHECK(map(usb(f),stick)==0);
    f.lx=128-50;CHECK(map(usb(f),stick)==0);
}

// Once round with a hand that is not quite steady: eight directions, each one once, none of them flickers.
static void check_stick_all_round() {
    constexpr int degrees_in_a_circle = 360;
    constexpr double pi = 3.14159265358979323846;
    uint32_t directions = stick_dpad(127, 0, 0);
    unsigned changes = 0;
    for (int degrees = 0; degrees <= degrees_in_a_circle; ++degrees) {
        const int shake = degrees % 3 * 5 - 5;
        const double angle = degrees * pi / 180;
        const int x = static_cast<int>(120 * std::cos(angle)) + shake;
        const int y = static_cast<int>(120 * std::sin(angle)) - shake;
        const uint32_t next = stick_dpad(x, y, directions);
        changes += next != directions ? 1 : 0;
        CHECK(next != 0);
        directions = next;
    }
    CHECK(changes == 8 && directions == DEV_BUTTON_RIGHT);
}

static void check_xinput(){
    uint32_t stick=0;
    CHECK(xinput_to_ds(0,0,0,stick)==0);
    CHECK(xinput_to_ds(XI_A,0,0,stick)==DEV_BUTTON_A);
    CHECK(xinput_to_ds(XI_B,0,0,stick)==DEV_BUTTON_B);
    CHECK(xinput_to_ds(XI_X,0,0,stick)==DEV_BUTTON_Y);
    CHECK(xinput_to_ds(XI_Y,0,0,stick)==DEV_BUTTON_X);
    CHECK(xinput_to_ds(XI_LEFT_SHOULDER|XI_RIGHT_SHOULDER,0,0,stick)==(DEV_BUTTON_L|DEV_BUTTON_R));
    CHECK(xinput_to_ds(XI_START|XI_BACK,0,0,stick)==(DEV_BUTTON_START|DEV_BUTTON_SELECT));
    CHECK(xinput_to_ds(XI_RIGHT_THUMB,0,0,stick)==VIEWER_HOST_INFO);
    CHECK((VIEWER_HOST_INFO&DS_BUTTON_MASK)==0);
    CHECK(xinput_to_ds(XI_LEFT_THUMB,0,0,stick)==VIEWER_HOST_LAW); // left thumb click: law panel
    CHECK((VIEWER_HOST_LAW&DS_BUTTON_MASK)==0);
    CHECK(xinput_to_ds(XI_DPAD_UP|XI_DPAD_RIGHT,0,0,stick)==(DEV_BUTTON_UP|DEV_BUTTON_RIGHT));
    CHECK(xinput_to_ds(XI_DPAD_DOWN|XI_DPAD_LEFT,0,0,stick)==(DEV_BUTTON_DOWN|DEV_BUTTON_LEFT));
    CHECK(xinput_to_ds(0,0,32767,stick)==DEV_BUTTON_UP);     // XInput Y is positive up
    CHECK(xinput_to_ds(0,-32768,0,stick)==DEV_BUTTON_LEFT);
    CHECK(xinput_to_ds(0,-12000,0,stick)==DEV_BUTTON_LEFT);  // hysteresis keeps it
    CHECK(xinput_to_ds(0,-8000,0,stick)==0);
    CHECK(xinput_to_ds(0,7000,-7000,stick)==0);              // resting/worn stick
}

// Fast-forward turns the sound off, so R2 must not switch on and off by itself.
static void check_trigger_at_rest() {
    unsigned presses = 0;
    bool was_held = false;
    Trigger finger;
    for (const int value : {0, 12, 25, 31, 29, 32, 28, 31, 30, 33, 27, 31}) { // a finger that rests on it
        const bool is_held = finger.update(value);
        presses += is_held && !was_held ? 1 : 0;
        was_held = is_held;
    }
    CHECK(presses == 1 && was_held);
    CHECK(!finger.update(20) && !finger.update(30) && finger.update(31));

    // Worn: it rests at 45 of 255. Alone it does nothing, and it still works.
    constexpr int worn_rest = 45;
    Trigger worn;
    worn.connect(worn_rest);
    CHECK(!worn.update(worn_rest) && !worn.update(worn_rest + 5));
    CHECK(worn.update(200) && !worn.update(worn_rest));

    // Plugged in with R2 down: that is no press. The next one is.
    Trigger held;
    held.connect(255);
    CHECK(!held.update(255) && !held.update(0));
    CHECK(held.update(31) && !held.update(0));
}

int main(){
    check_trigger_at_rest();
    check_fast_forward();
    check_overlapping_trigger_bindings();
    check_disconnected_controller();
    check_crc();
    check_layouts();
    check_buttons();
    check_stick();
    check_stick_all_round();
    check_xinput();
    std::puts("gamepad USB/Bluetooth DualSense layouts, checksum, mapping, stick hysteresis and XInput PASS");
    return 0;
}
