/* Exhibition UI snapshots. Own work by djultra64. */
#ifndef PC_SELECTOR_H
#define PC_SELECTOR_H
#include <stdint.h>
enum { PC_CUSTOM=32, PC_CAREER=33, PC_RANDOM=34 };
typedef struct {
    unsigned mask, count, roster[35], id[2], human[2], locked[2], category;
} PcSelector;
int pc_selector_ready(void);
void pc_selector_publish(const PcSelector *view);
#endif
