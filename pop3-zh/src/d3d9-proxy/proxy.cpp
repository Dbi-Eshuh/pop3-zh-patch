// pop3zh d3d9 overlay for Prince of Persia: The Two Thrones
// Renders bilingual (zh/en) subtitles on top of the game's own frame.
// Loaded as a drop-in d3d9.dll proxy next to POP3.EXE.
//
// Design notes:
//  - Forward rendering to system D3D9; keep localization changes scoped to fonts and captions.
//  - Device vtables are patched in place, as required by the tested driver.
//  - Bink is hooked through the game's import table so we know which movie is playing and
//    which frame we are on.

#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include "../caption_geometry.h"

// ------------------------------------------------------------------ logging

static FILE* g_log = NULL;
static char g_dir[MAX_PATH] = {0};      // directory of POP3.EXE

static void logmsg(const char* fmt, ...)
{
    if (!g_log)
    {
        char path[MAX_PATH];
        _snprintf(path, sizeof(path), "%s\\pop3zh-overlay.log", g_dir[0] ? g_dir : ".");
        g_log = fopen(path, "a");
        if (!g_log) return;
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

static void resolve_dir()
{
    if (g_dir[0]) return;
    char buf[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, buf, MAX_PATH);
    char* p = strrchr(buf, '\\');
    if (p) *p = 0;
    strcpy(g_dir, buf);
}

static std::string read_file(const char* rel)
{
    resolve_dir();
    char path[MAX_PATH];
    _snprintf(path, sizeof(path), "%s\\%s", g_dir, rel);
    FILE* f = fopen(path, "rb");
    if (!f) return std::string();
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::string s;
    s.resize(n > 0 ? n : 0);
    if (n > 0) fread(&s[0], 1, n, f);
    fclose(f);
    return s;
}

static std::wstring utf8_to_w(const std::string& s)
{
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), NULL, 0);
    std::wstring w;
    w.resize(n);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

// ------------------------------------------------------------------ config

struct Config
{
    std::string atlas = "pop3zh\\font-atlas.bin";
    std::string subs = "pop3zh\\subtitles.txt";
    SubtitleStyle dialogue;
    SubtitleStyle movie = {0.045f, 0.03f};
    float gap = 1.22f;
    float offset = 0.0f;    // subtitle time nudge (seconds)
    int enabled = 1;
    int hook = 1;           // 0 = proxy only, do not touch the device vtable
    int force_windowed = 0; // borderless on the current monitor; render size belongs to the game
    int in_buffer = 1;      // composite subtitles into the Bink frame buffer (works for FMV)
};

static Config g_cfg;

static void load_config()
{
    std::string s = read_file("pop3zh\\overlay.ini");
    if (s.empty()) { logmsg("[cfg] no overlay.ini, using defaults"); return; }
    char* ctx = NULL;
    char* line = strtok_s(&s[0], "\r\n", &ctx);
    while (line)
    {
        char key[64] = {0}, val[512] = {0};
        if (sscanf(line, " %63[^=]=%511[^\r\n]", key, val) == 2)
        {
            // trim
            char* e = key + strlen(key);
            while (e > key && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
            char* v = val;
            while (*v == ' ' || *v == '\t') ++v;
            if (!_stricmp(key, "atlas")) g_cfg.atlas = v;
            else if (!_stricmp(key, "subtitles")) g_cfg.subs = v;
            else if (!_stricmp(key, "dialogue_height")) g_cfg.dialogue.height = (float)atof(v);
            else if (!_stricmp(key, "dialogue_bottom")) g_cfg.dialogue.bottom = (float)atof(v);
            else if (!_stricmp(key, "movie_height")) g_cfg.movie.height = (float)atof(v);
            else if (!_stricmp(key, "movie_bottom")) g_cfg.movie.bottom = (float)atof(v);
            else if (!_stricmp(key, "gap")) g_cfg.gap = (float)atof(v);
            else if (!_stricmp(key, "offset")) g_cfg.offset = (float)atof(v);
            else if (!_stricmp(key, "enabled")) g_cfg.enabled = atoi(v);
            else if (!_stricmp(key, "hook")) g_cfg.hook = atoi(v);
            else if (!_stricmp(key, "force_windowed")) g_cfg.force_windowed = atoi(v);
            else if (!_stricmp(key, "in_buffer")) g_cfg.in_buffer = atoi(v);
        }
        line = strtok_s(NULL, "\r\n", &ctx);
    }
    for (auto style : {&g_cfg.dialogue, &g_cfg.movie}) {
        bool movie = style == &g_cfg.movie;
        if (!std::isfinite(style->height) || style->height < .005f || style->height > .08f)
            style->height = movie ? .045f : .033f;
        if (!std::isfinite(style->bottom) || style->bottom < 0 || style->bottom > .9f)
            style->bottom = .03f;
    }
    if (!std::isfinite(g_cfg.gap) || g_cfg.gap < 1 || g_cfg.gap > 2) g_cfg.gap = 1.22f;
    logmsg("[cfg] dialogue=%.3f/%.3f movie=%.3f/%.3f offset=%.2f",
           g_cfg.dialogue.height, g_cfg.dialogue.bottom, g_cfg.movie.height, g_cfg.movie.bottom, g_cfg.offset);
}

// ------------------------------------------------------------------ font atlas

struct Glyph
{
    int cp = 0;
    short x = 0, y = 0, w = 0, h = 0;
    short bx = 0, by = 0;   // bearing from pen origin
    short adv = 0;          // advance
};

struct Atlas
{
    bool ok = false;
    int texW = 0, texH = 0, basePx = 40, lineHeight = 40;
    std::vector<Glyph> glyphs;
    std::map<int, int> index;    // cp -> glyph idx
    std::vector<unsigned char> pixels;  // BGRA
};

static Atlas g_atlas;

static void load_atlas()
{
    std::string s = read_file(g_cfg.atlas.c_str());
    if (s.size() < 32) { logmsg("[atlas] not found or too small"); return; }
    const unsigned char* p = (const unsigned char*)s.data();
    if (memcmp(p, "POP3ZHFONT", 10) != 0) { logmsg("[atlas] bad magic"); return; }
    p += 10;
    int ver = *(const short*)p; p += 2;
    g_atlas.texW = *(const int*)p; p += 4;
    g_atlas.texH = *(const int*)p; p += 4;
    g_atlas.basePx = *(const int*)p; p += 4;
    g_atlas.lineHeight = *(const int*)p; p += 4;
    int count = *(const int*)p; p += 4;
    if (ver != 1 || g_atlas.texW <= 0 || g_atlas.texH <= 0 || count <= 0 || count > 100000)
    {
        logmsg("[atlas] header invalid ver=%d w=%d h=%d n=%d", ver, g_atlas.texW, g_atlas.texH, count);
        return;
    }
    const unsigned char* g0 = p;
    size_t need = (size_t)count * 20;
    if (s.size() < (size_t)(g0 - (const unsigned char*)s.data()) + need)
    {
        logmsg("[atlas] truncated glyph table");
        return;
    }
    g_atlas.glyphs.resize(count);
    for (int i = 0; i < count; ++i)
    {
        Glyph& gl = g_atlas.glyphs[i];
        gl.cp = *(const int*)p; p += 4;
        gl.x = *(const short*)p; p += 2;
        gl.y = *(const short*)p; p += 2;
        gl.w = *(const short*)p; p += 2;
        gl.h = *(const short*)p; p += 2;
        gl.bx = *(const short*)p; p += 2;
        gl.by = *(const short*)p; p += 2;
        gl.adv = *(const short*)p; p += 2;
        p += 2;   // padding
        g_atlas.index[gl.cp] = i;
    }
    size_t pix = (size_t)g_atlas.texW * g_atlas.texH * 4;
    if (s.size() < (size_t)(p - (const unsigned char*)s.data()) + pix)
    {
        logmsg("[atlas] truncated pixel data (%zu needed)", pix);
        return;
    }
    g_atlas.pixels.assign(p, p + pix);
    g_atlas.ok = true;
    logmsg("[atlas] loaded %dx%d base=%d glyphs=%d", g_atlas.texW, g_atlas.texH,
           g_atlas.basePx, count);
}

// ------------------------------------------------------------------ subtitles

struct Cue
{
    double start = 0, end = 0;
    std::wstring speaker;
    std::vector<std::wstring> zh;
    std::vector<std::wstring> en;
};

struct Track
{
    std::string movie;
    std::vector<Cue> cues;
};

static std::vector<Track> g_tracks;
static Track* g_cur = NULL;
static int g_cur_cue = -1;

static Track* find_track(const char* movieStem)
{
    if (!movieStem || !*movieStem) return NULL;
    for (size_t i = 0; i < g_tracks.size(); ++i)
        if (!_stricmp(g_tracks[i].movie.c_str(), movieStem)) return &g_tracks[i];
    for (size_t i = 0; i < g_tracks.size(); ++i)      // "track *" matches every movie
        if (g_tracks[i].movie == "*") return &g_tracks[i];
    return NULL;
}

// Format:
//   track P3C_010
//   cue 12.500 15.200 PRINCE
//   zh 很久以前……
//   zh 第二行
//   en Long ago...
//   cue ...
static void load_subs()
{
    std::string s = read_file(g_cfg.subs.c_str());
    if (s.empty()) { logmsg("[subs] %s not found", g_cfg.subs.c_str()); return; }
    Track* t = NULL;
    char* ctx = NULL;
    char* line = strtok_s(&s[0], "\r\n", &ctx);
    while (line)
    {
        char* p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '#' || *p == 0) { line = strtok_s(NULL, "\r\n", &ctx); continue; }

        if (!_strnicmp(p, "track ", 6))
        {
            g_tracks.push_back(Track());
            t = &g_tracks.back();
            t->movie = p + 6;
            while (!t->movie.empty() && (t->movie.back() == ' ' || t->movie.back() == '\t')) t->movie.pop_back();
        }
        else if (!_strnicmp(p, "cue ", 4) && t)
        {
            double a = 0, b = 0;
            char who[128] = {0};
            if (sscanf(p + 4, "%lf %lf %127[^\r\n]", &a, &b, who) >= 2)
            {
                Cue c;
                c.start = a; c.end = b;
                c.speaker = utf8_to_w(std::string(who));
                t->cues.push_back(c);
            }
        }
        else if (!_strnicmp(p, "zh ", 3) && t && !t->cues.empty())
        {
            t->cues.back().zh.push_back(utf8_to_w(std::string(p + 3)));
        }
        else if (!_strnicmp(p, "en ", 3) && t && !t->cues.empty())
        {
            t->cues.back().en.push_back(utf8_to_w(std::string(p + 3)));
        }
        line = strtok_s(NULL, "\r\n", &ctx);
    }
    int total = 0;
    for (size_t i = 0; i < g_tracks.size(); ++i) total += (int)g_tracks[i].cues.size();
    logmsg("[subs] %d tracks, %d cues", (int)g_tracks.size(), total);
}

#include "gameplay_subtitles.h"

// ------------------------------------------------------------------ movie state

static char g_movie[MAX_PATH] = {0};    // upper-case stem of the current .bik
static int g_movieW = 0, g_movieH = 0;
static double g_fps = 29.97;
static int g_frames = 0;
static int g_frame = 0;
static bool g_movieActive = false;

static void read_bik_header(const char* full)
{
    FILE* f = fopen(full, "rb");
    g_fps = 29.97; g_frames = 0;
    if (!f) return;
    unsigned char h[40] = {0};
    fread(h, 1, sizeof(h), f);
    fclose(f);
    if (memcmp(h, "BIK", 3) != 0) return;
    if (h[3] == 'i' || h[3] == 'j')      // Bink 2
    {
        g_frames = *(const int*)(h + 8);
        g_movieW = *(const int*)(h + 20);
        g_movieH = *(const int*)(h + 24);
        int fps100 = *(const int*)(h + 28);
        if (fps100 > 1000 && fps100 < 20000) g_fps = fps100 / 100.0;
    }
    else                                  // Bink 1
    {
        g_frames = *(const int*)(h + 8);
        g_movieW = *(const int*)(h + 0x0C);
        g_movieH = *(const int*)(h + 0x10);
        int num = *(const int*)(h + 0x1C), den = *(const int*)(h + 0x20);
        if (num > 0 && den > 0) g_fps = (double)num / (double)den;
    }
}

static void on_movie_open(const char* path)
{
    if (!path) return;
    const char* base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    const char* fwd = strrchr(base, '/');
    if (fwd) base = fwd + 1;
    strncpy(g_movie, base, MAX_PATH - 1);
    char* dot = strrchr(g_movie, '.');
    if (dot) *dot = 0;
    CharUpperA(g_movie);

    resolve_dir();
    char full[MAX_PATH];
    // Bink usually receives an absolute or game-relative path; try both.
    if (path[1] == ':') _snprintf(full, sizeof(full), "%s", path);
    else _snprintf(full, sizeof(full), "%s\\%s", g_dir, path);
    read_bik_header(full);

    g_frame = 0;
    g_movieActive = true;
    g_cur = find_track(g_movie);
    g_cur_cue = -1;
    logmsg("[bink] open %s fps=%.2f frames=%d track=%s", g_movie, g_fps, g_frames,
           g_cur ? "yes" : "no");
}

static void on_movie_close()
{
    if (g_movieActive) logmsg("[bink] close %s at frame %d", g_movie, g_frame);
    g_movieActive = false;
    g_frame = 0;
    g_cur = NULL;
    g_cur_cue = -1;
    g_movie[0] = 0;
}

// ------------------------------------------------------------------ bink IAT hook

typedef void* (__stdcall *BinkOpen_t)(const char*, unsigned int);
typedef void  (__stdcall *BinkDoFrame_t)(void*);
typedef void  (__stdcall *BinkClose_t)(void*);
typedef void  (__stdcall *BinkNextFrame_t)(void*);

static BinkOpen_t g_origBinkOpen = NULL;
static BinkDoFrame_t g_origBinkDoFrame = NULL;
static BinkClose_t g_origBinkClose = NULL;
static BinkNextFrame_t g_origBinkNextFrame = NULL;
static void* g_binkHandle = NULL;
typedef void (__stdcall *BinkCopyToBuffer_t)(void*, void*, unsigned int, unsigned int,
                                             unsigned int, unsigned int, unsigned int);
static BinkCopyToBuffer_t g_origBinkCopy = NULL;

static void __stdcall hkBinkCopy(void*, void*, unsigned int, unsigned int,
                                 unsigned int, unsigned int, unsigned int);

static void* __stdcall hkBinkOpen(const char* name, unsigned int flags)
{
    void* h = g_origBinkOpen ? g_origBinkOpen(name, flags) : NULL;
    if (h) { g_binkHandle = h; on_movie_open(name); }
    return h;
}

static void __stdcall hkBinkDoFrame(void* bink)
{
    if (g_origBinkDoFrame) g_origBinkDoFrame(bink);
    // frame counter is advanced in hkBinkCopy: one copy == one displayed frame
}

static void __stdcall hkBinkClose(void* bink)
{
    if (bink && bink == g_binkHandle) { on_movie_close(); g_binkHandle = NULL; }
    if (g_origBinkClose) g_origBinkClose(bink);
}

static bool g_iatPatched = false;
static void patch_iat()
{
    if (g_iatPatched) return;
    HMODULE bink = GetModuleHandleA("binkw32.dll");
    if (!bink) bink = LoadLibraryA("binkw32.dll");
    if (!bink) { logmsg("[bink] module missing"); return; }

    g_origBinkOpen = (BinkOpen_t)GetProcAddress(bink, "_BinkOpen@8");
    g_origBinkDoFrame = (BinkDoFrame_t)GetProcAddress(bink, "_BinkDoFrame@4");
    g_origBinkClose = (BinkClose_t)GetProcAddress(bink, "_BinkClose@4");
    g_origBinkCopy = (BinkCopyToBuffer_t)GetProcAddress(bink, "_BinkCopyToBuffer@28");
    g_origBinkNextFrame = (BinkNextFrame_t)GetProcAddress(bink, "_BinkNextFrame@4");
    if (!g_origBinkOpen || !g_origBinkDoFrame) { logmsg("[bink] exports missing"); return; }

    unsigned char* base = (unsigned char*)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd.VirtualAddress) { logmsg("[bink] no import dir"); return; }
    IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dd.VirtualAddress);

    int patched = 0;
    for (; imp->Name; ++imp)
    {
        const char* dll = (const char*)(base + imp->Name);
        if (_stricmp(dll, "binkw32.dll") != 0) continue;
        IMAGE_THUNK_DATA* iat = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; iat->u1.Function; ++iat)
        {
            void** slot = (void**)&iat->u1.Function;
            if (*slot == (void*)g_origBinkOpen) { VirtualProtect(slot, 4, PAGE_READWRITE, &dd.Size); *slot = (void*)hkBinkOpen; patched++; }
            else if (*slot == (void*)g_origBinkDoFrame) { VirtualProtect(slot, 4, PAGE_READWRITE, &dd.Size); *slot = (void*)hkBinkDoFrame; patched++; }
            else if (*slot == (void*)g_origBinkClose) { VirtualProtect(slot, 4, PAGE_READWRITE, &dd.Size); *slot = (void*)hkBinkClose; patched++; }
            else if (g_origBinkCopy && *slot == (void*)g_origBinkCopy) { VirtualProtect(slot, 4, PAGE_READWRITE, &dd.Size); *slot = (void*)hkBinkCopy; patched++; }
        }
    }
    if (patched > 0) g_iatPatched = true;
    logmsg("[bink] iat patched %d slots", patched);
}

