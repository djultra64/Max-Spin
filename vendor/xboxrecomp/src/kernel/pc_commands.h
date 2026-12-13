/* PC command handoff. One render owner, multiple producers. djultra64. */
#ifndef PC_COMMANDS_H
#define PC_COMMANDS_H
#include <stdint.h>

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
