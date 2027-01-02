/* Opt-in diagnostic for one report: a popup or loading icon stays on screen
 * while the menu behind it still takes input. With TOPSPIN_SCENE_TRACE=1 it
 * logs, only when it changes, which Menu scene has the focus, which visible
 * scenes are drawn above it and whether the loading ball was left enabled. It
 * samples after the original per-frame scene update and only reads guest
 * memory: interface resource names, flags and focus pointers, never on-screen
 * text or save data. Own diagnostics: djultra64. */
#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern ptrdiff_t g_xbox_mem_offset;
extern void __real_sub_0002CF60(void);
void __wrap_sub_0002CF60(void);
extern void menu_selector_update(uint32_t scene, int modal, int faceoff);

enum { MAX_SCENES = 128, MAX_LINES = 2000, NAME = 48, TEXT = 1024 };

/* Fields used by the original draw tree, focus and dialog code. */
enum {
    MANAGER_PTR = 0x2B969C, UI_PTR = 0x32EBD0, UI_MODAL = 0x4D8,
    BALL_ENABLED = 0x2B8A68 + 0x234,
    MANAGER_TREE = 0x1240, MANAGER_ACTIVE = 0x1244,
    NODE_CHILD = 0x10, NODE_NEXT = 0x14,
    SCENE_FLAGS = 0x18, SCENE_VISIBLE = 0x8000, SCENE_FOCUS = 0x174,
    SCENE_NAME = 0x18C, SCENE_ENABLED = 0x19C,
    CONTROL_NAME = 8, CONTROL_SCENE = 0xC
};

typedef struct { char data[TEXT]; size_t used; } Text;

static int guest(uint32_t address, void *out, size_t size)
{
    if (address < 0x10000u || (uint64_t)address + size > 0x4000000u)
        return 0;
    memcpy(out, (const void *)((uintptr_t)g_xbox_mem_offset + address), size);
    return 1;
}

static uint32_t word(uint32_t address)
{
    uint32_t value = 0;
    return guest(address, &value, sizeof value) ? value : 0;
}

/* RString: the characters, with their length 12 bytes before. Anything that is
 * not a plain resource name reads as '?'. */
static void name(uint32_t string, char out[NAME])
{
    uint32_t length = string >= 0x1000Cu ? word(string - 12) : 0;
    strcpy(out, "?");
    if (!length || length >= NAME || !guest(string, out, length))
        return;
    for (uint32_t i = 0; i < length; i++)
        if (!isalnum((unsigned char)out[i]) && out[i] != '_' && out[i] != '-')
            out[i] = '?';
    out[length] = 0;
}

static void focused(uint32_t scene, char out[NAME])
{
    uint32_t control = word(word(scene + SCENE_FOCUS));
    strcpy(out, "-");
    if (control && word(control + CONTROL_SCENE) == scene)
        name(word(control + CONTROL_NAME), out);
}

__attribute__((format(printf, 2, 3)))
static void add(Text *text, const char *format, ...)
{
    size_t room = sizeof text->data - text->used;
    va_list arguments;
    int size;
    va_start(arguments, format);
    size = vsnprintf(text->data + text->used, room, format, arguments);
    va_end(arguments);
    if (size > 0)
        text->used += (size_t)size < room ? (size_t)size : room - 1;
}

/* The title keeps the slot's presence separate from the open handle.
 * Check the two predicates in the USA menu's input dispatcher (B2B45 and
 * B2B52). Never print button values, device identifiers or typed text. */
static void input_status(uint32_t menu)
{
    static int enabled = -1;
    static unsigned last = ~0u, reports;
    if (enabled < 0) {
        const char *value = getenv("TOPSPIN_INPUT_STATUS");
        enabled = value && !strcmp(value, "1");
    }
    if (!enabled || !menu || reports >= 12) return;
    uint32_t pads = word(0x32E688);
    if (pads < 0x10000 || pads > 0x4000000u - 0xA04 ||
        menu < 0x10000 || menu > 0x4000000u - 0x478) return;
    unsigned ready = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint8_t flags, allowed;
        if (!guest(pads + 0x6D4 + i * 0xCC + 0xC8, &flags, 1) ||
            !guest(menu + 0x474 + i, &allowed, 1)) return;
        if (!(flags & 0x15) && allowed) ready |= 1u << i;
    }
    if (last != ready) {
        fprintf(stderr, "[INPUT-STATUS] menu enabled players mask=0x%x\n", ready);
        last = ready;
        ++reports;
    }
}