// ------------------------------------------------------------------ rendering

static IDirect3DDevice9* g_dev = NULL;
static UINT g_backbufferWidth = 0, g_backbufferHeight = 0;
static void remember_backbuffer(IDirect3DDevice9* dev) {
    IDirect3DSurface9* back = nullptr;
    if (SUCCEEDED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))) {
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(back->GetDesc(&desc))) { g_backbufferWidth=desc.Width; g_backbufferHeight=desc.Height; }
        back->Release();
    }
}
static IDirect3DTexture9* g_tex = NULL;
static IDirect3DStateBlock9* g_sb = NULL;
static int g_vpW = 1280, g_vpH = 720;
static bool g_ready = false;

struct TLVertex { float x, y, z, rhw; DWORD color; float u, v; };
#define TL_FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

static void emit_quad(std::vector<TLVertex>& v, float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1, DWORD color)
{
    TLVertex a = { x,     y,     0.f, 1.f, color, u0, v0 };
    TLVertex b = { x + w, y,     0.f, 1.f, color, u1, v0 };
    TLVertex c = { x + w, y + h, 0.f, 1.f, color, u1, v1 };
    TLVertex d = { x,     y + h, 0.f, 1.f, color, u0, v1 };
    v.push_back(a); v.push_back(b); v.push_back(c);
    v.push_back(a); v.push_back(c); v.push_back(d);
}

