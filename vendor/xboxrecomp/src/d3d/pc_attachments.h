/* Host image storage and sampling, independent of packet layout. djultra64 */
#ifndef MAXSPIN_PC_ATTACHMENTS_H
#define MAXSPIN_PC_ATTACHMENTS_H
#include <stdint.h>

enum PcAttachmentKind { PC_TARGET_NONE, PC_TARGET_DEPTH, PC_TARGET_RGB565, PC_TARGET_RGBA8 };
typedef struct {
    uint32_t color,zeta,width,height,color_pitch,zeta_pitch;
    uint32_t format,depth_bits,columns,storage;
    uint32_t clip_x,clip_y,clip_width,clip_height,extent_is_minimum;
} PcAttachment;
typedef enum {
    PC_VIEW_UNKNOWN, PC_VIEW_DEPTH, PC_VIEW_PACKED_DEPTH,
    PC_VIEW_RGB565, PC_VIEW_RGBA_PIXELS, PC_VIEW_RGBA_NORMALIZED
} PcViewType;
typedef struct {
    uint32_t allocation,width,height,pitch;
    PcViewType type;
} PcImageView;

int pc_vk_select_attachment(const PcAttachment *target);
int pc_vk_sample_attachment(unsigned stage,PcImageView view);
#endif
