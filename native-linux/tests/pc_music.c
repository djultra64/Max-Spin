/* Only the caller's register/stack contract and in-memory stand-ins. The
 * private comparison adds the one translated streaming routine. djultra64. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if(!(c)){fprintf(stderr,"line %u: %s\n",__LINE__,#c);exit(1);} }while(0)
_Thread_local uint32_t g_eax,g_ecx,g_edx,g_esp,g_ebx,g_esi,g_edi,g_ebp,g_seh_ebp;
ptrdiff_t g_xbox_mem_offset;
enum { BYTES=0x800000, STACK=0x700000, ROOT=0x11000, FILE_NAME=0x12000, OBJECT=0x13000, SLOT=0x14000 };
static uint8_t ram[BYTES];
static unsigned copies,opens,streams;
static size_t mapped=BYTES;
static int missing;
static const char *names[]={
    "Music Menu.xwb","Music WorldMap.xwb","MusicOnLine-Win.xwb",
    "Music Salon.xwb","MusicPlyrCreate.xwb"
};
static const char dir[]="d:\\Media\\Sounds\\Data\\";
static char installed[64],cached[64],opened[512];
static uint32_t arg(unsigned i) { uint32_t v; memcpy(&v,ram+g_esp+4*i,4); return v; }
static void put(uint32_t at,uint32_t v) { CHECK(at<=BYTES-4); memcpy(ram+at,&v,4); }
static uint32_t crc(const char *p)
{
    uint32_t c=~0u;
    while(*p) {
        c^=(uint8_t)*p++;
        for(unsigned i=0;i<8;++i)c=c&1?(c>>1)^0xedb88320u:c>>1;
    }
    return ~c;
}
static void name_paths(const char *name)
{
    snprintf(installed,sizeof installed,"%s%s",dir,name);
    snprintf(cached,sizeof cached,"Z:\\%u.xwb",(unsigned)crc(name));
}
size_t xbox_GetMappedSize(void) { return mapped; }
void test_copy(void)
{
    ++copies;
    g_eax=1;
    g_esp+=4;
}
#ifdef BASELINE
#define pc_music_init(x) ((void)(x))
#define handle_request test_copy
#else
#include "pc_music.h"
void handle_request(void);
#endif

#ifndef PRIVATE_CALLER
static void reset(void)
{
    g_xbox_mem_offset=(ptrdiff_t)(uintptr_t)ram;
    g_esp=STACK;
    mapped=BYTES;
    copies=0;g_eax=0x12345600;g_ecx=911;g_edx=415;
    memset(ram+STACK,0x5e,0x300);
    put(STACK,TOPSPIN_MUSIC_RETURN);
    put(STACK+4,STACK+0x48);
    put(STACK+8,STACK+0x88);
    put(STACK+12,1);
    strcpy((char*)ram+STACK+0x48,installed);
    strcpy((char*)ram+STACK+0x88,cached);
}
static void fallback(void)
{
    uint8_t before[0x300];
    memcpy(before,ram+STACK,sizeof before);
    handle_request();
    CHECK(copies==1 && !memcmp(before,ram+STACK,sizeof before));
}
int main(void)
{
    const char *option=getenv("TOPSPIN_NATIVE_MUSIC");
    if(option && !strcmp(option,"0")) {
        name_paths(names[0]);
        pc_music_init(1);
        reset();fallback();
        puts("PASS disabled routing preserves the cache request");
        return 0;
    }
    for(unsigned i=0;i<5;i++) {
        name_paths(names[i]);
        pc_music_init(0);
        reset();fallback();
        pc_music_init(1);
        reset();
        mapped=STACK+0x288;
        handle_request();
        CHECK(copies==0 && g_eax==0x12345601 && g_ecx==911 && g_edx==415 && g_esp==STACK+4);
        CHECK(!strcmp((char*)ram+STACK+0x48,installed));
        CHECK(!strcmp((char*)ram+STACK+0x88,installed));
        CHECK(ram[STACK+0x88+strlen(installed)+1]==0x5e);
        reset();ram[STACK+0x48]='D';handle_request();
        CHECK(copies==0 && ram[STACK+0x88]=='D' && !strcmp((char*)ram+STACK+0x89,installed+1));
        reset(); put(STACK,TOPSPIN_MUSIC_RETURN-1); fallback();
        reset(); put(STACK+4,STACK+0x4c); fallback();
        reset(); put(STACK+8,STACK+0x84); fallback();
        reset(); put(STACK+12,0);fallback();
        reset(); mapped=STACK+0x287;fallback();
        reset(); memset(ram+STACK+0x48,'n',64);fallback();
        reset(); memset(ram+STACK+0x88,'n',512);fallback();
        reset(); ram[STACK+0x48]='Z';fallback();
        reset(); ram[STACK+0x89]='.';fallback();
        reset(); ram[STACK+0x8b]^=1;fallback();
        reset(); g_xbox_mem_offset=0;fallback();
        reset(); g_esp=0xffffff80u;fallback();
        reset(); g_esp=0x7ff;fallback();
        reset(); g_esp=STACK+1;fallback();
    }
    name_paths("Other.xwb"); reset(); fallback();
    name_paths("..\\Other.xwb"); reset(); fallback();
    puts("PASS five installed music banks, exact frame bounds, other calls unchanged");
    return 0;
}
#else
#include "music_roles.h"
void fixture_load(void);
void *fixture_address(uint32_t address)
{
    CHECK(address>=0x10000 && address<=BYTES-4);
    return ram+address;
}
void stream_call(uint32_t address)
{
    switch(address) {
    case ROLE_NAME:
        memcpy(fixture_address(arg(1)),fixture_address(arg(2)),arg(3));break;
    case ROLE_PROBE:
        CHECK(!strcmp(fixture_address(arg(1)),(char *)ram+FILE_NAME));
        g_eax=missing?0:12;break;
    case ROLE_CLOSE: CHECK(arg(1)==12);break;
    case ROLE_CRC: g_eax=crc(fixture_address(arg(1)));break;
    case ROLE_BASE: g_eax=ROOT;break;
    case ROLE_FORMAT:
        if(arg(2)==0x200)
            snprintf(fixture_address(arg(1)),arg(2),"Z:\\%u.%s",(unsigned)arg(4),(char*)fixture_address(arg(5)));
        else {
            CHECK(arg(2)==64);
            snprintf(fixture_address(arg(1)),arg(2),"%s%s",(char*)fixture_address(arg(4)),(char*)fixture_address(arg(5)));
        }
        break;
    case ROLE_COPY:
        CHECK(!strcmp(fixture_address(arg(1)),installed));
        CHECK(!strcmp(fixture_address(arg(2)),cached));
        handle_request();
        return;
    case ROLE_OPEN:
        CHECK(arg(2)==0x80000000u && arg(3)==1 && !arg(4) && arg(5)==3 && arg(6)==0x60000000 && !arg(7));
        snprintf(opened,sizeof opened,"%s",(char*)fixture_address(arg(1)));
        ++opens;
        g_eax=0x1117;
        g_esp+=7*4;
        break;
    case ROLE_STREAM: {
        uint32_t *desc=fixture_address(arg(2));
        CHECK(arg(1)==0x5453 && arg(3)==SLOT && desc[0]==0x1117 && !desc[1]);
        CHECK(desc[2]==185 && desc[3]==20);
        ++streams;
        g_eax=0;
        g_esp+=3*4;
        break;
    }
    default: fprintf(stderr,"unexpected call %08x\n",address); abort();
    }
    g_esp+=4;
}
int main(void)
{
    g_xbox_mem_offset=(ptrdiff_t)(uintptr_t)ram;
    for(unsigned i=0;i<5;++i)for(int mode=0;mode<3;++mode) {
        memset(ram,0,sizeof ram);
        copies=opens=streams=0;
        missing=mode==2;
        pc_music_init(mode!=0);
        g_esp=STACK;g_ecx=OBJECT;g_esi=17;g_ebx=21;g_edi=43;
        put(STACK,0xaabbeeff);put(STACK+4,FILE_NAME);put(STACK+8,2);
        put(OBJECT+4,SLOT);put(OBJECT+8,1);
        put(ENGINE_VA,0x15000);put(0x15000+0x28,0x5453);
        strcpy((char*)ram+FILE_NAME,names[i]);strcpy((char*)ram+ROOT,dir);
        name_paths(names[i]);
        fixture_load();
        CHECK(g_esp==STACK+12 && g_esi==17 && g_ebx==21 && g_edi==43);
        if(missing) {
            CHECK(!opens && !copies && !streams && g_eax==0x80004005u);
        } else {
            CHECK(opens==1 && streams==1 && copies==(mode==0));
            CHECK(!strcmp(opened,mode?installed:cached));
        }
    }
    puts("PASS lifted caller: five direct reads, five cache controls, five missing banks");
    return 0;
}
#endif