static float text_width(const std::wstring& s, float px)
{
    float scale = px / (float)g_atlas.basePx;
    float w = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        std::map<int, int>::iterator it = g_atlas.index.find((int)s[i]);
        if (it == g_atlas.index.end()) { w += px * 0.5f; continue; }
        w += g_atlas.glyphs[it->second].adv * scale;
    }
    return w;
}

static const DWORD SPEAKER_COLOR = 0xFFE8B85C; // warm sand gold, shared by both render paths

static std::wstring speaker_label(const Cue& cue)
{
    return cue.speaker.empty() ? L"" : cue.speaker + L"\uff1a";
}

#include "subtitle_layout.h"

static void emit_text(std::vector<TLVertex>& v, const std::wstring& s, float x, float y,
                      float px, DWORD color)
{
    float scale = px / (float)g_atlas.basePx;
    float pen = x;
    float invW = 1.0f / (float)g_atlas.texW;
    float invH = 1.0f / (float)g_atlas.texH;
    for (size_t i = 0; i < s.size(); ++i)
    {
        std::map<int, int>::iterator it = g_atlas.index.find((int)s[i]);
        if (it == g_atlas.index.end()) { pen += px * 0.5f; continue; }
        const Glyph& g = g_atlas.glyphs[it->second];
        if (g.w > 0 && g.h > 0)
        {
            float gx = pen + g.bx * scale;
            float gy = y + g.by * scale;
            emit_quad(v, gx, gy, g.w * scale, g.h * scale,
                      g.x * invW, g.y * invH, (g.x + g.w) * invW, (g.y + g.h) * invH, color);
        }
        pen += g.adv * scale;
    }
}

