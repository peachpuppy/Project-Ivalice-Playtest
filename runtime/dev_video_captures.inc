// Test captures of the two screens and the extra pictures requested for diagnostics.
// Included once at the end of dev_video.cpp to read the same completed frame as the window.
// The video clock owns the sample schedule and the flag saved with a snapshot.

static void save_framebuffer(const char* directory,bool diagnostics=true);

static void configure_frame_samples(){
    sample_count=sample_next=0;sample_directory.clear();
    const std::string text=frame_directory("IVALICE_DEV_CAPTURE_FRAMES");
    if(text.empty())return;
    sample_directory=frame_directory("IVALICE_DEV_CAPTURE_FRAME_DIR");
    if(sample_directory.empty())dev_fail("frame sample directory required");
    size_t offset=0;
    while(offset<text.size()){
        if(sample_count==8 || text[offset]<'0' || text[offset]>'9')dev_fail("invalid frame samples");
        uint64_t frame=0;
        do{
            const unsigned digit=static_cast<unsigned>(text[offset]-'0');
            if(frame>(UINT64_MAX-digit)/10u)dev_fail("invalid frame samples");
            frame=frame*10u+digit;++offset;
        }while(offset<text.size() && text[offset]>='0' && text[offset]<='9');
        if(!frame)dev_fail("invalid frame samples");
        sample_frames[sample_count++]=frame;
        if(offset<text.size() && (text[offset++]!=',' || offset==text.size()))dev_fail("invalid frame samples");
    }
    // At most eight values; avoid GCC's small-array std::sort bounds warning.
    for(unsigned i=1;i<sample_count;++i){
        const uint64_t frame=sample_frames[i];unsigned j=i;
        while(j && sample_frames[j-1]>frame){sample_frames[j]=sample_frames[j-1];--j;}
        sample_frames[j]=frame;
    }
    for(unsigned i=1;i<sample_count;++i)if(sample_frames[i]==sample_frames[i-1])dev_fail("duplicate frame sample");
    if(!std::filesystem::create_directory(sample_directory))dev_fail("frame sample output must be fresh");
}
static void capture_sample_frame(){
    ++sample_next; // Do not retry file output during failure diagnostics.
    const auto out=std::filesystem::path(sample_directory)/("frame-"+std::to_string(completed_frames));
    dev_video_capture_presented(out.string().c_str());
    std::fprintf(stderr,"DEV_SAMPLE_FRAME_CAPTURED frame=%llu\n",static_cast<unsigned long long>(completed_frames));
}
void dev_video_capture_checkpoint_if_requested(){
    dev_perf_stop(); // Exclude checkpoint file output from final host-work sample.
    if(captured_checkpoint || !completed_frames)return;
    const std::string directory=frame_directory("IVALICE_DEV_CHECKPOINT_FRAME_DIR");if(directory.empty())return;
    captured_checkpoint=true; // Prevent recursion if diagnostic file output fails.
    dev_video_capture_presented(directory.c_str());
    std::fprintf(stderr,"DEV_CHECKPOINT_FRAME_CAPTURED frame=%llu\n",static_cast<unsigned long long>(completed_frames));
}
static void capture_visible_if_requested(){
    if(captured_visible || !(power&1u))return;
    const std::string directory=frame_directory("IVALICE_DEV_FRAME_DIR");if(directory.empty())return;
    bool varied=false;
    for(unsigned screen=0;screen<2 && !varied;++screen){const uint32_t* pixels=nds_gpu2d_framebuffer(static_cast<int>(screen));
        for(unsigned i=1;i<256u*192u;++i)if(pixels[i]!=pixels[0]){varied=true;break;}}
    if(!varied)return;
    dev_video_capture_presented(directory.c_str());captured_visible=true;
    std::fprintf(stderr,"DEV_VISIBLE_FRAME_CAPTURED frame=%llu\n",static_cast<unsigned long long>(completed_frames));
}

