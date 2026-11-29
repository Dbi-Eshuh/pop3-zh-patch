// Capture only the P3Common/P_Tutorial/Text control while it actually draws.
// Short prompts, dynamic key names and wrapped lines share this same control.
static void* g_tutorialRoot = nullptr;
static void* g_tutorialControl = nullptr;
static bool g_captureTutorial = false;
using NativeTextControlDraw = void(__thiscall*)(void*);
static NativeTextControlDraw g_nativeTextControlDraw = nullptr;
static void __thiscall observe_tutorial_control(void* self) {
    bool previous = g_captureTutorial;
    g_captureTutorial = self == g_tutorialControl;
    g_nativeTextControlDraw(self);
    g_captureTutorial = previous;
}
using UiQuad = void(__cdecl*)(float,float,float,float,float,float,float,float,
                             DWORD,DWORD,DWORD,DWORD,float,DWORD,void*);
static UiQuad g_origUiQuad = nullptr;
static void __cdecl layout_ui_quad(float x0, float y0, float x1, float y1,
        float u0, float v0, float u1, float v1, DWORD c0, DWORD c1, DWORD c2, DWORD c3,
        float angle, DWORD flags, void* texture) {
    g_origUiQuad(x0,y0,x1,y1,u0,v0,u1,v1,c0,c1,c2,c3,angle,flags,texture);
    if (!g_captureTutorial || !g_cfg.enabled || !((c0|c1|c2|c3) >> 24)) return;
    float top = fminf(y0,y1), bottom = fmaxf(y0,y1);
    if (bottom > 0 && top < 1)
        g_uiTextBounds.include(fminf(x0,x1),top,fmaxf(x0,x1),bottom);
}

static void install_ui_text_bounds() {
    if (g_origUiQuad) return;
    char host[MAX_PATH]; GetModuleFileNameA(nullptr, host, MAX_PATH);
    const char* file = strrchr(host, '\\');
    if (_stricmp(file ? file+1 : host, "POP3.EXE")) return;
    auto base = (unsigned char*)GetModuleHandleA(nullptr);
    auto entry = base+0x3e9180;
    const unsigned char prologue[] = {0x83,0xec,0x20,0x8b,0x4c,0x24,0x58};
    const unsigned char fullSig[] = {0x83,0xec,0x20,0x8b,0x4c,0x24,0x58,0x8b,0x44,0x24,0x5c,0x53,0x55,0x56,0x57,0x83};
    const unsigned char drawSig[] = {0x8b,0x41,0x40,0x85,0xc0,0x74,0x05,0xe9};
    auto draw = (NativeTextControlDraw*)(base+0x596a18);
    if (memcmp(entry, prologue, sizeof(prologue)) ||
        *draw != (NativeTextControlDraw)(base+0x4e7f60)) {
        // Fallback: dynamically locate UI quad emitter and text control draw vtable slot
        auto text = pe_section(base, ".text");
        auto rdata = pe_section(base, ".rdata");
        entry = find_bytes(text, fullSig, sizeof(fullSig));
        auto drawFn = find_bytes(text, drawSig, sizeof(drawSig));
        draw = drawFn ? reinterpret_cast<NativeTextControlDraw*>(find_aligned_pointer(rdata, drawFn)) : nullptr;
        if (!entry || !draw) {
            logmsg("[ui] unsupported native tutorial text instructions"); return;
        }
        logmsg("[ui] tutorial text bounds dynamically located (quad=%x drawSlot=%x)",
               (unsigned)(entry - base), (unsigned)((unsigned char*)draw - base));
    }
    // No relative instruction in this seven-byte prologue.
    auto trampoline = (unsigned char*)VirtualAlloc(nullptr, 12, MEM_COMMIT|MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!trampoline) return;
    memcpy(trampoline, prologue, 7); trampoline[7] = 0xe9;
    int jump = (int)((intptr_t)(entry+7)-(intptr_t)(trampoline+12)); memcpy(trampoline+8, &jump, 4);
    DWORD codeAccess, tableAccess;
    if (!VirtualProtect(entry, 7, PAGE_EXECUTE_READWRITE, &codeAccess)) {
        VirtualFree(trampoline, 0, MEM_RELEASE); return;
    }
    if (!VirtualProtect(draw, sizeof(*draw), PAGE_READWRITE, &tableAccess)) {
        VirtualProtect(entry, 7, codeAccess, &codeAccess);
        VirtualFree(trampoline, 0, MEM_RELEASE); return;
    }
    g_origUiQuad = (UiQuad)trampoline;
    g_nativeTextControlDraw = *draw;
    *draw = observe_tutorial_control;
    entry[0] = 0xe9; jump = (int)((intptr_t)layout_ui_quad-(intptr_t)(entry+5));
    memcpy(entry+1, &jump, 4); entry[5] = entry[6] = 0x90;
    VirtualProtect(draw, sizeof(*draw), tableAccess, &tableAccess);
    VirtualProtect(entry, 7, codeAccess, &codeAccess);
    FlushInstructionCache(GetCurrentProcess(), trampoline, 12);
    FlushInstructionCache(GetCurrentProcess(), entry, 7);
    logmsg("[ui] native tutorial control bounds installed");
}
