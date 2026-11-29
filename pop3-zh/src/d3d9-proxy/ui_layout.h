// Native Magma layout: render geometry is also the source of hit-test bounds.
// All addresses are RVAs in the supported Steam POP3.EXE, with dynamic PE
// byte-pattern fallbacks for Retail DVD / No-CD / Ubisoft Connect / GOG builds.
#include "pe_scanner.h"
#include "ui_layout_rules.h"

template<class T> static T& ui_field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<unsigned char*>(object)+offset);
}
static unsigned char* g_uiBase = nullptr;
static int g_nativeUiWidth = 640;
static double g_nativeHudAspect = 4.0/3;
static int g_nativeHudOffset = -170;

// Dynamically resolved vtable and instruction/global pointers (defaulting to Steam RVAs)
static unsigned char *g_vtRect1 = nullptr, *g_vtRect2 = nullptr, *g_vtPoint = nullptr, *g_vtList = nullptr;
static unsigned char *g_patchHudOffset = nullptr, *g_patchMouseClamp1 = nullptr, *g_patchMouseClamp2 = nullptr, *g_patchMouseCenter = nullptr;
static void **g_ptrUiManager = nullptr, **g_ptrUiContext = nullptr;

static void ensure_ui_vtable_ptrs() {
    if (!g_uiBase) return;
    if (!g_vtRect1)  g_vtRect1  = g_uiBase + 0x596bac;
    if (!g_vtRect2)  g_vtRect2  = g_uiBase + 0x596b54;
    if (!g_vtPoint)  g_vtPoint  = g_uiBase + 0x596c68;
    if (!g_vtList)   g_vtList   = g_uiBase + 0x595c60;
}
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
    ensure_ui_vtable_ptrs();
    const auto& name = ui_field<PcString>(root,0x40);
    if (strcmp(name.c_str(),"P3Main") && strcmp(name.c_str(),"P3Common") && strcmp(name.c_str(),"P3InGame")) return;
    UiRootLayout layout;
    auto add = [&](void* geom, UiAnchor anchor) {
        auto vt = ui_field<unsigned char*>(geom,0);
        bool rectangle = vt == g_vtRect1 || vt == g_vtRect2;
        if (!rectangle && vt != g_vtPoint) return;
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
            if (ui_field<unsigned char*>(obj,0)==g_vtList) layout.lists.push_back(obj);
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
static void write_ui_ptr(void* address, const void* data, size_t size) {
    if (!address) return;
    DWORD old;
    if (!VirtualProtect(address,size,PAGE_EXECUTE_READWRITE,&old)) return;
    memcpy(address,data,size);
    VirtualProtect(address,size,old,&old);
    FlushInstructionCache(GetCurrentProcess(),address,size);
}
static void write_ui_code(unsigned rva, const void* data, size_t size) {
    write_ui_ptr(g_uiBase+rva, data, size);
}
static void refresh_native_ui() {
    if (!g_uiBase) return;
    int width=native_ui_width(g_backbufferWidth,g_backbufferHeight);
    g_nativeHudAspect=native_hud_aspect(g_backbufferWidth,g_backbufferHeight);
    int hudOffset=native_hud_offset(g_backbufferWidth,g_backbufferHeight);
    if (hudOffset!=g_nativeHudOffset) {
        // This immediate is used only inside the native HUD draw loop. That
        // loop restores the renderer's projection and offset after each widget.
        write_ui_ptr(g_patchHudOffset ? g_patchHudOffset : g_uiBase+0x67140,&hudOffset,4);
        g_nativeHudOffset=hudOffset;
    }
    if (width!=g_nativeUiWidth) {
        for (auto& entry:g_uiLayouts) apply_native_geometry(entry.second,width);
        // Raw DirectInput deltas and the drawn dagger cursor use these same
        // logical units. Only the clamp and initial center were fixed at 640.
        write_ui_ptr(g_patchMouseClamp1 ? g_patchMouseClamp1 : g_uiBase+0x2ec85,&width,4);
        write_ui_ptr(g_patchMouseClamp2 ? g_patchMouseClamp2 : g_uiBase+0x2ec8c,&width,4);
        short center=short(width/2);
        write_ui_ptr(g_patchMouseCenter ? g_patchMouseCenter : g_uiBase+0x2ebe3,&center,2);
        void* manager = g_ptrUiManager ? *g_ptrUiManager : ui_field<void*>(g_uiBase,0xa6d83c);
        if (manager) {
            auto& x=ui_field<short>(manager,0x26);
            x=short((int)x*width/g_nativeUiWidth);
        }
        g_nativeUiWidth=width;
        logmsg("[ui-layout] backbuffer %ux%u, logical %dx480",g_backbufferWidth,g_backbufferHeight,width);
    }
    void* context = g_ptrUiContext ? *g_ptrUiContext : ui_field<void*>(g_uiBase,0xa6fc58);
    if (context) {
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
static bool install_native_ui_layout_dynamic(unsigned char* base) {
    auto text = pe_section(base, ".text");
    auto rdata = pe_section(base, ".rdata");
    if (!text.begin || !rdata.begin) return false;

    static const unsigned char loadFnSig[] = {0x8b,0x44,0x24,0x08,0x8b,0x54,0x24,0x04,0x50,0x52,0xe8};
    static const unsigned char destroyFnSig[] = {0x56,0x8b,0xf1,0xe8,0x38,0xfc,0xff,0xff,0xf6,0x44,0x24,0x08,0x01,0x74,0x09,0x56,0xe8};
    static const unsigned char drawFnSig[] = {0x56,0x8b,0xf1,0xb9,0x00,0x00,0x80,0x3f,0x89,0x88,0x54,0x01,0x00,0x00,0x89,0x88,0x58,0x01,0x00};
    static const unsigned char drawCtxSig[] = {0x8a,0x82,0xb6,0x01,0x00,0x00,0x84,0xc0,0x0f,0x84,0x8d,0x00,0x00,0x00};
    static const unsigned char aspectCallSig[] = {0xdd,0x44,0x24,0x20,0xdc,0x25,0,0,0,0,0xdd,0x1c,0x24,0xe8};
    static const char aspectCallMask[] = "xxxxxx????xxxx";
    static const unsigned char mouseClampSig[] = {0x3d,0x80,0x02,0x00,0x00,0x7e,0x05,0xb8,0x80,0x02,0x00,0x00,0x66,0x89,0x44,0x24,0x04};
    static const unsigned char mouseCenterSig[] = {0x66,0xc7,0x44,0x24,0x08,0x40,0x01,0x66,0xc7,0x44,0x24,0x0a,0xf0,0x00};
    static const unsigned char hudLoopSig[] = {0xb8,0xf4,0x00,0x00,0x00,0x8b,0x98,0x1c,0x01,0x00,0x00,0x74,0x3f,0x83,0xfe,0x19};

    auto loadFn = find_bytes(text, loadFnSig, sizeof(loadFnSig));
    auto destroyFn = find_bytes(text, destroyFnSig, sizeof(destroyFnSig));
    auto drawFnInner = find_bytes(text, drawFnSig, sizeof(drawFnSig));
    auto drawFn = drawFnInner ? drawFnInner - 5 : nullptr;
    auto drawCtx = find_bytes(text, drawCtxSig, sizeof(drawCtxSig));
    auto aspectSite = find_pattern(text, aspectCallSig, aspectCallMask, sizeof(aspectCallSig));
    auto clampSite = find_bytes(text, mouseClampSig, sizeof(mouseClampSig));
    auto centerSite = find_bytes(text, mouseCenterSig, sizeof(mouseCenterSig));
    auto hudSite = find_bytes(text, hudLoopSig, sizeof(hudLoopSig));

    if (!loadFn || !destroyFn || !drawFn || !drawCtx || !aspectSite || !clampSite || !centerSite || !hudSite)
        return false;

    auto loadSlot = find_aligned_pointer(rdata, loadFn);
    auto destroySlot = find_aligned_pointer(rdata, destroyFn);
    if (!loadSlot || !destroySlot) return false;

    // Resolve UI geometry and list vtables from their constructors in .text
    static const unsigned char r1Sig[] = {0xc7,0x06,0,0,0,0,0xc7,0x46,0x30,0,0,0,0,0xc7,0x46,0x3c,0xff,0xff};
    static const char r1Mask[] = "xx????xxx????xxxxx";
    static const unsigned char r2Sig[] = {0xc7,0x06,0,0,0,0,0xc7,0x46,0x24,0,0,0,0,0xc7,0x46,0x38,0xff,0xff};
    static const char r2Mask[] = "xx????xxx????xxxxx";
    static const unsigned char ptSig[] = {0xb8,0x00,0x00,0x80,0x3f,0xc7,0x06,0,0,0,0,0xc7,0x46,0x20,0,0,0,0,0x89,0x46,0x24};
    static const char ptMask[] = "xxxxxxx????xxx????xxx";
    static const unsigned char lsSig[] = {0xc7,0x06,0,0,0,0,0xc7,0x46,0x08,0,0,0,0,0x89,0x5c,0x24,0x14,0xc7};
    static const char lsMask[] = "xx????xxx????xxxxx";
    if (auto p = find_pattern(text, r1Sig, r1Mask, sizeof(r1Sig))) memcpy(&g_vtRect1, p + 2, 4);
    if (auto p = find_pattern(text, r2Sig, r2Mask, sizeof(r2Sig))) memcpy(&g_vtRect2, p + 2, 4);
    if (auto p = find_pattern(text, ptSig, ptMask, sizeof(ptSig))) memcpy(&g_vtPoint, p + 7, 4);
    if (auto p = find_pattern(text, lsSig, lsMask, sizeof(lsSig))) memcpy(&g_vtList, p + 2, 4);

    // Resolve global context and manager pointers from instructions
    memcpy(&g_ptrUiContext, drawFn + 1, 4);
    memcpy(&g_ptrUiManager, drawCtx + 0x9E, 4);

    g_uiBase = base;
    g_uiLoad = (UiLoad)loadFn; g_uiDestroy = (UiDestroy)destroyFn; g_uiDraw = (UiDraw)drawFn;
    g_patchHudOffset = hudSite + 0x48;
    g_patchMouseClamp1 = clampSite + 1;
    g_patchMouseClamp2 = clampSite + 8;
    g_patchMouseCenter = centerSite + 5;

    auto load = load_native_ui; auto destroy = destroy_native_ui;
    write_ui_ptr(loadSlot, &load, 4);
    write_ui_ptr(destroySlot, &destroy, 4);

    unsigned char* drawCall = drawCtx + 0xA4;
    int relDraw = (int)((intptr_t)draw_native_ui - (intptr_t)(drawCall + 5));
    write_ui_ptr(drawCall + 1, &relDraw, 4);

    unsigned char* aspectCall = aspectSite + 13;
    int relAspect = (int)((intptr_t)native_aspect_distance - (intptr_t)(aspectCall + 5));
    write_ui_ptr(aspectCall + 1, &relAspect, 4);

    const unsigned char skipSqueeze[] = {0xe9,0x8e,0,0,0,0x90}, skipPop = 0xeb;
    write_ui_ptr(drawCtx + 8, skipSqueeze, 6);
    write_ui_ptr(drawCtx + 0xB6, &skipPop, 1);

    auto hudAspect = &g_nativeHudAspect;
    write_ui_ptr(hudSite + 0x18, &hudAspect, 4);
    const unsigned char alwaysHud[] = {0x90,0x90};
    write_ui_ptr(hudSite + 0x0B, alwaysHud, 2);
    write_ui_ptr(hudSite + 0x64, alwaysHud, 2);

    logmsg("[ui-layout] dynamically located and installed widescreen UI layout, HUD margins and mouse bounds");
    return true;
}

static void install_native_ui_layout() {
    if (g_uiBase || !is_pop3_process()) return;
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
        logmsg("[ui-layout] fixed RVA %x mismatch, falling back to dynamic pattern scan",sig.rva);
        install_native_ui_layout_dynamic(base);
        return;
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
