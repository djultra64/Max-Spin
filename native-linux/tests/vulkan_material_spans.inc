/* Material spans through the production reader. Every publication must leave
 * the executor exactly as individual dispatch of the same words would, and the
 * physical GPU must draw with the published values. All command memory is
 * synthetic. Own work: djultra64. */
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif
#include "material_fixture.h"

extern int fixture_materials_begin(int mode);
extern void fixture_material_counting(int on);
extern unsigned fixture_material_individual(void);
extern void fixture_material_observed(unsigned *headers,unsigned *words);
extern unsigned fixture_stream_words(void);
extern int fixture_stream_pending(void);
extern uint32_t fixture_inventory(uint32_t subch,uint32_t method);

/* The material registers, written here independently of the reader. */
static const struct {uint32_t method,words;} material_ranges[]={
    {0x0260,8},{0x0288,2},{0x0a60,32},{0x1e20,2},{0x1e40,9},{0x1e70,1}
};
#define MATERIAL_RANGES (sizeof material_ranges/sizeof *material_ranges)

typedef struct {uint32_t subch,method,count; int noninc; uint32_t data[40];} MaterialPacket;

static int material_mode;
static struct {
    unsigned packets,headers,words,individual,seen;
    uint32_t inventory[2][0x800];
} material_total;
static uint32_t material_seed=0x3c6ef372u;
static uint32_t material_random(void)
{
    material_seed=material_seed*1664525u+1013904223u;
    return material_seed;
}

/* Words from `method` to the end of its range, 0 outside every range. */
static uint32_t material_room(uint32_t method)
{
    for(unsigned i=0;i<MATERIAL_RANGES;++i) {
        const uint32_t end=material_ranges[i].method+4*material_ranges[i].words;
        if(method>=material_ranges[i].method && method<end) return (end-method)/4;
    }
    return 0;
}

static void material_packet(MaterialPacket *p,uint32_t subch,uint32_t method,uint32_t count,int noninc)
{
    *p=(MaterialPacket){subch,method,count,noninc,{0}};
    for(uint32_t i=0;i<count;++i) {
        const uint32_t m=noninc ? method : method+4*i;
        /* The shadow and dot mapping words also reach renderer callbacks. */
        p->data[i]=m==0x1e6c || m==0x1e74 || m==0x1e78 ? 0 : material_random();
    }
}

/* The reader may take a run in one call only when the whole remaining packet
 * stays inside one range on subchannel 0. */
static void material_expect(const MaterialPacket *p,uint32_t done,uint32_t part)
{
    const uint32_t method=p->noninc ? p->method : p->method+4*done;
    const int native=material_mode==1 && !p->subch && !p->noninc &&
                     p->count-done<=material_room(method);
    for(uint32_t i=0;i<part;++i) {
        const uint32_t m=p->noninc ? method : method+4*i;
        ++material_total.inventory[p->subch][m>>2];
        if(!native && !p->subch && material_room(m)) ++material_total.individual;
    }
    material_total.words+=part;
}

/* Write the packets at `base` and publish dwords [0,end) in the pieces given
 * by `cuts`, comparing the whole executor after every piece. */
static int material_publish(const char *label,uint32_t base,const MaterialPacket *packets,unsigned n,
                            const unsigned *cuts,unsigned ncuts,unsigned end)
{
    uint32_t stream[512];
    unsigned at[32],total=0;
    for(unsigned i=0;i<n;++i) {
        at[i]=total;
        stream[total++]=(packets[i].noninc ? 0x40000000u : 0) | (packets[i].count<<18) |
                        (packets[i].subch<<13) | packets[i].method;
        memcpy(stream+total,packets[i].data,packets[i].count*4u);
        total+=packets[i].count;
    }
    if(end>total) end=total;
    memcpy(backing+base,stream,total*4u);
    unsigned from=0;
    for(unsigned piece=0;from<end;++piece) {
        const unsigned to=piece<ncuts && cuts[piece]<end ? cuts[piece] : end;
        FixtureWrite writes[32];
        unsigned count=0;
        for(unsigned i=0;i<n;++i) {
            const unsigned first=at[i]+1,last=first+packets[i].count;
            if(at[i]>=from && at[i]<to) ++material_total.headers;
            const unsigned a=first>from ? first : from, b=last<to ? last : to;
            if(a>=b) continue;
            const uint32_t done=a-first;
            writes[count++]=(FixtureWrite){packets[i].subch,
                packets[i].noninc ? packets[i].method : packets[i].method+4*done,
                b-a,packets[i].noninc,packets[i].data+done};
            material_expect(&packets[i],done,b-a);
        }
        const unsigned individual=fixture_material_individual(),words=fixture_stream_words();
        fixture_material_begin();
        int stalled=0;
        const uint32_t reached=nv2a_pb_run(base+4*from,base+4*to,&stalled);
        material_total.seen+=fixture_material_individual()-individual;
        const char *difference=
            reached!=base+4*to || stalled ? "stream position" :
            fixture_stream_words()-words!=to-from ? "stream words" :
            fixture_material_check(writes,count);
        if(difference) {
            printf("FAIL %s method=%04x piece=%u dwords=%u..%u: %s\n",
                   label,packets[0].method,piece,from,to,difference);
            ++failures;
            return 0;
        }
        from=to;
    }
    material_total.packets+=n;
    return 1;
}

