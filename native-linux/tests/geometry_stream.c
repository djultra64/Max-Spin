/* Command boundaries and packed indices, isolated from the renderer.
 * Exercise the production reader and its survey counters. Own work: djultra64. */
#define XBOX_CONTIG_BASE 0x1000u
#include "kernel/nv2a_pb_scan.c"
#include <assert.h>

#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
static uint32_t memory[16384];
static uint32_t actual[32768], expected[32768], used, wanted;
static unsigned bulk, individual, pumps, observed, refuse, visits;
static uint32_t methods[]={0x1800,0x1808,0x1810,0x1818};
static uint32_t seed=450983;
static uint32_t random32(void)
{
    seed=1664525u*seed+1013904223u;
    return seed;
}
ptrdiff_t xbox_GetMemoryOffset(void) { return (ptrdiff_t)memory; }
void xbox_Nv2aReleasePump(int at_put) { assert(!at_put); ++pumps; }
VpliBridge *vpli_enabled_bridge;
static int modelling;
static void title_step(void);
uint32_t vpli_read_header_impl(uint32_t at,VpliRawRead read_word)
{
    if (modelling) title_step();
    uint32_t word=read_word(at);
    if (modelling) title_step();
    return word;
}
uint32_t vpli_read_argument_impl(uint32_t at,VpliRawRead read_word)
{ ++observed; return read_word(at); }
void nv2a_pb_exec_report(void) { abort(); }
void nv2a_pb_texture_boundary(void) { /* isolated decoder, no textures */ }
void nv2a_pb_between_poll(void) { /* and no images */ }

static void append_one(uint32_t *buffer,uint32_t *n,uint32_t method,uint32_t word)
{
    if (method==0x1800) {
        buffer[(*n)++]=word&65535;
        buffer[(*n)++]=word>>16;
    } else if (method==0x1810) {
        for (uint32_t i=0; i<=word>>24; ++i)
            buffer[(*n)++]=(word&0xffffffu)+i;
    } else buffer[(*n)++]=word;
}

/* The title's GET, sampled where a fence release would take effect. */
static volatile uint32_t shown;
static uint32_t in_ring;
static unsigned samples;
static void check_position(void)
{
    uint32_t at=s_sub_active?in_ring:g_pb_live_va;
    assert(shown<=at && at-shown<PB_GET_STEP);
    ++samples;
}

/* Direct3D's wait for one fence, as the title does it: arm the spare slots
 * behind the fence when GET is 0x2400 bytes or more before it, look again, and
 * sleep when GET is still 0x2000 or more before it. Only a method 5 that the
 * walk reads after the arming ends that sleep. */
enum { RING=0x3000, RING_END=0xc000, SUB=0xd000 };
static struct {
    uint32_t pos,first,cursor,lap;      /* this fence, the oldest one held back, the write cursor */
    unsigned step,arm,look;
    int armed,asleep,event;
} title;
static uint32_t distance(void)
{
    uint32_t get=shown,pos=title.pos;
    if (get<RING || get>=RING_END) get=title.first;
    if (get<=title.cursor) get+=title.lap;
    if (pos<=title.cursor) pos+=title.lap;
    return pos>get?pos-get:0;
}
static void slots(uint32_t at,uint32_t a,uint32_t b,uint32_t c,uint32_t d)
{
    uint32_t *slot=memory+(at+0x10)/4;
    slot[0]=a; slot[1]=b; slot[2]=c; slot[3]=d;
}
static void title_step(void)
{
    const unsigned now=title.step++;
    if (now==title.arm && distance()>=0x2400) {
        title.armed=1; title.event=0;
        slots(title.pos,0x40110,0,0x40100,5);
    }
    if (now==title.look && title.armed) {
        if (distance()>=0x2000) title.asleep=1;
        else slots(title.pos,0x40100,0,0x40100,0);
    }
}

void nv2a_pb_exec_method(uint32_t subch,uint32_t method,uint32_t word)
{
    ++individual;
    if (modelling) {
        if (method==0x100 && word==5) title.event=1;
    } else if (s_get_reg) check_position();
    if (method==0x100 && word) nv2a_pb_stall();
    append_one(actual,&used,method,word);
    (void)subch;
}
static int emit(PcGeometryKind kind,const uint32_t *words,uint32_t count)
{
    ++visits;
    if (refuse) return 0;
    assert(pc_geometry_append(kind,words,count,actual,COUNT(actual),&used));
    bulk+=count;
    return 1;
}

