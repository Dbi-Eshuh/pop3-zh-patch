// Native Magma layout: render geometry is also the source of hit-test bounds.
// All addresses are RVAs in the supported Steam POP3.EXE, never disk writes.
#include "ui_layout_rules.h"

template<class T> static T& ui_field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<unsigned char*>(object)+offset);
}
static unsigned char* g_uiBase = nullptr;
static int g_nativeUiWidth = 640;
static double g_nativeHudAspect = 4.0/3;
static int g_nativeHudOffset = -170;
struct UiGeometry {
    void* data;
    short left, right;
    bool rectangle;
    UiAnchor anchor;
};
struct UiRootLayout {
    std::vector<UiGeometry> geometry;
    std::vector<void*> lists;
};
static std::map<void*,UiRootLayout> g_uiLayouts;
using UiLoad = void*(__thiscall*)(void*, unsigned, const char*);
using UiDestroy = void*(__thiscall*)(void*, unsigned);
using UiDraw = void(__thiscall*)(void*);
static UiLoad g_uiLoad = nullptr;
static UiDestroy g_uiDestroy = nullptr;
static UiDraw g_uiDraw = nullptr;

static void apply_native_geometry(UiRootLayout& root, int width) {
    for (auto& item : root.geometry) {
        int shift = native_ui_offset(item.anchor,width);
        ui_field<short>(item.data,0x1c) = short(item.left+shift);
        if (item.rectangle)
            ui_field<short>(item.data,0x1e) = short(item.right+shift+(item.anchor==UiAnchor::Stretch ? width-640 : 0));
    }
    // Lists cache their content rectangle (including the shared row columns).
    for (auto list : root.lists) ui_field<unsigned char>(list,0xc8) |= 0x20;
}
static void register_native_root(void* root) {
    if (!root || g_uiLayouts.count(root)) return;
    const auto& name = ui_field<PcString>(root,0x40);
    if (strcmp(name.c_str(),"P3Main") && strcmp(name.c_str(),"P3Common") && strcmp(name.c_str(),"P3InGame")) return;
    UiRootLayout layout;
    auto add = [&](void* geom, UiAnchor anchor) {
        auto vt = ui_field<unsigned char*>(geom,0);
        bool rectangle = vt == g_uiBase+0x596bac || vt == g_uiBase+0x596b54;
        if (!rectangle && vt != g_uiBase+0x596c68) return;
        for (auto& item : layout.geometry) if (item.data==geom) return;
        layout.geometry.push_back({geom,ui_field<short>(geom,0x1c),ui_field<short>(geom,0x1e),rectangle,anchor});
    };
    auto begin = ui_field<void**>(root,8), end = ui_field<void**>(root,12);
    for (auto p=begin; p!=end; ++p) {
        void* scene = *p;
        unsigned page = ui_field<unsigned>(scene,0x3c);
        auto first = ui_field<void**>(scene,0x30), last = ui_field<void**>(scene,0x34);
        for (auto h=first; h!=last; ++h) {
            void* obj = ui_field<void*>(*h,0x28);
            // P3Common/P_Tutorial/Text: its draw supplies visible bounds each frame.
            if (!strcmp(name.c_str(),"P3Common") && page==0xad4a224f &&
                ui_field<unsigned>(*h,0x24)==0x9bb908f9) {
                g_tutorialRoot=root; g_tutorialControl=obj;
            }
            if (ui_field<unsigned char*>(obj,0)==g_uiBase+0x595c60) layout.lists.push_back(obj);
            auto anchor = native_ui_anchor(page,ui_field<unsigned>(*h,0x24));
            if (anchor==UiAnchor::Left) continue;
            add(ui_field<void*>(obj,4),anchor);
            // Animated tracks copy their geometry from keyframes before drawing.
            if (void* track = ui_field<void*>(*h,0x2c)) {
                auto kb=ui_field<void**>(track,4), ke=ui_field<void**>(track,8);
                for (auto k=kb;k!=ke;++k) add(ui_field<void*>(*k,4),anchor);
            }
        }
    }
    logmsg("[ui-layout] %s: %u anchored geometries, %u lists",name.c_str(),(unsigned)layout.geometry.size(),(unsigned)layout.lists.size());
    g_uiLayouts.emplace(root,std::move(layout));
    apply_native_geometry(g_uiLayouts[root],g_nativeUiWidth);
}
static void write_ui_code(unsigned rva, const void* data, size_t size) {
    DWORD old;
    auto address=g_uiBase+rva;
    if (!VirtualProtect(address,size,PAGE_EXECUTE_READWRITE,&old)) return;
    memcpy(address,data,size);
    VirtualProtect(address,size,old,&old);
    FlushInstructionCache(GetCurrentProcess(),address,size);
}
static void refresh_native_ui() {
    if (!g_uiBase) return;
    int width=native_ui_width(g_backbufferWidth,g_backbufferHeight);
    g_nativeHudAspect=native_hud_aspect(g_backbufferWidth,g_backbufferHeight);
    int hudOffset=native_hud_offset(g_backbufferWidth,g_backbufferHeight);
    if (hudOffset!=g_nativeHudOffset) {
        // This immediate is used only inside the native HUD draw loop. That
        // loop restores the renderer's projection and offset after each widget.
        write_ui_code(0x67140,&hudOffset,4);
        g_nativeHudOffset=hudOffset;
    }
    if (width!=g_nativeUiWidth) {
        for (auto& entry:g_uiLayouts) apply_native_geometry(entry.second,width);
        // Raw DirectInput deltas and the drawn dagger cursor use these same
        // logical units. Only the clamp and initial center were fixed at 640.
        write_ui_code(0x2ec85,&width,4);
        write_ui_code(0x2ec8c,&width,4);
        short center=short(width/2);
        write_ui_code(0x2ebe3,&center,2);
        if (void* manager=ui_field<void*>(g_uiBase,0xa6d83c)) {
            auto& x=ui_field<short>(manager,0x26);
            x=short((int)x*width/g_nativeUiWidth);
        }
        g_nativeUiWidth=width;
        logmsg("[ui-layout] backbuffer %ux%u, logical %dx480",g_backbufferWidth,g_backbufferHeight,width);
    }
    if (void* context=ui_field<void*>(g_uiBase,0xa6fc58)) {
        ui_field<short>(context,0x58)=short(width);
        ui_field<short>(context,0x5a)=480;
    }
}
static void* __thiscall load_native_ui(void* self,unsigned flags,const char* name) {
    void* root=g_uiLoad(self,flags,name);
    register_native_root(root);
    refresh_native_ui();
    return root;
}
static void* __thiscall destroy_native_ui(void* self,unsigned flags) {
    // Remove addresses before the engine releases them, including allocator reuse.
    if (self==g_tutorialRoot) { g_tutorialRoot=nullptr; g_tutorialControl=nullptr; }
    g_uiLayouts.erase(self);
    return g_uiDestroy(self,flags);
}
static void __thiscall draw_native_ui(void* self) {
    refresh_native_ui();
    g_uiDraw(self);
}
static double __cdecl native_aspect_distance(double fromFourThree) {
    return std::min(std::fabs(fromFourThree),std::min(std::fabs(fromFourThree-(16.0/9-4.0/3)),
                                                    std::fabs(fromFourThree-(16.0/10-4.0/3))));
}
static void install_native_ui_layout() {
    if (g_uiBase) return;
    char host[MAX_PATH]; GetModuleFileNameA(nullptr,host,MAX_PATH);
    auto file=strrchr(host,'\\');
    if (_stricmp(file ? file+1 : host,"POP3.EXE")) return;
    auto base=(unsigned char*)GetModuleHandleA(nullptr);
    const struct {unsigned rva; std::initializer_list<unsigned char> bytes;} signatures[]={
        {0x57ff8c,{0x40,0xe3,0x41,0x00}}, {0x595cb8,{0xf0,0xae,0x8d,0x00}},
        {0x47eac6,{0xe8,0xb5,0x2f,0x05,0x00}}, {0x11e8d,{0xe8,0x24,0xea,0x4e,0x00}},
        {0x2ec84,{0x3d,0x80,0x02,0,0}}, {0x2ec8b,{0xb8,0x80,0x02,0,0}},
        {0x2ebde,{0x66,0xc7,0x44,0x24,0x08,0x40,0x01}},
        {0x47ea2a,{0x0f,0x84,0x8d,0,0,0}}, {0x47ead8,{0x74,0x0b}},
        {0x67103,{0x74,0x3f}}, {0x6715c,{0x74,0x17}},
        {0x6710e,{0xdc,0x0d,0x58,0xd1,0x97,0}},
        {0x6713a,{0xc7,0x80,0x1c,0x01,0,0,0x56,0xff,0xff,0xff}}
    };
    for (auto& sig:signatures) if (memcmp(base+sig.rva,sig.bytes.begin(),sig.bytes.size())) {
        logmsg("[ui-layout] unsupported instructions at RVA %x",sig.rva); return;
    }
    g_uiBase=base;
    g_uiLoad=(UiLoad)(base+0x1e340); g_uiDestroy=(UiDestroy)(base+0x4daef0); g_uiDraw=(UiDraw)(base+0x4d1a80);
    auto load=load_native_ui; auto destroy=destroy_native_ui;
    write_ui_code(0x57ff8c,&load,4); write_ui_code(0x595cb8,&destroy,4);
    const struct {unsigned rva; const void* target;} calls[]={
        {0x47eac6,(const void*)draw_native_ui},{0x11e8d,(const void*)native_aspect_distance}
    };
    for(auto& call:calls) {
        int relative=(int)((intptr_t)call.target-(intptr_t)(base+call.rva+5));
        write_ui_code(call.rva+1,&relative,4);
    }
    // Replace the engine's optional fixed 0.75 horizontal menu squeeze with
    // the aspect-aware logical viewport. Skip both its push and matching pop.
    const unsigned char skipSqueeze[]={0xe9,0x8e,0,0,0,0x90}, skipPop=0xeb;
    write_ui_code(0x47ea2a,skipSqueeze,6); write_ui_code(0x47ead8,&skipPop,1);
    // Redirect only the HUD instruction's constant operand; the shared 4:3
    // constant and the scene's camera/billboard paths remain engine-owned.
    auto hudAspect=&g_nativeHudAspect;
    write_ui_code(0x67110,&hudAspect,4);
    // Apply AND restore the local HUD projection for every ratio, including
    // the original menu's 5:4 modes. Do not change the global widescreen flag.
    const unsigned char alwaysHud[]={0x90,0x90};
    write_ui_code(0x67103,alwaysHud,2); write_ui_code(0x6715c,alwaysHud,2);
    logmsg("[ui-layout] native anchors, HUD edge placement, widescreen modes and mouse bounds installed");
}
