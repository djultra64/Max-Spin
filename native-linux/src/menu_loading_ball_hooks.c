/* Full16:9 loading retains the original normalized Progress position/scale.
 * Preserve existing pipeline routing and original CPU effects. djultra64. */
#include <stddef.h>
#include <stdint.h>

extern _Thread_local uint32_t g_eax;
extern ptrdiff_t g_xbox_mem_offset;
extern void sub_0001D9F0_gen(void);
extern void __real_sub_000CB820(void);
extern void __real_sub_0008AD40(void);
void sub_0001D9F0(void)
{
 sub_0001D9F0_gen();
}
void __wrap_sub_000CB820(void)
{
 __real_sub_000CB820();
}

/* The original career loader enables the loading ball (object 0x2B8A68) and
 * disables it only when it succeeds. When the saved career fails validation it
 * returns with the ball still enabled, and every later file read presents it
 * over the warning and the menu. Disable it on that path as the success path
 * does. The result and the warning flags are left as the original set them. */
void __wrap_sub_0008AD40(void)
{
 __real_sub_0008AD40();
 if (!(g_eax & 0xffu))
  *(volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + 0x2B8A68u + 0x234u) = 0;
}
