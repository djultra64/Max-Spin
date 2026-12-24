/* Visual work between two original steps, through the title's own functions.
 * Own work: djultra64. */
#include "scene_visual_pose.h"
#define RECOMP_GENERATED_CODE
#include "actor_binding_cpu_guard.h"
#include <string.h>

extern size_t xbox_GetMappedSize(void);
extern size_t g_xbox_total_ram;
extern void sub_000FFBC0(void);
extern void sub_0013C910(void);
extern void __real_sub_000632F0(void);

static int ram(uint32_t p, uint32_t n)
{
    uint64_t end = (uint64_t)p + n;
    return p >= 0x10000 && !(p & 3) && end <= g_xbox_total_ram && end <= xbox_GetMappedSize();
}

static uint8_t *address(uint32_t p)
{
    return (uint8_t *)((uintptr_t)g_xbox_mem_offset + p);
}

static uint32_t word(uint32_t p)
{
    uint32_t v;
    memcpy(&v, address(p), sizeof v);
    return v;
}

static void put(uint32_t p, uint32_t v)
{
    memcpy(address(p), &v, sizeof v);
}

/* Arguments first to last. All three functions remove their own. */
static int call(void (*function)(void), uint32_t receiver, uint32_t return_pc,
                const uint32_t *argument, unsigned count)
{
    const uint32_t bytes = 4*(count+1);
    if (g_esp < 0x10000+0x4000 || !ram(g_esp-bytes,bytes)) return 0;
    VabGuestCpu saved;
    vab_cpu_save(&saved);
    const uint32_t stack = g_esp;
    g_esp -= bytes;
    put(g_esp,return_pc);
    for (unsigned i=0; i<count; ++i) put(g_esp+4+4*i,argument[i]);
    g_ecx = receiver;
    function();
    const int clean = g_esp == stack;
    vab_cpu_restore(&saved);
    return clean;
}

enum { PLAYERS = 2, TRACKS = 5 };

/* The enable bytes: the ball first, then player by player. */
static unsigned enables(uint32_t replay, uint32_t at[1+PLAYERS*TRACKS])
{
    const uint32_t descriptor = word(replay+0x10);
    const uint32_t tracks = ram(0x41346c,4) ? word(0x41346c) : 0;
    unsigned n = 0;
    if (!tracks || tracks > TRACKS || !ram(descriptor,0x4c)) return 0;
    const uint32_t table = word(descriptor+0x48);
    if (!ram(table,PLAYERS*0x10)) return 0;
    at[n++] = descriptor;
    for (unsigned p=0; p<PLAYERS; ++p) {
        const uint32_t list = word(table+p*0x10+4);
        if (!ram(list,tracks*0x34)) return 0;
        for (unsigned t=0; t<tracks; ++t) at[n++] = list+t*0x34;
    }
    return n;
}

int topspin_pose_sample(uint32_t replay, uint32_t index, float alpha, uint32_t *kept)
{
    uint32_t at[1+PLAYERS*TRACKS], argument[3] = {index-1, index};
    uint8_t before[1+PLAYERS*TRACKS];
    const unsigned n = enables(replay,at);
    for (unsigned i=0; i<n; ++i) before[i] = *address(at[i]);
    memcpy(argument+2,&alpha,sizeof alpha);
    if (!call(sub_000FFBC0,replay,0x100659,argument,3)) return 0;
    /* A cleared body was not written, so its previous transform is whole. */
    for (unsigned i=0; i<n; ++i) if (before[i] && !*address(at[i])) {
        *address(at[i]) = before[i];
        ++*kept;
    }
    return 1;
}

int topspin_pose_animate(uint32_t root)
{
    return call(__real_sub_000632F0,root,0x1004d3,NULL,0);
}

int topspin_pose_attach(uint32_t replay)
{
    return call(sub_0013C910,replay+0xab4,0xed578,NULL,0);
}