static void sample(unsigned long long update)
{
    static Text previous;
    static unsigned lines;
    Text scenes = {{0}, 0}, above = {{0}, 0}, line = {{0}, 0};
    uint32_t manager = word(MANAGER_PTR), menu = word(UI_PTR);
    uint32_t seen[MAX_SCENES], active, node;
    unsigned count, i;
    char scene_name[NAME], control_name[NAME];
    const char *modal_text = "-";
    uint8_t modal = 0, ball = 0;
    int reached_active = 0;

    if (!manager) /* the Menu interface does not exist yet */
        return;
    input_status(menu);
    if (menu && guest(menu + UI_MODAL, &modal, 1))
        modal_text = modal ? "1" : "0";
    guest(BALL_ENABLED, &ball, 1);
    active = word(manager + MANAGER_ACTIVE);
    /* The first child is drawn first, so later siblings are on top. */
    node = word(word(manager + MANAGER_TREE) + NODE_CHILD);
    for (count = 0; node && count < MAX_SCENES; count++, node = word(node + NODE_NEXT)) {
        uint8_t enabled = 0;
        int shown;
        for (i = 0; i < count && seen[i] != node; i++) {}
        if (i < count) /* damaged list: it loops */
            break;
        seen[count] = node;
        shown = (word(node + SCENE_FLAGS) & SCENE_VISIBLE) != 0;
        if (node == active)
            reached_active = 1;
        else if (!shown)
            continue;
        name(word(node + SCENE_NAME), scene_name);
        guest(node + SCENE_ENABLED, &enabled, 1);
        add(&scenes, "%s%s:%s%s%s", scenes.used ? "," : "", scene_name,
            node == active ? "*" : "", shown ? "v" : "", enabled ? "e" : "d");
        if (reached_active && node != active) {
            focused(node, control_name);
            add(&above, "%s%s[%s]", above.used ? "," : "", scene_name, control_name);
        }
    }
    strcpy(scene_name, "-");
    strcpy(control_name, "-");
    if (active) {
        name(word(active + SCENE_NAME), scene_name);
        focused(active, control_name);
    }
    add(&line, "active=%s focus=%s modal=%s ball=%d above=%s scenes=%s", scene_name,
        control_name, modal_text, ball != 0,
        !reached_active ? "?" : above.used ? above.data : "-",
        scenes.used ? scenes.data : "-");
    if (!strcmp(line.data, previous.data) || lines > MAX_LINES)
        return;
    previous = line;
    if (lines++ == MAX_LINES)
        fputs("[SCENE-TRACE] line limit reached; restart to trace again\n", stderr);
    else
        fprintf(stderr, "[SCENE-TRACE] update=%llu %s\n", update, line.data);
}

void __wrap_sub_0002CF60(void)
{
    static int enabled = -1;
    static unsigned long long updates;
    __real_sub_0002CF60();
    if (getenv("MAXSPIN_SELECTOR_A")) {
        uint32_t active=word(word(MANAGER_PTR)+MANAGER_ACTIVE);
        uint8_t modal=0;
        guest(word(UI_PTR)+UI_MODAL,&modal,1);
        char current[NAME];
        name(word(active+SCENE_NAME),current);
        menu_selector_update(!strcmp(current,"newplayerselect")?active:0,modal,
                             !strcmp(current,"newfacetoface"));
    }
    if (enabled < 0) {
        const char *value = getenv("TOPSPIN_SCENE_TRACE");
        enabled = value && !strcmp(value, "1");
    }
    if (enabled)
        sample(++updates);
}
