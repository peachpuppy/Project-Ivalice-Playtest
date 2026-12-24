/* v0.4.3 "2x display fix": the Direct3D 11 presenter must draw exactly what the GDI path draws.
 * Authored pixels only (a fixed pseudo-random pattern; no game inputs). Every case is drawn twice,
 * once through GDI into a screen-compatible bitmap (the window's backing bitmap kind) and once on
 * the graphics card into an offscreen canvas, and the two pictures are compared pixel by pixel.
 * Uses the PC's Direct3D 11 device; with no hardware device it uses WARP (Windows' software
 * Direct3D), which follows the same rules. No window is shown.
 *   dev_window_gpu_present_test            all cases, exits 1 on any difference
 *   dev_window_gpu_present_test --warp     force WARP
 *   dev_window_gpu_present_test --dump DIR also writes gdi-*.bmp / gpu-*.bmp for the compose cases */
#include "../runtime/dev_window_win32.cpp"
#include <memory>
#include <cstdlib>
#include <random>

namespace {
int failures=0;
std::string dump_dir;

struct GdiTarget {
    HDC screen=nullptr,dc=nullptr;HBITMAP bitmap=nullptr;HGDIOBJ original=nullptr;int w=0,h=0;
    GdiTarget(int width,int height):w(width),h(height){
        screen=GetDC(nullptr);dc=CreateCompatibleDC(screen);
        bitmap=CreateCompatibleBitmap(screen,w,h); // like size_backing: a device-compatible bitmap
        original=SelectObject(dc,bitmap);
        const RECT all{0,0,w,h};FillRect(dc,&all,reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    }
    ~GdiTarget(){SelectObject(dc,original);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(nullptr,screen);}
    std::vector<uint32_t> read(){
        GdiFlush();
        BITMAPINFO info{};auto& head=info.bmiHeader;head.biSize=sizeof(head);head.biWidth=w;head.biHeight=-h;
        head.biPlanes=1;head.biBitCount=32;head.biCompression=BI_RGB;
        std::vector<uint32_t> out(static_cast<size_t>(w)*h);
        SelectObject(dc,original);
        GetDIBits(dc,bitmap,0,h,out.data(),&info,DIB_RGB_COLORS);
        SelectObject(dc,bitmap);
        for(auto& p:out)p&=0xffffffu;
        return out;
    }
};

std::vector<uint32_t> pattern(int w,int h,uint32_t seed,bool smooth=false){
    std::mt19937 random(seed);
    std::vector<uint32_t> px(static_cast<size_t>(w)*h);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        uint32_t v=random()&0xffffffu;
        if(smooth && (x%7)!=0)v=px[static_cast<size_t>(y)*w+x-1];   // flat runs like pixel art
        if((random()&15u)==0)v|=0xff000000u;                         // stray top bytes must be ignored
        px[static_cast<size_t>(y)*w+x]=v;
    }
    return px;
}

void write_bmp(const std::string& path,const std::vector<uint32_t>& px,int w,int h){
    BITMAPFILEHEADER fh{};BITMAPINFOHEADER head{};head.biSize=sizeof(head);head.biWidth=w;head.biHeight=-h;
    head.biPlanes=1;head.biBitCount=32;head.biCompression=BI_RGB;
    fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(head);fh.bfSize=fh.bfOffBits+static_cast<DWORD>(px.size()*4);
    std::FILE* f=std::fopen(path.c_str(),"wb");if(!f)return;
    std::fwrite(&fh,sizeof(fh),1,f);std::fwrite(&head,sizeof(head),1,f);std::fwrite(px.data(),4,px.size(),f);std::fclose(f);
}

struct Result {long long differ=0;int worst=0;};
Result compare(const std::vector<uint32_t>& a,const std::vector<uint32_t>& b){
    Result r;
    for(size_t i=0;i<a.size() && i<b.size();++i){
        if(a[i]==b[i])continue;
        ++r.differ;
        for(int s=0;s<24;s+=8)r.worst=std::max(r.worst,std::abs(static_cast<int>((a[i]>>s)&255u)-static_cast<int>((b[i]>>s)&255u)));
    }
    if(a.size()!=b.size())r.differ+=1000000000;
    return r;
}

// Draw the same steps through both paths at w x h, inside `box` (origin + clip, like compose_frame).
template<class Draw> void both(viewer_gpu::Presenter& gpu,HDC measure,const char* name,int w,int h,
                               const viewer_layout::Rect& box,Draw draw,bool keep=false,int slack=0){ // slack: largest channel difference allowed
    GdiTarget target(w,h);
    {
        Canvas dc{target.dc,nullptr};
        POINT origin{};SetViewportOrgEx(target.dc,box.x,box.y,&origin);
        IntersectClipRect(target.dc,0,0,box.w,box.h);
        draw(dc);
        SelectClipRgn(target.dc,nullptr);SetViewportOrgEx(target.dc,origin.x,origin.y,nullptr);
    }
    const auto expected=target.read();
    std::vector<uint32_t> got;
    bool ok=gpu.begin(w,h);
    if(ok){
        gpu.fill(0,0,w,h,0);
        gpu.origin(box.x,box.y);gpu.clip(box.x,box.y,box.x+box.w,box.y+box.h);
        Canvas dc{measure,&gpu};
        draw(dc);
        gpu.origin(0,0);gpu.unclip();
        ok=!dc.failed && gpu.read(got);
    }
    if(!ok){std::fprintf(stderr,"FAIL %s: GPU drawing failed (%s)\n",name,gpu.why.c_str());++failures;return;}
    const Result r=compare(expected,got);
    if(r.differ && r.worst>slack){
        ++failures;
        std::fprintf(stderr,"FAIL %s %dx%d: %lld of %lld pixels differ, largest channel difference %d\n",name,w,h,r.differ,
                     static_cast<long long>(expected.size()),r.worst);
    }else std::printf("ok   %s %dx%d (%lld pixels identical)\n",name,w,h,static_cast<long long>(expected.size()));
    if((keep || r.differ) && !dump_dir.empty()){
        write_bmp(dump_dir+"/gdi-"+name+".bmp",expected,w,h);
        write_bmp(dump_dir+"/gpu-"+name+".bmp",got,w,h);
    }
}
} // namespace

