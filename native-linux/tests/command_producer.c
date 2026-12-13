/* Exact state comparison for the USA command producers. djultra64. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef REFERENCE_ONLY
#include "pc_commands.h"
#endif

enum { DEV = 0x01000000u, LOCAL = 0x12300000u };
#define PFB 0xfd100410u
#define PUT 0xfd800040u
typedef struct {
    uint32_t address[48], value[48];
    unsigned words, calls, stores;
    uint32_t written[2];
} Memory;
static Memory mem;
static uint32_t eax, ecx, edx, esi, esp;
static unsigned busy_cycles, faults, reads;
static uint32_t flush_address;

static uint32_t *cell(uint32_t va) {
    for (unsigned i=0; i<mem.words; ++i)
        if (mem.address[i] == va) return &mem.value[i];
    if (mem.words == 48) abort();
    mem.address[mem.words] = va;
    return &mem.value[mem.words++];
}
static uint32_t *access32(uint32_t va) {
    uint32_t *p = cell(va);
    if (va == flush_address) { ++faults; *p &= ~0x10000u; }
    return p;
}
static uint32_t shadow(uint32_t va) {
    if (va != PFB) abort();
    ++reads;
    return *cell(va);
}
static int using_pc;
static void topspin_pb_lineage_put_store(uint32_t va, uint32_t value) {
    if (mem.stores++) abort();
    mem.written[0] = va;
    mem.written[1] = value;
#ifndef REFERENCE_ONLY
    if (using_pc) { pc_commands_publish(cell(va), va, value); return; }
#endif
    *cell(va) = value;
}
#define MEM32(a) (*access32((uint32_t)(a)))
#define PUSH32(s,v) do { (s) -= 4; MEM32(s) = (v); } while (0)
#define POP32(s,v) do { (v) = MEM32(s); (s) += 4; } while (0)
#define LO8(x) ((uint8_t)(x))
#define HI8(x) ((uint8_t)((x)>>8))
#define RECOMP_PARITY8(x) (!__builtin_parity((uint8_t)(x)))
#define TEST_Z(a,b) (!((a)&(b)))
#define TEST_NZ(a,b) (((a)&(b))!=0)
#define CMP_EQ(a,b) ((a)==(b))
#define CMP_NE(a,b) ((a)!=(b))
#define RECOMP_ABI_CALL(a,b) do { \
    if (++mem.calls > 16) abort(); \
    eax = (mem.calls <= busy_cycles); ecx = 0; esp += 4; \
} while (0)
#include "producers.inc"

typedef struct {
    Memory state;
    uint32_t registers[5];
} Outcome;
static Outcome run(unsigned role, unsigned mode, unsigned sample, int native) {
    static void (*const funcs[2][3])(void) = {
        { original_flush, original_submit, original_drain },
        { native_flush, native_submit, native_drain },
    };
    mem = (Memory){0};
    using_pc = native;
    eax = sample; ecx = DEV; edx = ~sample; esi = 0x13572468; esp = 0x100000;
    busy_cycles = sample & 3u;
    *cell(DEVICE_PTR) = DEV;
    *cell(BUSY_PTR) = (mode & 8u) != 0;
    *cell(DEV) = 0x80000000u | ((sample * 0x172411u) & 0x0ffffffcu);
    *cell(DEV+8) = ((mode & 1u) ? 4u : 0u) | ((mode & 2u) ? 0x2000u : 0);
    *cell(DEV+0x76c) = 0x8ffffffcu - (sample << 5);
    *cell(DEV+0x1c10) = mode & 4u ? LOCAL : PUT - 0x40u;
    *cell(DEV+0x1c18) = mode & 16u ? LOCAL : 0xfd000000u;
    *cell(DEV+0x2c) = sample - 3;
    *cell(DEV+0x30) = 0x21000u;
    *cell(DEV+0x2468) = sample ^ 0x553311ffu;
    flush_address = *cell(DEV+0x1c18) + 0x100410u;
    *cell(flush_address) = (sample * 0x8123ac37u) & ~0x10000u;
    *cell(PUT) = sample ^ 0xa5a50000u;
    *cell(DUMMY_PTR) = *cell(DUMMY_PTR+4) = 77;
    reads = faults = 0;
    funcs[native][role]();
    Outcome out = {mem, {eax, ecx, edx, esi, esp}};
    return out;
}
int main(void) {
    unsigned total=0, fast=0, failed=0, published=0;
#ifndef REFERENCE_ONLY
    if (!pc_commands_start(shadow, 1)) return 2;
#endif
    for (unsigned role=0; role<3; ++role)
        for (unsigned mode=0; mode<32; ++mode)
            for (unsigned sample=0; sample<128; ++sample) {
                Outcome before = run(role, mode, sample, 0);
                unsigned original = faults;
#ifndef REFERENCE_ONLY
                uint32_t first = pc_commands_ticket();
#endif
                Outcome after = run(role, mode, sample, 1);
                const int barrier = !role || !(mode & 2u);
                const int direct = barrier && !(mode & 16u);
                const int submit = role && barrier && !(mode & 4u);
                int error = memcmp(&before, &after, sizeof before) ||
                    original != 3u * barrier || faults != (direct ? 0u : original) ||
                    reads != (unsigned)direct ||
                    mem.stores != (unsigned)(TAGGED && role==1);
#ifndef REFERENCE_ONLY
                error |= (uint32_t)(pc_commands_ticket()-first) != (unsigned)submit;
#endif
                if (error && ++failed <= 3)
                    fprintf(stderr, "role %u mode %u sample %u, PFB %u -> %u, shadow %u\n",
                            role, mode, sample, original, faults, reads);
                fast += direct; published += submit; ++total;
            }
    printf("%s %u command cases, %u direct fences, %u published, %u failed\n",
           failed ? "FAIL" : "PASS", total, fast, published, failed);
    return failed != 0;
}
