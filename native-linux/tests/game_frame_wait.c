/* Which wait each title image gives the SDK's VBlank thread. No SDK, game or
 * window. Own work: djultra64. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
/* Same overwrite rule as the Windows title build's setenv. */
static int setenv(const char *name,const char *value,int overwrite){
    if(!overwrite&&getenv(name))return 0;
    return _putenv_s(name,value);
}
static int unsetenv(const char *name){return _putenv_s(name,"");}
#endif
#include "game_frame_wait.h"

#define SWITCH "RECOMP_TIMER_DEADLINE_WAIT"
static const char *const images[]={"default.xbe","TopSpin(Menu).xbe","TopSpin(Game).xbe",
    "TopSpin(Career).xbe","TopSpin(Training).xbe","TopSpin(PlayerCreator).xbe",
    "TopSpin(Shop).xbe","TopSpin(Online).xbe","TopSpin(Stop).xbe"};
static int failures;
static const char *chosen(void){const char *value=getenv(SWITCH);return value?value:"(unset)";}
static void expect(const char *name,const char *what,const char *want){
    unsigned ok=!strcmp(chosen(),want);
    if(!ok){fprintf(stderr,"FAIL %s: %s, " SWITCH "=%s, wanted %s\n",name,what,chosen(),want);failures++;}
}

int main(void){
    for(unsigned i=0;i<sizeof images/sizeof *images;i++){
        unsetenv(SWITCH);
        if(topspin_configure_game_frame_wait(images[i])!=1)failures++;
        expect(images[i],"default run uses the monotonic deadline wait","1");
    }
    /* An explicit choice wins, including the way back to the previous wait. */
    static const char *const explicit_values[]={"0","1"};
    for(unsigned i=0;i<2;i++){
        setenv(SWITCH,explicit_values[i],1);
        if(topspin_configure_game_frame_wait("TopSpin(Career).xbe")!=1)failures++;
        expect("TopSpin(Career).xbe","explicit choice is preserved",explicit_values[i]);
    }
    unsetenv(SWITCH);
    if(topspin_configure_game_frame_wait(NULL)!=1)failures++;
    expect("(no image)","nothing is selected","(unset)");
    if(failures){fprintf(stderr,"game_frame_wait: %d failure(s)\n",failures);return 1;}
    puts("PASS monotonic VBlank deadline wait for all nine images; explicit " SWITCH " preserved");
    return 0;
}
