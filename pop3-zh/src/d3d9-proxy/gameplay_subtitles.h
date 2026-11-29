// DARE voice snapshots. Engine calls remain on the engine's own thread; the
// renderer only reads immutable tracks and copied playback positions.
#include "pe_scanner.h"
using VoiceClock = float(__thiscall*)(void*);
using VoiceParams = void(__thiscall*)(void*, void*, int);
using VoiceDelete = void*(__thiscall*)(void*, unsigned);
struct VoiceHooks { VoiceClock clock; VoiceParams params; VoiceDelete destroy; };
static VoiceHooks g_voiceHooks[4] = {};
static SRWLOCK g_voiceLock = SRWLOCK_INIT;
struct PlayingVoice { const Track* track; float seconds; unsigned long long order; };
static std::map<DWORD, const Track*> g_voiceTracks;
static std::map<void*, PlayingVoice> g_voices;
static unsigned long long g_voiceOrder = 0;

static void publish_voice(void* voice, DWORD id, float seconds)
{
    auto found = g_voiceTracks.find(id);
    bool changed = false;
    AcquireSRWLockExclusive(&g_voiceLock);
    if (found == g_voiceTracks.end() || seconds < 0 || !isfinite(seconds))
        g_voices.erase(voice);
    else {
        auto old = g_voices.find(voice);
        changed = old == g_voices.end() || old->second.track != found->second ||
                       seconds < old->second.seconds;
        auto order = changed ? ++g_voiceOrder : old->second.order;
        g_voices[voice] = {found->second, seconds, order};
    }
    ReleaseSRWLockExclusive(&g_voiceLock);
    if (changed) logmsg("[voice] start %08lx at %.3f", id, seconds);
}
static void remove_voice(void* voice)
{
    AcquireSRWLockExclusive(&g_voiceLock);
    g_voices.erase(voice);
    ReleaseSRWLockExclusive(&g_voiceLock);
}
template<unsigned N> static void __fastcall caption_voice_params(void* voice, void*, void* params, int flags)
{
    g_voiceHooks[N].params(voice, params, flags);
    auto resource = *(DWORD**)((char*)voice + 4);
    DWORD id = resource ? *resource : 0;
    if (g_voiceTracks.find(id) != g_voiceTracks.end())
        publish_voice(voice, id, g_voiceHooks[N].clock(voice));
    else remove_voice(voice);
}
template<unsigned N> static void* __fastcall caption_voice_delete(void* voice, void*, unsigned flags)
{
    remove_voice(voice);
    return g_voiceHooks[N].destroy(voice, flags);
}
static const Cue* gameplay_cue()
{
    const Cue* result = nullptr;
    unsigned long long order = 0;
    AcquireSRWLockShared(&g_voiceLock);
    for (const auto& entry : g_voices) {
        const auto& voice = entry.second;
        if (voice.order < order) continue;
        const double t = voice.seconds + g_cfg.offset;
        for (const auto& cue : voice.track->cues)
            if (t >= cue.start && t < cue.end) {
                result = &cue; order = voice.order; break;
            }
    }
    ReleaseSRWLockShared(&g_voiceLock);
    return result;
}
template<unsigned N> static void hook_voice_table(unsigned char* base, unsigned rva,
    unsigned destroy, unsigned clock, unsigned params,
    const unsigned char* clockSig = nullptr, size_t clockSigLen = 0,
    const unsigned char* paramsSig = nullptr, size_t paramsSigLen = 0)
{
    auto table = (void**)(base + rva);
    if (table[0] != base+destroy || table[8] != base+clock || table[12] != base+params) {
        // Fallback: dynamically locate the DARE voice vtable in .rdata by matching slot 8 (clock) and slot 12 (params)
        table = nullptr;
        if (clockSig && paramsSig) {
            auto text = pe_section(base, ".text");
            auto rdata = pe_section(base, ".rdata");
            auto clockFn = find_bytes(text, clockSig, clockSigLen);
            auto paramsFn = find_bytes(text, paramsSig, paramsSigLen);
            if (clockFn && paramsFn && rdata.begin && rdata.size >= 13 * sizeof(void*)) {
                unsigned char* end = rdata.begin + rdata.size - 13 * sizeof(void*);
                for (unsigned char* p = rdata.begin; p <= end; p += sizeof(void*)) {
                    auto cand = reinterpret_cast<void**>(p);
                    if (cand[8] == clockFn && cand[12] == paramsFn) { table = cand; break; }
                }
            }
        }
        if (!table) {
            logmsg("[voice] unsupported DARE table %x", rva); return;
        }
        logmsg("[voice] dynamically located DARE table #%u at RVA %x", N, (unsigned)((unsigned char*)table - base));
    }
    DWORD old;
    if (!VirtualProtect(table, 13*sizeof(void*), PAGE_READWRITE, &old)) return;
    g_voiceHooks[N] = {(VoiceClock)table[8], (VoiceParams)table[12], (VoiceDelete)table[0]};
    table[0] = (void*)caption_voice_delete<N>; table[12] = (void*)caption_voice_params<N>;
    VirtualProtect(table, 13*sizeof(void*), old, &old);
    logmsg("[voice] hooked DARE table %x", (unsigned)((unsigned char*)table - base));
}
static void install_gameplay_subtitles()
{
    static bool installed = false;
    if (installed) return;
    if (g_voiceTracks.empty()) {
        for (const auto& track : g_tracks) {
            unsigned long id;
            if (sscanf(track.movie.c_str(), "VOICE_%lx", &id) == 1)
                g_voiceTracks[id] = &track;
        }
    }
    if (!is_pop3_process()) return;
    auto base = (unsigned char*)GetModuleHandleA(NULL);
    // Stream, buffered software voice and multichannel voice implementations.
    // All share resource +4, float clock at slot 8, parameters at slot 12.
    static const unsigned char c0[] = {0x8b,0x49,0x5c,0x85,0xc9,0x74,0x05,0xe9}, p0[] = {0x81,0xec,0x14,0x04,0x00,0x00};
    static const unsigned char c1[] = {0x56,0x8b,0xf1,0x8b,0x46,0x60,0x85,0xc0,0x75,0x08}, p1[] = {0x81,0xec,0x04,0x04,0x00,0x00};
    static const unsigned char c2[] = {0x56,0x8b,0xf1,0x8b,0x46,0x60,0x85,0xc0,0x75,0x08}, p2[] = {0x6a,0xff,0x64,0xa1,0x00,0x00,0x00,0x00,0x68};
    static const unsigned char c3[] = {0x8b,0x41,0x70,0x85,0xc0,0x74,0x0d,0x8b,0x00,0x85,0xc0,0x74,0x07}, p3[] = {0x56,0x57,0x8b,0xf9,0x8b,0x47,0x04,0x50};
    hook_voice_table<0>(base, 0x594520, 0x4c36a0, 0x4c3380, 0x4c3490, c0, sizeof(c0), p0, sizeof(p0));
    hook_voice_table<1>(base, 0x593de0, 0x4bca60, 0x4bc710, 0x4bc800, c1, sizeof(c1), p1, sizeof(p1));
    hook_voice_table<2>(base, 0x593e28, 0x4bd550, 0x4bd050, 0x4bd2d0, c2, sizeof(c2), p2, sizeof(p2));
    hook_voice_table<3>(base, 0x5945d8, 0x4c47d0, 0x4c4ed0, 0x4c4690, c3, sizeof(c3), p3, sizeof(p3));
    if (g_voiceHooks[0].clock) {
        installed = true;
        logmsg("[voice] playback-clock captions installed: %u tracks", (unsigned)g_voiceTracks.size());
    }
}