/* Every first word and length of each range, cut at varying points; then each
 * whole range cut everywhere and delivered one word at a time. */
static void material_sweep(void)
{
    MaterialPacket p;
    for(unsigned g=0;g<MATERIAL_RANGES;++g) {
        const uint32_t method=material_ranges[g].method,words=material_ranges[g].words;
        for(uint32_t first=0;first<words;++first)
            for(uint32_t count=1;count<=words-first;++count) {
                material_packet(&p,0,method+4*first,count,0);
                const unsigned cut=1+material_random()%(count+1);
                if(!material_publish("span",0x20000,&p,1,&cut,1,~0u)) return;
            }
        for(uint32_t cut=1;cut<=words+1;++cut) {
            material_packet(&p,0,method,words,0);
            if(!material_publish("cut",0x20000,&p,1,&cut,1,~0u)) return;
        }
        unsigned each[40];
        for(uint32_t i=0;i<=words;++i) each[i]=i+1;
        material_packet(&p,0,method,words,0);
        if(!material_publish("one word at a time",0x20000,&p,1,each,words+1,~0u)) return;
    }
}

/* Runs that leave a range, start in a gap, repeat one method or use another
 * subchannel keep individual dispatch, wherever PUT cuts them. */
static void material_declined(void)
{
    static const struct {uint32_t subch,method,count; int noninc;} cases[]={
        {0,0x027c,2,0},{0,0x0260,9,0},{0,0x0280,1,0},{0,0x0280,4,0},{0,0x0284,3,0},
        {0,0x028c,2,0},{0,0x0a5c,3,0},{0,0x0adc,2,0},{0,0x0ad0,6,0},{0,0x0ae0,4,0},
        {0,0x1e24,2,0},{0,0x1e28,3,0},{0,0x1e3c,3,0},{0,0x1e60,3,0},{0,0x1e64,2,0},
        {0,0x1e6c,2,0},{0,0x1e70,2,0},{0,0x1e74,1,0},
        {0,0x0a60,5,1},{0,0x1e40,3,1},{0,0x1e60,3,1},{0,0x0288,2,1},
        {1,0x0260,3,0},{1,0x0a60,4,0},{1,0x1e60,1,0},{1,0x1e70,1,0},
    };
    for(unsigned i=0;i<sizeof cases/sizeof *cases;++i)
        for(uint32_t cut=1;cut<=cases[i].count+1;++cut) {
            MaterialPacket p;
            material_packet(&p,cases[i].subch,cases[i].method,cases[i].count,cases[i].noninc);
            if(!material_publish("declined",0x20000,&p,1,&cut,1,~0u)) return;
        }
}

/* A packet left behind when the walk moves elsewhere applies only the words
 * that were published, and its old resume address starts a new packet. */
static void material_abandoned(void)
{
    MaterialPacket a,b,c;
    for(unsigned g=0;g<MATERIAL_RANGES;++g) {
        const uint32_t method=material_ranges[g].method,words=material_ranges[g].words;
        const unsigned published[]={0,words/2,words-1};
        for(unsigned i=0;i<3;++i) {
            const unsigned end=1+published[i];
            material_packet(&a,0,method,words,0);
            material_packet(&b,0,material_ranges[(g+1)%MATERIAL_RANGES].method,1,0);
            material_packet(&c,0,method,words,0);
            if(!material_publish("abandoned",0x20000,&a,1,NULL,0,end)) return;
            if(!fixture_stream_pending()) {
                puts("FAIL truncated material packet was not pending");++failures;return;
            }
            if(!material_publish("elsewhere",0x22000,&b,1,NULL,0,~0u)) return;
            if(fixture_stream_pending()) {
                puts("FAIL abandoned material packet still pending");++failures;return;
            }
            if(!material_publish("old resume address",0x20000+4*end,&c,1,NULL,0,~0u)) return;
        }
    }
}

