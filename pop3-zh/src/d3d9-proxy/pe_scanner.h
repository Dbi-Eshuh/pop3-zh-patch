// Lightweight PE section & byte-pattern scanner for cross-edition POP3.EXE support
// (Steam, Ubisoft Connect / Uplay, GOG, and retail executables).
#pragma once
#include <windows.h>
#include <cstring>

struct PeSpan {
    unsigned char* begin = nullptr;
    size_t size = 0;
};

static bool is_pop3_process() {
    char host[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, host, MAX_PATH);
    const char* file = strrchr(host, '\\');
    file = file ? file + 1 : host;
    // Skip the official configuration launcher frontend (PrinceOfPersia.exe)
    if (!_stricmp(file, "PrinceOfPersia.exe") || !_stricmp(file, "Launcher.exe")) return false;
    return true;
}

static PeSpan pe_section(unsigned char* base, const char* name) {
    if (!base) return {};
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return {};
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return {};
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (strncmp(reinterpret_cast<const char*>(sec[i].Name), name, 8) == 0) {
            size_t sz = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
            return {base + sec[i].VirtualAddress, sz};
        }
    }
    return {};
}

// Match pattern where mask[i] == 'x' requires exact byte match and '?' is a wildcard.
static unsigned char* find_pattern(PeSpan span, const unsigned char* pat, const char* mask, size_t len) {
    if (!span.begin || span.size < len || !len) return nullptr;
    unsigned char* end = span.begin + span.size - len;
    for (unsigned char* p = span.begin; p <= end; ++p) {
        bool ok = true;
        for (size_t i = 0; i < len; ++i) {
            if (mask && mask[i] == '?') continue;
            if (p[i] != pat[i]) { ok = false; break; }
        }
        if (ok) return p;
    }
    return nullptr;
}

static unsigned char* find_bytes(PeSpan span, const unsigned char* pat, size_t len) {
    return find_pattern(span, pat, nullptr, len);
}

static void** find_aligned_pointer(PeSpan span, const void* target) {
    if (!span.begin || span.size < sizeof(void*) || !target) return nullptr;
    unsigned char* end = span.begin + span.size - sizeof(void*);
    for (unsigned char* p = span.begin; p <= end; p += sizeof(void*)) {
        if (*reinterpret_cast<void* const*>(p) == target)
            return reinterpret_cast<void**>(p);
    }
    return nullptr;
}
