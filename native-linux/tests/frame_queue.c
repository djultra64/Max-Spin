/* Two-slot display queue, including a private differential build that calls
 * only the three lifted routines on stand-in memory. djultra64. */
#include "pc_frame_queue.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Thread_local uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_seh_ebp;
ptrdiff_t g_xbox_mem_offset;
#ifndef CURRENT_VA
#define CURRENT_VA 0x00100000u
#endif
enum { DEVICE = 0x00020000, STACK = 0x00038000, BYTES = 0x00800000 };
/* One page past the mapped size, so a missing range check reads real memory. */
static uint32_t memory[(BYTES + 0x1000) / 4];
static uint32_t contiguous, forced_flags;
static int force_flags;
static uint32_t *const device = memory + DEVICE / 4;
static unsigned acknowledgements, start_writes, register_touches;
static uint32_t start_value;
static int enabled = 1;
static unsigned trials, failures, legacy_touches;
#define CHECK(x) do { if (!(x)) { if (failures++ < 6) fprintf(stderr, \
  "case %u line %d: %s\n", trials, __LINE__, #x); } } while (0)

size_t xbox_GetMappedSize(void) { return BYTES; }
uint32_t xbox_ContiguousAllocatedBytes(void) { return contiguous; }
int nv2a_flip_enabled(void) { return enabled; }
void nv2a_flip_increment_read(void) { ++acknowledgements; }
void xbox_Nv2aRegWrite(uint32_t reg, uint32_t value)
{
    CHECK(reg == 0xfd600800u);
    start_value = value;
    ++start_writes;
}

#ifdef ORIGINAL_QUEUE
void ORIGINAL_QUEUE(void);
static uint32_t advance, unused;
static uint8_t palette_port;
void *fixture_address(uint32_t va)
{
    if (va < BYTES) return (uint8_t *)memory + va;
    ++register_touches;
    switch (va) {
    case 0xfd40071cu:
        if (!(++advance & 1u)) ++acknowledgements;
        return &unused;
    case 0xfd600800u:
        ++start_writes;
        return &start_value;
    case 0xfd003240u: return &unused;
    case 0xfd6813c8u: case 0xfd6813c9u: return &palette_port;
    default: fprintf(stderr, "unrecognized fixture address %08x\n", va); abort();
    }
}
#endif

typedef struct {
    uint32_t queue[0x7e8 / 4];
    uint32_t current, result, stack, next, ready, address, starts, acks;
} Outcome;

static void execute(int original, const uint32_t *initial, Outcome *out)
{
    memcpy(device, initial, sizeof out->queue);
    g_eax = 0x7f112233u; g_ecx = DEVICE; g_edx = 0xffeeddccu; g_esp = STACK;
    g_ebx = 11; g_esi = 22; g_edi = 33; g_ebp = g_seh_ebp = 44;
    memory[STACK / 4] = 0x0040abcd;
    memory[CURRENT_VA / 4] = 0x07580000;
    start_value = 0x00500000;
    acknowledgements = start_writes = register_touches = 0;
#ifdef ORIGINAL_QUEUE
    if (original) {
        advance = unused = 0;
        ORIGINAL_QUEUE();
        CHECK(advance == acknowledgements * 2);
        legacy_touches += register_touches;
    } else
#endif
    {
        (void)original;
        CHECK(topspin_complete_frames(CURRENT_VA));
        CHECK(g_ebp == 44 && g_seh_ebp == 44);
        CHECK(!register_touches);
    }
    CHECK(g_ebx == 11 && g_esi == 22 && g_edi == 33);
    CHECK(memory[STACK / 4] == 0x0040abcd);
    memcpy(out->queue, device, sizeof out->queue);
    out->current = memory[CURRENT_VA / 4]; out->result = g_eax; out->stack = g_esp;
    out->next = g_ecx; out->ready = g_edx; out->address = start_value;
    out->starts = start_writes; out->acks = acknowledgements;
}

static void exercise(unsigned mask, uint32_t read_index, unsigned mode, unsigned palette)
{
    uint32_t words[0x7e8 / 4] = {0};
    const uint32_t serial = mode & 32 ? UINT32_MAX : 610;
    words[0] = 0xfd000000u;
    words[1] = 1281;
    words[2] = force_flags ? forced_flags : (mode & 1) ? 0x80000000u : 0x40000000u;
    words[0x1b4/4] = (mode & 2 ? 0x01000000 : 0) | (mode & 4 ? 0x200000 : 0);
    words[0x1b8/4] = (mode >> 3) & 1u;
    words[0x1d0/4] = (mode >> 4) & 1u;
    words[0x1bc/4] = read_index; words[0x1c0/4] = serial;
    unsigned consumed = 0;
    for (unsigned k = 0; k < 2; ++k) {
        unsigned idx = (read_index + k) & 1u;
        unsigned at = 0x174/4 + 3 * idx;
        words[at] = mask & (1u << k) ? 0xff9 : 0;
        words[at+1] = serial + !!(mask & (4u << k));
        words[at+2] = k ? 0x02a00000 : 0x01300000;
        words[0x7dc/4+idx] = (palette >> (2*k)) & 3u;
        uint8_t *curve = (uint8_t *)words + 0x1dc + idx*768;
        for (unsigned i = 0; i < 768; ++i) curve[i] = (uint8_t)(i + i/256 + 17*idx);
        if (k == consumed && words[at] && words[at+1] == serial) ++consumed;
    }
    Outcome actual;
    ++trials;
#ifdef ORIGINAL_QUEUE
    Outcome reference;
    execute(1, words, &reference);
#endif
    execute(0, words, &actual);
    CHECK(actual.result == consumed && actual.acks == consumed);
    CHECK(actual.stack == STACK + 4 && actual.queue[0x1bc/4] == read_index + consumed);
    CHECK(actual.next == DEVICE + 0x174 + ((read_index + consumed) & 1u)*12);
    CHECK(actual.current == (consumed == 2 ? 0x02a00000u : consumed ? 0x01300000u : 0x07580000u));
    CHECK(actual.starts == (words[0x1b8/4] ? 0 : consumed));
#ifdef ORIGINAL_QUEUE
    CHECK(!memcmp(&reference, &actual, sizeof actual));
#endif
    uint8_t received[768];
    int last = -1;
    for (unsigned k = 0; k < consumed; ++k) {
        unsigned idx = (read_index+k)&1u;
        if (words[0x7dc/4+idx] == 1) last = (int)idx;
    }
    CHECK(topspin_take_display_curve(received) == (last >= 0));
    if (last >= 0) CHECK(!memcmp(received, (uint8_t *)words + 0x1dc + last*768, 768));
    CHECK(!topspin_take_display_curve(received));
}

