// Identify the six original DXT5 font pages by content, then attach a repacked
// Unicode page to the resource. D3DSPD_IUNKNOWN owns the replacement lifetime.
// No references are retained to the game's DEFAULT-pool resources (Reset).
static const GUID kUiFontPage = {0x91ae4051, 0xe78e, 0x49f6, {0xa5,0x56,0x41,0xad,0xf3,0xc2,0x10,0x35}};

struct UiFontPage
{
    unsigned int sourceW, sourceH, hash, w, h;
    std::string alpha;
};

static const std::vector<UiFontPage>& ui_font_pages()
{
    static bool loaded = false;
    static std::vector<UiFontPage> pages;
    if (loaded) return pages;
    loaded = true;
    std::string data = read_file("pop3zh\\ui-fonts.bin");
    if (data.empty()) return pages;
    if (data.size() < 12 || memcmp(data.data(), "P3ZHMFT1", 8))
    { logmsg("[ui] invalid font pack header"); return pages; }
    unsigned int count;
    memcpy(&count, data.data()+8, 4);
    if (count != 6) { logmsg("[ui] expected six font pages"); return pages; }
    size_t pos = 12;
    for (unsigned int i = 0; i < count; ++i)
    {
        if (pos + 20 > data.size()) break;
        unsigned int fields[5];
        memcpy(fields, data.data()+pos, 20);
        pos += 20;
        UiFontPage p = {fields[0], fields[1], fields[2], fields[3], fields[4], {}};
        if (p.w == 0 || p.h == 0 || p.w > 1024 || p.h > 1024 || pos + p.w*p.h > data.size()) break;
        p.alpha.assign(data.data()+pos, p.w*p.h);
        pos += p.w*p.h;
        pages.push_back(p);
    }
    if (pages.size() != count || pos != data.size())
    { pages.clear(); logmsg("[ui] truncated font pack"); }
    else logmsg("[ui] loaded %u replacement font pages", count);
    return pages;
}

static void attach_ui_font(IDirect3DDevice9* dev, IDirect3DBaseTexture9* src, IDirect3DBaseTexture9* dst)
{
    const auto& pages = ui_font_pages();
    if (pages.empty() || !src || !dst || src->GetType() != D3DRTYPE_TEXTURE) return;
    auto tex = static_cast<IDirect3DTexture9*>(src);
    D3DSURFACE_DESC desc;
    if (FAILED(tex->GetLevelDesc(0, &desc)) || desc.Format != D3DFMT_DXT5) return;
    bool candidate = false;
    for (const auto& p : pages)
        if (p.sourceW == desc.Width && p.sourceH == desc.Height) candidate = true;
    if (!candidate) return;
    D3DLOCKED_RECT lr;
    if (FAILED(tex->LockRect(0, &lr, NULL, D3DLOCK_READONLY))) return;
    unsigned int hash = 2166136261u;
    const unsigned int rowBytes = ((desc.Width+3)/4)*16;
    for (unsigned int y = 0; y < (desc.Height+3)/4; ++y)
    {
        auto row = static_cast<const unsigned char*>(lr.pBits) + y*lr.Pitch;
        for (unsigned int x = 0; x < rowBytes; ++x) hash = (hash ^ row[x])*16777619u;
    }
    tex->UnlockRect(0);
    for (size_t i = 0; i < pages.size(); ++i)
    {
        const auto& p = pages[i];
        if (p.hash != hash || p.sourceW != desc.Width || p.sourceH != desc.Height) continue;
        IDirect3DTexture9* replacement = NULL;
        HRESULT hr = dev->CreateTexture(p.w, p.h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &replacement, NULL);
        if (FAILED(hr)) { logmsg("[ui] page %u create failed %08x", (unsigned)i, hr); return; }
        hr = replacement->LockRect(0, &lr, NULL, 0);
        if (SUCCEEDED(hr))
        {
            for (unsigned int y = 0; y < p.h; ++y)
            {
                auto row = reinterpret_cast<unsigned int*>(static_cast<unsigned char*>(lr.pBits) + y*lr.Pitch);
                for (unsigned int x = 0; x < p.w; ++x)
                    row[x] = 0x00ffffffu | ((unsigned int)(unsigned char)p.alpha[y*p.w+x] << 24);
            }
            replacement->UnlockRect(0);
            src->SetPrivateData(kUiFontPage, replacement, sizeof(IUnknown*), D3DSPD_IUNKNOWN);
            hr = dst->SetPrivateData(kUiFontPage, replacement, sizeof(IUnknown*), D3DSPD_IUNKNOWN);
        }
        replacement->Release();
        logmsg("[ui] page %u hash=%08x attach=%08x src=%p dst=%p", (unsigned)i, hash, hr, src, dst);
        return;
    }
}

static IDirect3DBaseTexture9* replacement_ui_font(IDirect3DBaseTexture9* original)
{
    if (!original || ui_font_pages().empty()) return NULL;
    IDirect3DBaseTexture9* replacement = NULL;
    DWORD size = sizeof(replacement);
    if (FAILED(original->GetPrivateData(kUiFontPage, &replacement, &size))) return NULL;
    // GetPrivateData with D3DSPD_IUNKNOWN adds a reference; the caller releases it.
    return replacement;
}

#include "pe_scanner.h"

static void fix_ui_symbol_decode()
{
    char host[MAX_PATH];
    GetModuleFileNameA(NULL, host, MAX_PATH);
    const char* filename = strrchr(host, '\\');
    if (_stricmp(filename ? filename+1 : host, "POP3.EXE")) return;
    if (ui_font_pages().empty()) return;
    // POP3's controller-symbol switch truncates UTF-16 to BL at 0x4111AC (Steam RVA 0x111AC).
    // Thus 家 (0x5BB6), e.g., becomes the 0xB6 controller icon. Read BX instead:
    // legacy 0xB3..0xBE icons still work, full Unicode characters bypass the switch.
    auto base = reinterpret_cast<unsigned char*>(GetModuleHandleA(NULL));
    auto at = base + 0x111AC;
    const unsigned char expected[] = {0x0F,0xB6,0xC3,0x05,0x4D,0xFF,0xFF,0xFF,0x83,0xF8,0x0B};
    const unsigned char patched_sig[] = {0x0F,0xB7,0xC3,0x05,0x4D,0xFF,0xFF,0xFF,0x83,0xF8,0x0B};
    if (memcmp(at, expected, sizeof(expected)))
    {
        if (!memcmp(at, patched_sig, sizeof(patched_sig))) return;
        // Fallback: dynamically scan the .text section for Ubisoft Connect / GOG / other POP3.EXE builds
        auto text = pe_section(base, ".text");
        if (find_bytes(text, patched_sig, sizeof(patched_sig))) return;
        at = find_bytes(text, expected, sizeof(expected));
        if (!at)
        {
            logmsg("[ui] symbol decoder pattern not found in POP3 executable");
            return;
        }
        logmsg("[ui] symbol decoder dynamically located at RVA %x", (unsigned)(at - base));
    }
    DWORD old;
    if (!VirtualProtect(at, sizeof(expected), PAGE_EXECUTE_READWRITE, &old)) return;
    at[1] = 0xB7;
    VirtualProtect(at, sizeof(expected), old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, sizeof(expected));
    logmsg("[ui] fixed UTF-16 controller-symbol decoding");
}
