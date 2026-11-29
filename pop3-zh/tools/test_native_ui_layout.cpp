// Run without a game window. Fixtures use the observed Magma object layout;
// exercise the production registration, resize and destruction paths.
#include "../src/d3d9-proxy/proxy.cpp"
#include <cassert>
#include <array>

static unsigned char hudRenderer[0x124]={}, hudSettings[0x1b7]={};
static void* hudRendererPtr=hudRenderer;
static void* hudSettingsPtr=hudSettings;
static int hudUpdates=0,hudDraws=0,expectedHudOffset=0;
static float expectedHudScale=0;
static void* expectedHud=nullptr;
static void __thiscall update_hud_fixture(void*) { ++hudUpdates; }
static void __thiscall draw_hud_fixture(void* widget,void* hud) {
    assert(hud==expectedHud);
    unsigned index=ui_field<unsigned>(widget,4);
    bool centered=(index>=25 && index<=29)||index==47||index==85||index==48||index==49;
    assert(std::fabs(ui_field<float>(hudRenderer,0xf4)-expectedHudScale)<.001f);
    assert(ui_field<int>(hudRenderer,0x11c)==(centered?13:expectedHudOffset));
    ++hudDraws;
}
static void test_native_hud_loop() {
    // Execute the supported EXE's real HUD loop in isolation, replacing only
    // its external globals and widget callbacks. This checks native restoration
    // and centered-widget exceptions, not a second C++ copy of the algorithm.
    const char* exePath = getenv("POP3_EXE_PATH");
    if (!exePath || !*exePath) exePath = "D:/steam/steamapps/common/Prince of Persia Two Thrones/POP3.EXE";
    FILE* f=fopen(exePath,"rb");assert(f);
    fseek(f,0,SEEK_END);std::vector<unsigned char> exe(ftell(f));rewind(f);
    assert(fread(exe.data(),1,exe.size(),f)==exe.size());fclose(f);
    auto nt=(IMAGE_NT_HEADERS*)(exe.data()+((IMAGE_DOS_HEADER*)exe.data())->e_lfanew);
    auto section=IMAGE_FIRST_SECTION(nt);unsigned char* source=nullptr;
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)
        if(0x670a0>=section[i].VirtualAddress && 0x670a0<section[i].VirtualAddress+section[i].SizeOfRawData)
            source=exe.data()+section[i].PointerToRawData+0x670a0-section[i].VirtualAddress;
    assert(source);
    auto code=(unsigned char*)VirtualAlloc(nullptr,0x1000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);assert(code);
    memcpy(code,source,0xec);
    for(unsigned i=0;i+4<=0xec;++i) {
        unsigned value;memcpy(&value,code+i,4);
        void* replacement=value==0xcf0218?(void*)&hudRendererPtr:value==0xa01ef4?(void*)&hudSettingsPtr:nullptr;
        if(replacement)memcpy(code+i,&replacement,4);
    }
    assert(code[0x18]==0xe8 && ui_field<unsigned>(code,0xa0)==unsigned(-170));
    int call=(intptr_t)update_hud_fixture-(intptr_t)(code+0x1d);memcpy(code+0x19,&call,4);
    auto aspect=&g_nativeHudAspect;memcpy(code+0x70,&aspect,4);
    assert(code[0x63]==0x74 && code[0xbc]==0x74);
    memset(code+0x63,0x90,2);memset(code+0xbc,0x90,2);
    unsigned char hud[0x17c]={},widgets[90][12]={};
    void* vtable[]={nullptr,(void*)draw_hud_fixture};expectedHud=hud;
    for(unsigned i=0;i<90;++i) {
        ui_field<void*>(widgets[i],0)=vtable;ui_field<unsigned>(widgets[i],4)=i;
        ui_field<unsigned>(widgets[i],8)=1;ui_field<void*>(hud,0x14+i*4)=widgets[i];
    }
    for(auto size:{std::array<unsigned,2>{800,600},{2560,1440},{1280,800},{1280,1024},{3440,1440},{800,600}}) {
        bool wide=size[0]*3>size[1]*4;hudSettings[0x1b6]=wide;
        ui_field<float>(hudRenderer,0xf4)=123.f;ui_field<float>(hudRenderer,0xf8)=100.f;
        ui_field<int>(hudRenderer,0x11c)=13;hudUpdates=hudDraws=0;
        g_nativeHudAspect=native_hud_aspect(size[0],size[1]);
        int offset=native_hud_offset(size[0],size[1]);memcpy(code+0xa0,&offset,4);
        expectedHudOffset=offset;expectedHudScale=float(100*g_nativeHudAspect);
        FlushInstructionCache(GetCurrentProcess(),code,0xec);
        assert(((int(__cdecl*)(void*))code)(hud)==1);
        assert(hudUpdates==90 && hudDraws==90);
        assert(ui_field<float>(hudRenderer,0xf4)==123.f && ui_field<int>(hudRenderer,0x11c)==13);
    }
    // Execute the native inverse projection with no external calls. The HUD
    // converts its pixel vertices through this transform before the renderer
    // projects them again. The previous test omitted this division and falsely
    // treated the integer HUD offset as physical screen pixels.
    unsigned char* inverseSource=nullptr;
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)
        if(0x4ce90>=section[i].VirtualAddress && 0x4ce90<section[i].VirtualAddress+section[i].SizeOfRawData)
            inverseSource=exe.data()+section[i].PointerToRawData+0x4ce90-section[i].VirtualAddress;
    assert(inverseSource);memcpy(code+0x100,inverseSource,0x52);
    FlushInstructionCache(GetCurrentProcess(),code+0x100,0x52);
    auto inverse=(void(__cdecl*)(void*,float*,const float*))(code+0x100);
    for(auto size:{std::array<unsigned,2>{800,600},{1920,1080},{2560,1440},{1280,800},{1920,1200},{1280,1024},{3440,1440}}) {
        float w=float(size[0]),h=float(size[1]),a=float(native_hud_aspect(size[0],size[1]));
        unsigned char projection[0x24]={};
        ui_field<float>(projection,0x14)=a;ui_field<float>(projection,0x18)=1.f;
        ui_field<float>(projection,0x1c)=w*.5f;ui_field<float>(projection,0x20)=h*.5f;
        // Observed HUD origin and main dial dimensions; no screenshot estimate.
        float left=w/64+native_hud_offset(size[0],size[1]),top=h*.02083f;
        float vertex[]={left,top,1},world[3];inverse(projection,world,vertex);
        float screenLeft=world[0]+w*.5f,screenTop=h*.5f-world[1];
        assert(std::fabs(screenLeft-screenTop)<.6f);
        float corner[]={left+w*.15f,top+h*.20f,1};inverse(projection,world,corner);
        assert(std::fabs((world[0]+w*.5f-screenLeft)-(h*.5f-world[1]-screenTop))<.001f);
    }
    VirtualFree(code,0,MEM_RELEASE);
    puts("PASS native HUD: equal projected left/top margins, square dial, 90 widgets and renderer restoration (5:4 through 21:9)");
}

