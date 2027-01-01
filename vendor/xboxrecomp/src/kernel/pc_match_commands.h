/* Max Spin match renderer. Own work: djultra64. */
#ifndef PC_MATCH_COMMANDS_H
#define PC_MATCH_COMMANDS_H
#include <stdint.h>
/* 0 unhandled, 1 queued on timer owner, 2 completed synchronously. */
typedef int (*PcMatchNotify)(uint32_t value);
void pc_match_notifications(PcMatchNotify service);
typedef void (*PcMatchTimeline)(unsigned op,uint32_t value);
void pc_match_timeline(PcMatchTimeline timeline);
typedef void (*PcMatchWord)(uint32_t channel,uint32_t reg,uint32_t value);
/* Install before the first submission, on the render owner. */
void pc_match_fifo_install(PcMatchWord sink);
typedef const uint32_t *(*PcMatchView)(uint32_t at,uint32_t *limit);
void pc_match_batch_source(PcMatchView source);
typedef int (*PcMatchCopy)(uint32_t at,uint32_t *dst,uint32_t words);
void pc_match_packet_source(PcMatchCopy source);
void pc_match_execute(uint32_t channel,uint32_t reg,uint32_t value);
#endif