static void set_scanout(const char *value)
{
#ifdef _WIN32
    _putenv_s("TOPSPIN_NATIVE_SCANOUT", value);
#else
    setenv("TOPSPIN_NATIVE_SCANOUT", value, 1);
#endif
}

/* The range check, the contiguous window and the switch. Each refused queue has
 * the right magic word, so only the check under test can refuse it. */
static void boundaries(void)
{
    const uint32_t magic = 0xfd000000u;
    const uint32_t refused[] = {0x00030001u, 0x00008000u, BYTES - 0x200u};
    for (unsigned i = 0; i < 3; ++i) {
        memcpy((uint8_t *)memory + refused[i], &magic, sizeof magic);
        g_ecx = refused[i];
        CHECK(!topspin_complete_frames(CURRENT_VA));
    }
    const ptrdiff_t offset = g_xbox_mem_offset;
    g_xbox_mem_offset = (ptrdiff_t)((uintptr_t)memory - 0x80000000u);
    memset(device, 0, 0x7e4);
    device[0] = magic;
    device[0x1c0/4] = device[0x178/4] = 7;
    device[0x174/4] = 1;
    device[0x17c/4] = 0x01300000u;
    contiguous = DEVICE + 0x100;
    g_ecx = 0x80000000u + DEVICE;
    CHECK(!topspin_complete_frames(0x80100000u));
    contiguous = BYTES;
    CHECK(topspin_complete_frames(0x80100000u));
    CHECK(g_eax == 1 && g_ecx == 0x80000000u + DEVICE + 0x180 && memory[0x100000/4] == 0x01300000u);
    contiguous = 0;
    g_xbox_mem_offset = offset;

    g_ecx = DEVICE;
    set_scanout("0");
    CHECK(!topspin_frame_queue_init(1));
    CHECK(!topspin_complete_frames(CURRENT_VA));
    set_scanout("1");
    CHECK(topspin_frame_queue_init(1));
}

int main(void)
{
    g_xbox_mem_offset = (ptrdiff_t)(uintptr_t)memory;
    CHECK(!topspin_frame_queue_init(0));
    g_ecx = DEVICE;
    device[0] = 0xfd000000u;
    CHECK(!topspin_complete_frames(CURRENT_VA));
    CHECK(topspin_frame_queue_init(1));
    const uint32_t indices[] = {0, 1, UINT32_MAX};
    const unsigned palettes[] = {0, 1, 4, 5, 15};
    for (unsigned i=0; i<3; ++i)
        for (unsigned mask=0; mask<16; ++mask)
            for (unsigned mode=0; mode<64; ++mode)
                for (unsigned p=0; p<5; ++p)
                    exercise(mask,indices[i],mode,palettes[p]);
    const unsigned matrix = trials;

    /* Surface flags that are neither exactly interlaced nor progressive. */
    const uint32_t formats[] = {0xc0000000u, 0, 0x80000ff9u};
    for (unsigned f = 0; f < 3; ++f)
        for (unsigned mode = 0; mode < 64; ++mode) {
            force_flags = 1;
            forced_flags = formats[f];
            exercise(3, 0, mode, 0);
        }
    force_flags = 0;
    boundaries();

    uint32_t invalid[] = {0, DEVICE+1, BYTES-8, 0x8ffffffcu, UINT32_MAX};
    for (size_t i=0; i<sizeof invalid/sizeof invalid[0]; ++i) {
        g_ecx = invalid[i];
        CHECK(!topspin_complete_frames(CURRENT_VA));
    }
    g_ecx = DEVICE;
    CHECK(!topspin_complete_frames(BYTES));
    device[0] = 0;
    CHECK(!topspin_complete_frames(CURRENT_VA));
    device[0] = 0xfd000000u;
    enabled = 0;
    CHECK(!topspin_complete_frames(CURRENT_VA));
    printf("%s %u display queue cases (+%u boundary), original register accesses %u, failures %u\n",
           failures ? "FAIL" : "PASS", matrix, trials - matrix, legacy_touches, failures);
    return !!failures;
}
