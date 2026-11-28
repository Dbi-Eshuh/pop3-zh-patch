// PC action descriptions and dialogs live in POPData.bf/pop4pclocal.dat, outside MGB.
// Route all UTF-16 text lookups through section/key dictionaries, including
// formatted dialog text and countdowns. Mouse labels use the same UTF-16 boundary;
// keyboard and gamepad labels retain their native reader.
#include "../../build/ui/actions.h"
#include "../../build/ui/dialogs.h"
#include "../../build/ui/mouse_keys.h"

struct PcString
{
    unsigned proxy;
    union { char small[16]; const char* heap; } data;
    unsigned size, capacity;
    const char* c_str() const { return capacity < 16 ? data.small : (data.heap ? data.heap : ""); }
};
static_assert(sizeof(PcString) == 28, "POP3 uses the 32-bit MSVC string layout");
using PcTextLookup = const wchar_t*(__thiscall*)(void*, const PcString*, const PcString*);
static PcTextLookup g_pcTextLookup = nullptr;
using PcWideConstruct = void*(__thiscall*)(void*, const wchar_t*);
static PcWideConstruct g_pcWideConstruct = nullptr;
static void* __cdecl construct_dialog_text(void* destination, const wchar_t* text) {
    return g_pcWideConstruct(destination,text);
}
using PcKeyLookup = const wchar_t*(__thiscall*)(void*, unsigned char, unsigned char, unsigned char);
using PcShortKeyLookup = const wchar_t*(__thiscall*)(void*, unsigned char, unsigned char);
static PcKeyLookup g_pcKeyLookup = nullptr;
static PcShortKeyLookup g_pcShortKeyLookup = nullptr;

static const wchar_t* mouse_button_label(unsigned char device, unsigned char button)
{
    return device == 1 && button < sizeof(kUiMouseKeys)/sizeof(*kUiMouseKeys)
        ? kUiMouseKeys[button] : nullptr;
}
static const wchar_t* __thiscall localized_key(void* self, unsigned char device,
    unsigned char button, unsigned char shortName)
{
    auto label = mouse_button_label(device, button);
    return label ? label : g_pcKeyLookup(self, device, button, shortName);
}
static const wchar_t* __thiscall localized_short_key(void* self, unsigned char device, unsigned char button)
{
    auto label = mouse_button_label(device, button);
    return label ? label : g_pcShortKeyLookup(self, device, button);
}

static const wchar_t* __thiscall localized_pc_text(void* self,
    const PcString* section, const PcString* key)
{
    if (!strcmp(section->c_str(), "Actions"))
        for (const auto& entry : kUiActions)
            if (!strcmp(key->c_str(), entry.key)) return entry.text;
    for (const auto& entry : kUiDialogs)
        if (!strcmp(section->c_str(), entry.section) && !strcmp(key->c_str(), entry.key))
            return entry.text;
    return g_pcTextLookup(self, section, key);
}

using TutorialTokenLookup = void*(__cdecl*)(void*, const unsigned*);
using InputBindingLookup = bool(__thiscall*)(void*, unsigned char, unsigned char, unsigned char*, unsigned char*);
static TutorialTokenLookup g_tutorialTokenLookup = nullptr;
static InputBindingLookup g_inputBindingLookup = nullptr;
static void* g_inputBindings = nullptr;
static unsigned char* g_activeInputDevice = nullptr;
static void** g_pcLocale = nullptr;
static void* __cdecl localized_tutorial_token(void* destination, const unsigned* key) {
    // d17/d18 occur only in the camera-reset prompt. The original d18 resolves
    // to "right analog stick" even on PC. Resolve action 10's actual binding;
    // keep d3's mouse movement wording and every other resource token native.
    if (key[0]==0x0b00461d && (key[1]==17 || key[1]==18)) {
        if (key[1]==17) return g_pcWideConstruct(destination,L"按");
        unsigned char device=255,button=0;
        if (*g_activeInputDevice==2)
            g_inputBindingLookup(g_inputBindings,10,2,&device,&button);
        else if (!g_inputBindingLookup(g_inputBindings,10,0,&device,&button))
            g_inputBindingLookup(g_inputBindings,10,1,&device,&button);
        return g_pcWideConstruct(destination,localized_key(*g_pcLocale,device,button,1));
    }
    return g_tutorialTokenLookup(destination,key);
}