static bool ensure_device_res()
{
    if (!g_dev) return false;
    if (!g_ready)
    {
        if (!g_atlas.ok) load_atlas();
        if (!g_atlas.ok) return false;
        HRESULT hr = g_dev->CreateTexture(g_atlas.texW, g_atlas.texH, 1, 0, D3DFMT_A8R8G8B8,
                                          D3DPOOL_MANAGED, &g_tex, NULL);
        if (FAILED(hr) || !g_tex) { logmsg("[gfx] CreateTexture failed %08x", hr); return false; }
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(g_tex->LockRect(0, &lr, NULL, 0)))
        {
            for (int y = 0; y < g_atlas.texH; ++y)
                memcpy((unsigned char*)lr.pBits + y * lr.Pitch,
                       &g_atlas.pixels[(size_t)y * g_atlas.texW * 4], (size_t)g_atlas.texW * 4);
            g_tex->UnlockRect(0);
        }
        if (FAILED(g_dev->CreateStateBlock(D3DSBT_ALL, &g_sb))) g_sb = NULL;
        g_ready = true;
        logmsg("[gfx] resources ready (%dx%d)", g_atlas.texW, g_atlas.texH);
    }
    return true;
}

static void draw_overlay(IDirect3DDevice9* dev, const Cue* selected)
{
    if (!selected) return;
    const Cue& cue = *selected;
    static const Cue* lastCue = nullptr;
    if (lastCue != selected) {
        lastCue = selected;
        logmsg("[cue] gameplay=%d start=%.3f zh=%u en=%u", !g_movieActive,
               cue.start, (unsigned)cue.zh.size(), (unsigned)cue.en.size());
    }

    if (!ensure_device_res()) return;

    D3DVIEWPORT9 vp;
    if (FAILED(dev->GetViewport(&vp))) return;
    g_vpW = (int)vp.Width; g_vpH = (int)vp.Height;

    auto layout = subtitle_layout(cue, g_vpW, g_vpH, g_cfg.dialogue, g_uiTextBounds);
    float zhpx = layout.zh, enpx = layout.en;
    float lineZh = layout.lineZh, lineEn = layout.lineEn;
    float zhShadow = caption_shadow(zhpx), enShadow = caption_shadow(enpx);

    int nZh = (int)cue.zh.size();
    int nEn = (int)cue.en.size();
    float baseY = layout.top;

    if (!g_sb || FAILED(g_sb->Capture())) return;

    dev->SetVertexShader(NULL);
    dev->SetPixelShader(NULL);
    dev->SetFVF(TL_FVF);
    dev->SetTexture(0, g_tex);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
    dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    dev->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);

    std::vector<TLVertex> verts;
    verts.reserve(2048);

    float y = baseY;
    const std::wstring label = speaker_label(cue);
    for (int i = 0; i < nZh; ++i)
    {
        float nameW = i == 0 ? text_width(label, zhpx) : 0;
        float w = nameW + text_width(cue.zh[i], zhpx);
        float x = ((float)g_vpW - w) * 0.5f;
        if (i == 0) {
            emit_text(verts, label, x + zhShadow, y + zhShadow, zhpx, 0xC0000000);
            emit_text(verts, label, x, y, zhpx, SPEAKER_COLOR);
        }
        emit_text(verts, cue.zh[i], x + nameW + zhShadow, y + zhShadow, zhpx, 0xC0000000);
        emit_text(verts, cue.zh[i], x + nameW, y, zhpx, 0xFFFFFFFF);
        y += lineZh;
    }
    if (nEn > 0)
    {
        y += layout.separation;
        for (int i = 0; i < nEn; ++i)
        {
            float w = text_width(cue.en[i], enpx);
            float x = ((float)g_vpW - w) * 0.5f;
            emit_text(verts, cue.en[i], x + enShadow, y + enShadow, enpx, 0xB0000000);
            emit_text(verts, cue.en[i], x, y, enpx, 0xFFD8D0C0);
            y += lineEn;
        }
    }

    if (!verts.empty())
    {
        HRESULT hr = dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)(verts.size() / 3), &verts[0], sizeof(TLVertex));
        if (FAILED(hr)) logmsg("[draw] subtitle draw failed: %08x", hr);
    }

    if (g_sb) g_sb->Apply();
}


// ------------------------------------------------------------------ software compositing into the Bink frame

static const Cue* current_cue(double* outT)
{
    if (!g_movieActive || !g_cur) return NULL;
    double t = (g_fps > 0 ? (double)g_frame / g_fps : 0.0) + g_cfg.offset;
    if (outT) *outT = t;
    for (size_t i = 0; i < g_cur->cues.size(); ++i)
    {
        const Cue& c = g_cur->cues[i];
        if (t >= c.start && t <= c.end) return &c;
    }
    return NULL;
}

static inline void blend_px(unsigned char* p, int bpp, int r, int g, int b, float a)
{
    if (bpp == 4)
    {
        p[0] = (unsigned char)(p[0] * (1 - a) + b * a);
        p[1] = (unsigned char)(p[1] * (1 - a) + g * a);
        p[2] = (unsigned char)(p[2] * (1 - a) + r * a);
    }
    else if (bpp == 3)
    {
        p[0] = (unsigned char)(p[0] * (1 - a) + b * a);
        p[1] = (unsigned char)(p[1] * (1 - a) + g * a);
        p[2] = (unsigned char)(p[2] * (1 - a) + r * a);
    }
    else if (bpp == 2)
    {
        unsigned short v = *(unsigned short*)p;
        int dr = ((v >> 11) & 0x1F) << 3;
        int dg = ((v >> 5) & 0x3F) << 2;
        int db = (v & 0x1F) << 3;
        dr = (int)(dr * (1 - a) + r * a);
        dg = (int)(dg * (1 - a) + g * a);
        db = (int)(db * (1 - a) + b * a);
        *(unsigned short*)p = (unsigned short)(((dr >> 3) << 11) | ((dg >> 2) << 5) | (db >> 3));
    }
}

