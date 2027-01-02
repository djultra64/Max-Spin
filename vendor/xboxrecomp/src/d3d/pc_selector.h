/* Exhibition UI snapshots. Own work by djultra64. */
#ifndef PC_SELECTOR_H
#define PC_SELECTOR_H
#include <stdint.h>
enum { PC_WOMEN=32, PC_CUSTOM=48, PC_CAREER=49, PC_RANDOM=50 };
typedef struct {
    unsigned mask, count, roster[35], id[4], human[4], locked[4], category;
    unsigned sides, women, focus[2];
} PcSelector;
int pc_selector_ready(void);
void pc_selector_publish(const PcSelector *view);
void pc_selector_faceoff(void);
#endif
