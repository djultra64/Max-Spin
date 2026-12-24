/* Development input integration. Own work: djultra64.
 * SDL maps physical positions through input_host; title-specific action
 * remapping and matching Xbox/PlayStation/Switch prompts remain release work.
 */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdatomic.h>
#ifdef _WIN32
#include <windows.h>
#include "graphics_settings_io.h"
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "input/input_host.h"
#include "controls.h"
#include "keyboard_focus.h"
static TopSpinActionBindings actions;
static TopSpinControlContext context=TOPSPIN_CONTEXT_MENU;
static InputHostConfig current_config;
static int controls_started;
_Static_assert(INPUT_SRC_COUNT<=64,"prompt source packing requires six bits");
#include "prompt_sources9.h"
static TopspinSources9 applied_prompt_sources;
static void publish_prompt_sources(const InputHostConfig*cfg){(void)topspin_sources9_publish(&applied_prompt_sources,&cfg->padmap);}
int topspin_controls_guest_sources9(uint8_t out[9]){return topspin_sources9_read(&applied_prompt_sources,out);}
int topspin_controls_guest_sources(uint8_t out[6]){uint8_t all[9];if(!out||!topspin_controls_guest_sources9(all))return 0;memcpy(out,all,6);return 1;}

/* SDL's X11 backend only reconciles modifiers on focus gain. The server
 * can report the next repeat as an ordinary KeyDown. Snapshot the keys
 * on this display at attachment and focus gain. SDL already owns Xlib. */
static TopspinKeyHold key_hold;
#ifndef _WIN32
static SDL_WindowID input_window;
static int last_focus;

static int focused_x11_keys(unsigned char keys[32])
{
    SDL_Window *window = SDL_GetKeyboardFocus();
    const char *driver = SDL_GetCurrentVideoDriver();
    if (!window || !driver || strcmp(driver, "x11")) return 0;
    void *display = SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                            SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
    if (!display) return 0;
    typedef int (*QueryKeys)(void *, char *);
    static SDL_SharedObject *xlib;
    static QueryKeys query;
    if (!xlib) {
        xlib = SDL_LoadObject("libX11.so.6");
        if (xlib) query = (QueryKeys)SDL_LoadFunction(xlib, "XQueryKeymap");
    }
    return query && query(display, (char *)keys);
}
#endif

static void keyboard_focus(int focused)
{
#ifndef _WIN32
    last_focus = focused;
    unsigned char keys[32];
    topspin_held_keys_focus(&key_hold, focused && focused_x11_keys(keys) ? keys : NULL);
#else
    /* The native HWND host filters keys on the foreground owner. */
    (void)focused;
#endif
}

void topspin_controls_event(const SDL_Event *event)
{
    if (event->type == SDL_EVENT_WINDOW_FOCUS_GAINED || event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
#ifndef _WIN32
        if (input_window && event->window.windowID != input_window) return;
#endif
        int focused = event->type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        keyboard_focus(focused);
        xbox_HostInputFocus(focused);
    } else if (event->type == SDL_EVENT_KEY_UP ||
               (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat)) {
        int down = event->type == SDL_EVENT_KEY_DOWN;
        if (topspin_held_key_event(&key_hold, event->key.raw, down))
            topspin_controls_key(event->key.key, down);
    }
}

void topspin_controls_finish_events(void)
{
#ifndef _WIN32
    /* A worker can attach to an already focused X11 window. Reconcile the
     * drained event queue with SDL's current focus, just as the Windows
     * owner checks its HWND. Never accept input for a different window. */
    if (input_window) {
        SDL_Window *window = SDL_GetKeyboardFocus();
        int focused = window && SDL_GetWindowID(window) == input_window;
        if (focused != last_focus) {
            keyboard_focus(focused);
            xbox_HostInputFocus(focused);
        }
    }
    /* KeyUp can be absent if a key pressed elsewhere was released before
     * its first repeat. Only revisit a nonempty mask, never add new keys. */
    if (key_hold.pending) {
        unsigned char keys[32];
        if (focused_x11_keys(keys)) topspin_held_keys_refresh(&key_hold, keys);
        else topspin_held_keys_focus(&key_hold, NULL);
    }
#endif
}