static uint32_t header(uint32_t method,uint32_t count)
{ return 0x40000000u | count<<18 | method; }
static void run(uint32_t at,uint32_t end,int stall,uint32_t stop)
{
    int halted=-1;
    uint32_t position=nv2a_pb_run(at,end,&halted);
    assert(position==stop && halted==stall);
}
static void bounds(void)
{
    uint32_t dst[8]={77,8,6,5,33,9,4,44}, before[8];
    memcpy(before,dst,sizeof dst);
    uint32_t n=2;
    uint32_t values[8]={0x02000003,0x03000008,3,4,5,6,7,8};
    assert(!pc_geometry_append(PC_GEOMETRY_RANGES,values,2,dst,8,&n));
    assert(!pc_geometry_append(PC_GEOMETRY_PAIRS,values,4,dst,8,&n));
    assert(!pc_geometry_append(PC_GEOMETRY_INDICES,values,7,dst,8,&n));
    assert(!pc_geometry_append(PC_GEOMETRY_VERTICES,values,7,dst,8,&n));
    assert(!pc_geometry_append((PcGeometryKind)99,values,1,dst,8,&n));
    assert(!pc_geometry_append(PC_GEOMETRY_PAIRS,values,UINT32_MAX,dst,8,&n));
    assert(n==2 && !memcmp(dst,before,sizeof dst));
    assert(pc_geometry_append(PC_GEOMETRY_PAIRS,values,3,dst,8,&n));
    assert(n==8 && dst[0]==77 && dst[1]==8 && dst[6]==3 && dst[7]==0);
}
static void partitions(void)
{
    VpliBridge observer={0};
    uint32_t totals[4]={0};
    uint32_t *p=memory+0x1000/4;
    for(unsigned n=0;n<8192;++n) {
        unsigned kind=n%4;
        unsigned count=1u+(random32()%((kind==2)?96:2047));
        uint32_t method=methods[kind];
        uint32_t channel=(n%9==0)?1:0;
        refuse=n%11==0;
        vpli_enabled_bridge=n%13==0?&observer:NULL;
        int native=!channel && !refuse && !vpli_enabled_bridge;
        p[0]=header(method,count)|(channel<<13);
        used=wanted=bulk=individual=observed=visits=0;
        for(unsigned j=0;j<count;++j) {
            p[j+1]=random32();
            append_one(expected,&wanted,method,p[j+1]);
        }
        unsigned initial=s_tot_words;
        uint32_t end=0x1004+count*4;
        unsigned first=random32()%(count+1);
        uint32_t a=0x1004+first*4,b=a+4*(random32()%(count-first+1));
        run(0x1000,a,0,a);
        assert(bulk+individual==first);
        run(a,b,0,b);
        assert(bulk+individual==(b-0x1004)/4);
        run(b,end,0,end);
        assert(!s_pend.count && s_tot_words-initial==count+1);
        assert(used==wanted && !memcmp(actual,expected,used*4u));
        assert(individual==(native?0:count) && bulk==(native?count:0));
        assert(observed==(vpli_enabled_bridge?count:0));
        if(channel || vpli_enabled_bridge) assert(!visits);
        if(!channel) totals[kind]+=count;
    }
    for(unsigned k=0;k<4;++k) {
        int found=0;
        for(int i=0;i<s_seen_count;++i) {
            if(s_seen[i].subch || s_seen[i].method!=methods[k]) continue;
            assert(s_seen[i].count==totals[k]); ++found;
        }
        assert(found==(getenv("RECOMP_PB_SCAN")!=NULL));
    }
    if (!getenv("RECOMP_PB_SCAN")) assert(!s_seen_count);
    assert(g_pb_words==8192 && pumps==32);
    vpli_enabled_bridge=NULL;
    refuse=0;
}