struct WidgetFixture {
    unsigned char geom[0x30]={}, object[0xd0]={}, handle[0x30]={};
    WidgetFixture(unsigned id, bool rect, short x, short second, bool list=false) {
        ui_field<unsigned char*>(geom,0)=g_uiBase+(rect?0x596bac:0x596c68);
        ui_field<short>(geom,0x1c)=x; ui_field<short>(geom,0x1e)=second;
        ui_field<float>(geom,0x24)=ui_field<float>(geom,0x28)=1.f;
        ui_field<unsigned char*>(object,0)=g_uiBase+(list?0x595c60:0x5954c0);
        ui_field<void*>(object,4)=geom;
        ui_field<unsigned>(handle,0x24)=id;ui_field<void*>(handle,0x28)=object;
    }
    short x() {return ui_field<short>(geom,0x1c);}
    short second() {return ui_field<short>(geom,0x1e);}
};
static void* __thiscall destroyed(void* root,unsigned flags) {
    assert(flags==1 && !g_uiLayouts.count(root)); return root;
}
int main() {
    g_uiBase=(unsigned char*)0x400000;g_nativeUiWidth=640;
    WidgetFixture label(0xb28e0c5a,false,70,150),slider(0x6bd238d7,false,330,146),
        value(0x680cb67a,true,522,630),back(0xcdfc6e09,false,0,425),
        defaults(0x123b4c35,false,460,425),time(0xcfa6377b,true,330,472),
        caption(0x39c170f9,true,0,300),list(0x25a158b9,false,118,169,true),
        picture(0x9216050a,true,439,583),shade(0x9e026a73,true,-30,669),
        yes(0x4daa7349,false,250,300),text(0x9bb908f9,true,0,633),
        tutorial(0x9bb908f9,true,25,615);
    void* display[]={label.handle,slider.handle,value.handle,back.handle,defaults.handle};
    void* row[]={caption.handle,time.handle};
    void* save[]={list.handle,picture.handle,shade.handle};
    void* popup[]={yes.handle,text.handle};
    void* teaching[]={tutorial.handle};
    unsigned char scenes[5][0x80]={},root[0x70]={};
    void* scenePointers[]={scenes[0],scenes[1],scenes[2],scenes[3],scenes[4]};
    auto scene=[&](int index,unsigned id,void** first,size_t size) {
        ui_field<unsigned>(scenes[index],0x3c)=id;
        ui_field<void**>(scenes[index],0x30)=first;ui_field<void**>(scenes[index],0x34)=first+size;
    };
    scene(0,0x551b6e53,display,5);scene(1,0x44f63a32,row,2);
    scene(2,0x52829828,save,3);scene(3,0x05e006e4,popup,2);
    scene(4,0xad4a224f,teaching,1);
    ui_field<void**>(root,8)=scenePointers;ui_field<void**>(root,12)=scenePointers+5;
    auto& name=ui_field<PcString>(root,0x40);strcpy(name.data.small,"P3Common");name.size=8;name.capacity=15;
    register_native_root(root);
    assert(g_uiLayouts.size()==1 && g_uiLayouts[root].lists.size()==1);
    assert(g_tutorialRoot==root && g_tutorialControl==tutorial.object);
    for(auto size: {std::array<unsigned,2>{1600,1200},{1280,720},{1920,1080},{1280,800},{1920,1200},{800,600}}) {
        int w=native_ui_width(size[0],size[1]),extra=w-640;
        apply_native_geometry(g_uiLayouts[root],w);
        assert(label.x()==70 && label.second()==150 && back.x()==0 && back.second()==425);
        assert(slider.x()==330+extra && slider.second()==146 && defaults.x()==460+extra);
        assert(value.x()==522+extra && value.second()-value.x()==108);
        assert(caption.x()==0 && list.x()==118 && time.x()==330+extra);
        assert(picture.x()==439+extra && picture.second()-picture.x()==144);
        assert(shade.x()==-30 && shade.second()==669+extra);
        assert(yes.x()==250+extra/2 && text.x()==extra/2 && text.second()-text.x()==633);
        assert(ui_field<float>(slider.geom,0x24)==1.f && ui_field<unsigned char>(list.object,0xc8)&0x20);
        // Equal physical scale on both axes; rounded logical width has <0.1% error.
        assert(std::fabs((double)size[0]/w/((double)size[1]/480)-1)<.001);
        register_native_root(root); // duplicate load must not recapture shifted coordinates
        apply_native_geometry(g_uiLayouts[root],w);
        assert(slider.x()==330+extra);
    }
    g_uiDestroy=destroyed;assert(destroy_native_ui(root,1)==root);
    assert(!g_tutorialRoot && !g_tutorialControl);
    assert(g_uiLayouts.empty());register_native_root(root); // allocator address reuse
    assert(g_tutorialRoot==root && g_tutorialControl==tutorial.object);
    apply_native_geometry(g_uiLayouts[root],768);assert(slider.x()==458);
    for(double ratio:{4.0/3,16.0/9,16.0/10}) assert(native_aspect_distance(ratio-4.0/3)<1e-9);
    assert(native_aspect_distance(1.0-4.0/3)>.1);
    assert(native_hud_offset(800,600)==0 && native_hud_offset(1600,1200)==0);
    assert(native_hud_offset(1280,720)==-213 && native_hud_offset(2560,1440)==-427);
    assert(native_hud_offset(1280,800)==-128 && native_hud_offset(1920,1200)==-192);
    assert(native_hud_offset(1280,1024)==40);
    g_uiLayouts.clear();g_uiBase=nullptr;
    g_vtRect1=g_vtRect2=g_vtPoint=g_vtList=nullptr;
    test_native_hud_loop();
    puts("PASS native UI: aspect scale, edge margins, save columns, popup center, resize reversibility, load/unload lifecycle");
}
