/* The first visible frame belongs to the renderer. djultra64. */
#include "window_canvas.h"
#include "window_geometry.h"
#include <assert.h>
#include <stdio.h>

static int ready=1,commits;
int pc_vk_open_canvas(uint32_t w,uint32_t h)
{
    assert(w==1280 && h==720);
    return ready;
}
PcVkResult pc_vk_present(PcVkFrame *out)
{
    assert(out==NULL);
    ++commits;
    return PC_VK_QUEUED;
}

int main(void)
{
    const char *drivers[]={"x11","windows","wayland",NULL};
    for(unsigned i=0;i<sizeof drivers/sizeof drivers[0];++i) {
        assert(topspin_open_window_canvas(1,drivers[i])==PC_VK_SKIPPED);
        assert(commits==0);
    }
    assert(topspin_open_window_canvas(0,"x11")==PC_VK_SKIPPED);
    assert(topspin_open_window_canvas(0,"windows")==PC_VK_SKIPPED);
    assert(topspin_open_window_canvas(0,NULL)==PC_VK_SKIPPED);
    assert(commits==0);
    assert(topspin_open_window_canvas(0,"wayland")==PC_VK_QUEUED);
    ready=0;
    assert(topspin_open_window_canvas(0,"wayland")==PC_VK_FAILED);
    assert(topspin_open_window_canvas(1,"windows")==PC_VK_FAILED);
    assert(commits==1);
    const int heights[]={720,900,1080,1440,1800,2160};
    for(unsigned i=0;i<sizeof heights/sizeof heights[0];++i) {
        int w=0,h=0;
        int y=heights[i],x=y/9*16;
        assert(topspin_fit_window(x,y,5120,2880,0,0,&w,&h));
        assert(w==x && h==y);
        assert(topspin_fit_window(x,y,1280,800,0,0,&w,&h));
        assert(w==1248 && h==702);
        assert(topspin_fit_window(x,y,1920,1040,0,0,&w,&h));
        assert(w*9==h*16 && w<=x && h<=y && w<=1888 && h<=976);
    }
    int w=1280,h=720;
    assert(!topspin_fit_window(2560,1440,320,180,0,0,&w,&h));
    assert(w==1280 && h==720);
    puts("PASS attached and standalone canvas startup, six client sizes");
    return 0;
}
