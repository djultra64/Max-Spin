/* What happened between a voice stop and the title hearing that it is idle.
 * RECOMP_APU_WAIT_TRACE=1; off, each call here is one test. Own work: djultra64. */
#ifndef APU_WAIT_TRACE_H
#define APU_WAIT_TRACE_H

#include <stdint.h>

enum {
    APU_WAIT_ON,            /* handle */
    APU_WAIT_OFF,           /* handle, voice state, voice format */
    APU_WAIT_IDLE,          /* handle, report it replaced or 0xFFFFFFFF, trap enabled */
    APU_WAIT_LINE,          /* up or down, ISTS, FECTL */
    APU_WAIT_FRONT,         /* FECTL written by the title */
    APU_WAIT_ISR_BEGIN,     /* 1: taken by the thread that was running */
    APU_WAIT_ISR_END        /* the same, what the routine returned */
};
#define APU_WAIT_STACK 24

int  apu_wait_trace_on(void);
void apu_wait_event(int kind, uint32_t a, uint32_t b, uint32_t c);
/* A guest thread read the system time. True once, when it has polled for long
 * enough to be reported with apu_wait_report. */
int  apu_wait_poll(uint32_t caller, int level, int worker);
void apu_wait_report(const uint32_t *stack, int count);

#endif