// alpha at one texel, clamped to the glyph's own rectangle so bilinear
// sampling can never bleed in a neighbour from the atlas
static inline float texel_alpha_clamped(int x, int y, const Glyph& gl)
{
    if (x < gl.x) x = gl.x;
    if (y < gl.y) y = gl.y;
    if (x > gl.x + gl.w - 1) x = gl.x + gl.w - 1;
    if (y > gl.y + gl.h - 1) y = gl.y + gl.h - 1;
    return g_atlas.pixels[((size_t)y * g_atlas.texW + x) * 4 + 3] / 255.0f;
}

// draw one character into the movie buffer, scaled by `scale` (bilinear sampling;
// the atlas is baked at 40 px while the movie band is ~24 px, so nearest sampling
// turns the thin serif strokes into ragged stair-steps)
static void blit_char(unsigned char* base, int pitch, int bpp, int clipW, int clipH,
                      float ox, float oy, int cp, float penX, float penY, float scale,
                      int r, int g, int b, float alpha)
{
    std::map<int, int>::iterator it = g_atlas.index.find(cp);
    if (it == g_atlas.index.end()) return;
    const Glyph& gl = g_atlas.glyphs[it->second];
    if (gl.w <= 0 || gl.h <= 0) return;
    int dw = (int)(gl.w * scale + 0.5f);
    int dh = (int)(gl.h * scale + 0.5f);
    if (dw <= 0 || dh <= 0) return;
    // Fractional buffer offsets keep the shadow close after the movie is enlarged.
    float originX = (int)(penX + gl.bx * scale) + ox;
    float originY = (int)(penY + gl.by * scale) + oy;
    int dx0 = (int)floorf(originX), dy0 = (int)floorf(originY);
    float fractionX=originX-dx0, fractionY=originY-dy0;
    if(fractionX>0) ++dw;
    if(fractionY>0) ++dh;
    for (int y = 0; y < dh; ++y)
    {
        float fy = gl.y + ((float)y + 0.5f - fractionY) / scale - 0.5f;
        int sy0 = (int)floorf(fy);
        float ty = fy - sy0;
        int ty0 = dy0 + y;
        if (ty0 < 0 || ty0 >= clipH) continue;
        unsigned char* row = base + (size_t)ty0 * pitch;
        for (int x = 0; x < dw; ++x)
        {
            int tx0 = dx0 + x;
            if (tx0 < 0 || tx0 >= clipW) continue;
            float fx = gl.x + ((float)x + 0.5f - fractionX) / scale - 0.5f;
            int sx0 = (int)floorf(fx);
            float tx = fx - sx0;
            float a = texel_alpha_clamped(sx0, sy0, gl) * (1 - tx) * (1 - ty)
                    + texel_alpha_clamped(sx0 + 1, sy0, gl) * tx * (1 - ty)
                    + texel_alpha_clamped(sx0, sy0 + 1, gl) * (1 - tx) * ty
                    + texel_alpha_clamped(sx0 + 1, sy0 + 1, gl) * tx * ty;
            if (a <= 0.01f) continue;
            blend_px(row + (size_t)tx0 * bpp, bpp, r, g, b, a * alpha);
        }
    }
}

static void compose_into_buffer(unsigned char* dest, int pitch, int bpp, int W, int H)
{
    if (!g_atlas.ok || W <= 0 || H <= 0 || bpp < 2 || bpp > 4) return;
    double tt = 0;
    const Cue* cue = current_cue(&tt);
    if (!cue) return;
    const std::wstring label = speaker_label(*cue);

    auto style = g_cfg.movie;
    if (style.height <= 0) style.height = .045f;
    auto layout = subtitle_layout(*cue, W, H, style);
    float zhpx = layout.zh, enpx = layout.en;
    float lineZh = layout.lineZh, lineEn = layout.lineEn;
    int nZh = (int)cue->zh.size(), nEn = (int)cue->en.size();
    float y = layout.top;
    float screenScaleX = fmaxf(1.f,(float)g_backbufferWidth/W);
    float screenScaleY = fmaxf(1.f,(float)g_backbufferHeight/H);
    float shadow = caption_shadow(zhpx*screenScaleY);

    // Chinese gets a 4-way dark outline; English a soft drop shadow (thin serifs would be eaten by an outline)
    static const float OFFSETS[4][2] = { { -1.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, -1.0f }, { 0.0f, 1.0f } };

    for (int pass = 0; pass < 7; ++pass)
    {
        int rr, gg, bb;
        float al, dx, dy;
        if (pass < 4) { rr = gg = bb = 0; dx = OFFSETS[pass][0]/screenScaleX; dy = OFFSETS[pass][1]/screenScaleY; al = 0.85f; }
        else if (pass == 4) { rr = gg = bb = 0; dx = shadow/screenScaleX; dy = shadow/screenScaleY; al = 0.35f; }
        else { rr = 255; gg = 255; bb = 255; dx = 0; dy = 0; al = 1.0f; }

        float penY = y;
        for (int i = 0; i < nZh; ++i)
        {
            const std::wstring line = (i == 0 ? label : L"") + cue->zh[i];
            float w = text_width(line, zhpx);
            float charScale = zhpx / g_atlas.basePx;
            float pen = (W - w) * 0.5f;
            for (size_t k = 0; k < line.size(); ++k)
            {
                bool gold = pass >= 5 && i == 0 && k < label.size();
                blit_char(dest, pitch, bpp, W, H, dx, dy, (int)line[k], pen, penY,
                          charScale, gold ? (SPEAKER_COLOR >> 16) & 255 : rr,
                          gold ? (SPEAKER_COLOR >> 8) & 255 : gg, gold ? SPEAKER_COLOR & 255 : bb, al);
                std::map<int, int>::iterator it = g_atlas.index.find((int)line[k]);
                pen += (it == g_atlas.index.end()) ? zhpx * 0.5f
                                                   : g_atlas.glyphs[it->second].adv * charScale;
            }
            penY += lineZh;
        }
        if (nEn)
        {
            penY += layout.separation;
            bool enPass = (pass >= 4);          // English only gets the shadow + fill
            for (int i = 0; i < nEn && enPass; ++i)
            {
                float w = text_width(cue->en[i], enpx);
                float pen = (W - w) * 0.5f;
                for (size_t k = 0; k < cue->en[i].size(); ++k)
                {
                    blit_char(dest, pitch, bpp, W, H, dx, dy, (int)cue->en[i][k], pen, penY,
                              enpx / g_atlas.basePx,
                              pass == 4 ? 0 : 216, pass == 4 ? 0 : 208, pass == 4 ? 0 : 192, al);
                    std::map<int, int>::iterator it = g_atlas.index.find((int)cue->en[i][k]);
                    pen += (it == g_atlas.index.end()) ? enpx * 0.5f
                                                       : g_atlas.glyphs[it->second].adv * (enpx / g_atlas.basePx);
                }
                penY += lineEn;
            }
        }
    }
}

