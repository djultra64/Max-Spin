/* CPU-only leaf doubles for the translated USA loading route. djultra64. */
#define _GNU_SOURCE
#include "recomp_funcs.h"
#include "loading_layout.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

ptrdiff_t g_xbox_mem_offset;
RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;
RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3, g_xmm4;

enum {
    DEVICE = 0x70000, SURFACE = 0xa0000, VB = 0x80000, ALIAS = 0x80090000u,
    GUEST_STACK = 0x50000, LOADER_INPUT = 0x60000, TAIL_BYTES = 28,
};
static const size_t RAM = 0x4000000, MAPPING = 0x84000000ull;
static const char prefix[] = "d:\\Media\\Loadings\\";
static unsigned fan_calls, swaps, texture_loads, formats, allocations;
static const char *stem, *expected;
static int fallback, widescreen, admitted;

int GETTER(const char *label, uint32_t size[2])
{
    assert(!strcmp(label, IMAGE));
    size[0] = widescreen ? 1280 : 640;
    size[1] = widescreen ? 720 : 480;
    return 1;
}

void LANGUAGE(void) { assert(0); }
void COPY(void) { assert(0); }
void RANDOM(void) { eax = 2; esp += 4; }

void FORMAT(void)
{
    char *destination = (void *)XBOX_PTR(MEM32(esp + 4));
    assert(MEM32(esp + 8) == 64);
    const char *selected = (const void *)XBOX_PTR(MEM32(esp + 16));
    if (formats++) {
        assert(fallback && !strcmp(selected, "Eng"));
        snprintf(destination, 64, "%sLoad%s00.jpg", prefix, selected);
    } else {
        const char *language = (const void *)XBOX_PTR(MEM32(esp + 20));
        assert(!strcmp(selected, stem) && !strcmp(language, "Eng") && MEM32(esp + 24) == 2);
        snprintf(destination, 64, "%s%s%s02.jpg", prefix, selected, language);
    }
    esp += 4;
}

void EXISTS(void) { eax = !fallback; esp += 4; }
void INIT(void) { MEM32(ecx) = 0; esp += 4; }

void LOAD(void)
{
    assert(!strcmp((const void *)XBOX_PTR(MEM32(esp + 8)), expected));
    MEM32(ecx) = 0x40000;
    MEM32(ecx + 4) = 1024;
    MEM32(ecx + 8) = 512;
    MEMF(ecx + 12) = .5f / 1024;
    MEMF(ecx + 16) = .5f / 512;
    ++texture_loads;
    eax = 1;
    esp += 12;
}

void CLEAR(void) { esp += 8; }
void BIND_TEXTURE(void) { esp += 12; }
void PRESENT(void)
{
    assert(MEM32(esp) == PRESENT_RETURN && MEM32(esp + 4) == 0);
    assert(fan_calls == swaps + 1);
    ++swaps;
    esp += 8;
}
void RELEASE(void) { esp += 4; }
void INIT_VB(void) { MEM32(ecx + 12) = 0; esp += 4; }
void ALLOC_VB(void)
{
    MEM32(ecx + 4) = VB;
    MEM32(VB) = 0x01000001;
    MEM32(VB + 4) = ALIAS & 0x0fffffff;
    memset((void *)XBOX_PTR(ALIAS + 112), 0xbd, TAIL_BYTES);
    ++allocations;
    esp += 8;
}
void PREP_VB(void) { esp += 4; }
void FINISH_VB(void) { esp += 4; }
void FREE_VB(void) { esp += 4; }
void RESERVE(void) { assert(0); }
void FENCE(void) { assert(MEM32(esp + 4) == VB); esp += 8; }
void RESTORE(void) { assert(0); }

void BIND_STREAM(void)
{
    assert(MEM32(esp + 4) == 0 && MEM32(esp + 8) == VB && MEM32(esp + 12) == 28);
    assert(MEM32(VB) == 0x01000001);
    MEM32(VB) += 0x80000;
    esp += 16;
}

void SET_FVF(void) { assert(MEM32(esp + 4) == 0x144); esp += 8; }