/* Settings/controls.ini sits next to the graphics.ini both launchers name.
 * One key=value per line. A missing file, unknown key or invalid value leaves
 * the setting as it was. TOPSPIN_KEY_* and TOPSPIN_BIND_* are read afterwards,
 * so they keep priority. Own work: djultra64. */
#define CONTROLS_INI_LIMIT 16384u
#define KEY_LIST_LIMIT 255u /* input_bindings_parse copies no more than this. */

/* 1 read, 0 missing, -1 rejected. Never follow a link or wait on a pipe.
 * text needs one byte more than the limit. */
static int read_settings(const char *path,char *text,size_t *used)
{
#ifdef _WIN32
    if(topspin_windows_read_file(path,text,CONTROLS_INI_LIMIT,used))return 1;
    DWORD reason=GetLastError();
    return reason==ERROR_FILE_NOT_FOUND||reason==ERROR_PATH_NOT_FOUND?0:-1;
#else
    int fd=open(path,O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return errno==ENOENT||errno==ENOTDIR?0:-1;
    struct stat info;
    int ok=!fstat(fd,&info)&&S_ISREG(info.st_mode);
    *used=0;
    while(ok&&*used<=CONTROLS_INI_LIMIT){
        ssize_t got=read(fd,text+*used,CONTROLS_INI_LIMIT+1u-*used);
        if(got<0&&errno==EINTR)continue;
        if(got<0)ok=0;
        if(got<=0)break;
        *used+=(size_t)got;
    }
    close(fd);
    return ok&&*used&&*used<=CONTROLS_INI_LIMIT?1:-1;
#endif
}

static char *trimmed(char *text)
{
    while(*text&&isspace((unsigned char)*text))text++;
    char *end=text+strlen(text);
    while(end>text&&isspace((unsigned char)end[-1]))*--end=0;
    return text;
}

static int percentage(const char *text,int limit,int *out)
{
    int value=0;
    if(!text||!*text||strlen(text)>3)return 0;
    for(;*text;text++){if(*text<'0'||*text>'9')return 0;value=value*10+(*text-'0');}
    if(value>limit)return 0;
    *out=value;
    return 1;
}

/* The parser truncates long lists and accepts lists without a key. Refuse
 * both, so a typing error cannot leave an action without its key. */
static int key_setting(TopSpinAction action,const char *value)
{
    if(!value||!*value||strlen(value)>KEY_LIST_LIMIT)return 0;
    TopSpinActionBindings next=actions;
    if(!topspin_action_bind_key(&next,action,value))return 0;
    if(!next.keys.count[action]&&SDL_strcasecmp(value,"none"))return 0;
    actions=next;
    return 1;
}

/* value is NULL when the line has an embedded NUL: always invalid. */
static int control_setting(InputHostConfig *cfg,const char *key,const char *value,int *known)
{
    int percent;
    *known=1;
    if(!strcmp(key,"rumble_percent")){
        if(!percentage(value,100,&percent))return 0;
        cfg->rumble_percent=percent;return 1;
    }
    if(!strcmp(key,"deadzone_left_percent")||!strcmp(key,"deadzone_right_percent")){
        if(!percentage(value,50,&percent))return 0;
        if(key[9]=='l')cfg->padmap.deadzone_left=(uint8_t)percent;
        else cfg->padmap.deadzone_right=(uint8_t)percent;
        return 1;
    }
    for(unsigned a=0;a<TOPSPIN_ACTION_COUNT;a++)
        if(!strcmp(key,topspin_action_name((TopSpinAction)a)))
            return key_setting((TopSpinAction)a,value);
    *known=0;
    return 0;
}

static void load_control_settings(InputHostConfig *cfg)
{
    char path[4096],text[CONTROLS_INI_LIMIT+1u];
    const char *graphics=getenv("TOPSPIN_GRAPHICS_INI"),*name=graphics;
    if(!graphics||!*graphics)return;
    for(const char *p=graphics;*p;p++){
        if(*p=='/')name=p+1;
#ifdef _WIN32
        if(*p=='\\')name=p+1;
#endif
    }
    int size=snprintf(path,sizeof(path),"%.*scontrols.ini",(int)(name-graphics),graphics);
    if(size<0||(size_t)size>=sizeof(path))return;
    size_t used=0;
    int found=read_settings(path,text,&used);
    if(!found)return;
    if(found<0){
        fprintf(stderr,"[INPUT] controls.ini: not a readable regular file of 1 to 16384 bytes; using defaults\n");
        return;
    }
    unsigned applied=0,ignored=0;
    char *line=text,*end=text+used;
    if(used>=3&&!memcmp(line,"\xef\xbb\xbf",3))line+=3;
    while(line<end){
        char *stop=memchr(line,'\n',(size_t)(end-line));
        if(!stop)stop=end;
        *stop=0;
        int embedded=strlen(line)!=(size_t)(stop-line);
        char *key=trimmed(line),*value=strchr(key,'=');
        line=stop+1;
        if((!*key&&!embedded)||*key=='#'||*key==';')continue;
        int known=0;
        if(value){
            *value++=0;
            key=trimmed(key);value=embedded?NULL:trimmed(value);
            if(control_setting(cfg,key,value,&known)){applied++;continue;}
        }
        if(ignored++<32)
            fprintf(stderr,known?"[INPUT] controls.ini: invalid value for %.40s ignored\n":
                                 "[INPUT] controls.ini: unknown key %.40s ignored\n",key);
    }
    fprintf(stderr,"[INPUT] controls.ini: %u setting(s) applied, %u ignored; rumble %d%%, dead zones %d%%/%d%%\n",
            applied,ignored,cfg->rumble_percent,cfg->padmap.deadzone_left,cfg->padmap.deadzone_right);
}

void topspin_controls_start(void) {
    InputHostConfig cfg;
    xbox_HostInputDefaults(&cfg);
    /* Local modern bumper convention, shared with original Black/White
     * prompt slots: White=left bumper, Black=right bumper. */
    cfg.padmap.source[INPUT_WHITE]=INPUT_SRC_LEFT_SHOULDER;
    cfg.padmap.source[INPUT_BLACK]=INPUT_SRC_RIGHT_SHOULDER;
    cfg.use_sdl=1; cfg.players=1;
    /* Diagnostic isolation only: use the SDK's SDL virtual pad while leaving
     * every physical controller untouched. Both explicit gates are required. */
    const char*virtual_pad=getenv("TOPSPIN_DIAGNOSTIC_VIRTUAL_PAD");
    const char*diagnostics=getenv("TOPSPIN_MANUAL_DIAGNOSTICS");
    if(virtual_pad&&!strcmp(virtual_pad,"1")&&diagnostics&&!strcmp(diagnostics,"1")) {
        cfg.no_pads=1;cfg.virtual_pads=1;
        /* Only this isolated diagnostic pad may keep receiving title-local
         * scripted input while screenshots are inspected in another window. */
        cfg.ignore_focus=1;
        fprintf(stderr,"[INPUT] Diagnostic virtual pad enabled; physical pads excluded\n");
    }
    const char*script_keys=getenv("RECOMP_PAD_SCRIPT_KEYS");
    cfg.keyboard=cfg.virtual_pads?(script_keys&&!strcmp(script_keys,"1")?INPUT_HOST_KEYBOARD_SLOT1:INPUT_HOST_KEYBOARD_OFF):INPUT_HOST_KEYBOARD_MERGE; cfg.rumble_on_connect=0;
    /* A title zero, including vibration OFF, must stop an active pulse.
     * The SDK's default minimum200ms would extend it after that zero. */
    cfg.rumble_min_ms=0;
    input_bindings_parse(&cfg.keys,INPUT_START,"Return");
    input_bindings_parse(&cfg.keys,INPUT_A,"Space");
    input_bindings_parse(&cfg.keys,INPUT_B,"Escape");
    input_bindings_parse(&cfg.keys,INPUT_X,"U");
    input_bindings_parse(&cfg.keys,INPUT_Y,"I");
    input_bindings_parse(&cfg.keys,INPUT_BLACK,"O");
    input_bindings_parse(&cfg.keys,INPUT_WHITE,"P");
    input_bindings_parse(&cfg.keys,INPUT_BACK,"Tab");
    input_bindings_parse(&cfg.keys,INPUT_LEFT_TRIGGER,"Q");
    input_bindings_parse(&cfg.keys,INPUT_RIGHT_TRIGGER,"E");
    input_bindings_parse(&cfg.keys,INPUT_LEFT_THUMB,"LShift");
    input_bindings_parse(&cfg.keys,INPUT_RIGHT_THUMB,"RShift");
    input_bindings_parse(&cfg.keys,INPUT_LSTICK_UP,"W");
    input_bindings_parse(&cfg.keys,INPUT_LSTICK_DOWN,"S");
    input_bindings_parse(&cfg.keys,INPUT_LSTICK_LEFT,"A");
    input_bindings_parse(&cfg.keys,INPUT_LSTICK_RIGHT,"D");
    input_bindings_parse(&cfg.keys,INPUT_RSTICK_UP,"T");
    input_bindings_parse(&cfg.keys,INPUT_RSTICK_DOWN,"G");
    input_bindings_parse(&cfg.keys,INPUT_RSTICK_LEFT,"F");
    input_bindings_parse(&cfg.keys,INPUT_RSTICK_RIGHT,"H");
    input_bindings_parse(&cfg.keys,INPUT_DPAD_UP,"Up");
    input_bindings_parse(&cfg.keys,INPUT_DPAD_DOWN,"Down");
    input_bindings_parse(&cfg.keys,INPUT_DPAD_LEFT,"Left");
    input_bindings_parse(&cfg.keys,INPUT_DPAD_RIGHT,"Right");
    topspin_actions_defaults(&actions);
    load_control_settings(&cfg);
    /* Explicit image context is only a starting context. A verified pause/UI
     * transition must call topspin_controls_context before custom match/UI
     * bindings are advertised as complete in all scenes. */
#ifdef TOPSPIN_XBE_NAME
    if(strstr(TOPSPIN_XBE_NAME,"(Game)")||strstr(TOPSPIN_XBE_NAME,"(Training)"))context=TOPSPIN_CONTEXT_MATCH;
#endif
    for(unsigned a=0;a<TOPSPIN_ACTION_COUNT;a++) {
        char env[96];const char*name=topspin_action_name((TopSpinAction)a);
        snprintf(env,sizeof(env),"TOPSPIN_BIND_%s",name);
        for(char*p=env;*p;p++)*p=(char)toupper((unsigned char)*p);
        const char*value=getenv(env);
        if(value&&!topspin_action_bind(&actions,(TopSpinAction)a,value))fprintf(stderr,"[INPUT] Invalid action source for %s\n",name);
        snprintf(env,sizeof(env),"TOPSPIN_KEY_%s",name);
        for(char*p=env;*p;p++)*p=(char)toupper((unsigned char)*p);
        value=getenv(env);
        if(value&&!topspin_action_bind_key(&actions,(TopSpinAction)a,value))fprintf(stderr,"[INPUT] Invalid action key for %s\n",name);
    }
    if(!topspin_actions_project(&actions,context,&cfg.padmap,&cfg.keys)) {
        fprintf(stderr,"[INPUT] Conflicting action bindings; using defaults\n");
        topspin_actions_defaults(&actions);
        topspin_actions_project(&actions,context,&cfg.padmap,&cfg.keys);
    }
    /* Read nothing until the window is known to have the focus. The Windows
     * host reports it every frame from the first. Elsewhere SDL sends no
     * focus-lost event to a window that never had it (a game image attaching
     * while another window is in front), so ask. Own work: djultra64. */
#ifdef _WIN32
    cfg.start_unfocused=1;
#else
    int windows=0;
    SDL_Window **attached = SDL_GetWindows(&windows);
    input_window = attached && windows == 1 ? SDL_GetWindowID(attached[0]) : 0;
    SDL_free(attached);
    cfg.start_unfocused=windows>0&&!SDL_GetKeyboardFocus();
    keyboard_focus(windows>0 && !cfg.start_unfocused);
#endif
    /* RecompLauncher names the controller it found; prompts follow it until
     * player 1's pad, real input or a chosen family says otherwise. */
    const char*launcher_pad=getenv("RECOMPLAUNCHER_PAD");
    if(launcher_pad&&!strcmp(launcher_pad,"xbox"))cfg.default_family=INPUT_FAMILY_XBOX;
    if(launcher_pad&&!strcmp(launcher_pad,"playstation"))cfg.default_family=INPUT_FAMILY_PLAYSTATION;
    current_config=cfg;
    int found=xbox_HostInputStart(&cfg);
    publish_prompt_sources(&cfg);
    controls_started=1;
    const char*family=getenv("TOPSPIN_CONTROLLER_FAMILY");
    if(family){int f=topspin_family_parse(family);if(f==-2||!xbox_HostInputSetPromptFamily(f))fprintf(stderr,"[INPUT] Invalid controller family override\n");}
    fprintf(stderr,"[INPUT] Native probe: %d physical gamepad(s); keyboard navigation enabled\n",found);
}

void topspin_controls_key(unsigned key,int down) {
    int vk=0;
    switch(key) {
    case SDLK_TAB: vk=0x09; break;
    case SDLK_LSHIFT: vk=0xa0; break;
    case SDLK_RSHIFT: vk=0xa1; break;
    case SDLK_RETURN: vk=0x0d; break;
    case SDLK_SPACE: vk=0x20; break;
    case SDLK_ESCAPE: vk=0x1b; break;
    case SDLK_I: vk=0x49; break;
    case SDLK_UP: vk=0x26; break;
    case SDLK_DOWN: vk=0x28; break;
    case SDLK_LEFT: vk=0x25; break;
    case SDLK_RIGHT: vk=0x27; break;
    default:
        if(key>=SDLK_A && key<=SDLK_Z) vk=(int)(key-SDLK_A)+'A';
        else if(key>=SDLK_0 && key<=SDLK_9) vk=(int)(key-SDLK_0)+'0';
        else if(key>=SDLK_F1 && key<=SDLK_F12) vk=(int)(key-SDLK_F1)+0x70;
        break;
    }
    if(vk) xbox_HostInputKey(vk,down);
}

void topspin_controls_context(TopSpinControlContext next) {
    if(next!=TOPSPIN_CONTEXT_MENU&&next!=TOPSPIN_CONTEXT_MATCH)return;
    if(!controls_started){context=next;return;}
    InputHostConfig config=current_config;
    if(topspin_actions_project(&actions,next,&config.padmap,&config.keys)) {
        current_config=config;context=next;xbox_HostInputConfigure(&current_config);
        publish_prompt_sources(&current_config);
    }
}
int topspin_controls_prompt(TopSpinAction action,TopSpinActionPrompt*prompt) {
    if(!controls_started||!topspin_action_in_context(action,context))return 0;
    InputDeviceIdentity identity;
    xbox_HostInputLastDevice(&identity);
    return topspin_action_prompt(&actions,action,&identity,prompt);
}
