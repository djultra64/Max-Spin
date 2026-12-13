/* Hidden synthetic parent, isolated keyboard samples and no game. djultra64. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static int held, focused, reported, presses, releases;
static HWND foreground;
static HWND synthetic_foreground(void) { return foreground; }
static SHORT synthetic_key(int key) { return key==VK_RETURN && held ? (SHORT)0x8000 : 0; }
#define GetForegroundWindow synthetic_foreground
#define GetAsyncKeyState synthetic_key
#include "../src/host_windows.c"

void guest_turn_set_code(const void *start,size_t length) { (void)start; (void)length; abort(); }
IDirect3DDevice8 *xbox_GetD3DDevice(void) { abort(); }
void xbox_HostInputFocus(int focus) { focused=focus; }
void xbox_HostInputKey(int key,int down)
{
    if(key!=VK_RETURN || reported==down) abort();
    reported=down;
    if(down) ++presses;
    else ++releases;
}

#define REQUIRE(condition) do { if(!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 1; } } while(0)

int main(void)
{
    SetEnvironmentVariableW(L"MAX_SPIN_QUIT_EVENT",NULL);
    HWND owner=CreateWindowExW(0,L"STATIC",L"",WS_POPUP|WS_CLIPCHILDREN,
                               0,0,640,360,NULL,NULL,GetModuleHandleW(NULL),NULL);
    int w=0,h=0;
    REQUIRE(owner && topspin_windows_attach_drawable((uintptr_t)owner,&w,&h));
    HWND view=GetWindow(owner,GW_CHILD);
    REQUIRE(w==640 && h==360 && view && GetParent(view)==owner && !IsWindowEnabled(view));
    D3D8VkHost host;
    topspin_windows_vulkan_host(&host,(uintptr_t)owner);
    const int sizes[][2]={{854,480},{1280,720},{2560,1440},{3840,2160},{1360,765}};
    for(unsigned i=0;i<sizeof sizes/sizeof sizes[0];++i){
        REQUIRE(SetWindowPos(owner,NULL,0,0,sizes[i][0],sizes[i][1],SWP_NOACTIVATE|SWP_NOZORDER));
        REQUIRE(topspin_windows_sync_drawable());
        REQUIRE(view==GetWindow(owner,GW_CHILD));
        host.drawable_size(&w,&h,NULL);
        REQUIRE(w==sizes[i][0] && h==sizes[i][1]);
    }
    foreground=owner; held=1;
    REQUIRE(!topspin_windows_poll_input() && focused && !presses);
    REQUIRE(!topspin_windows_poll_input() && !reported);
    held=0;
    REQUIRE(!topspin_windows_poll_input() && !reported);
    held=1;
    REQUIRE(!topspin_windows_poll_input() && reported && presses==1);
    foreground=NULL;
    REQUIRE(!topspin_windows_poll_input() && !reported && !focused && releases==1);
    foreground=owner;
    REQUIRE(!topspin_windows_poll_input() && focused && !reported && presses==1);
    held=0;
    REQUIRE(!topspin_windows_poll_input() && !reported);
    held=1;
    REQUIRE(!topspin_windows_poll_input() && reported && presses==2);
    /* Keep the test window invisible. IsIconic reads the top-level state,
     * while the private child keeps its old positive client rectangle. */
    LONG_PTR style=GetWindowLongPtrW(owner,GWL_STYLE);
    SetWindowLongPtrW(owner,GWL_STYLE,style|WS_MINIMIZE);
    REQUIRE(IsIconic(owner));
    host.drawable_size(&w,&h,NULL);
    REQUIRE(w==0 && h==0);
    REQUIRE(DestroyWindow(owner) && !IsWindow(view) && topspin_windows_poll_input());
    puts("PASS local render view, five sizes, minimize and held-key suppression");
    return 0;
}
