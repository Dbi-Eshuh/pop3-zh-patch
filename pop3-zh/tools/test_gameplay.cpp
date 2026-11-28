#include <windows.h>
#include <map>
#include <vector>
#include <string>
#include <cmath>
#include <cstdio>
#include <cassert>
struct Cue { double start, end; };
struct Track { std::string movie; std::vector<Cue> cues; };
static std::vector<Track> g_tracks;
static struct { double offset = 0; } g_cfg;
static void logmsg(const char*, ...) {}
#include "../src/d3d9-proxy/gameplay_subtitles.h"
int main()
{
    Track a{"VOICE_1", {{0,1}, {2,4}}}, b{"VOICE_2", {{0,3}}};
    g_voiceTracks = {{1,&a}, {2,&b}};
    void* x = (void*)1; void* y = (void*)2;
    publish_voice(x,1,.5f); assert(gameplay_cue()==&a.cues[0]);
    publish_voice(x,1,1.5f); assert(!gameplay_cue());
    publish_voice(x,1,2.5f); assert(gameplay_cue()==&a.cues[1]);
    // Rewind follows audio position, unrelated to elapsed wall time.
    publish_voice(x,1,.2f); assert(gameplay_cue()==&a.cues[0]);
    publish_voice(y,2,1); assert(gameplay_cue()==&b.cues[0]);
    publish_voice(x,1,.3f); assert(gameplay_cue()==&b.cues[0]);
    remove_voice(y); assert(gameplay_cue()==&a.cues[0]);
    publish_voice(x,99,0); assert(!gameplay_cue());
    publish_voice(x,1,.5f); publish_voice(x,1,-1); assert(!gameplay_cue());
    publish_voice(x,1,.5f); publish_voice(x,1,NAN); assert(!gameplay_cue());
    publish_voice(x,1,.5f); remove_voice(x); assert(!gameplay_cue());
    puts("Gameplay captions: cue gaps, rewind, overlap priority, reuse and stop passed");
}
