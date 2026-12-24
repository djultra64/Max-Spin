/* PC command handoff. One render owner, multiple producers. djultra64. */
#ifndef PC_COMMANDS_H
#define PC_COMMANDS_H
#include <stdint.h>
#include "pc_frame_tag.h"

/* Internal executor handoff. The allocation query is installed before the
 * first owner starts. Standalone command-wake clients need no memory map. */
typedef int (*PcAllocationQuery)(uint32_t, uint32_t, uint32_t *, uint32_t *, uint64_t *);
void pc_commands_track(PcAllocationQuery query);
uint32_t pc_commands_snapshot(const volatile uint32_t *put, uint32_t get);
void pc_commands_skip(void);
int pc_commands_packet(uint32_t at, uint32_t end, PcFrameTag *out);
void pc_commands_presented(const PcFrameTag *tag);
uint64_t pc_commands_now(void);
void nv2a_pb_tag_packet(uint32_t at, uint32_t end, int continuation, int indirect);
void nv2a_pb_tag_reset(void);
void nv2a_pb_idle_present(void);

typedef uint32_t (*PcCommandRead)(uint32_t address);
int pc_commands_start(PcCommandRead read_register, int fine_timer);
void pc_commands_stop(void);

/* A nonzero result contains the value the producer must leave in its
 * scratch register. Zero selects the original sequence without side effects. */
uint32_t pc_commands_fence(uint32_t base);
void pc_commands_publish(volatile uint32_t *word, uint32_t address, uint32_t value);
uint32_t pc_commands_position(const volatile uint32_t *word);

/* Sample BEFORE checking the queues. A notification between that check and
 * the system wait must cause the owner to return without blocking. */
uint32_t pc_commands_ticket(void);
void pc_commands_notify(void);
int pc_commands_wait(uint32_t ticket);
#endif
