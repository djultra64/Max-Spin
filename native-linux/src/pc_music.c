/* The five streamed music banks are already regular files on PC. At this
 * call the USA loader has successfully opened the bank and built two
 * stack-local paths. Give its read-only streaming open the installed path.
 * Leave the sound engine, packet sizing and error handling intact.
 * Own work by djultra64. */
#include "pc_music.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern _Thread_local uint32_t g_eax, g_esp;
extern ptrdiff_t g_xbox_mem_offset;
extern size_t xbox_GetMappedSize(void);
extern void TOPSPIN_MUSIC_ORIGINAL(void);

static int enabled;

void pc_music_init(int verified)
{
    const char *option = getenv("TOPSPIN_NATIVE_MUSIC");
    enabled = verified && (!option || strcmp(option, "0"));
}

static int use_installed_bank(void)
{
    /* cdecl, one verified return site. Source and destination are adjacent
     * arrays in the caller. Never follow arbitrary path pointers. */
    enum { SOURCE=0x48, DESTINATION=0x88, END=DESTINATION+512 };
    const uint32_t stack = g_esp;
    if (!enabled || !g_xbox_mem_offset || stack < 0x10000 || (stack & 3) ||
        stack > 0x04000000u-END || (size_t)stack+END > xbox_GetMappedSize()) return 0;
    unsigned char *frame = (unsigned char *)((uintptr_t)g_xbox_mem_offset+stack);
    uint32_t call[4];
    memcpy(call,frame,sizeof call);
    if (call[0] != TOPSPIN_MUSIC_RETURN || call[1] != stack+SOURCE ||
        call[2] != stack+DESTINATION || call[3] != 1) return 0;

    /* Exact USA relative filenames and the decimal CRC32 names produced
     * by the loader. Save data, custom banks and other cache users never
     * enter this path, even when they call the same copy routine. */
    static const struct { const char *bank, *cache; } paths[] = {
        {"Music Menu.xwb",       "Z:\\4049095896.xwb"},
        {"Music WorldMap.xwb",   "Z:\\1860802649.xwb"},
        {"MusicOnLine-Win.xwb",  "Z:\\2110355278.xwb"},
        {"Music Salon.xwb",      "Z:\\2795627392.xwb"},
        {"MusicPlyrCreate.xwb",  "Z:\\2814346936.xwb"}
    };
    static const char root[] = ":\\Media\\Sounds\\Data\\";
    const char *source = (const char *)frame+SOURCE;
    char *destination = (char *)frame+DESTINATION;
    if ((*source!='d' && *source!='D') || memcmp(source+1,root,sizeof root-1)) return 0;
    for (unsigned i=0; i<sizeof paths/sizeof *paths; ++i) {
        if (strncmp(source+sizeof root,paths[i].bank,DESTINATION-SOURCE-sizeof root) ||
            strncmp(destination,paths[i].cache,END-DESTINATION)) continue;
        memcpy(destination,source,sizeof root+strlen(paths[i].bank)+1);
        fprintf(stderr,"[PC-MUSIC] streaming installed bank %s\n",paths[i].bank);
        /* The caller discards AL and removes the parameters itself. */
        g_eax = (g_eax & 0xffffff00u) | 1u;
        g_esp += 4;
        return 1;
    }
    return 0;
}

void TOPSPIN_MUSIC_WRAPPER(void)
{
    if (!use_installed_bank()) TOPSPIN_MUSIC_ORIGINAL();
}