void dev_video_capture_presented(const char* directory){if(!completed_frames)dev_fail("no completed video frame");save_framebuffer(directory);}
void dev_video_capture_step_pair(const char* directory){
    if(!completed_frames)dev_fail("no completed video frame");
    save_framebuffer(directory,false);
}
void dev_video_capture(const char* directory){
    nds_gpu2d_start_frame();nds_gpu2d_render_frame();nds_gpu2d_vblank();nds_gpu2d_finish_frame();
    save_framebuffer(directory);
}
static void save_bmp(const std::filesystem::path& path,const uint32_t* pixels,unsigned width,unsigned height=192u){
    std::vector<uint8_t> rgba(static_cast<size_t>(width)*height*4u);
    for(size_t i=0;i<static_cast<size_t>(width)*height;++i){rgba[4*i]=static_cast<uint8_t>(pixels[i]>>16);rgba[4*i+1]=static_cast<uint8_t>(pixels[i]>>8);rgba[4*i+2]=static_cast<uint8_t>(pixels[i]);rgba[4*i+3]=255;}
    FrameRgba8 f{rgba.data(),rgba.size(),width,height,width*4u};auto size=frame_bmp_size(&f);
    if(size.status!=FRAME_BMP_OK)dev_fail("BMP size");
    std::vector<uint8_t> encoded(size.size);
    if(frame_bmp_encode(&f,encoded.data(),encoded.size()).status!=FRAME_BMP_OK)dev_fail("BMP encode");
    FILE* file=nullptr;
#ifdef _WIN32
    if(_wfopen_s(&file,path.c_str(),L"wb")!=0)file=nullptr;
#else
    file=std::fopen(path.c_str(),"wb");
#endif
    if(!file)dev_fail("BMP open");
    auto written=std::fwrite(encoded.data(),1,encoded.size(),file);auto closed=std::fclose(file);
    if(written!=encoded.size() || closed)dev_fail("BMP write");
}
static void save_framebuffer(const char* directory,bool diagnostics){
    std::filesystem::path out(directory);
    if(!std::filesystem::create_directory(out))dev_fail("capture output must be fresh");
    for(int screen=0;screen<2;++screen)save_bmp(out/(screen?"bottom.bmp":"top.bmp"),nds_gpu2d_framebuffer(screen),256u);
    // The interactive controller recycles exactly these two files in each slot.
    if(!diagnostics)return;
    if (scene_shown) {
        save_bmp(out / "scene.bmp", scene_picture.pixels(), two_screen_scene::width, two_screen_scene::rows);
        return;
    }
    // Widescreen prototype: also the presented wide lower screen (diagnostic; the
    // guest's own 256-pixel screens above are unchanged).
    if(wide3d_width>256u && completed_frames){
        unsigned width=256u;const uint32_t* wide=dev_video_presented_wide(1u,&width);
        if(wide && width>256u)save_bmp(out/"wide.bmp",wide,width);
        const unsigned slot=(completed_frames-1u)&1u;
        if(effect_frame[slot] && effect_trace){
            const auto& original=wide3d[slot];
            std::vector<uint32_t> raw(original.size()), expected(original.size());
            for(unsigned y=0;y<192;++y){
                const auto& r=light_rows[slot][y];
                for(unsigned x=0;x<wide3d_width;++x){
                    const unsigned i=y*wide3d_width+x;
                    raw[i]=rgb_from_3d(original[i]);
                    expected[i]=rgb_from_3d(r.combine(original[i],x));
                }
                if(!y)std::fprintf(stderr,"DEV_EFFECT_ROW frame=%llu display=%08x blend=%04x alpha=%04x bg3=%04x master=%04x ref=%d/%d pa=%d pc=%d supported=%d\n",static_cast<unsigned long long>(completed_frames),r.display,r.blend,r.alpha,r.bg,r.master,r.ref_x,r.ref_y,r.pa,r.pc,r.supported());
            }
            save_bmp(out/"effect-raw.bmp",raw.data(),wide3d_width);
            save_bmp(out/"effect-predicted.bmp",expected.data(),wide3d_width);
        }
        std::fprintf(stderr,"DEV_VIDEO_WIDE_FRAME frame=%llu presented=%u gate=%d cover_left=%u%% cover_right=%u%%\n",
            static_cast<unsigned long long>(completed_frames),width,wide_gate,wide_cover[0],wide_cover[1]);
    }
    if(frame_directory("IVALICE_DEV_SPRITE_DUMP")=="1")dev_geometry_sprite_dump((out/"sprites.txt").string().c_str());
    // Internal render scale: the presented lower screen at scale (scaled.bmp).
    if(dev_video_render_scale()>1u && completed_frames){
        unsigned width=0,height=0,native_width=256;
        const uint32_t* native=dev_video_presented_wide(1u,&native_width);
        const uint32_t* scaled=presented_scaled(native,native_width,&width,&height,true);
        if(scaled)save_bmp(out/"scaled.bmp",scaled,width,height);
        if(scaled && !scaled_mask.empty())save_bmp(out/"scaled-mask.bmp",scaled_mask.data(),width/dev_video_render_scale());
        std::fprintf(stderr,"DEV_RENDER_SCALE_PIXELS no_3d=%u not_equal=%u\n",scaled_no_alpha,scaled_mismatch);
        std::fprintf(stderr,"DEV_RENDER_SCALE_FRAME frame=%llu scale=%u size=%ux%u\n",
            static_cast<unsigned long long>(completed_frames),dev_video_render_scale(),width,height);
    }
}
