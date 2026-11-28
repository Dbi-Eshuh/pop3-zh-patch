// Build/run with the project's i686 compiler after build_ui_fonts.py.
#include <windows.h>
#include <cstring>
#include <cwchar>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <string>
static void logmsg(const char*, ...) {}
#include "../src/d3d9-proxy/ui_actions.h"

static const wchar_t* __thiscall original(void* self, const PcString* section, const PcString* key)
{
    assert(self == (void*)0x1234);
    assert(section && key);
    return L"[R-Click]";
}
static PcString str(const char* text, bool heap = false)
{
    PcString s{};
    s.size = strlen(text);
    s.capacity = heap || s.size >= 16 ? (s.size > 31 ? s.size : 31) : 15;
    if (s.capacity >= 16) s.data.heap = text; else strcpy(s.data.small, text);
    return s;
}
static unsigned seenDevice, seenButton, seenShort;
static void* __thiscall wide_constructor(void* destination,const wchar_t* text) {
    assert(destination==(void*)0x2345);
    assert(!wcscmp(text,L"确定要退出当前游戏吗？"));
    return destination;
}
static const wchar_t* __thiscall original_key(void* self, unsigned char device, unsigned char button,
    unsigned char shortName)
{
    assert(self == (void*)0x1234);
    seenDevice = device; seenButton = button; seenShort = shortName;
    return L"native key";
}
static const wchar_t* __thiscall original_short_key(void* self, unsigned char device, unsigned char button)
{
    return original_key(self, device, button, 2);
}
static std::wstring constructed;
static unsigned char bindings[3][2];
static void* __thiscall capture_constructor(void* destination,const wchar_t* text) {
    assert(destination==(void*)0x2345);constructed=text;return destination;
}
static bool __thiscall binding_lookup(void* self,unsigned char action,unsigned char slot,
        unsigned char* device,unsigned char* button) {
    assert(self==bindings && action==10 && slot<3);
    if(bindings[slot][0]==255) return false;
    *device=bindings[slot][0];*button=bindings[slot][1];return true;
}
static unsigned tokenCalls;
static void* __cdecl token_lookup(void* destination,const unsigned* key) {
    assert(destination==(void*)0x2345 && key);++tokenCalls;return destination;
}
static void test_camera_prompt() {
    unsigned char active=0;void* locale=(void*)0x1234;
    g_pcWideConstruct=capture_constructor;g_tutorialTokenLookup=token_lookup;
    g_inputBindingLookup=binding_lookup;g_inputBindings=bindings;
    g_activeInputDevice=&active;g_pcLocale=&locale;
    volatile TutorialTokenLookup lookup=localized_tutorial_token;
    unsigned key[]={0x0b00461d,17};
    assert(lookup((void*)0x2345,key)==(void*)0x2345 && constructed==L"按");
    key[1]=18;
    memset(bindings,255,sizeof(bindings));bindings[1][0]=1;bindings[1][1]=2;
    lookup((void*)0x2345,key);assert(constructed==L"[中键]");
    bindings[1][1]=1;lookup((void*)0x2345,key);assert(constructed==L"[右键]");
    bindings[0][0]=0;bindings[0][1]=19;
    lookup((void*)0x2345,key);assert(constructed==L"native key" && seenDevice==0 && seenButton==19);
    active=2;bindings[2][0]=2;bindings[2][1]=59;
    lookup((void*)0x2345,key);assert(constructed==L"native key" && seenDevice==2 && seenButton==59);
    memset(bindings,255,sizeof(bindings));active=0;
    lookup((void*)0x2345,key);assert(seenDevice==255);
    key[1]=3;lookup((void*)0x2345,key);
    key[0]=0x12345678;key[1]=18;lookup((void*)0x2345,key);assert(tokenCalls==2);
    puts("Camera prompt: current middle/right/keyboard/gamepad binding, unbound and other tokens passed");
}
int main()
{
    g_pcTextLookup = original;
    g_pcWideConstruct = wide_constructor;
    auto dialog = str("ConfirmInGameQuit"), body = str("Text");
    volatile auto construct = construct_dialog_text;
    assert(construct((void*)0x2345,localized_pc_text((void*)0x1234,&dialog,&body))==(void*)0x2345);
    // Invoke using the game's thiscall ABI, including its two stack arguments.
    volatile PcTextLookup lookup = localized_pc_text;
    for (bool heap : {false, true}) {
        auto section = str("Actions", heap);
        for (const auto& entry : kUiActions) {
            auto key = str(entry.key, heap);
            assert(!wcscmp(lookup((void*)0x1234, &section, &key), entry.text));
        }
        // Even a key that looks like an action must not localize outside Actions.
        for (const char* name : {"Keys", "KeysLong", "KeysShortest"}) {
            section = str(name, heap);
            auto key = str("Action_39", heap);
            assert(!wcscmp(lookup((void*)0x1234, &section, &key), L"[R-Click]"));
        }
        section = str("Actions", heap);
        auto internal = str("Action_11", heap);
        assert(!wcscmp(lookup((void*)0x1234, &section, &internal), L"[R-Click]"));
        for (const auto& entry : kUiDialogs) {
            section = str(entry.section, heap);
            auto key = str(entry.key, heap);
            assert(!wcscmp(lookup((void*)0x1234, &section, &key), entry.text));
        }
        for (const char* name : {"Keys", "KeysLong", "KeysShortest", "General", "MapNames", "Unknown"}) {
            section = str(name, heap);
            auto key = str("Text", heap);
            assert(!wcscmp(lookup((void*)0x1234, &section, &key), L"[R-Click]"));
        }
        section = str("ConfirmQuit", heap);
        auto unknown = str("Unknown", heap);
        assert(!wcscmp(lookup((void*)0x1234, &section, &unknown), L"[R-Click]"));
    }
    g_pcKeyLookup = original_key;
    g_pcShortKeyLookup = original_short_key;
    volatile PcKeyLookup keyLookup = localized_key;
    volatile PcShortKeyLookup shortLookup = localized_short_key;
    for (unsigned device : {0, 1, 2, 255})
        for (unsigned button = 0; button < 256; ++button)
            for (unsigned mode = 0; mode < 3; ++mode) {
                seenDevice = seenButton = seenShort = 999;
                auto label = mode == 2 ? shortLookup((void*)0x1234, device, button) :
                    keyLookup((void*)0x1234, device, button, mode);
                if (device == 1 && button < 12) {
                    assert(!wcscmp(label,kUiMouseKeys[button]));
                    assert(seenDevice == 999);
                } else {
                    assert(!wcscmp(label, L"native key"));
                    assert(seenDevice == device && seenButton == button && seenShort == mode);
                }
            }
    assert(!wcscmp(localized_short_key((void*)0x1234,1,0),L"[左键]"));
    assert(!wcscmp(localized_short_key((void*)0x1234,1,1),L"[右键]"));
    assert(!wcscmp(localized_short_key((void*)0x1234,1,2),L"[中键]"));
    test_camera_prompt();
    puts("PC labels: 26 actions, 30 dialogs, 12 mouse names, keyboard isolation, unknown fields and thiscall ABI passed");
}
