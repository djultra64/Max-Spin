/* PC command handoff. One render owner, multiple producers. djultra64. */
#ifndef PC_COMMANDS_H
#define PC_COMMANDS_H
#include <stdint.h>
#include "pc_frame_tag.h"

/* Select a private timeline before the owner is created. */
void pc_port_enable(void);
int pc_port_active(void);
volatile uint32_t *pc_port_writer(void);
volatile uint32_t *pc_port_reader(void);
uint32_t pc_port_consumed(void);
uint32_t pc_port_record(void);
int pc_port_complete(volatile uint32_t *done, uint32_t issued,
                     uint32_t record, uint32_t value);

/* Internal executor handoff. The allocation query is installed before the
 * first owner starts. Standalone command-wake clients need no memory map. */
typedef int (*PcAllocationQuery)(uint32_t, uint32_t, uint32_t *, uint32_t *, uint64_t *);
int pc_commands_tagging(void);
int pc_commands_enable_batches(const void *memory);
const uint32_t *pc_commands_view(uint32_t at,uint32_t *limit);
int pc_commands_copy(uint32_t at,uint32_t *dst,uint32_t words);
uint32_t pc_commands_pending_bytes(void);
void pc_commands_batch_report(void);
void pc_commands_mark_losses(uint64_t *refused, uint64_t *discarded);
void pc_commands_track(PcAllocationQuery query);
uint32_t pc_commands_snapshot(const volatile uint32_t *put, uint32_t get);
void pc_commands_skip(void);
int pc_commands_packet(uint32_t at, uint32_t end, PcFrameTag *out);
void pc_commands_presented(const PcFrameTag *tag);
uint64_t pc_commands_now(void);
void nv2a_pb_tag_packet(uint32_t at, uint32_t end, int continuation, int indirect);
void nv2a_pb_tag_reset(void);
void nv2a_pb_idle_present(void);
enum { PC_EXEC_NONE, PC_EXEC_BUSY, PC_EXEC_IDLE, PC_EXEC_DISPLAY, PC_EXEC_SOFTWARE };
void nv2a_pb_cost_state(unsigned state);
void nv2a_pb_cost_late(uint64_t ns);
void nv2a_pb_cost_report(void);

/* Private render-owner counters. The PGRAPH library never calls the
 * command library. Revision is the value sent with an accepted mesh. */
enum {
    PB_ATTEMPTS,
    PB_VERTICES,
    PB_MESH,
    PB_SCREEN,
    PB_GPU_VERTICES,
    PB_EMPTY,
    PB_ROUTE,
    PB_ALIAS_DROP,
    PB_NO_WRITE,
    PB_BACKEND,
    PB_SHORT_BATCH,
    PB_CPU_FALLBACK,
    PB_GUEST_FAILED,
    PB_CLEARS,
    PB_EPOCHS,
    PB_ALIAS_PROBES,
    PB_ALIAS_OK,
    PB_ALIAS_FAILED,
    PB_ALIAS_SAVED,
    PB_GATHER_VERTICES,
    PB_GATHER_BYTES,
    PB_GATHER_SAMPLES,
    PB_GATHER_NS,
    PB_CONST_STEPS,
    PB_CONST_CHANGES,
    PB_MESH_REVISIONS,
    PB_EPOCH_HIT,
    PB_HIT_BYTES,
    PB_MISS_COLD,
    PB_MISS_OFF,
    PB_MISS_INDEXED,
    PB_MISS_FORCE,
    PB_MISS_SMALL,
    PB_MISS_ALLOCATION,
    PB_MISS_EPOCH,
    PB_MISS_SOURCE,
    PB_MISS_REUSED,
    PB_MISS_COMPLETED,
    PB_COMPARE_BYTES,
    PB_UPDATE_BYTES,
    PB_CHANGED_LEVELS,
    PB_PARTIAL_UNKNOWN,
    PB_UPDATE_FAILED,
    PB_SHADOW_CHECKS,
    PB_SHADOW_BYTES,
    PB_SHADOW_MISMATCH,
    PB_SHADOW_SKIPPED,
    PB_TRACE_LOST,
    PB_UNKNOWN_CLOCK,
    PB_BUSY_NS,
    PB_IDLE_NS,
    PB_STALL_NS,
    PB_SOFTWARE_NS,
    PB_WAKE_LATE_NS,
    PB_INDIRECT_PACKETS,
    PB_INDIRECT_DRAWS,
    PB_COUNTERS
};
typedef struct {
    uint64_t count[PB_COUNTERS];
    uint32_t revision;
    int shadow;
} PcReplay;
PcReplay *pgraph_replay_counters(void);
uint64_t nv2a_vsh_constant_changes(void);

/* Stack-only proof of one negative alias query. Never stored in a texture
 * or reused by a later binding. */
typedef struct {
    uint64_t serial, routing;
    uint32_t stage, address, width, height, format;
} PcAliasProbe;
void pgraph_track_allocations(uint64_t (*sample)(void));
int pgraph_probe_texture(uint32_t address, uint32_t width, uint32_t height,
                         uint32_t format, uint32_t pitch, PcAliasProbe *probe);
int pgraph_bind_probed_texture(uint32_t address, const void *data, uint32_t width,
                               uint32_t height, uint32_t format, uint32_t levels,
                               uint64_t epoch, const PcAliasProbe *probe);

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
/* First command publication while the owner was parked, or zero on timeout. */
int pc_commands_wait_timed(uint32_t ticket, uint64_t *published_ns);
#endif