/* Writes to the same slots through both routes in one stream, split at every
 * word: the last value in stream order must win. */
static void material_order(void)
{
    static const struct {uint32_t subch,method,count; int noninc;} stream[]={
        {0,0x0a60,4,0},{0,0x0a60,3,1},{0,0x0a64,2,0},{0,0x1e60,1,0},{0,0x09c0,2,0},
        {0,0x0280,4,0},{0,0x1e40,11,0},{0,0x1e60,1,1},{0,0x0ac0,8,0},{1,0x0a60,2,0},
        {0,0x1e70,1,0},{0,0x0260,8,0},{0,0x0288,2,0},{0,0x1e20,2,0},{0,0x0adc,1,0},
    };
    enum {N=sizeof stream/sizeof *stream};
    MaterialPacket p[N];
    unsigned total=0;
    for(unsigned i=0;i<N;++i) total+=1+stream[i].count;
    for(unsigned split=1;split<total;++split) {
        for(unsigned i=0;i<N;++i)
            material_packet(&p[i],stream[i].subch,stream[i].method,stream[i].count,stream[i].noninc);
        if(!material_publish("stream order",0x20000,p,N,&split,1,~0u)) return;
    }
}

static void material_reset(void)
{
    MaterialPacket p[MATERIAL_RANGES];
    for(unsigned i=0;i<MATERIAL_RANGES;++i)
        p[i]=(MaterialPacket){0,material_ranges[i].method,material_ranges[i].words,0,{0}};
    material_publish("reset",0x20000,p,MATERIAL_RANGES,NULL,0,~0u);
}

static void material_triangle(void)
{
    method(NV097_SET_BEGIN_END,5);
    for(unsigned v=0;v<3;++v)
        for(unsigned c=0;c<3;++c) real_value(NV097_SET_VERTEX3F+c*4,positions[v][c]);
    method(NV097_SET_BEGIN_END,0);
}

static void material_pixel(const char *name,uint32_t expected)
{
    if(!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff112233,1,0)) exit(2);
    const unsigned before=draw_count();
    material_triangle();
    PcVkFrame frame;
    PcVkPixels img;
    if(pc_vk_present(&frame)!=PC_VK_OFFSCREEN || !pc_vk_read_rgba(&frame,&img)) exit(2);
    const uint8_t *p=img.rgba+10*img.pitch+12*4;
    const uint32_t actual=((uint32_t)p[3]<<24)|(p[0]<<16)|(p[1]<<8)|p[2];
    const int ok=actual==expected && draw_count()==before+1;
    printf("%s material %s color=%08x expected=%08x\n",ok?"PASS":"FAIL",name,actual,expected);
    failures+=!ok;
}

