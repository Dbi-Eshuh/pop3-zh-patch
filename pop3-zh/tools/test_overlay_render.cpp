// Exercise the actual production compositor against the system D3D9 driver.
// Hidden window: no game saves, desktop modes or user input are changed.
#include "../src/d3d9-proxy/proxy.cpp"
#include <cassert>

static void ok(HRESULT hr) { assert(SUCCEEDED(hr)); }

static bool sand_gold(DWORD color) {
    int r=(color>>16)&255, g=(color>>8)&255, b=color&255;
    return r>190 && g>140 && r-g>25 && g-b>50;
}

static void test_layout() {
    const int sizes[][2]={{800,600},{1280,720},{1920,1080},{2560,1440},{1280,800},{1920,1200},{2560,1600}};
    TextBounds tutorial; tutorial.include(.2f,.78f,.8f,.95f);
    unsigned checks=0;
    for(const auto& track:g_tracks) for(const auto& cue:track.cues) for(const auto& size:sizes) {
        for(float height:{.005f,.02f,.08f}) for(float bottom:{0.f,.075f,.5f,.9f}) {
            SubtitleStyle style={height,bottom};
            auto normal=subtitle_layout(cue,size[0],size[1],style);
            auto moved=subtitle_layout(cue,size[0],size[1],style,tutorial);
            assert(normal.top>=0 && normal.top+normal.height<=size[1]);
            assert(moved.top>=0 && moved.top+moved.height<=size[1]);
            assert(moved.top+moved.height <= tutorial.top*size[1]-.014f*size[1]);
            if(normal.top+normal.height <= tutorial.top*size[1]-.015f*size[1]) assert(normal.top==moved.top);
            assert(moved.zh<=size[1]*height+.01f);
            for(size_t i=0;i<cue.zh.size();++i)
                assert(text_width((i==0?speaker_label(cue):L"")+cue.zh[i],moved.zh)<=size[0]*.901f);
            for(const auto& line:cue.en) assert(text_width(line,moved.en)<=size[0]*.901f);
            ++checks;
        }
    }
    auto normal=subtitle_layout(g_tracks[0].cues[0],800,600,g_cfg.dialogue);
    assert(std::fabs(normal.zh-19.8f)<.01f && std::fabs(normal.en-13.2f)<.01f);
    for(float px:{3.f,6.f,12.f,24.f,48.f,128.f})
        assert(caption_shadow(px)*std::sqrt(2.f)<=3.001f);
    puts("PASS default Chinese 3.3% (19.8 px) and English 2.2% (13.2 px) at 600p");
    printf("PASS %u cue/size/position layouts: screen bounds, bilingual widths and tutorial separation\n", checks);
}