void DRAW(void)
{
    assert(MEM32(esp) == DRAW_RETURN && MEM32(esp + 4) == 7);
    assert(MEM32(esp + 8) == 0 && MEM32(esp + 12) == 4);
    const TopspinLoadingVertex *quad = (const void *)XBOX_PTR(ALIAS);
    const int scaled = !BASELINE && widescreen && admitted;
    const float width = scaled ? 1280 : 1024, height = scaled ? 720 : 512;
    const float u_end = (scaled ? 639.5f : 1023.5f) / 1024;
    const float v_end = (scaled ? 479.5f : 511.5f) / 512;
    for (unsigned i = 0; i < 4; ++i) {
        const int left = i == 0 || i == 3;
        assert(quad[i].x == (left ? 0 : width) && quad[i].y == (i < 2 ? 0 : height));
        assert(quad[i].u == (left ? .5f / 1024 : u_end));
        assert(quad[i].v == (i < 2 ? .5f / 512 : v_end));
        assert(quad[i].color == 0xffffffff && quad[i].z == 1 && quad[i].rhw == 1);
    }
    for (unsigned i = 0; i < TAIL_BYTES; ++i)
        assert(MEM8(ALIAS + 112 + i) == 0xbd);
    ++fan_calls;
    esp += 16;
}

static void run_case(const char *test, const char *source, int miss, int wide, int stock)
{
    stem = source;
    fallback = miss;
    widescreen = wide;
    admitted = stock;
    char path[64];
    if (fallback)
        snprintf(path, sizeof path, "%sLoadEng00.jpg", prefix);
    else
        snprintf(path, sizeof path, "%s%sEng02.jpg", prefix, stem);
    expected = path;
    fan_calls = swaps = texture_loads = formats = allocations = 0;
    MEM32(DEVICE) = 0x68000;
    MEM32(DEVICE + 4) = 0x69000;
    MEM32(DEVICE + 0xed8) = wide ? 1280 : 640;
    MEM32(DEVICE + 0xedc) = wide ? 720 : 480;
    MEM32(DEVICE + 0xee4) = 0x3f800000;
    MEM32(SURFACE + 0x10) = wide ? (719u << 12) | 1279u : (479u << 12) | 639u;
    memcpy((void *)XBOX_PTR(LOADER_INPUT), stem, strlen(stem) + 1);
    MEM32(LOADER_INPUT + 0x10) = 3;
    ecx = LOADER_INPUT;
    esp = GUEST_STACK;
    ebx = 0x12345678;
    esi = 0x88776655;
    edi = 0xabcdefff;
    LOADER();
    assert(esp == GUEST_STACK + 4 && ebx == 0x12345678 && esi == 0x88776655 && edi == 0xabcdefff);
    assert(texture_loads == 1 && allocations == 2 && fan_calls == 2 && swaps == 2);
    assert(formats == (fallback ? 2u : 1u));
    const int scaled = !BASELINE && wide && stock;
    printf("%s %-14s %s | 2 fans, 2 presents, ABI and 28 guard bytes PASS\n",
           IMAGE, test, scaled ? "1280x720 / content UV" : "1024x512 / original UV");
}

int main(void)
{
#ifdef _WIN32
    unsigned char *ram = VirtualAlloc(NULL, MAPPING, MEM_RESERVE, PAGE_NOACCESS);
    assert(ram);
    assert(VirtualAlloc(ram, RAM, MEM_COMMIT, PAGE_READWRITE) == ram);
    assert(VirtualAlloc(ram + 0x80000000ull, RAM, MEM_COMMIT, PAGE_READWRITE) == ram + 0x80000000ull);
    assert(!_putenv_s("TOPSPIN_LOADING_LAYOUT", "1"));
#else
    unsigned char *ram = mmap(NULL, MAPPING, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(ram != MAP_FAILED);
    assert(!mprotect(ram, RAM, PROT_READ | PROT_WRITE));
    assert(!mprotect(ram + 0x80000000ull, RAM, PROT_READ | PROT_WRITE));
    assert(!setenv("TOPSPIN_LOADING_LAYOUT", "1", 1));
#endif
    g_xbox_mem_offset = (ptrdiff_t)ram;
    MEM32(DEVICE_GLOBAL) = DEVICE;
    MEM32(DEVICE + 0x19f4) = SURFACE;
    MEM32(DEVICE + 0x1a04) = SURFACE;
    MEM32(DEVICE + 0x1a08) = SURFACE;
    MEM32(FRAMEWORK_GLOBAL) = 0x78000;
    MEMF(UNIT_FLOAT) = 1;
    memcpy((void *)XBOX_PTR(ENGLISH), "Eng", 4);

    run_case("stock Tip", "Tip00", 0, 1, 1);
    run_case("Load fallback", "Tip00", 1, 1, 1);
    run_case("unknown JPG", "Unknown", 0, 1, 0);
    run_case("native 4:3", "Tip00", 0, 0, 1);
#ifdef _WIN32
    assert(VirtualFree(ram, 0, MEM_RELEASE));
#else
    assert(!munmap(ram, MAPPING));
#endif
    return 0;
}