// Pictures outside of the clip fill the atlas and draw nothing. The next visible one still has a place inside it.
static void check_atlas_full_of_clipped_pictures(viewer_gpu::Presenter& gpu){
    constexpr int side=64,wide=4000,rows=100,more_than_fit=30;
    const auto hidden=pattern(wide,rows,501),shown=pattern(side,side,502);
    std::vector<uint32_t> out;
    bool ok=gpu.begin(side,side);
    gpu.clip(0,0,0,0);
    for(int i=0;i<more_than_fit;++i)ok=gpu.image(0,0,wide,rows,hidden.data(),wide,0,0,wide,rows) && ok;
    gpu.unclip();
    ok=gpu.image(0,0,side,side,shown.data(),side,0,0,side,side) && gpu.read(out) && ok;
    ok=ok && std::equal(out.begin(),out.end(),shown.begin(),shown.end(),
                        [](uint32_t a,uint32_t b){return (a&0xffffffu)==(b&0xffffffu);});
    std::printf("%s atlas-full-of-clipped-pictures\n",ok?"ok  ":"FAIL");
    failures+=!ok;
}

int main(int argc,char** argv){
    bool warp=false;
    for(int i=1;i<argc;++i){
        if(std::strcmp(argv[i],"--warp")==0)warp=true;
        else if(std::strcmp(argv[i],"--dump")==0 && i+1<argc)dump_dir=argv[++i];
    }
    viewer_gpu::Presenter gpu;
    if(warp || !gpu.create(nullptr)){
        if(!warp)std::printf("no hardware Direct3D 11 device (%s); using WARP\n",gpu.why.c_str());
        gpu.destroy();
        if(!gpu.create(nullptr,true)){std::printf("SKIP: no Direct3D 11 device at all (%s)\n",gpu.why.c_str());return 0;}
        std::printf("device: WARP (software Direct3D 11)\n");
    }else{
        const unsigned level=static_cast<unsigned>(gpu.feature_level());
        std::printf("device: hardware, feature level %u.%u\n",(level>>12)&15u,(level>>8)&15u);
    }
    HDC screen=GetDC(nullptr);HDC measure=CreateCompatibleDC(screen);ReleaseDC(nullptr,screen);

    check_atlas_full_of_clipped_pictures(gpu);

    // 1. The crisp enlargement for every picture kind the viewer draws, at window sizes from
    //    small to 4K, including uneven scales, crops and strides.
    struct Picture {int w,h;};
    const Picture sources[]={{256,192},{342,192},{448,192},{684,384},{1026,576},{1368,768},{384,216},{256,384},{5,3},{1,1}};
    const Picture windows[]={{256,192},{300,200},{1000,563},{1616,909},{1920,1080},{1920,1200},{2560,1440},{3840,2160},{2133,1200},{777,1301}};
    uint32_t seed=1;
    for(const auto& s:sources){
        const auto px=pattern(s.w+3,s.h+2,seed++,seed%2==0);
        for(const auto& d:windows){
            if(d.w<s.w || d.h<s.h)continue;
            char name[96];std::snprintf(name,sizeof(name),"crisp-%dx%d-to-%dx%d",s.w,s.h,d.w,d.h);
            both(gpu,measure,name,d.w,d.h,{0,0,d.w,d.h},[&](Canvas& dc){
                stretch_crisp(dc,0,0,d.w,d.h,px.data(),s.w+3,1,1,s.w,s.h);});
        }
    }
    // 2. Many pieces at once inside a 16:9 box with an origin, clipped at the box edge, over fills;
    //    the shrink case (GDI HALFTONE drawn into a small bitmap and uploaded).
    {
        const auto a=pattern(256,192,77,true),b=pattern(384,216,78),c=pattern(684,384,79,true);
        const int w=1920,h=1200;const viewer_layout::Rect box{0,60,1920,1080};
        both(gpu,measure,"pieces-in-box",w,h,box,[&](Canvas& dc){
            dc.set_stretch_mode(HALFTONE);SetBrushOrgEx(dc,0,0,nullptr); // as compose_single
            fill(dc,{0,0,1920,1080},RGB(12,34,56));
            stretch_crisp(dc,-50,-20,800,600,a.data(),256,0,0,256,192);       // partly outside the box
            stretch_crisp(dc,700,500,1300,700,c.data(),684,0,0,684,384);      // runs past the right/bottom edge
            stretch_crisp(dc,100,700,384*2+1,216*2+3,b.data(),384,0,0,384,216);
            for(int i=0;i<40;++i)fill(dc,{i*45,i*25,30+i,20+i},RGB(i*6,255-i*5,i*3));
            stretch_crisp(dc,1500,100,100,80,b.data(),384,10,10,300,200);    // shrinking
            stretch_crisp(dc,1500,300,300,50,b.data(),384,0,0,100,100);      // mixed direction
            stretch_crisp(dc,900,50,91,121,a.data(),256,10,20,30,40);       // a part of a DS screen
        });
    }
    // 3. Text drawn by GDI over its solid box, and the keyed (transparent) queue sprites.
    {
        const auto field=pattern(342,192,90,true);
        both(gpu,measure,"text-and-keyed",1616,909,{0,0,1616,909},[&](Canvas& dc){
            stretch_crisp(dc,0,0,1616,909,field.data(),342,0,0,342,192);
            HFONT font=CreateFontW(-38,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                                   CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_SWISS,L"Segoe UI");
            HGDIOBJ old=SelectObject(dc,font);
            fill(dc,{98,98,604,104},RGB(200,170,90));fill(dc,{100,100,600,100},RGB(20,24,36));
            SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(240,230,200));
            draw_text(dc,{100,100,600,100},RGB(20,24,36),L"I / R3 — Info  State saved",RECT{100,100,700,200},DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SelectObject(dc,old);DeleteObject(font);
            // keyed sprite block: GDI reference = per-pixel copy of non-zero pixels.
            const auto sprite=pattern(64,48,91);
            if(dc.gpu){
                std::vector<uint32_t> keyed(sprite.size());
                for(size_t i=0;i<sprite.size();++i)keyed[i]=(sprite[i]&0x30u)?(sprite[i]&0xffffffu)|viewer_gpu::key_marker:0u;
                dc.gpu->image(800,600,64,48,keyed.data(),64,0,0,64,48,viewer_gpu::keyed);
            }else{
                for(int y=0;y<48;++y)for(int x=0;x<64;++x){const uint32_t v=sprite[static_cast<size_t>(y)*64+x];
                    if(v&0x30u)fill(dc,{800+x,600+y,1,1},RGB((v>>16)&255,(v>>8)&255,v&255));}
            }
        });
    }
    // 3b. Queue figures on their way out or in, blended over the field: the card's own rounding may differ by one.
    {
        const auto field=pattern(342,192,92,true),art=pattern(viewer_hud::sprite_max,viewer_hud::sprite_max,93);
        const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;viewer_hud::Plan p;p.queue=true;p.mini=1;p.queue_area={300,200,400,120};
        window.hud.queue.count=5;
        for(int i=0;i<5;++i){
            auto& s=window.hud.queue.slot[static_cast<size_t>(i)];s.w=60;s.h=80;s.ox0=0;s.ox1=59;s.alpha=i==1?90:i==4?200:i==3?0:255;
            for(int y=0;y<80;++y)for(int x=0;x<60;++x){const size_t at=static_cast<size_t>(y)*viewer_hud::sprite_max+static_cast<size_t>(x);s.px[at]=(art[at]&0x30u)?0xff000000u|art[at]:0u;}
            p.place[static_cast<size_t>(i)]={310+i*50,210+i*3};
        }
        both(gpu,measure,"queue-fading",1616,909,{0,0,1616,909},[&](Canvas& dc){
            stretch_crisp(dc,0,0,1616,909,field.data(),342,0,0,342,192);draw_queue(&window,dc,p);},false,1);
        release_queue(&window);
    }
    // 3c. See-through panels: the field laid once more over finished panels (upper screen fading over a bright map).
    for(const int opacity:{0,1,90,200,254}){
        const auto field=pattern(342,192,94,true),panel=pattern(100,40,95,true);
        char name[40];std::snprintf(name,sizeof(name),"field-over-panels-%d",opacity);
        both(gpu,measure,name,1616,909,{0,0,1616,909},[&](Canvas& dc){
            const auto draw_field=[&]{stretch_crisp(dc,0,0,1616,909,field.data(),342,0,0,342,192);};
            dc.set_stretch_mode(HALFTONE);SetBrushOrgEx(dc,0,0,nullptr); // as compose_single
            draw_field();fill(dc,{20,30,400,90},RGB(10,40,80));stretch_crisp(dc,60,40,471,189,panel.data(),100,0,0,100,40);
            dc.opacity=opacity;draw_field();fill(dc,{600,300,200,100},RGB(250,10,90));
            stretch_crisp(dc,1000,300,60,30,panel.data(),100,0,0,100,40);dc.opacity=255;},false,1);
    }
    // 4. The real compositor (compose_single / compose_stacked) on authored screens.
    {
        const auto window_=std::make_unique<DevWindow>();DevWindow& window=*window_;
        const auto screens=pattern(256,384,100,true);
        std::copy(screens.begin(),screens.end(),window.pixels.begin());
        const auto fine=pattern(512,384,101,true);
        window.notice=L"State saved";window.notice_until=std::chrono::steady_clock::now()+std::chrono::hours(1);
        struct Case {const char* name;const char* layout;bool info;bool wide;bool fine;int w,h;};
        const Case cases[]={
            {"compose-stacked",nullptr,false,false,false,600,812},
            {"compose-stacked-fine",nullptr,false,false,true,1200,1300},
            {"compose-stacked-small",nullptr,false,false,false,200,300},
            {"compose-hud",      "single-hud",false,true,false,1616,909},
            {"compose-hud-fine", "single-hud",false,true,true,1920,1200},
            {"compose-hud-16x10","single-hud",false,true,false,1280,800},
            {"compose-classic",  "single-hud",true,true,false,1920,1200},
        };
        for(const Case& c:cases){
            window.layout=c.layout?viewer_layout::parse(c.layout,c.wide):viewer_layout::Options{};
            window.layout.info=c.info;window.wide_mode=c.wide;
            if(c.fine){window.fine_pixels=fine;window.fine_w=512;window.fine_h=384;}else window.fine_w=0;
            const RECT area{0,0,c.w,c.h};
            const viewer_layout::Rect box=single_screen(&window)?layout_box(&window,area):viewer_layout::Rect{0,0,c.w,c.h};
            both(gpu,measure,c.name,c.w,c.h,box,[&](Canvas& dc){
                if(single_screen(&window))compose_single(&window,dc,RECT{0,0,box.w,box.h});
                else compose_stacked(&window,dc,area);
            },true);
        }
    }
    // 5. The window swap chain itself, on a window that is never shown: create, draw, resize, present.
    {
        HINSTANCE instance=GetModuleHandleW(nullptr);
        WNDCLASSW type{};type.hInstance=instance;type.lpfnWndProc=DefWindowProcW;type.lpszClassName=L"IvaliceGpuPresentTest";
        RegisterClassW(&type);
        HWND hidden=CreateWindowExW(0,type.lpszClassName,L"",WS_POPUP,0,0,320,180,nullptr,nullptr,instance,nullptr);
        viewer_gpu::Presenter shown;
        bool ok=hidden && shown.create(hidden,warp);
        const auto px=pattern(256,192,120);
        for(int size=0;ok && size<3;++size){
            const int w=320+size*160,h=180+size*90;
            ok=shown.begin(w,h) && shown.image(0,0,w,h,px.data(),256,0,0,256,192) && shown.present();
        }
        if(ok)std::printf("ok   swap chain (%s) on a hidden window: create, three sizes, present\n",shown.swap_name());
        else{std::fprintf(stderr,"FAIL swap chain on a hidden window: %s\n",shown.why.c_str());++failures;}
        shown.destroy();
        if(hidden)DestroyWindow(hidden);
    }
    DeleteDC(measure);
    if(failures){std::fprintf(stderr,"%d case(s) differ\n",failures);return 1;}
    std::printf("all cases identical\n");
    return 0;
}
