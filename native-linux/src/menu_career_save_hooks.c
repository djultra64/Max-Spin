/* Original bodies remain authoritative. Own diagnostics: djultra64. */
#include "career_trace.h"
extern void sub_000F7280_gen(void);
extern void sub_000F5240_gen(void);
extern void sub_000F6400_gen(void);
void sub_000F7280(void)
{
 unsigned token=topspin_career_trace_begin(TOPSPIN_CAREER_MENU,TOPSPIN_CAREER_VALIDATE);
 sub_000F7280_gen();topspin_career_trace_end(token);
}
void sub_000F5240(void)
{
 unsigned token=topspin_career_trace_begin(TOPSPIN_CAREER_MENU,TOPSPIN_CAREER_PACK_LOAD);
 sub_000F5240_gen();topspin_career_trace_end(token);
}
void sub_000F6400(void)
{
 unsigned token=topspin_career_trace_begin(TOPSPIN_CAREER_MENU,TOPSPIN_CAREER_SAVE_WRITE);
 sub_000F6400_gen();topspin_career_trace_end(token);
}

/* Original Continue Career, warning and dismissal boundaries. */
extern void sub_0005A470_gen(void);
void sub_0005A470(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_LIST_SHOW);
    sub_0005A470_gen();
    topspin_career_trace_end(token);
}

extern void sub_0005A650_gen(void);
void sub_0005A650(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_LIST_HIDE);
    sub_0005A650_gen();
    topspin_career_trace_end(token);
}

extern void sub_0005A6F0_gen(void);
void sub_0005A6F0(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_SELECT);
    sub_0005A6F0_gen();
    topspin_career_trace_end(token);
}

extern void sub_000B7670_gen(void);
void sub_000B7670(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_CORRUPT_SHOW);
    sub_000B7670_gen();
    topspin_career_trace_end(token);
}

extern void sub_000B8FC0_gen(void);
void sub_000B8FC0(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_EMPTY_SHOW);
    sub_000B8FC0_gen();
    topspin_career_trace_end(token);
}

extern void sub_000AAEC0_gen(void);
void sub_000AAEC0(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_YES_NO_RESULT);
    sub_000AAEC0_gen();
    topspin_career_trace_end(token);
}

extern void sub_000AC150_gen(void);
void sub_000AC150(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_INFO_OK);
    sub_000AC150_gen();
    topspin_career_trace_end(token);
}

extern void sub_000AC300_gen(void);
void sub_000AC300(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_INFO_BACK);
    sub_000AC300_gen();
    topspin_career_trace_end(token);
}

extern void sub_000B2830_gen(void);
void sub_000B2830(void)
{
    unsigned token = topspin_career_trace_begin(TOPSPIN_CAREER_MENU, TOPSPIN_CAREER_SPACE_CHECK);
    sub_000B2830_gen();
    topspin_career_trace_end(token);
}
