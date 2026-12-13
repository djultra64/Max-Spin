/* Same pixel coordinates for the top-level window and each child. djultra64. */
#ifndef MAX_SPIN_DISPLAY_DPI_H
#define MAX_SPIN_DISPLAY_DPI_H
#include <windows.h>
#include <stdint.h>
static inline void maxspin_display_dpi(void)
{
    typedef BOOL (WINAPI *SetAwareness)(HANDLE);
    SetAwareness awareness=(SetAwareness)(void*)GetProcAddress(
        GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext");
    if(!awareness||!awareness((HANDLE)(intptr_t)-4))SetProcessDPIAware();
}
#endif
