/* Generated image-scoped Font2d adapter. Own work: djultra64. */
#include "native_video.h"
#include "rui_canvas.h"
#include "rui_font_profiles.h"
extern void __real_sub_000CF060(void);
/* rui_font_aspect.c. Same correction, and also for the tilted world map text. */
extern void topspin_rui_font_aspect_tilted(const TopspinRuiFontProfile*,TopspinFontVideoSelectedSize,void(*original)(void));
static const TopspinRuiFontProfile profile=TOPSPIN_RUI_FONT_CAREER_PROFILE;
void __wrap_sub_000CF060(void)
{topspin_rui_font_aspect_tilted(&profile,topspin_native_video_selected_size,__real_sub_000CF060);}
