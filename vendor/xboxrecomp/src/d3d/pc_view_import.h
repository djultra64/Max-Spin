/* Adapt a texture declaration at the resource boundary. djultra64 */
#ifndef MAXSPIN_PC_VIEW_IMPORT_H
#define MAXSPIN_PC_VIEW_IMPORT_H
#include "pc_attachments.h"
#include "d3d8_xbox.h"

static inline PcImageView pc_import_view(uint32_t addr,uint32_t w,uint32_t h,uint32_t fmt,uint32_t pitch)
{
    PcImageView view={addr,w,h,pitch,PC_VIEW_UNKNOWN};
    switch (fmt) {
    case D3DFMT_LIN_A8B8G8R8: view.type=PC_VIEW_PACKED_DEPTH; break;
    case D3DFMT_LIN_D16: case D3DFMT_D16: view.type=PC_VIEW_DEPTH; break;
    case D3DFMT_R5G6B5: view.type=PC_VIEW_RGB565; break;
    case D3DFMT_LIN_A8R8G8B8: view.type=PC_VIEW_RGBA_PIXELS; break;
    case D3DFMT_A8R8G8B8: view.type=PC_VIEW_RGBA_NORMALIZED; break;
    }
    return view;
}
#endif