static void __stdcall hkBinkCopy(void* bink, void* dest, unsigned int pitch, unsigned int height,
                                 unsigned int destx, unsigned int desty, unsigned int flags)
{
    if (g_origBinkCopy) g_origBinkCopy(bink, dest, pitch, height, destx, desty, flags);
    if (bink && bink == g_binkHandle && g_movieActive) ++g_frame;
    if (!g_cfg.in_buffer || !g_cfg.enabled) return;
    if (!bink || !dest || bink != g_binkHandle || !g_movieActive) return;
    if (!g_atlas.ok) load_atlas();
    if (!g_atlas.ok) return;
    int W = g_movieW > 0 ? g_movieW : 640;
    int H = g_movieH > 0 ? g_movieH : 448;
    int bpp = (int)(pitch / (unsigned int)W);
    static int logged = 0;
    if (logged < 3) { logged++; logmsg("[buf] copy pitch=%u h=%u destx=%u desty=%u flags=%08x bpp=%d movie=%dx%d",
                                       pitch, height, destx, desty, flags, bpp, W, H); }
    if (bpp < 2 || bpp > 4) return;
    unsigned char* base = (unsigned char*)dest;
    compose_into_buffer(base, (int)pitch, bpp, W, H);
}


// ------------------------------------------------------------------ native UI font resources
#include "ui_fonts.h"
#include "ui_actions.h"
#include "ui_text_bounds.h"
#include "ui_layout.h"
using SetTexture_t = HRESULT(__stdcall*)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
using UpdateTexture_t = HRESULT(__stdcall*)(IDirect3DDevice9*, IDirect3DBaseTexture9*, IDirect3DBaseTexture9*);
static SetTexture_t g_origSetTexture = nullptr;
static UpdateTexture_t g_origUpdateTexture = nullptr;
static HRESULT __stdcall hooked_SetTexture(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* tex)
{
    auto replacement = replacement_ui_font(tex);
    HRESULT hr = g_origSetTexture(dev, stage, replacement ? replacement : tex);
    if (replacement) replacement->Release();
    return hr;
}
static HRESULT __stdcall hooked_UpdateTexture(IDirect3DDevice9* dev, IDirect3DBaseTexture9* src,
                                               IDirect3DBaseTexture9* dst)
{
    HRESULT hr = g_origUpdateTexture(dev, src, dst);
    if (SUCCEEDED(hr)) attach_ui_font(dev, src, dst);
    return hr;
}

// ------------------------------------------------------------------ borderless window enforcement

static void borderless_window(HWND h, UINT width, UINT height)
{
    if (!h || !width || !height) return;
    MONITORINFO monitor = {sizeof(monitor)};
    if (!GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    const RECT& bounds = monitor.rcMonitor;
    LONG x = bounds.left + ((bounds.right-bounds.left)-(LONG)width)/2;
    LONG y = bounds.top + ((bounds.bottom-bounds.top)-(LONG)height)/2;
    RECT target = {x,y,x+(LONG)width,y+(LONG)height};
    LONG style = GetWindowLongA(h, GWL_STYLE);
    LONG want = (style & ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_BORDER)) | WS_POPUP;
    if (style != want)
        SetWindowLongA(h, GWL_STYLE, want);
    RECT r;
    GetWindowRect(h, &r);
    if (style != want || !EqualRect(&r, &target))
        SetWindowPos(h, NULL, target.left, target.top, target.right-target.left,
                     target.bottom-target.top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void enforce_borderless(IDirect3DDevice9* dev)
{
    if (!g_cfg.force_windowed || !dev) return;
    D3DDEVICE_CREATION_PARAMETERS cp = {};
    IDirect3DSurface9* back = nullptr;
    if (SUCCEEDED(dev->GetCreationParameters(&cp)) &&
        SUCCEEDED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))) {
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(back->GetDesc(&desc))) borderless_window(cp.hFocusWindow,desc.Width,desc.Height);
        back->Release();
    }
}

// Keep the engine's render dimensions. Changing only the backbuffer breaks its
// offscreen targets, viewport and postprocessing. Apply on EVERY mode change.
static void windowed_parameters(D3DPRESENT_PARAMETERS* pp)
{
    if (!g_cfg.force_windowed || !pp) return;
    pp->Windowed = TRUE;
    pp->FullScreen_RefreshRateInHz = 0;
    if (pp->PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE)
        pp->PresentationInterval = D3DPRESENT_INTERVAL_ONE;
}

typedef HRESULT(__stdcall *Reset_t)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
static Reset_t g_origReset = NULL;
static HRESULT __stdcall hooked_Reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp)
{
    if (pp) logmsg("[display] Reset request %ux%u windowed=%d", pp->BackBufferWidth,
                   pp->BackBufferHeight, pp->Windowed);
    // State blocks retain references to the game's DEFAULT pool resources.
    if (g_sb) { g_sb->Release(); g_sb = NULL; }
    if (g_tex) { g_tex->Release(); g_tex = NULL; }
    g_ready = false;
    windowed_parameters(pp);
    HRESULT hr = g_origReset(dev, pp);
    if (SUCCEEDED(hr)) { enforce_borderless(dev); remember_backbuffer(dev); refresh_native_ui(); g_uiTextBounds = {}; }
    logmsg("[display] Reset result=%08x windowed=%d", hr, pp ? pp->Windowed : -1);
    return hr;
}

// ------------------------------------------------------------------ device hook

#define VTBL_SLOTS 120
static bool g_vtblHooked = false;
static HRESULT(__stdcall *g_origEndScene)(IDirect3DDevice9*) = NULL;

static void handle_hotkeys()
{
    static bool prevF7 = false, prevF8 = false, prevF9 = false;
    bool f7 = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
    bool f8 = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    bool f9 = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
    if (f7 && !prevF7) { g_cfg.offset -= 0.2f; logmsg("[hot] offset=%.1f", g_cfg.offset); }
    if (f8 && !prevF8) { g_cfg.offset += 0.2f; logmsg("[hot] offset=%.1f", g_cfg.offset); }
    if (f9 && !prevF9) { logmsg("[hot] movie=%s frame=%d t=%.2f", g_movie, g_frame,
                                g_fps > 0 ? g_frame / g_fps : 0.0); }
    prevF7 = f7; prevF8 = f8; prevF9 = f9;
}