/* Each probe reads a different group through the finished pixel. */
static void material_probes(void)
{
    vertex_program(3);
    /* One stage adds its two constants; the final combiner shows spare0. */
    material_reset();
    static const MaterialPacket one[]={
        {0,0x1e60,1,0,{1}},
        {0,0x0a60,1,0,{0x40402010u}},
        {0,0x0a80,1,0,{0x80103050u}},
        {0,0x0ac0,1,0,{0x01200220u}},
        {0,0x0260,1,0,{0x11201220u}},
        {0,0x1e40,1,0,{0x00000c00u}},
        {0,0x0aa0,1,0,{0x00000c00u}},
        {0,0x0288,2,0,{0x0000000cu,0x00001c00u}},
    };
    const unsigned cut=3;
    material_publish("one stage",0x20000,one,sizeof one/sizeof *one,&cut,1,~0u);
    material_pixel("stage constants",0xc0505060u);
    static const MaterialPacket factor={0,0x0a60,1,0,{0x40101010u}};
    material_publish("partial",0x20000,&factor,1,NULL,0,~0u);
    material_pixel("partial factor span",0xc0204060u);

    /* Two stages: one span covers all four stage fields, another the colour
     * outputs and the control word. */
    material_reset();
    MaterialPacket two[]={
        {0,0x0a60,32,0,{0}},
        {0,0x1e40,9,0,{0x000000d0u,0x00000c00u}},
        {0,0x0260,2,0,{0x12200000u,0x1d201220u}},
        {0,0x0288,2,0,{0x0000000cu,0x00001c00u}},
    };
    two[0].data[0]=0xff102030u; two[0].data[1]=0xff405060u;     /* factor0 */
    two[0].data[8]=0x20000000u; two[0].data[9]=0x30000000u;     /* factor1 */
    two[0].data[16]=0x000000d0u; two[0].data[17]=0x00000c00u;   /* alpha outputs */
    two[0].data[24]=0x01200000u; two[0].data[25]=0x0d200120u;   /* colour inputs */
    two[1].data[8]=0x00011002u;                 /* two stages, own constants */
    const unsigned middle=20;
    material_publish("two stages",0x20000,two,sizeof two/sizeof *two,&middle,1,~0u);
    material_pixel("two stage spans",0x50507090u);

    material_reset();
    static const MaterialPacket constants[]={
        {0,0x1e60,1,0,{1}},
        {0,0x1e20,2,0,{0x77123456u,0x00204060u}},
        {0,0x0288,2,0,{0x20020001u,0x00001100u}},
    };
    material_publish("final constants",0x20000,constants,3,&cut,1,~0u);
    material_pixel("final constants",0x773274b6u);

    /* Stage 0 samples its solid texture only once the program span says so. */
    material_reset();
    const uint32_t offset=0x14000,color=0xff1188bbu;
    for(unsigned i=0;i<256;++i) memcpy(backing+offset+i*4,&color,4);
    const uint32_t setup[9]={offset,0x00011200u,0x303u,1u<<30,64u<<16,
                             0x01010000u,0,0x00100010u,0};
    for(unsigned i=0;i<9;++i) method(0x1b00+4*i,setup[i]);
    static const MaterialPacket texture[]={
        {0,0x1e60,1,0,{1}},
        {0,0x1e70,1,0,{1}},
        {0,0x0288,2,0,{0x00000008u,0x00001800u}},
    };
    material_publish("texture program",0x20000,texture,3,&cut,1,~0u);
    material_pixel("texture program span",color);
}

/* The batch dump reads most combiner words from the executor state. Every
 * printed slot must hold the word that was published for that register. */
static void material_batch_log(void)
{
    material_reset();
    MaterialPacket p[]={
        {0,0x0260,8,0,{0x14300000u,0x1c300000u,0x14200000u,0x14100000u,
                       0x14000000u,0x04300000u,0x0c300000u,0x0d300000u}},
        {0,0x0288,2,0,{0x0000000cu,0x00001c00u}},
        {0,0x0a60,32,0,{0}},
        {0,0x1e20,2,0,{0x00112233u,0x00445566u}},
        {0,0x1e40,9,0,{0x000000c0u,0x000000d0u}},
        {0,0x1e70,1,0,{0}},
    };
    for(unsigned i=0;i<8;++i) {
        p[2].data[i]=0xff000100u+i;                       /* factor0 */
        p[2].data[8+i]=0xff000200u+i;                     /* factor1 */
        p[2].data[16+i]=i==0 ? 0x00000c00u : 0x00000d00u; /* alpha outputs */
        p[2].data[24+i]=i==0 ? 0x04200000u : i==1 ? 0x0c200000u : 0x20200000u;
    }
    p[4].data[8]=2;
    material_publish("batch words",0x20000,p,sizeof p/sizeof *p,NULL,0,~0u);
    method(0x1e78,0x11);
    static const unsigned expected[17]={2,0,0x11,0xff000100u,0xff000101u,
        0xff000200u,0xff000201u,0x04200000u,0x0c200000u,0xc0,0xd0,
        0x14300000u,0x1c300000u,0xc00,0xd00,0x0c,0x1c00};

    const char *path="material-batch.log";
    FILE *capture=fopen(path,"w");
    if(!capture) {puts("FAIL material batch log file");++failures;return;}
    fflush(stderr);
#ifdef _WIN32
    const int saved=_dup(_fileno(stderr));
    if(saved<0 || _dup2(_fileno(capture),_fileno(stderr))) exit(2);
#else
    const int saved=dup(fileno(stderr));
    if(saved<0 || dup2(fileno(capture),fileno(stderr))<0) exit(2);
#endif
    fixture_material_dump(1);
    material_triangle();
    fixture_material_dump(0);
    fflush(stderr);
#ifdef _WIN32
    _dup2(saved,_fileno(stderr));
    _close(saved);
#else
    dup2(saved,fileno(stderr));
    close(saved);
#endif
    fclose(capture);
    unsigned v[17],found=0;
    char line[512];
    FILE *log=fopen(path,"r");
    while(log && fgets(line,sizeof line,log)) {
        /* Problems reported during the draw stay visible. */
        if(strstr(line,"VUID") || strstr(line,"rror") || strstr(line,"ailed") ||
           strstr(line,"[D3D8-VK]")) fputs(line,stderr);
        if(!found) found=sscanf(line,"  [BATCH]   cmb ctl %x stage %x/%x f0 %x %x f1 %x %x cicw %x %x"
            " cocw %x %x aicw %x %x aocw %x %x spfog %x %x",v,v+1,v+2,v+3,v+4,v+5,v+6,
            v+7,v+8,v+9,v+10,v+11,v+12,v+13,v+14,v+15,v+16)==17;
    }
    if(log) fclose(log);
    remove(path);
    int ok=found;
    for(unsigned i=0;found && i<17;++i)
        if(v[i]!=expected[i]) {
            printf("FAIL batch dump slot %u=%08x expected=%08x\n",i,v[i],expected[i]);
            ok=0;
        }
    printf("%s material batch dump combiner slots\n",ok?"PASS":"FAIL");
    failures+=!ok;
}

