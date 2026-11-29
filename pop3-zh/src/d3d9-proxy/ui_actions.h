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

static bool install_ui_actions_dynamic(unsigned char* base)
{
    auto text = pe_section(base, ".text");
    if (!text.begin || text.size < 128) return false;
    // Position-independent signatures for the target lookup and constructor functions
    static const unsigned char wideCtorSig[] = {0x56,0x8b,0xf1,0x57,0x8b,0x7c,0x24,0x0c,0x33,0xc0,0xc7,0x46,0x18,0x07,0x00,0x00};
    static const unsigned char ansiLookupSig[] = {0x8b,0x44,0x24,0x04,0x56,0x8b,0xf1,0x50,0x8d,0x4c,0x24,0x0c,0x51,0x8b,0xce,0xe8};
    static const unsigned char ansi2WideSig[] = {0x83,0xec,0x24,0xa1,0,0,0,0,0x53,0x56,0x57,0x8b,0x7c,0x24,0x44,0x89,0x44,0x24,0x2c,0x33,0xdb};
    static const char ansi2WideMask[] = "xxxx????xxxxxxxxxxxxx";
    static const unsigned char wrapperSig[] = {0xc6,0x44,0x24,0x0c,0x00,0x33,0xc0,0xb9,0x00,0x01,0x00,0x00,0xbf};

    auto wideCtor = find_bytes(text, wideCtorSig, sizeof(wideCtorSig));
    auto ansiLookup = find_bytes(text, ansiLookupSig, sizeof(ansiLookupSig));
    auto ansi2WideInner = find_pattern(text, ansi2WideSig, ansi2WideMask, sizeof(ansi2WideSig));
    auto ansi2Wide = ansi2WideInner ? ansi2WideInner - 21 : nullptr;
    if (!wideCtor || !ansiLookup || !ansi2Wide) return false;

    // Locate the 3 UTF-16 locale wrappers (0x1B3F0 text, 0x1BA90 key, 0x1BD30 short key)
    std::vector<unsigned char*> wrappers;
    PeSpan scan = text;
    while (auto hit = find_bytes(scan, wrapperSig, sizeof(wrapperSig))) {
        if (hit >= text.begin + 52) wrappers.push_back(hit - 52);
        size_t adv = (size_t)(hit - scan.begin) + sizeof(wrapperSig);
        if (adv >= scan.size) break;
        scan.begin += adv; scan.size -= adv;
    }
    if (wrappers.size() < 3) return false;

    g_pcTextLookup = reinterpret_cast<PcTextLookup>(wrappers[0]);
    g_pcKeyLookup = reinterpret_cast<PcKeyLookup>(wrappers[1]);
    g_pcShortKeyLookup = reinterpret_cast<PcShortKeyLookup>(wrappers[2]);
    g_pcWideConstruct = reinterpret_cast<PcWideConstruct>(wideCtor);

    // Scan .text for all relative CALLs (0xE8) to these functions and redirect them
    unsigned patchedText = 0, patchedAnsi = 0, patchedKeys = 0;
    auto patch_call = [](unsigned char* at, const void* target) {
        DWORD old;
        if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
        int rel = static_cast<const unsigned char*>(target) - (at + 5);
        memcpy(at + 1, &rel, 4);
        VirtualProtect(at, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, 5);
        return true;
    };

    for (size_t i = 0; i + 5 <= text.size; ++i) {
        unsigned char* at = text.begin + i;
        if (*at != 0xE8) continue;
        int rel; memcpy(&rel, at + 1, 4);
        unsigned char* dest = at + 5 + rel;
        if (dest == wrappers[0]) {
            if (patch_call(at, (const void*)localized_pc_text)) ++patchedText;
        } else if (dest == wrappers[1]) {
            if (patch_call(at, (const void*)localized_key)) ++patchedKeys;
        } else if (dest == wrappers[2]) {
            if (patch_call(at, (const void*)localized_short_key)) ++patchedKeys;
        } else if (dest == ansiLookup) {
            // Pair of ANSI lookup followed within 28 bytes by ANSI-to-wide constructor
            for (size_t j = i + 5; j + 5 <= text.size && j <= i + 28; ++j) {
                unsigned char* at2 = text.begin + j;
                if (*at2 != 0xE8) continue;
                int rel2; memcpy(&rel2, at2 + 1, 4);
                if (at2 + 5 + rel2 == ansi2Wide) {
                    if (patch_call(at, (const void*)localized_pc_text) &&
                        patch_call(at2, (const void*)construct_dialog_text))
                        ++patchedAnsi;
                    break;
                }
            }
        }
    }
    // Dynamically locate camera-reset tutorial prompt token hook (resource 0x0b00461d)
    static const unsigned char camTokenSiteSig[] = {0x50,0xc7,0x44,0x24,0x28,0x1d,0x46,0x00,0x0b,0x89,0x4c,0x24,0x2c,0xe8};
    static const unsigned char inputBindFnSig[] = {0x8a,0x41,0x08,0x84,0xc0,0x74,0x37,0x0f,0xb6,0x44,0x24,0x04,0x0f,0xb6,0x54,0x24};
    static const unsigned char bindingsRefSig[] = {0x6a,0x00,0xb9,0,0,0,0,0xe8,0,0,0,0,0xc7,0x05};
    static const char bindingsRefMask[] = "xxx????x????xx";
    static const unsigned char activeDevRefSig[] = {0x83,0xc4,0x04,0x83,0xf8,0x02,0x75,0x13,0x8a,0x0d};
    static const unsigned char localeRefSig[] = {0x88,0x5c,0x24,0x1c,0xe8,0,0,0,0,0x8b,0x0d,0,0,0,0,0x8d,0x54,0x24,0x48,0x52};
    static const char localeRefMask[] = "xxxxx????xx????xxxxx";

    auto camSite = find_bytes(text, camTokenSiteSig, sizeof(camTokenSiteSig));
    auto bindFn = find_bytes(text, inputBindFnSig, sizeof(inputBindFnSig));
    auto bindRef = find_pattern(text, bindingsRefSig, bindingsRefMask, sizeof(bindingsRefSig));
    auto devRef = find_bytes(text, activeDevRefSig, sizeof(activeDevRefSig));
    auto locRef = find_pattern(text, localeRefSig, localeRefMask, sizeof(localeRefSig));
    if (camSite && bindFn && bindRef && devRef && locRef) {
        unsigned char* callAt = camSite + 13;
        int rel; memcpy(&rel, callAt + 1, 4);
        g_tutorialTokenLookup = reinterpret_cast<TutorialTokenLookup>(callAt + 5 + rel);
        g_inputBindingLookup = reinterpret_cast<InputBindingLookup>(bindFn);
        memcpy(&g_inputBindings, bindRef + 3, 4);
        memcpy(&g_activeInputDevice, devRef + 10, 4);
        memcpy(&g_pcLocale, locRef + 11, 4);
        patch_call(callAt, (const void*)localized_tutorial_token);
    }
    logmsg("[ui] dynamic scan hooked %u UTF-16 lookups, %u ANSI dialog pairs, %u mouse key calls",
           patchedText, patchedAnsi, patchedKeys);
    return patchedText > 0;
}

static void install_ui_actions()
{
    static bool installed = false;
    if (installed || !is_pop3_process()) return;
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
            logmsg("[ui] fixed RVA %x mismatch, falling back to dynamic pattern scan", call.rva);
            if (install_ui_actions_dynamic(base)) installed = true;
            return;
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