typedef HRESULT(__stdcall *Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
static Present_t g_origPresent = NULL;

static void present_subtitles(IDirect3DDevice9* dev)
{
    if (!g_cfg.enabled || g_movieActive) return;
    const Cue* cue = gameplay_cue();
    if (!cue) return;
    IDirect3DSurface9 *back = nullptr, *rt = nullptr, *depth = nullptr;
    D3DVIEWPORT9 vp;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return;
    dev->GetRenderTarget(0, &rt); dev->GetDepthStencilSurface(&depth);
    dev->GetViewport(&vp);
    D3DSURFACE_DESC desc; back->GetDesc(&desc);
    if (SUCCEEDED(dev->BeginScene())) {
        dev->SetDepthStencilSurface(nullptr);
        dev->SetRenderTarget(0, back);
        D3DVIEWPORT9 full = {0, 0, desc.Width, desc.Height, 0, 1};
        dev->SetViewport(&full);
        draw_overlay(dev, cue);
        dev->SetRenderTarget(0, rt);
        dev->SetDepthStencilSurface(depth);
        dev->SetViewport(&vp);
        g_origEndScene(dev);
    }
    if (depth) depth->Release();
    if (rt) rt->Release();
    back->Release();
}

static HRESULT __stdcall hooked_Present(IDirect3DDevice9* dev, const RECT* src, const RECT* dst,
                                        HWND wnd, const RGNDATA* dirty)
{
    g_dev = dev;
    handle_hotkeys();
    present_subtitles(dev);
    g_uiTextBounds = {};
    return g_origPresent ? g_origPresent(dev, src, dst, wnd, dirty) : S_OK;
}

typedef HRESULT(__stdcall *CreateAdditionalSwapChain_t)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*, IDirect3DSwapChain9**);
static CreateAdditionalSwapChain_t g_origCreateAdditionalSwapChain = NULL;
static HRESULT(__stdcall *g_origScPresent)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*) = NULL;
static bool g_scHooked = false;

static HRESULT __stdcall hooked_ScPresent(IDirect3DSwapChain9* sc, const RECT* src, const RECT* dst,
                                          HWND wnd, const RGNDATA* dirty)
{
    IDirect3DDevice9* dev = NULL;
    if (sc && sc->GetDevice(&dev) == S_OK && dev)
    {
        g_dev = dev;
        present_subtitles(dev);
        g_uiTextBounds = {};
        dev->Release();
    }
    return g_origScPresent ? g_origScPresent(sc, src, dst, wnd, dirty) : S_OK;
}

static void hook_swapchain(IDirect3DSwapChain9* sc)
{
    if (!sc || g_scHooked) return;
    void** vt = *(void***)sc;
    g_origScPresent = (HRESULT(__stdcall*)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*))vt[3];
    DWORD old = 0;
    if (VirtualProtect(&vt[3], sizeof(void*), PAGE_READWRITE, &old))
    {
        vt[3] = (void*)&hooked_ScPresent;
        VirtualProtect(&vt[3], sizeof(void*), old, &old);
        g_scHooked = true;
        logmsg("[d3d9] swapchain Present hooked (%p)", g_origScPresent);
    }
}

static HRESULT __stdcall hooked_CreateAdditionalSwapChain(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp,
                                                          IDirect3DSwapChain9** out)
{
    windowed_parameters(pp);
    HRESULT hr = g_origCreateAdditionalSwapChain ? g_origCreateAdditionalSwapChain(dev, pp, out) : E_FAIL;
    logmsg("[d3d9] CreateAdditionalSwapChain hr=%08x %dx%d", hr,
           pp ? (int)pp->BackBufferWidth : 0, pp ? (int)pp->BackBufferHeight : 0);
    if (SUCCEEDED(hr) && out && *out) hook_swapchain(*out);
    return hr;
}

static void hook_device(IDirect3DDevice9* dev)
{
    if (g_vtblHooked || !dev) return;
    void** table = *(void***)dev;
    DWORD old;
    if (!VirtualProtect(table, sizeof(void*) * VTBL_SLOTS, PAGE_READWRITE, &old)) return;
    g_origReset = (Reset_t)table[16];
    g_origPresent = (Present_t)table[17];
    g_origEndScene = (HRESULT(__stdcall*)(IDirect3DDevice9*))table[42];
    g_origUpdateTexture = (UpdateTexture_t)table[31];
    g_origSetTexture = (SetTexture_t)table[65];
    table[16] = (void*)hooked_Reset;
    table[17] = (void*)hooked_Present;
    table[31] = (void*)hooked_UpdateTexture;
    table[65] = (void*)hooked_SetTexture;
    if (g_cfg.force_windowed) {
        g_origCreateAdditionalSwapChain = (CreateAdditionalSwapChain_t)table[13];
        table[13] = (void*)hooked_CreateAdditionalSwapChain;
    }
    VirtualProtect(table, sizeof(void*) * VTBL_SLOTS, old, &old);
    g_vtblHooked = true;
    logmsg("[d3d9] localization hooks installed (borderless=%d)", g_cfg.force_windowed);
}

// ------------------------------------------------------------------ IDirect3D9 wrapper

