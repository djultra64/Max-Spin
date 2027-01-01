/* The import boundary. A pitched clear and a tiled draw on one allocation
 * share one image. View coordinates belong to the sampler. djultra64 */
#ifndef MAXSPIN_PC_ATTACHMENT_IMPORT_H
#define MAXSPIN_PC_ATTACHMENT_IMPORT_H
#include "pc_attachments.h"

static inline int pc_import_target(PcAttachment *out,uint32_t word)
{
    out->storage=word>>16;
    out->columns=1;
    out->depth_bits=16;
    switch (word&65535u) {
    case 0x0113:
        out->format=out->color ? PC_TARGET_RGB565 : PC_TARGET_DEPTH;
        break;
    case 0x0213:
        out->format=PC_TARGET_RGB565;
        break;
    case 0x1128:
        out->columns=2;
        /* fall through */
    case 0x0128:
    case 0x0228:
        out->format=PC_TARGET_RGBA8;
        out->depth_bits=24;
        break;
    default:
        out->format=PC_TARGET_NONE;
        return 0;
    }
    return 1;
}
#endif