static unsigned quadCalls=0;
static void __cdecl native_quad_test(float x0,float y0,float x1,float y1,float u0,float v0,float u1,float v1,
        DWORD c0,DWORD c1,DWORD c2,DWORD c3,float angle,DWORD flags,void* texture) {
    assert(x0==.2f && x1==.8f && y1>y0 && u0==0 && v0==0 && u1==1 && v1==1);
    assert(c0==c1 && c1==c2 && c2==c3 && angle==0 && flags==7);
    ++quadCalls;
}
static void __thiscall native_text_control_test(void* self) {
    const wchar_t* text=*static_cast<const wchar_t**>(self);
    if (!*text) return; // Hidden/empty native control submits no glyphs.
    layout_ui_quad(.2f,.78f,.8f,.83f,0,0,1,1,0xffffffff,0xffffffff,0xffffffff,0xffffffff,0,7,(void*)1);
    if (wcschr(text,L'\n'))
        layout_ui_quad(.2f,.86f,.8f,.92f,0,0,1,1,0xffffffff,0xffffffff,0xffffffff,0xffffffff,0,7,(void*)1);
}
static void test_native_bounds() {
    g_origUiQuad=native_quad_test;
    g_nativeTextControlDraw=native_text_control_test;
    const wchar_t* tutorial=L"";
    g_tutorialControl=&tutorial;
    volatile NativeTextControlDraw draw=observe_tutorial_control;
    for (auto text:{L"按 [中键]\n镜头回中",L"按 [左键]",L"按 [Space] 跳跃",L"按 [右键]\n靠墙跑动\n即可沿墙奔跑"}) {
        tutorial=text;g_uiTextBounds={};
        // Identical words in a menu must not be mistaken for teaching.
        const wchar_t* menu=text;draw(&menu);
        assert(!g_uiTextBounds.visible() && !g_captureTutorial);
        draw(&tutorial);
        assert(g_uiTextBounds.top==.78f);
        assert(g_uiTextBounds.bottom==(wcschr(text,L'\n')?.92f:.83f));
        auto moved=subtitle_layout(g_tracks[0].cues[0],800,600,g_cfg.dialogue,g_uiTextBounds);
        assert(moved.top+moved.height<=.765f*600+.01f);
        assert(!g_captureTutorial);
    }
    // Non-tutorial and transparent quads cannot expand the obstacle.
    float top=g_uiTextBounds.top;
    layout_ui_quad(.2f,.5f,.8f,.9f,0,0,1,1,0xffffffff,0xffffffff,0xffffffff,0xffffffff,0,7,nullptr);
    g_captureTutorial=true;
    layout_ui_quad(.2f,.5f,.8f,.9f,0,0,1,1,0,0,0,0,0,7,(void*)1);
    assert(g_uiTextBounds.top==top);
    g_uiTextBounds={};g_captureTutorial=false;tutorial=L"";draw(&tutorial);
    assert(!g_uiTextBounds.visible());
    auto restored=subtitle_layout(g_tracks[0].cues[0],800,600,g_cfg.dialogue,g_uiTextBounds);
    auto normal=subtitle_layout(g_tracks[0].cues[0],800,600,g_cfg.dialogue);
    assert(restored.top==normal.top);
    g_tutorialControl=nullptr;
    puts("PASS tutorial control: short prompts, dynamic keys, wrapped bounds, menu exclusion and disappearance");
}

static void save_bitmap(const char* path, int w, int h, const std::vector<DWORD>& pixels) {
    BITMAPFILEHEADER file={}; BITMAPINFOHEADER info={};
    info.biSize=sizeof(info);info.biWidth=w;info.biHeight=-h;info.biPlanes=1;info.biBitCount=32;
    file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(info);file.bfSize=file.bfOffBits+pixels.size()*4;
    FILE* out=fopen(path,"wb");assert(out);
    fwrite(&file,sizeof(file),1,out);fwrite(&info,sizeof(info),1,out);fwrite(pixels.data(),4,pixels.size(),out);fclose(out);
}