static void control_flow(void)
{
    /* New style wrap, CALL, RETURN, then a stalling method followed by a
     * second draw. An incrementing packet must retain per-method dispatch. */
    uint32_t *high=memory+0x1c00/4,*low=memory+0x1000/4,*sub=memory+0x1400/4;
    high[0]=header(0x1800,2); high[1]=0x00010000; high[2]=0x00030002;
    high[3]=0x1001;
    low[0]=0x1402;
    sub[0]=header(0x1808,2); sub[1]=4; sub[2]=5; sub[3]=0x20000;
    low[1]=header(0x100,1); low[2]=6;
    low[3]=header(0x1810,1); low[4]=0x02000007;
    low[5]=(2u<<18)|0x1818; low[6]=10;low[7]=11;
    used=bulk=individual=0;
    run(0x1c00,0x1020,1,0x100c);
    assert(used==7 && bulk==4 && individual==1 && !s_sub_active);
    run(0x100c,0x1020,0,0x1020);
    assert(used==12 && bulk==5 && individual==3);
    for(unsigned i=0;i<used;++i) assert(actual[i]==i);

    /* A jump to a different cursor cancels a suspended packet. */
    low[0]=header(0x1818,7); low[1]=12;
    run(0x1000,0x1008,0,0x1008);
    assert(s_pend.count==6 && actual[12]==12);
    high[0]=header(0x1808,1);high[1]=13;
    run(0x1c00,0x1c08,0,0x1c08);
    assert(!s_pend.count && used==14 && actual[13]==13);
}
/* One run longer than the distance at which Direct3D sleeps, with a call and
 * a jump back. GET must follow the walk through all of it, never pass it, and
 * stay in the ring while a subroutine runs. */
static void read_position(void)
{
    const uint32_t start=0x2000,call=0x5000,sub=0x9000,wrap=0x7000,stop=0x1800;
    uint32_t at;
    for(at=start;at<wrap;at+=8) {
        memory[at/4]=header(0x120,1);
        memory[at/4+1]=0;
    }
    memory[call/4]=sub|2u;
    memory[call/4+1]=0;                 /* an empty packet after the return */
    for(at=sub;at<sub+0x2800;at+=8) {
        memory[at/4]=header(0x120,1);
        memory[at/4+1]=0;
    }
    memory[at/4]=0x20000;
    memory[wrap/4]=0x1001;
    for(at=0x1000;at<stop;at+=8) {
        memory[at/4]=header(0x120,1);
        memory[at/4+1]=0;
    }
    shown=start;in_ring=call;used=samples=0;
    nv2a_pb_publish_get(&shown);
    run(start,stop,0,stop);
    assert(samples==(wrap-start)/8-1+0x2800/8+(stop-0x1000)/8);
    assert(shown<stop && stop-shown<=PB_GET_STEP+8);
    nv2a_pb_publish_get(NULL);
    shown=77;
    run(start,start+0x1000,0,start+0x1000);
    assert(shown==77);
}

static void fill(uint32_t at,uint32_t end,uint32_t bytes)
{
    while (at<end) {
        uint32_t n=end-at<bytes?end-at:bytes;
        memset(memory+at/4,0,n);
        memory[at/4]=header(0x120,n/4-1);
        at+=n;
    }
}
static void fence(uint32_t at,uint32_t reference)
{
    memory[at/4]=(1u<<18)|(5u<<13)|0x310; memory[at/4+1]=reference;
    memory[at/4+2]=(1u<<18)|0x1d70;       memory[at/4+3]=reference;
    slots(at,0x41d90,0,0x41d90,0);
}
/* LIVE is the code under test. The others are earlier behaviour: the walk's
 * own address after a run, and nothing but that. */
enum { LIVE, RAW_END, END_ONLY };
/* One walk with the title arming and looking at two given points. Those are
 * before and after every header read and every publication. Returns 0 for no
 * sleep, 1 for a sleep the event ended, 2 for one without end. */
