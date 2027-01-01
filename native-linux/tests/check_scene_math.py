"""Compare the derived math hooks with the local lifted USA routines. CPU-only. djultra64."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
GAME = ROOT / "src/recomp/game"

PRELUDE = r"""
#define RECOMP_GENERATED_CODE
#include "match_scene.h"
#include "recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
RECOMP_TLS uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esi,g_edi,g_esp,g_ebp,g_seh_ebp;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top,g_fp_cmp,g_df;
RECOMP_TLS uint16_t g_fp_control_word,g_fp_cc;
RECOMP_TLS RecompXmm g_xmm0,g_xmm1,g_xmm2,g_xmm3,g_xmm4,g_xmm5,g_xmm6,g_xmm7;
static _Alignas(16) unsigned char arena[4*1024*1024];
ptrdiff_t g_xbox_mem_offset;
ptrdiff_t xbox_GetMemoryOffset(void) { return g_xbox_mem_offset; }
size_t g_xbox_total_ram=sizeof arena;
size_t xbox_GetMappedSize(void) { return sizeof arena; }
void *vkc_match_index(size_t *bytes) { *bytes=0;return NULL; }
unsigned pc_program_import(const void *p,size_t bytes) { return 0; }
uint32_t pc_program_find(const uint32_t *w,unsigned count) { return 0; }
uint32_t pc_scene_source(uint32_t offset) { return offset; }
int pc_scene_execute_vertices(const uint32_t *d,uint32_t n,PcSceneVertices *v) { abort(); }
static PcSceneSink receiver;
static unsigned sync_ops[5],signals_seen;
int pc_scene_sync(unsigned op,uint32_t value)
{
    if (op>PC_SYNC_IDLE) abort();
    ++sync_ops[op];
    if (op==PC_SYNC_RELEASE) signals_seen=value;
    return 1;
}
static void check_signals(void)
{
    uint32_t record=0x80030000u;
    uint32_t *dst=(uint32_t *)(arena+0x30000);
    for (unsigned run=0;run<8193;++run) {
        uint32_t id=0xfffffffcu+2*run,copy[8];
        if (!topspin_scene_signal_begin(record,id)) abort();
        memcpy(copy,dst,32);
        if (!run && (topspin_scene_signal_begin(record+32,id+8192) ||
                     topspin_scene_signal_change(2,record+32,id))) abort();
        for (unsigned i=0;i<4;++i) {
            const uint32_t args[]={id,record+i*8};
            if (i==2 && !topspin_scene_signal_change(1,record,id)) abort();
            if (i==3 && !topspin_scene_signal_change(2,record,id)) abort();
            if (i==3 && run%2 && !topspin_scene_signal_change(3,record,id)) abort();
            if (memcmp(dst,copy,32) || dst[2*i]!=pc_scene_marker(PC_SCENE_SIGNAL+i,1) ||
                dst[2*i+1]!=id || !receiver(PC_SCENE_SIGNAL+i,args,2)) abort();
        }
        if (signals_seen!=id || !topspin_scene_signal_change(3,record,id)) abort();
    }
    if (sync_ops[PC_SYNC_POSITION]!=8193 || sync_ops[PC_SYNC_RELEASE]!=8193 ||
        sync_ops[PC_SYNC_WAIT]!=8193 || sync_ops[PC_SYNC_WAKE]!=4097 || sync_ops[PC_SYNC_IDLE]) abort();
    puts("PASS 8193 ordered signals including wrap, collision, late wake and cancel");
}
static uint32_t expected_count, expected_value, seen_records;
void pc_scene_install(PcSceneSink sink) { receiver=sink; }
int pc_scene_execute(uint32_t kind,const uint32_t *data,uint32_t words)
{
    if (kind!=PC_SCENE_DRAW || data[0]!=5 || data[1]!=expected_count ||
        words!=PC_SCENE_FIXED+(expected_count+1)/2 || data[2]!=expected_value ||
        data[PC_SCENE_FIXED]!=expected_value ||
        (expected_count%2 && data[words-1]>>16)) abort();
    ++seen_records;
    return 1;
}
static void check_delivery(void)
{
    const uint32_t put=0x80020000u,source=0x80040000u;
    g_xbox_mem_offset=(ptrdiff_t)arena-0x80000000u;
    if (topspin_scene_can_snapshot()) abort();
    topspin_scene_delivery();
    if (!topspin_scene_can_snapshot()) abort();
    uint32_t *dst=(uint32_t *)(arena+0x20000);
    uint32_t keys[256][2],old[2]={0},invalid[2]={3,0};
    if (receiver(PC_SCENE_KEY,invalid,2) || receiver(PC_SCENE_KEY,invalid,1)) abort();
    for (unsigned pass=0;pass<4;++pass) {
        expected_count=pass==0 ? 3 : pass==1 ? 600 : 6003;
        for (unsigned i=0;i<257;++i) {
            expected_value=1+pass*257+i;
            PcSceneState state={.actor=expected_value};
            memcpy(arena+0x40000,&expected_value,4);
            const uint32_t next=topspin_scene_draw(put,5,expected_count,source,&state,8192);
            memset(arena+0x40000,0,expected_count*2);
            if (i==256 && pass>=2) {
                if (next!=put+4*(1+PC_SCENE_FIXED+(expected_count+1)/2) ||
                    !receiver(PC_SCENE_DRAW,dst+1,(next-put)/4-1)) abort();
                break;
            }
            if (next!=put+12 || dst[0]!=pc_scene_marker(PC_SCENE_KEY,2)) abort();
            if (pass>=2) memcpy(keys[i],dst+1,8);
            else if (!receiver(PC_SCENE_KEY,dst+1,2) || receiver(PC_SCENE_KEY,dst+1,2)) abort();
        }
        if (pass<2) continue;
        if (pass==3 && receiver(PC_SCENE_KEY,old,2)) abort();
        memcpy(old,keys[0],8);
        for (unsigned i=256;i--;) {
            expected_value=1+pass*257+i;
            if (!receiver(PC_SCENE_KEY,keys[i],2)) abort();
        }
    }
    if (seen_records!=1028) abort();
    check_signals();
    if (topspin_scene_can_snapshot()) abort();
    puts("PASS live command view after signal collision");
    topspin_scene_delivery_report();
    puts("PASS 1028 host snapshots, stale keys, pool saturation, slot reuse and inline recovery");
}
"""

CHECK = r"""
static void args(uint32_t site,uint32_t a,uint32_t b,uint32_t c)
{
    g_esp=0x3f0000;
    MEM32(g_esp)=site; MEM32(g_esp+4)=a; MEM32(g_esp+8)=b; MEM32(g_esp+12)=c;
}
static void compare(const char *what,unsigned sample,unsigned size)
{
    if (!memcmp(arena+0x20000,arena+0x30000,size)) return;
    for (unsigned j=0;j<size;j+=4)
        if (MEM32(0x20000+j)!=MEM32(0x30000+j)) {
            fprintf(stderr,"%s sample %u word %u differs %08x / %08x\n",what,sample,j/4,
                    MEM32(0x20000+j),MEM32(0x30000+j));
            exit(1);
        }
}
static void verify_tracks(void)
{
    enum { count=129, src=0x14000, actor=0x18000,tracks=0x19000,tree=0x1a000,
           parents=0x1b000, pos=0x40000, q=0x50000, scales=0x53000, adjust=0x56000,
           temp=0x59000, unpacked=0x5a000, reference=0x20000, actual=0x30000, span=64*(count+1) };
    MEMF(0x2227e8)=1; MEMF(0x227858)=1.0f/65535;
    MEMF(0x22353c)=0; MEMF(0x223818)=-1; MEMF(0x22e370)=0.001f;
    MEM32(actor+0xb0)=tree; MEM32(tree+0x58)=parents;
    MEM32(actor+0x5c)=adjust; MEM32(tracks)=pos;
    MEM32(tracks+4)=scales; MEM32(tracks+8)=q;
    for (unsigned run=0;run<32;++run) {
        g_fp_control_word=(run&1)?0x37f:0x7f;
        const int wide=g_fp_control_word&0x300;
        float t=(float)(run/2)/15;
        uint32_t weight; memcpy(&weight,&t,4);
        for (unsigned i=0;i<count;++i) {
            MEM32(parents+4*i)=i%11 ? i/2 : UINT32_MAX;
            for (unsigned j=0;j<3;++j) {
                const unsigned k=3*i+j;
                MEM16(src+2*k)=(uint16_t)(k*781+run*37+i*run*19);
                MEMF(pos+4*k)=(int)(k%29)-14;
                MEMF(scales+4*k)=0.7f+(k%13)/19.0f;
                MEMF(adjust+4*k)=0.9f+(k%7)/11.0f;
            }
            args(0x5c3d8,reference+16*i,0,0);
            g_ecx=src+6*i;
            sub_0005C3F0();
        }
        if (topspin_scene_tracks(actual,src,count,0,0,wide)!=count-1) abort();
        compare("tracks",run,16*(count-1));
        memcpy(arena+unpacked,arena+reference,16*count);
        for (unsigned i=0;i<count;++i) {
            float old[4]={0,0,0,i%2?-1:1};
            if (!(i%7)) memcpy(old,arena+unpacked+16*i,16);
            memcpy(arena+reference+16*i,old,16);
            memcpy(arena+actual+16*i,old,16);
            args(0x5c4f1,reference+16*i,reference+16*i,unpacked+16*i);
            MEM32(g_esp+16)=weight;
            sub_00185A8E();
        }
        if (topspin_scene_tracks(actual,src,count,1,weight,wide)!=count-1) abort();
        compare("blended tracks",run,16*(count-1));
        memcpy(arena+q,arena+reference,count*16);
        MEMF(tracks+12)=1.23f;
        memset(arena+reference,0,span*2);
        for (unsigned i=0;i<4;++i) for (unsigned j=0;j<4;++j)
            MEMF(reference+i*64+j*20)=1;
        memcpy(arena+reference+span,arena+reference,128);
        memcpy(arena+actual,arena+reference,span*2);
        for (unsigned i=1;i<count-1;++i) {
            unsigned parent=MEM32(parents+4*i)+1;
            for (unsigned j=0;j<3;++j) {
                unsigned k=i*3+j;
                float tr=MEMF(pos+4*k);
                if (parent) {
                    unsigned p=(parent-1)*3+j;
                    tr*=MEMF(tracks+12)*(MEMF(scales+4*p)*MEMF(adjust+4*p));
                }
                MEMF(temp+16+4*j)=tr;
                MEMF(temp+4*j)=MEMF(tracks+12)*(MEMF(scales+4*k)*MEMF(adjust+4*k));
            }
            for (unsigned pass=0;pass<2;++pass) {
                unsigned m=reference+pass*span+64*(i+1);
                args(0x64b05,m,0,0);
                MEM32(g_esp+16)=pass ? scales+12*i : temp;
                MEM32(g_esp+20)=0; MEM32(g_esp+24)=q+16*i; MEM32(g_esp+28)=temp+16;
                sub_001851D5();
                args(0x64b57,m,m,reference+span+parent*64);
                reference_001848F5();
            }
        }
        if (topspin_scene_scaled(actor,tracks,actual,actual+span,1,count,wide)!=count-2) abort();
        compare("dual pose",run,span*2);
    }
    MEM32(actor+0x12c)=1; MEM32(actor+0x128)=temp+128;
    MEM32(temp+128+4*8)=q;
    if (topspin_scene_scaled(actor,tracks,actual,actual+span,1,count,0)!=7 ||
        topspin_scene_scaled(actor,tracks,actual,actual+span,8,count,0) ||
        topspin_scene_scaled(actor,tracks,actual,actual,1,count,0) ||
        topspin_scene_tracks(src,src,count,0,0,0)) abort();
    puts("PASS 4096 decoded and blended rotations, 8128 scaled matrices and override boundary");
}
static void verify_assets(const char *path)
{
    FILE *file=fopen(path,"rb");
    if (!file) abort();
    unsigned cases=0,nodes=0;
    for (;;) {
        uint32_t sizes[2];
        if (fread(sizes,4,2,file)!=2) break;
        const unsigned n=sizes[0],count=sizes[1];
        if (n>4096 || n<2 || count>4096 || count<2) abort();
        const unsigned actor=0x60000,tree=0x61000,tracks=0x62000,map=0x63000;
        const unsigned parents=0x65000,rotations=0x70000,positions=0x80000;
        const unsigned world=0x90000,ref=0xe0000,output=0x130000,bind=0x180000;
        if (fread(arena+parents,4,n,file)!=n || fread(arena+map,2,n,file)!=n ||
            fread(arena+rotations,16,n,file)!=n || fread(arena+positions,12,n,file)!=n) abort();
        MEM32(actor+0xb0)=tree; MEM32(tree+0x58)=parents;
        MEM32(tracks)=positions; MEM32(tracks+8)=rotations;
        MEM32(actor+0x54)=output; MEM32(actor+0x104)=map;
        const float id[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        memcpy(arena+ref,id,64);
        for (unsigned i=0;i<n;++i) {
            const unsigned m=ref+64*(i+1);
            args(0x18537c,m,rotations+16*i,0);
            reference_001850F3();
            memcpy(arena+m+48,arena+positions+12*i,12);
            const unsigned parent=MEM32(parents+4*i)+1u;
            if (parent>i) abort();
            args(0x64563,m,m,ref+parent*64);
            reference_001848F5();
        }
        memcpy(arena+world,arena+ref,128);
        PcPoseExit tail;
        if (!topspin_scene_hierarchy(actor,tracks,world,n,0,&tail) ||
            memcmp(arena+world,arena+ref,64*(n+1))) abort();
        if (!topspin_scene_remap(actor,world+64,n,1,NULL)) abort();
        for (unsigned i=0;i<n;++i) {
            unsigned slot=MEM16(map+2*i);
            if (slot>=count || memcmp(arena+output+slot*64,arena+ref+(i+1)*64,64)) abort();
        }
        /* Compare all FIG transforms with their own signed non-unit scale,
         * including secondary joints outside the main animation tracks. */
        for (unsigned i=0;i<count;++i) {
            if (fread(arena+bind,4,10,file)!=10) abort();
            args(0x18537c,ref+64*i,bind+24,0);
            reference_001850F3();
            if (!topspin_scene_rotation(0x18537c,world+64*i,bind+24,0)) abort();
            for (unsigned j=0;j<2;++j) {
                float *r=(float *)(arena+(j?ref:world)+64*i);
                for (unsigned k=0;k<3;++k) for (unsigned a=0;a<3;++a)
                    r[k*4+a]*=MEMF(bind+12+4*k);
                memcpy(r+12,arena+bind,12);
            }
        }
        if (memcmp(arena+ref,arena+world,64*count)) abort();
        printf("PASS asset %u, %u parent links and %u figure transforms\n",++cases,n,count);
        nodes+=count;
    }
    if (ferror(file) || cases!=4 || nodes!=1132) abort();
    fclose(file);
}
static void asset_case(unsigned trial,int native)
{
    const uint32_t state=0x14000, stream=0x15000, data=0x16000, base=0x18000;
    const uint32_t literals=0x11000, distances=0x12000;
    for (int i=0;i<=16;i++) MEM32(0x302D48+4*i)=(1u<<i)-1;
    /* 0 literal, 1 repeated run, 2 subtable, 3 end or longer run.
     * Distances include a run across the window boundary and self-copy. */
    for (unsigned i=0;i<6;i++) {
        unsigned v[]={65,3,2,9,93,32};
        unsigned op[]={0,16,1,19,0,18};
        MEM32(literals+8*i)=((i<4?2:1)<<8)|op[i];
        MEM32(literals+8*i+4)=v[i];
    }
    if (!(trial%5)) MEM32(literals+24)=0x260;
    if (!(trial%7)) MEM32(literals+24)=0x240;
    for (int i=0;i<2;i++) {
        MEM32(distances+i*8)=i?0x115:0x110;
        MEM32(distances+i*8+4)=i?4:1;
    }
    for (unsigned i=0;i<512;i++) MEM8(data+i)=(uint8_t)((i*83+trial*17)^(trial>>2));
    for (unsigned i=0;i<1024;i++) MEM8(base+i)=(uint8_t)(i+trial);
    memset(arena+state,0,64);memset(arena+stream,0,64);
    MEM32(stream)=data;MEM32(stream+4)=10+(trial%101);
    MEM32(state+0x28)=base;MEM32(state+0x2c)=base+1024;
    MEM32(state+0x30)=base;MEM32(state+0x34)=base+trial%720;
    MEM32(state+0x1c)=trial%8;MEM32(state+0x20)=trial&((1u<<(trial%8))-1u);
    args(0x10000,2,1,literals);
    MEM32(g_esp+16)=distances;MEM32(g_esp+20)=state;MEM32(g_esp+24)=stream;
    g_ebx=3;g_esi=5;g_edi=7;
    if (native) sub_001808F0(); else reference_001808F0();
    if (g_esp!=0x3f0004 || g_ebx!=3 || g_esi!=5 || g_edi!=7) abort();
    uint32_t regs[]={g_eax,g_ecx,g_edx};
    uint8_t *dst=arena+(native?0x30000:0x20000);
    memcpy(dst,arena+base,1024);
    memcpy(dst+1024,arena+state,64);
    memcpy(dst+1088,arena+stream,64);
    memcpy(dst+1152,regs,sizeof regs);
}
int main(int argc,char **argv)
{
    g_xbox_mem_offset=(ptrdiff_t)arena;
    const float two=2;
    memcpy(arena+0x22785c,&two,4);
    topspin_scene_start();
    for (unsigned i=0;i<2048;i++) {
        asset_case(i,0);
        asset_case(i,1);
        compare("unpack",i,1164);
    }
    puts("PASS 2048 window, distance, end marker and short DEFLATE cases");
    memset(arena,0,sizeof arena);
    memcpy(arena+0x22785c,&two,4);
    g_eax=g_ebx=g_ecx=g_edx=g_esi=g_edi=g_esp=0;
    for (unsigned i=0;i<1024;++i) {
        g_fp_control_word=(i&1)?0x37f:0x7f;
        float input[32];
        for (unsigned j=0;j<32;++j)
            input[j]=(float)((int)((i*31+j*17+i*j*71)%991)-495)/717.0f;
        memcpy(arena+0x10000,input,sizeof input);
        args(0x18537c,0x20000,0x10000,0); reference_001850F3();
        args(0x18537c,0x30000,0x10000,0); sub_001850F3();
        if (g_esp!=0x3f000c || g_eax!=0x30000) return 2;
        compare("rotation",i,64);
        args(0x64563,0x20000,0x10000,0x10040); reference_001848F5();
        RecompXmm expected[]={xmm0,xmm1,xmm2,xmm3,xmm4,xmm5};
        args(0x64563,0x30000,0x10000,0x10040); sub_001848F5();
        RecompXmm seen[]={xmm0,xmm1,xmm2,xmm3,xmm4,xmm5};
        if (g_esp!=0x3f0010 || g_eax!=0x30000 || g_ecx!=0x30000 ||
            memcmp(expected,seen,sizeof seen)) return 3;
        compare("multiply",i,64);
        if (i<312) memcpy(arena+0x40000+i*64,input,64);
    }
    for (unsigned j=0;j<2;++j) {
        g_ecx=0x18000;
        MEM32(g_ecx+0xc0)=MEM32(g_ecx+0xc8)=312;
        MEM32(g_ecx+0xc4)=0x40000;
        MEM32(g_ecx+0xcc)=0x20000+j*0x10000;
        args(0x79bdf,0x10040,0,0);
        if (j) sub_000797F0(); else reference_000797F0();
        if (g_esp!=0x3f0008 || g_eax!=312 || g_ecx!=0x20000+j*0x10000+311*64) return 4;
    }
    compare("world palette",0,312*64);
    g_fp_control_word=0x7f;
    if (argc==2) verify_assets(argv[1]);
    verify_tracks();
    check_delivery();
    puts("PASS 1024 quaternion matrices, 1024 products, 312 world transforms and ABI");
    return 0;
}
"""


def function(source, name):
    text = source.read_text(encoding="utf-8")
    start = text.index(f"void sub_{name}(void)\n{{")
    return text[start:text.index("\n}", start) + 2] + "\n"


def fixture_assets(path, output):
    sys.path.insert(0, str(ROOT / "tools"))
    import character_formats as cf
    members = cf.payloads(path.read_bytes())

    def read(member):
        data = members["media/gamepart/" + member]
        return cf.unpack_zlb(data) if data.startswith(b"PAM-ZLB") else data

    with output.open("wb") as f:
        for animation in ("player", "playerw", "player50", "playerw50"):
            art = read("arts/" + animation + ".art")
            figure = read("women.fig" if "w" in animation else "men.fig")
            cf.parse_figure(figure)
            count, = struct.unpack_from("<I", figure, 4)
            names = figure[8 + 44 * count:]
            index = {}
            rows = []
            for i in range(count):
                row = 8 + 44 * i
                at, = struct.unpack_from("<I", figure, row + 40)
                index[names[at:names.index(0, at)]] = i
                rows.append(figure[row:row + 40])
            pool, n = struct.unpack_from("<II", art, 28)
            if art[12:19] != b"ANI-PR3" or n != 26 or 44 + pool + n*8 > len(art):
                raise ValueError("Unsupported animation header")
            strings = art[44:44+pool]
            mapped = []
            parents = []
            for i in range(n):
                parent, at = struct.unpack_from("<iI", art, 44 + pool + 8*i)
                if not -1 <= parent < i:
                    raise ValueError("Invalid animation parent")
                parents.append(parent)
                mapped.append(index[strings[at:strings.index(0, at)]])
            # Exercise the real graph with a controlled local pose. These
            # transforms are test vectors, not a sampled gameplay frame.
            f.write(struct.pack("<II", n, count))
            f.write(struct.pack(f"<{n}i", *parents))
            f.write(struct.pack(f"<{n}H", *mapped))
            f.write(b"".join(rows[i][24:] for i in mapped))
            f.write(b"".join(rows[i][:12] for i in mapped))
            f.write(b"".join(rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--game-wad", type=Path)
    parser.add_argument("--cc", default="clang" if os.name == "nt" else "cc")
    args = parser.parse_args()
    parts = [PRELUDE]
    for name in ("001808F0", "001848F5", "001849F3", "001850F3", "000797F0"):
        file = "recomp_0011.c" if name == "000797F0" else "recomp_0040.c"
        original = function(GAME / file, name)
        if name == "001849F3":
            parts.append(original)
            continue
        parts.append(original.replace("void sub_", "void reference_", 1))
        derived = function(args.build / "scene/game" / name / file, name)
        if "topspin_scene_" not in derived:
            raise ValueError("Missing hook " + name)
        parts.append(derived)
    for name in ("0005C3F0", "00184488", "00185A8E", "00184400", "001851D5"):
        file = "recomp_0008.c" if name == "0005C3F0" else "recomp_0040.c"
        original = function(GAME / file, name)
        if name == "001851D5":
            for target in ("001848F5", "001850F3"):
                original = original.replace("sub_" + target, "reference_" + target)
        parts.append(original)
    with tempfile.TemporaryDirectory(prefix="maxspin-rig-") as tmp:
        fixture = Path(tmp) / "scene.c"
        exe = Path(tmp) / ("check.exe" if os.name == "nt" else "check")
        fixture.write_text("\n".join([*parts, CHECK]), encoding="utf-8")
        subprocess.run([args.cc, "-std=gnu11", "-O2", "-ffp-contract=off", "-I", GAME, "-I", ROOT / "src",
                        "-I", ROOT.parent / "vendor/xboxrecomp/src", fixture, ROOT / "src/match_scene.c",
                        "-o", exe, "-lm"], check=True)
        command = [exe]
        if args.game_wad:
            data = Path(tmp) / "rig.bin"
            fixture_assets(args.game_wad, data)
            command.append(data)
        subprocess.run(command, check=True)


if __name__ == "__main__":
    main()