static void test_movie_labels() {
    g_cur=find_track("P3C_010"); assert(g_cur);
    g_movieActive=true;g_fps=100;g_frame=300;g_cfg.offset=0;
    assert(current_cue(nullptr)->speaker==L"凯琳娜");
    // Exercise all supported Bink pixel formats, including padded row pitch.
    g_cfg.movie.height=.045f;
    for(const auto& dimensions : {std::pair<int,int>{800,600}, {640,448}}) for(int bpp=2;bpp<=4;++bpp){
        const int w=dimensions.first,h=dimensions.second,pitch=w*bpp+16;
        std::vector<unsigned char> buffer(pitch*h,0);
        for(int y=0;y<h;++y) memset(buffer.data()+y*pitch+w*bpp,0xa5,16);
        compose_into_buffer(buffer.data(),pitch,bpp,w,h);
        unsigned gold=0,white=0;std::vector<DWORD> pixels;
        for(int y=0;y<h;++y){
            for(int j=0;j<16;++j)assert(buffer[y*pitch+w*bpp+j]==0xa5);
            for(int x=0;x<w;++x){
                const auto* p=buffer.data()+y*pitch+x*bpp;DWORD color;
                if(bpp==2){unsigned v=p[0]|(p[1]<<8);color=(((v>>11)&31)<<19)|(((v>>5)&63)<<10)|((v&31)<<3);}
                else color=(p[2]<<16)|(p[1]<<8)|p[0];
                if(sand_gold(color))++gold;
                if((color&255)>190 && ((color>>8)&255)>190 && (color>>16)>190)++white;
                if(y<h/2 || x<30 || x>=w-30)assert(color==0);
                pixels.push_back(color);
            }
        }
        assert(gold>50 && white>100);
        if(bpp==4) save_bitmap(w==800?"build/movie-speaker-800x600.bmp":"build/movie-speaker-640x448.bmp",w,h,pixels);
        printf("PASS Bink %dx%d %d-bit: %u gold name pixels, %u body pixels, no backdrop\n",w,h,bpp*8,gold,white);
    }
    g_movieActive=false;g_cur=nullptr;
}
int main() {
    g_log = fopen("build/render-test.log", "w");
    assert(g_log);
    GetCurrentDirectoryA(MAX_PATH, g_dir);
    strcat(g_dir, "\\dist\\pop3-zh-patch\\payload");
    load_config();
    assert(ui_font_pages().size() == 6);
    g_cfg.dialogue.bottom = .075f; g_cfg.gap = 1.22f;
    load_subs(); install_gameplay_subtitles();
    assert(g_voiceTracks.size() >= 539);
    unsigned labels=0;
    for(const auto& t:g_tracks) for(const auto& c:t.cues){assert(!c.speaker.empty());++labels;}
    assert(labels==1094);
    load_atlas(); test_layout(); test_native_bounds();
    // A single audio resource switches between all three central speakers.
    auto mixed=find_track("VOICE_00880022");assert(mixed && mixed->cues.size()==13);
    assert(mixed->cues[0].speaker==L"王子");
    assert(mixed->cues[1].speaker==L"法拉");
    assert(mixed->cues[3].speaker==L"黑暗王子");
    assert(g_cfg.force_windowed == 0);
    D3DPRESENT_PARAMETERS unchanged = {}; unchanged.BackBufferWidth = 800;
    unchanged.BackBufferHeight = 600; unchanged.FullScreen_RefreshRateInHz = 60;
    auto original = unchanged; windowed_parameters(&unchanged);
    assert(!memcmp(&original, &unchanged, sizeof(original)));

    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "CaptionRenderTest";
    RegisterClassA(&wc);
    HWND wnd = CreateWindowA(wc.lpszClassName,"CaptionRenderTest",WS_OVERLAPPEDWINDOW,
        0,0,800,600,NULL,NULL,wc.hInstance,NULL);
    auto create = (Direct3DCreate9_t)GetProcAddress(load_real_d3d9(), "Direct3DCreate9");
    IDirect3D9* d3d = create(D3D_SDK_VERSION); assert(d3d);
    D3DPRESENT_PARAMETERS pp = {}; pp.Windowed=TRUE; pp.hDeviceWindow=wnd;
    pp.BackBufferWidth=800; pp.BackBufferHeight=600; pp.BackBufferFormat=D3DFMT_X8R8G8B8;
    pp.SwapEffect=D3DSWAPEFFECT_DISCARD;
    ok(d3d->CreateDevice(0,D3DDEVTYPE_HAL,wnd,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&pp,&g_dev));
    auto dev=g_dev;
    g_origEndScene=(HRESULT(__stdcall*)(IDirect3DDevice9*))(*(void***)dev)[42];
    g_origReset=(Reset_t)(*(void***)dev)[16];
    const UINT sizes[][2]={{800,600},{1280,720},{1920,1080},{2560,1440},{1280,800},{1920,1200},{2560,1600}};
    for (int pass=0; pass<7; ++pass) {
        if (pass) { pp.BackBufferWidth=sizes[pass][0];pp.BackBufferHeight=sizes[pass][1];ok(hooked_Reset(dev,&pp)); }
        ok(dev->Clear(0,NULL,D3DCLEAR_TARGET,0xff405060,1,0));
        IDirect3DSurface9 *rt=nullptr,*depth=nullptr;
        ok(dev->CreateRenderTarget(320,240,D3DFMT_X8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&rt,NULL));
        ok(dev->CreateDepthStencilSurface(320,240,D3DFMT_D16,D3DMULTISAMPLE_NONE,0,TRUE,&depth,NULL));
        ok(dev->SetRenderTarget(0,rt)); ok(dev->SetDepthStencilSurface(depth));
        D3DVIEWPORT9 vp={7,9,200,150,.2f,.8f};ok(dev->SetViewport(&vp));
        const D3DRENDERSTATETYPE states[]={D3DRS_SRGBWRITEENABLE,D3DRS_FOGENABLE,
            D3DRS_STENCILENABLE,D3DRS_ZENABLE,D3DRS_BLENDOP,D3DRS_FILLMODE};
        const DWORD values[]={TRUE,TRUE,TRUE,TRUE,D3DBLENDOP_SUBTRACT,D3DFILL_WIREFRAME};
        for (unsigned i=0;i<6;++i)ok(dev->SetRenderState(states[i],values[i]));
        ok(dev->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_ADD));
        ok(dev->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_COUNT2));
        publish_voice((void*)1,0x0081004f,1.f);
        assert(gameplay_cue()); present_subtitles(dev);
        for(unsigned i=0;i<6;++i){DWORD value;ok(dev->GetRenderState(states[i],&value));assert(value==values[i]);}
        DWORD stage;ok(dev->GetTextureStageState(1,D3DTSS_COLOROP,&stage));assert(stage==D3DTOP_ADD);
        ok(dev->GetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,&stage));assert(stage==D3DTTFF_COUNT2);
        D3DVIEWPORT9 after;ok(dev->GetViewport(&after));assert(!memcmp(&vp,&after,sizeof(vp)));
        IDirect3DSurface9* actual;ok(dev->GetRenderTarget(0,&actual));assert(actual==rt);actual->Release();
        ok(dev->GetDepthStencilSurface(&actual));assert(actual==depth);actual->Release();
        IDirect3DSurface9 *back,*read;
        ok(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back));
        ok(dev->CreateOffscreenPlainSurface(pp.BackBufferWidth,pp.BackBufferHeight,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&read,NULL));
        ok(dev->GetRenderTargetData(back,read));
        D3DLOCKED_RECT lr;ok(read->LockRect(&lr,NULL,D3DLOCK_READONLY));
        unsigned light=0, dark=0, gold=0; std::vector<DWORD> pixels;
        for(UINT y=0;y<pp.BackBufferHeight;++y)for(UINT x=0;x<pp.BackBufferWidth;++x){
            DWORD color=*(DWORD*)((char*)lr.pBits+y*lr.Pitch+x*4)&0xffffff;
            if(y<pp.BackBufferHeight/2)assert(color==0x405060);
            if((color&255)>180 && ((color>>8)&255)>180 && (color>>16)>180)++light;
            if(color<0x405060)++dark;
            if(sand_gold(color))++gold;
            pixels.push_back(color);
        }
        assert(light>300 && dark>300 && gold>50);
        // No full-width backdrop: scene edges stay unchanged even below the text.
        for(UINT y=0;y<pp.BackBufferHeight;++y)assert(pixels[y*pp.BackBufferWidth]==0x405060);
        if(!pass) save_bitmap("build/overlay-800x600.bmp",800,600,pixels);
        read->UnlockRect();read->Release();
        ok(dev->SetDepthStencilSurface(NULL));ok(dev->SetRenderTarget(0,back));
        back->Release();rt->Release();depth->Release();
        printf("PASS %ux%u: %u body / %u gold pixels, preserved scene pixels/target/depth/viewport/states\n",pp.BackBufferWidth,pp.BackBufferHeight,light,gold);
    }
    remove_voice((void*)1);
    test_movie_labels();
    if(g_sb){g_sb->Release();g_sb=nullptr;}
    if(g_tex){g_tex->Release();g_tex=nullptr;}
    dev->Release();d3d->Release();DestroyWindow(wnd);
}
