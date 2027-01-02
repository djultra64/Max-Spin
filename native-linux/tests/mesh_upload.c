/* No window or Vulkan calls. Own work: djultra64. */
#include "pc_mesh_upload.h"

int main(void)
{
    if (!pc_expand_mesh_indices(0x1002,0x164e) || pc_expand_mesh_indices(0x10de,0x164e)
        || pc_expand_mesh_indices(0x1002,0x7550) || pc_expand_mesh_indices(0x1002,0x15bf)) return 1;
    const uint16_t order[]={2,0,1,1,2};
    uint8_t src[3][256],out[7][256];
    for (unsigned i=0;i<sizeof src;i++) ((uint8_t *)src)[i]=(uint8_t)(i/13+i);
    for (unsigned stride=16;stride<=256;stride+=16) for (int loop=0;loop<=1;loop++) {
        memset(out,0xab,sizeof out);
        pc_gather_vertices(out,src,stride,order,5,loop);
        for (unsigned i=0;i<5u+loop;i++)
            if (memcmp((uint8_t *)out+stride*i,(uint8_t *)src+stride*order[i%5],stride)) return 2;
        if (((uint8_t *)out)[stride*(5+loop)]!=0xab) return 3;
    }
    return 0;
}