static void material_section(const char *name,void (*run)(void))
{
    const unsigned before=failures,packets=material_total.packets;
    run();
    printf("%s material %s packets=%u\n",failures==before?"PASS":"FAIL",name,
           material_total.packets-packets);
}

static int material_images(int mode)
{
    material_mode=mode;
    if(!fixture_materials_begin(mode)) ++failures;
    if(!fixture_material_refusals()) {puts("FAIL material consumer refusals");++failures;}
    material_section("spans and cuts",material_sweep);
    material_section("declined runs",material_declined);
    material_section("abandoned packets",material_abandoned);
    material_section("stream order",material_order);
    material_probes();
    material_batch_log();
    unsigned headers,words,inventory=0;
    fixture_material_observed(&headers,&words);
    for(uint32_t subch=0;subch<2;++subch)
        for(uint32_t m=0;m<0x800;++m)
            inventory+=material_total.inventory[subch][m]!=fixture_inventory(subch,m*4);
    const int ok=material_total.seen==material_total.individual && !inventory &&
        headers==(mode==3 ? material_total.headers : 0) &&
        words==(mode==3 ? material_total.words : 0);
    printf("%s material route packets=%u words=%u individual=%u expected=%u observed=%u/%u"
           " inventory mismatches=%u\n",ok?"PASS":"FAIL",material_total.packets,
           material_total.words,material_total.seen,material_total.individual,
           headers,words,inventory);
    failures+=!ok;
    pgraph_d3d11_shutdown();
    return failures!=0;
}

/* CPU ingestion time of typical material changes. Nothing is drawn. */
static int material_benchmark(int mode)
{
    if(!fixture_materials_begin(mode)) return 1;
    static const struct {const char *name; unsigned n; uint32_t span[7][2];} cases[]={
        {"one stage",7,{{0x0260,1},{0x0a60,1},{0x0ac0,1},{0x0aa0,1},{0x1e40,1},{0x0288,2},{0x1e60,1}}},
        {"eight stages",6,{{0x0260,8},{0x0288,2},{0x0a60,32},{0x1e20,2},{0x1e40,9},{0x1e70,1}}},
    };
    method(NV097_SET_COMBINER_CONTROL,1);
    for(unsigned c=0;c<sizeof cases/sizeof *cases;++c) {
        uint32_t stream[80];
        unsigned total=0,words=0;
        for(unsigned i=0;i<cases[c].n;++i) {
            const uint32_t count=cases[c].span[i][1];
            stream[total++]=(count<<18)|cases[c].span[i][0];
            for(uint32_t j=0;j<count;++j) stream[total++]=material_random();
            words+=count;
        }
        memcpy(backing+0x24000,stream,total*4u);
        const uint32_t end=0x24000u+total*4u;
        int stalled=0;
        fixture_material_counting(1);
        const unsigned before=fixture_material_individual();
        if(nv2a_pb_run(0x24000u,end,&stalled)!=end || stalled) abort();
        const unsigned individual=fixture_material_individual()-before;
        if(individual!=(mode==1 ? 0 : words)) {
            printf("FAIL material bench route individual=%u\n",individual);
            return 1;
        }
        fixture_material_counting(0);
        const unsigned loops=200000;
        const double start=timer_ms();
        for(unsigned j=0;j<loops;++j)
            if(nv2a_pb_run(0x24000u,end,&stalled)!=end || stalled) abort();
        printf("BENCH materials %s packets=%u words=%u loops=%u ms=%.3f\n",
               cases[c].name,cases[c].n,words,loops,timer_ms()-start);
    }
    pgraph_d3d11_shutdown();
    return 0;
}
