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

/* ---- Replay cameras ------------------------------------------------------ */

enum { CAMERAS = 4, ENTRY = 0xa0, SETUP = 0x3c, POINTS = 64 };
#define CRANE_STEP 0.5f                 /* height lost by one original draw */
typedef struct { float at[3]; } Point;

static float scalar(uint32_t p)
{
    float v;
    memcpy(&v, address(p), sizeof v);
    return v;
}

static void put_float(uint32_t p, float v)
{
    memcpy(address(p), &v, sizeof v);
}

int topspin_pose_cameras(uint32_t d, int half, void (*render)(void))
{
    /* Entries whose crane moved in the last whole step. */
    static _Thread_local uint32_t moving[CAMERAS];
    struct { uint32_t setup, count; uint8_t started; Point points[POINTS]; } average[CAMERAS];
    float height[CAMERAS];
    unsigned averages = 0;
    int complete = 1;
    const uint32_t count = word(d+0x2c), list = word(d+0x30);
    const uint32_t setups = word(d+0x34), first = word(d+0x38);
    if (!count || count > CAMERAS || !ram(list,count*ENTRY) ||
        !setups || setups > 0x1000 || !ram(first,setups*SETUP)) {
        memset(moving,0,sizeof moving);
        render();
        return !count;
    }
    for (uint32_t i=0; i<count; ++i) {
        const uint32_t entry = list+i*ENTRY;
        height[i] = scalar(entry+0x94);
        if (!half) continue;
        if (moving[i] == entry) put_float(entry+0x94,height[i]+CRANE_STEP/2);
        const uint32_t index = word(entry+0x88);
        if (!*address(entry) || !*address(entry+1) || index >= setups) continue;
        const uint32_t setup = first+index*SETUP, n = word(setup+0x2c), at = word(setup+0x30);
        int known = 0;
        for (unsigned k=0; k<averages; ++k) known |= average[k].setup == setup;
        if (known || *address(setup+0x2a) != 1 || !*address(setup+0x34) || n < 2) continue;
        if (n > POINTS || !ram(at,n*sizeof(Point))) {
            complete = 0;
            continue;
        }
        average[averages].setup = setup;
        average[averages].count = n;
        average[averages].started = *address(setup+0x34);
        memcpy(average[averages].points,address(at),n*sizeof(Point));
        /* The draw replaces the oldest target by a new one. Moving a target
         * that stays by half of that difference yields half of the step. */
        const Point *p = average[averages++].points;
        for (unsigned c=0; c<3; ++c)
            put_float(at+4*c,p[0].at[c]+(p[n-1].at[c]-p[0].at[c])*0.5f);
    }
    render();
    if (word(d+0x2c) != count || word(d+0x30) != list || !ram(list,count*ENTRY)) {
        memset(moving,0,sizeof moving);
        return 0;
    }
    for (uint32_t i=0; i<CAMERAS; ++i) {
        const uint32_t entry = list+i*ENTRY;
        if (i >= count) moving[i] = 0;
        else if (half) put_float(entry+0x94,height[i]);
        else moving[i] = scalar(entry+0x94) == height[i]-CRANE_STEP ? entry : 0;
    }
    /* Each draw moves the list to a new allocation of the same length. */
    while (averages) {
        const uint32_t setup = average[--averages].setup, n = average[averages].count;
        const uint32_t at = word(setup+0x30);
        if (word(setup+0x2c) != n || !ram(at,n*sizeof(Point))) {
            complete = 0;
            continue;
        }
        memcpy(address(at),average[averages].points,n*sizeof(Point));
        *address(setup+0x34) = average[averages].started;
    }
    return complete;
}