class WrapD3D9 : public IDirect3D9
{
public:
    IDirect3D9* real = NULL;
    LONG ref = 1;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv)
    {
        if (!ppv) return E_POINTER;
        static const GUID kIID_IUnknown = {0x00000000,0x0000,0x0000,{0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
        static const GUID kIID_IDirect3D9 = {0x81bdcbca,0x64d4,0x426d,{0xae,0x8d,0xad,0x01,0x47,0xf4,0x27,0x5c}};
        if (!memcmp(&riid, &kIID_IUnknown, sizeof(GUID)) || !memcmp(&riid, &kIID_IDirect3D9, sizeof(GUID)))
        {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        return real ? real->QueryInterface(riid, ppv) : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return (ULONG)InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release()
    {
        LONG n = InterlockedDecrement(&ref);
        if (n == 0) { if (real) real->Release(); delete this; }
        return (ULONG)n;
    }
    HRESULT STDMETHODCALLTYPE RegisterSoftwareDevice(void* fn) { return real->RegisterSoftwareDevice(fn); }
    UINT STDMETHODCALLTYPE GetAdapterCount() { return real->GetAdapterCount(); }
    HRESULT STDMETHODCALLTYPE GetAdapterIdentifier(UINT a, DWORD b, D3DADAPTER_IDENTIFIER9* c) { return real->GetAdapterIdentifier(a, b, c); }
    UINT STDMETHODCALLTYPE GetAdapterModeCount(UINT a, D3DFORMAT b) { return real->GetAdapterModeCount(a, b); }
    HRESULT STDMETHODCALLTYPE EnumAdapterModes(UINT a, D3DFORMAT b, UINT c, D3DDISPLAYMODE* d) { return real->EnumAdapterModes(a, b, c, d); }
    HRESULT STDMETHODCALLTYPE GetAdapterDisplayMode(UINT a, D3DDISPLAYMODE* b) { return real->GetAdapterDisplayMode(a, b); }
    HRESULT STDMETHODCALLTYPE CheckDeviceType(UINT a, D3DDEVTYPE b, D3DFORMAT c, D3DFORMAT d, BOOL e) { return real->CheckDeviceType(a, b, c, d, e); }
    HRESULT STDMETHODCALLTYPE CheckDeviceFormat(UINT a, D3DDEVTYPE b, D3DFORMAT c, DWORD d, D3DRESOURCETYPE e, D3DFORMAT f) { return real->CheckDeviceFormat(a, b, c, d, e, f); }
    HRESULT STDMETHODCALLTYPE CheckDeviceMultiSampleType(UINT a, D3DDEVTYPE b, D3DFORMAT c, BOOL d, D3DMULTISAMPLE_TYPE e, DWORD* f) { return real->CheckDeviceMultiSampleType(a, b, c, d, e, f); }
    HRESULT STDMETHODCALLTYPE CheckDepthStencilMatch(UINT a, D3DDEVTYPE b, D3DFORMAT c, D3DFORMAT d, D3DFORMAT e) { return real->CheckDepthStencilMatch(a, b, c, d, e); }
    HRESULT STDMETHODCALLTYPE CheckDeviceFormatConversion(UINT a, D3DDEVTYPE b, D3DFORMAT c, D3DFORMAT d) { return real->CheckDeviceFormatConversion(a, b, c, d); }
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(UINT a, D3DDEVTYPE b, D3DCAPS9* c) { return real->GetDeviceCaps(a, b, c); }
    HMONITOR STDMETHODCALLTYPE GetAdapterMonitor(UINT a) { return real->GetAdapterMonitor(a); }
    HRESULT STDMETHODCALLTYPE CreateDevice(UINT adapter, D3DDEVTYPE type, HWND hwnd, DWORD flags,
                                           D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out)
    {
        if (pp)
            logmsg("[d3d9] game asked for %ux%u windowed=%d fmt=%u hz=%u",
                   (unsigned)pp->BackBufferWidth, (unsigned)pp->BackBufferHeight,
                   (int)pp->Windowed, (unsigned)pp->BackBufferFormat,
                   (unsigned)pp->FullScreen_RefreshRateInHz);
        windowed_parameters(pp);
        if (g_cfg.force_windowed && pp) borderless_window(hwnd,pp->BackBufferWidth,pp->BackBufferHeight);
        HRESULT hr = real->CreateDevice(adapter, type, hwnd, flags, pp, out);
        logmsg("[d3d9] CreateDevice hr=%08x dev=%p %dx%d", hr, out ? *out : NULL,
               pp ? (int)pp->BackBufferWidth : 0, pp ? (int)pp->BackBufferHeight : 0);
        if (SUCCEEDED(hr) && out && *out && g_cfg.hook) {
            // Re-run idempotent hooks at CreateDevice time in case a packed/encrypted
            // wrapper (e.g. retail/platform DRM stub) only finished unpacking after Direct3DCreate9.
            fix_ui_symbol_decode();
            install_ui_actions();
            install_ui_text_bounds();
            install_native_ui_layout();
            install_gameplay_subtitles();
            patch_iat();
            hook_device(*out);
            enforce_borderless(*out);
            remember_backbuffer(*out);
            refresh_native_ui();
        }
        return hr;
    }
};

// ------------------------------------------------------------------ exports

typedef IDirect3D9* (__stdcall *Direct3DCreate9_t)(UINT);
typedef HRESULT(__stdcall *Direct3DCreate9Ex_t)(UINT, IDirect3D9Ex**);

static HMODULE load_real_d3d9()
{
    char path[MAX_PATH];
    GetSystemDirectoryA(path, MAX_PATH);
    strcat(path, "\\d3d9.dll");
    HMODULE h = LoadLibraryA(path);
    if (!h) logmsg("[d3d9] failed to load %s err=%lu", path, GetLastError());
    return h;
}

extern "C" __declspec(dllexport) IDirect3D9* __stdcall Direct3DCreate9(UINT sdk)
{
    resolve_dir();
    logmsg("=== pop3zh overlay loaded (Direct3DCreate9 sdk=%u) ===", sdk);
    load_config();
    load_subs();
    fix_ui_symbol_decode();
    install_ui_actions();
    install_ui_text_bounds();
    install_native_ui_layout();
    install_gameplay_subtitles();
    patch_iat();

    HMODULE real = load_real_d3d9();
    if (!real) return NULL;
    Direct3DCreate9_t fn = (Direct3DCreate9_t)GetProcAddress(real, "Direct3DCreate9");
    if (!fn) return NULL;
    IDirect3D9* p = fn(sdk);
    if (!p) return NULL;
    WrapD3D9* w = new WrapD3D9();
    w->real = p;
    return w;
}

extern "C" __declspec(dllexport) HRESULT __stdcall Direct3DCreate9Ex(UINT sdk, IDirect3D9Ex** out)
{
    HMODULE real = load_real_d3d9();
    if (!real) return E_FAIL;
    Direct3DCreate9Ex_t fn = (Direct3DCreate9Ex_t)GetProcAddress(real, "Direct3DCreate9Ex");
    if (!fn) return E_NOTIMPL;
    return fn(sdk, out);
}

extern "C" __declspec(dllexport) int __stdcall D3DPERF_BeginEvent(DWORD c, LPCWSTR n) { return 0; }
extern "C" __declspec(dllexport) int __stdcall D3DPERF_EndEvent() { return 0; }
extern "C" __declspec(dllexport) void __stdcall D3DPERF_SetMarker(DWORD c, LPCWSTR n) {}
extern "C" __declspec(dllexport) void __stdcall D3DPERF_SetRegion(DWORD c, LPCWSTR n) {}
extern "C" __declspec(dllexport) BOOL __stdcall D3DPERF_QueryRepeatFrame() { return FALSE; }
extern "C" __declspec(dllexport) void __stdcall D3DPERF_SetOptions(DWORD o) {}
extern "C" __declspec(dllexport) DWORD __stdcall D3DPERF_GetStatus() { return 0; }

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        resolve_dir();
        DisableThreadLibraryCalls(mod);
    }
    return TRUE;
}