static int wait_once(int mode,uint32_t start,const uint32_t *put,unsigned puts_count,
                     unsigned arm,unsigned look)
{
    uint32_t at=start;
    slots(title.pos,0x41d90,0,0x41d90,0);
    title.step=0; title.arm=arm; title.look=look;
    title.armed=title.asleep=title.event=0;
    shown=start; used=0;
    nv2a_pb_publish_get(mode==END_ONLY?NULL:&shown);
    for (unsigned i=0;i<puts_count;++i) do {
        int halted;
        at=nv2a_pb_run(at,put[i],&halted);
        assert(halted || at==put[i]);
        for (int pass=0;pass<2;++pass) {        /* the second finds the method busy */
            title_step();
            if (mode==LIVE) {
                nv2a_pb_publish_end(at);
                assert(shown==(s_sub_active?s_sub_return:at));
            } else shown=at;
        }
        title_step();
    } while (at!=put[i]);
    assert(!s_sub_active && !s_pend.count);
    nv2a_pb_publish_get(NULL);
    return title.asleep?title.event?1:2:0;
}
/* Every order of the title's two looks against the walk. The low-bits check
 * between them is left out, which only allows more orders. */
static void wait_orders(int mode,uint32_t start,const uint32_t *put,unsigned puts_count,
                        unsigned result[3])
{
    result[0]=result[1]=result[2]=0;
    assert(!wait_once(mode,start,put,puts_count,UINT32_MAX,UINT32_MAX));
    const unsigned steps=title.step;
    for (unsigned arm=0;arm<steps;++arm)
        for (unsigned look=arm;look<steps;++look)
            ++result[wait_once(mode,start,put,puts_count,arm,look)];
}
static void fence_wait(void)
{
    VpliBridge observer={0};
    unsigned result[3];
    vpli_enabled_bridge=&observer;
    modelling=1;

    /* The largest packet there is, right before the fence. */
    title.first=0x5000; title.pos=0x8020; title.lap=0x9000;
    fill(RING,0x5000,0x400); fence(0x5000,0x103);
    fill(0x5020,0x6020,0x400); fill(0x6020,0x8020,0x2000); fence(0x8020,0x105);
    fill(0x8040,0x9040,0x400);
    const uint32_t whole[]={0x9040}, split[]={0x7000,0x8038,0x9040};
    title.cursor=0x9040;
    wait_orders(END_ONLY,RING,whole,1,result);
    assert(result[2]);                          /* the freeze */
    wait_orders(LIVE,RING,whole,1,result);
    assert(result[0] && result[1] && !result[2]);
    wait_orders(LIVE,RING,split,3,result);
    assert(result[0] && result[1] && !result[2]);

    /* After it a subroutine outside the ring that stops twice. */
    fill(0x8040,0x8440,0x400);
    memory[0x8440/4]=SUB|2u;
    fill(0x8444,0x9044,0x400);
    memory[SUB/4]=memory[SUB/4+4]=(1u<<18)|0x100;
    memory[SUB/4+1]=memory[SUB/4+5]=7;
    fill(SUB+8,SUB+16,8);
    memory[SUB/4+6]=0x20000;
    const uint32_t call[]={0x9044};
    title.cursor=0x9044;
    wait_orders(RAW_END,RING,call,1,result);
    assert(result[2]);
    wait_orders(LIVE,RING,call,1,result);
    assert(result[0] && result[1] && !result[2]);

    /* The fence on the other side of the wrap. */
    title.first=0x9000; title.pos=0x5000; title.lap=0x8000;
    fill(0x8000,0x9000,0x400); fence(0x9000,0x103); fill(0x9020,0xb000,0x400);
    memory[0xb000/4]=RING|1u;
    fill(RING,0x5000,0x400); fence(0x5000,0x105); fill(0x5020,0x6000,0x400);
    const uint32_t wrapped[]={0x6000};
    title.cursor=0x6000;
    wait_orders(END_ONLY,0x8000,wrapped,1,result);
    assert(result[2]);
    wait_orders(LIVE,0x8000,wrapped,1,result);
    assert(result[0] && result[1] && !result[2]);

    modelling=0;
    vpli_enabled_bridge=NULL;
}
int main(void)
{
    assert(!pc_geometry_install(NULL));
    assert(pc_geometry_install(emit));
    assert(!pc_geometry_install(emit));
    bounds();
    partitions();
    control_flow();
    read_position();
    fence_wait();
    puts("PASS 8192 split packets, wrap, call, return, stall, read position, fence wait, cursor reset, accounting and bounds");
    return 0;
}
