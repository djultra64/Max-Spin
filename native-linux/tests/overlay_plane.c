/* Synthetic direct video sources and destinations. Own work: djultra64. */
#include "xdk_overlay_plane.h"
#include <stdio.h>
#include <stdlib.h>

static int checks, failures;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    fprintf(stderr, "FAIL %s line %d: %s\n", __func__, __LINE__, #condition); } } while (0)

static TopspinVideoSurface movie(uint32_t w, uint32_t h, uint32_t stride)
{
    TopspinVideoSurface s = {0x80100000u, 0x2400u,
                             (stride / 64 - 1) << 24 | (h - 1) << 12 | (w - 1)};
    return s;
}

int main(void)
{
    const TopspinVideoSurface sd = movie(640, 480, 1280);
    const TopspinVideoRect full = {0,0,640,480}, hd = {0,0,1280,720};
    const TopspinVideoRect crop = {16,6,656,356}, panel = {160,120,480,360};
    TopspinOverlayPlane p;
    CHECK(topspin_overlay_plane(sd,full,full,&p));
    CHECK(p.address == 0x100000 && p.pitch == 1280 && !p.first_x);
    CHECK(p.width == 640 && p.height == 480 && p.cover);
    CHECK(p.x == 0 && p.y == 0 && p.w == 1 && p.h == 1);
    CHECK(p.aspect_num == 4 && p.aspect_den == 3);
    CHECK(topspin_overlay_plane(sd,full,hd,&p) && p.cover);
    CHECK(p.aspect_num == 4 && p.aspect_den == 3);
    CHECK(topspin_overlay_plane(movie(656,360,1344),crop,full,&p));
    CHECK(p.address == 0x100000 + 6 * 1344 && p.pitch == 1344 && p.first_x == 16);
    CHECK(p.width == 640 && p.height == 350 && p.cover);
    CHECK(topspin_overlay_plane(sd,full,panel,&p));
    CHECK(p.x == 0.25f && p.y == 0.25f && p.w == 0.5f && p.h == 0.5f && !p.cover);
    CHECK(topspin_overlay_plane(movie(1280,720,2560),hd,hd,&p));
    CHECK(p.aspect_num == 16 && p.aspect_den == 9);
    TopspinVideoSurface bad = sd;
    bad.format = 0x2500;
    CHECK(!topspin_overlay_plane(bad,full,full,&p));
    CHECK(!topspin_overlay_plane(movie(640,480,1216),full,full,&p));
    CHECK(!topspin_overlay_plane(movie(640,479,1280),full,full,&p));
    CHECK(!topspin_overlay_plane(movie(639,480,1280),full,full,&p));
    CHECK(!topspin_overlay_plane(sd,hd,full,&p));
    CHECK(!topspin_overlay_plane(sd,(TopspinVideoRect){1,0,640,480},full,&p));
    CHECK(!topspin_overlay_plane(sd,(TopspinVideoRect){0,0,0,1},full,&p));
    CHECK(!topspin_overlay_plane(sd,(TopspinVideoRect){0,5,128,4},full,&p));
    CHECK(!topspin_overlay_plane(sd,full,(TopspinVideoRect){0,0,1281,720},&p));
    CHECK(!topspin_overlay_plane(sd,full,(TopspinVideoRect){0,10,16,10},&p));
    CHECK(!topspin_overlay_plane(sd,full,(TopspinVideoRect){0,0,640,0xffffffff},&p));
    bad = sd;
    bad.data = 0x07ffff00;
    CHECK(!topspin_overlay_plane(bad,full,full,&p));
    bad.data = 0x03ffff00;
    CHECK(!topspin_overlay_plane(bad,full,full,&p));
    bad.data = 0x04100000;
    CHECK(topspin_overlay_plane(bad,full,full,&p) && p.address == 0x04100000);
    /* Exact fits are shown; one pair further is not. */
    bad.data = 0x04000000 - 480 * 1280;
    CHECK(topspin_overlay_plane(bad,full,full,&p) && p.address == 0x04000000 - 480 * 1280);
    bad.data += 2;
    CHECK(!topspin_overlay_plane(bad,full,full,&p));
    /* The PC plane takes up to 1920x1080. */
    CHECK(topspin_overlay_plane(movie(2048,4,4096),(TopspinVideoRect){0,0,1920,4},full,&p));
    CHECK(!topspin_overlay_plane(movie(2048,4,4096),(TopspinVideoRect){0,0,1921,4},full,&p));
    CHECK(topspin_overlay_plane(movie(4,1200,64),(TopspinVideoRect){0,0,4,1080},full,&p));
    CHECK(!topspin_overlay_plane(movie(4,1200,64),(TopspinVideoRect){0,0,4,1081},full,&p));
    if (failures) return EXIT_FAILURE;
    printf("PASS: %d direct movie surface checks\n",checks);
    return EXIT_SUCCESS;
}