static void install_ui_actions()
{
    static bool installed = false;
    if (installed) return;
    char host[MAX_PATH]; GetModuleFileNameA(NULL, host, MAX_PATH);
    const char* file = strrchr(host, '\\');
    if (_stricmp(file ? file+1 : host, "POP3.EXE")) return;
    auto base = reinterpret_cast<unsigned char*>(GetModuleHandleA(NULL));
    const struct { unsigned rva, original; const void* replacement; } calls[] = {
        // All 58 callers of the native UTF-16 reader in the supported EXE.
        // Keep its body unchanged so unknown sections and keyboard names stay native.
        {0x65D4, 0x1B3F0, (const void*)localized_pc_text},
        {0x666B, 0x1B3F0, (const void*)localized_pc_text},
        {0x89B3, 0x1B3F0, (const void*)localized_pc_text},
        {0x8A5E, 0x1B3F0, (const void*)localized_pc_text},
        {0x8AFE, 0x1B3F0, (const void*)localized_pc_text},
        {0x8B9E, 0x1B3F0, (const void*)localized_pc_text},
        {0x9A77, 0x1B3F0, (const void*)localized_pc_text},
        {0x9B4F, 0x1B3F0, (const void*)localized_pc_text},
        {0x103BE, 0x1B3F0, (const void*)localized_pc_text},
        {0x104D9, 0x1B3F0, (const void*)localized_pc_text},
        {0x130A9, 0x1B3F0, (const void*)localized_pc_text},
        {0x1315D, 0x1B3F0, (const void*)localized_pc_text},
        {0x13206, 0x1B3F0, (const void*)localized_pc_text},
        {0x132AF, 0x1B3F0, (const void*)localized_pc_text},
        {0x13358, 0x1B3F0, (const void*)localized_pc_text},
        {0x13401, 0x1B3F0, (const void*)localized_pc_text},
        {0x134AA, 0x1B3F0, (const void*)localized_pc_text},
        {0x13553, 0x1B3F0, (const void*)localized_pc_text},
        {0x135F8, 0x1B3F0, (const void*)localized_pc_text},
        {0x136A1, 0x1B3F0, (const void*)localized_pc_text},
        {0x1374A, 0x1B3F0, (const void*)localized_pc_text},
        {0x137F3, 0x1B3F0, (const void*)localized_pc_text},
        {0x1389C, 0x1B3F0, (const void*)localized_pc_text},
        {0x13945, 0x1B3F0, (const void*)localized_pc_text},
        {0x139F2, 0x1B3F0, (const void*)localized_pc_text},
        {0x21F6D, 0x1B3F0, (const void*)localized_pc_text},
        {0x22048, 0x1B3F0, (const void*)localized_pc_text},
        {0x220E9, 0x1B3F0, (const void*)localized_pc_text},
        {0x221CA, 0x1B3F0, (const void*)localized_pc_text},
        {0x2226B, 0x1B3F0, (const void*)localized_pc_text},
        {0x2234C, 0x1B3F0, (const void*)localized_pc_text},
        {0x223ED, 0x1B3F0, (const void*)localized_pc_text},
        {0x224CE, 0x1B3F0, (const void*)localized_pc_text},
        {0x2256F, 0x1B3F0, (const void*)localized_pc_text},
        {0x22650, 0x1B3F0, (const void*)localized_pc_text},
        {0x226F1, 0x1B3F0, (const void*)localized_pc_text},
        {0x227D2, 0x1B3F0, (const void*)localized_pc_text},
        {0x22873, 0x1B3F0, (const void*)localized_pc_text},
        {0x22954, 0x1B3F0, (const void*)localized_pc_text},
        {0x229F5, 0x1B3F0, (const void*)localized_pc_text},
        {0x22AD6, 0x1B3F0, (const void*)localized_pc_text},
        {0x22B9C, 0x1B3F0, (const void*)localized_pc_text},
        {0x22CD1, 0x1B3F0, (const void*)localized_pc_text},
        {0x22DA1, 0x1B3F0, (const void*)localized_pc_text},
        {0x22E58, 0x1B3F0, (const void*)localized_pc_text},
        {0x22F39, 0x1B3F0, (const void*)localized_pc_text},
        {0x22FD7, 0x1B3F0, (const void*)localized_pc_text},
        {0x230B2, 0x1B3F0, (const void*)localized_pc_text},
        {0x235D8, 0x1B3F0, (const void*)localized_pc_text},
        {0x236B9, 0x1B3F0, (const void*)localized_pc_text},
        {0x23794, 0x1B3F0, (const void*)localized_pc_text},
        {0x23811, 0x1B3F0, (const void*)localized_pc_text},
        {0x238C5, 0x1B3F0, (const void*)localized_pc_text},
        {0x23A44, 0x1B3F0, (const void*)localized_pc_text},
        {0x23AFE, 0x1B3F0, (const void*)localized_pc_text},
        {0x23C0E, 0x1B3F0, (const void*)localized_pc_text},
        {0x23CF2, 0x1B3F0, (const void*)localized_pc_text},
        {0x23DED, 0x1B3F0, (const void*)localized_pc_text},
        // These dialog fields used the ANSI reader followed by an ANSI-to-wide
        // constructor. Change BOTH ends of each pair to keep the text UTF-16.
        {0x208C2, 0x1B390, (const void*)localized_pc_text},
        {0x208D5, 0x4D4940, (const void*)construct_dialog_text},
        {0x20A30, 0x1B390, (const void*)localized_pc_text},
        {0x20A43, 0x4D4940, (const void*)construct_dialog_text},
        {0x20C9D, 0x1B390, (const void*)localized_pc_text},
        {0x20CB0, 0x4D4940, (const void*)construct_dialog_text},
        {0x21826, 0x1B390, (const void*)localized_pc_text},
        {0x21839, 0x4D4940, (const void*)construct_dialog_text},
        {0x231A7, 0x1B390, (const void*)localized_pc_text},
        {0x231BA, 0x4D4940, (const void*)construct_dialog_text},
        {0x23274, 0x1B390, (const void*)localized_pc_text},
        {0x23284, 0x4D4940, (const void*)construct_dialog_text},
        {0x232E0, 0x1B390, (const void*)localized_pc_text},
        {0x232F3, 0x4D4940, (const void*)construct_dialog_text},
        {0x233C8, 0x1B390, (const void*)localized_pc_text},
        {0x233D8, 0x4D4940, (const void*)construct_dialog_text},
        {0x23434, 0x1B390, (const void*)localized_pc_text},
        {0x23447, 0x4D4940, (const void*)construct_dialog_text},
        {0x2353F, 0x1B390, (const void*)localized_pc_text},
        {0x23552, 0x4D4940, (const void*)construct_dialog_text},
        {0x23EB9, 0x1B390, (const void*)localized_pc_text},
        {0x23EC9, 0x4D4940, (const void*)construct_dialog_text},
        {0x23F25, 0x1B390, (const void*)localized_pc_text},
        {0x23F38, 0x4D4940, (const void*)construct_dialog_text},
        {0x24030, 0x1B390, (const void*)localized_pc_text},
        {0x24043, 0x4D4940, (const void*)construct_dialog_text},
        {0x24123, 0x1B390, (const void*)localized_pc_text},
        {0x24136, 0x4D4940, (const void*)construct_dialog_text},
        {0x2422E, 0x1B390, (const void*)localized_pc_text},
        {0x2423E, 0x4D4940, (const void*)construct_dialog_text},
        {0x24268, 0x1B390, (const void*)localized_pc_text},
        {0x2427B, 0x4D4940, (const void*)construct_dialog_text},
        {0x9C29, 0x1BA90, (const void*)localized_key},
        {0x9C7C, 0x1BA90, (const void*)localized_key},
        {0x1E0CD, 0x1BA90, (const void*)localized_key},
        {0x238A9, 0x1BA90, (const void*)localized_key},
        {0x1E087, 0x1BD30, (const void*)localized_short_key},
        {0x1100D, 0x1FC50, (const void*)localized_tutorial_token},
    };
    for (const auto& call : calls) {
        auto at = base+call.rva;
        int offset;
        memcpy(&offset, at+1, 4);
        if (*at != 0xE8 || at+5+offset != base+call.original) {
            logmsg("[ui] unsupported PC label lookup at %x", call.rva); return;
        }
    }
    g_pcTextLookup = reinterpret_cast<PcTextLookup>(base+0x1B3F0);
    g_pcWideConstruct = reinterpret_cast<PcWideConstruct>(base+0x5EF0);
    g_pcKeyLookup = reinterpret_cast<PcKeyLookup>(base+0x1BA90);
    g_pcShortKeyLookup = reinterpret_cast<PcShortKeyLookup>(base+0x1BD30);
    g_tutorialTokenLookup = reinterpret_cast<TutorialTokenLookup>(base+0x1FC50);
    g_inputBindingLookup = reinterpret_cast<InputBindingLookup>(base+0x2A770);
    g_inputBindings = base+0x603898;
    g_activeInputDevice = base+0x6038A8;
    g_pcLocale = reinterpret_cast<void**>(base+0x602520);
    for (const auto& call : calls) {
        auto at = base+call.rva;
        DWORD old;
        if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return;
        int offset = static_cast<const unsigned char*>(call.replacement) - (at+5);
        memcpy(at+1, &offset, 4);
        VirtualProtect(at, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, 5);
    }
    installed = true;
    logmsg("[ui] localized 26 PC actions, 30 dialogs, mouse keys and camera tutorial binding");
}
