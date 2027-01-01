/* Game command reader. Direct runs can come from a committed PC batch.
 * Indirect calls are copied at execution. Observers keep the live view.
 * This reader owns header decoding, partial packets and control flow.
 * The observer must see each word once even when a packet spans PUTs.
 * Own work: djultra64. */
#include "pc_match_commands.h"

#include "pc_scene.h"

static PcMatchCopy match_copy;
static uint32_t packet_data[PC_SCENE_CAP];
void pc_match_packet_source(PcMatchCopy source) { match_copy=source; }
static PcMatchView match_view;
void pc_match_batch_source(PcMatchView source) { match_view=source; }

static PcSceneSink scene_sink;
static uint32_t scene_args[PC_SCENE_CAP], scene_used;
void pc_scene_install(PcSceneSink sink) { scene_sink=sink; }

static PcMatchWord match_sink;
static uint64_t match_headers, match_blocks, match_scalars;
void pc_match_fifo_install(PcMatchWord sink)
{
    match_sink=sink;
    if (sink) fprintf(stderr,"[MATCH-FIFO] Game command reader enabled\n");
}

static uint32_t match_segment(uint32_t va,uint32_t end,uint32_t *jump)
{
    const uint32_t begin=va, top=XBOX_CONTIG_BASE+XBOX_CONTIG_WINDOW;
    *jump=0;
    if (s_no_call<0) s_no_call=getenv("RECOMP_PB_NO_CALL")!=NULL;
    if (va<XBOX_CONTIG_BASE || va>=top || ((va|end)&3u)) {
        ++s_tot_unknown;
        return va;
    }
    if (end>top) end=top;
    if (s_pend.count && s_pend.va!=va) {
        s_pend.count=0;
#ifdef XBOXRECOMP_VISUAL_EXPORT
        if (s_tag_enabled) nv2a_pb_tag_reset();
#endif
    }
    /* A captured range is contiguous up to PUT or its wrap jump.
     * Indirect lists may be patched by the title until the call executes. */
    const uint32_t *words=NULL;
    if (match_view && !vpli_enabled_bridge && !s_sub_active)
        words=match_view(va,&end);
    PcMatchCopy copy=!words && !vpli_enabled_bridge ? match_copy : NULL;
    while (va<end && va-begin<0x400000u) {
        const uint32_t at=va;
        int resume=s_pend.count!=0;
        uint32_t header=0;
        if (!resume) {
            if (!s_sub_active) show_position(at);
            if (copy) {
                if (!copy(at,&header,1)) { ++s_tot_unknown; break; }
            } else header=words ? words[(at-begin)/4] :
                   vpli_enabled_bridge ? vpli_read_header_impl(at,nv2a_pb_read) : nv2a_pb_read(at);
            va+=4;
            const uint32_t length=header&8191u;
            const uint32_t kind=(header>>13)&63;
            /* Signals are position-bound. Do not treat an indirect signal
             * or a malformed reference as an ordinary scene record. */
            if (scene_sink && (header&0xfff80000u)==PC_SCENE_MAGIC &&
                (kind<PC_SCENE_SIGNAL || (kind>=PC_SCENE_BARRIER && kind<=PC_SCENE_LAST)) &&
                length && length<=PC_SCENE_CAP && (kind!=PC_SCENE_KEY || length==2u)) {
                s_pend.count=length;
                s_pend.method=kind;
                s_pend.subch=8; /* private, never a guest channel */
                s_pend.noninc=1;
                scene_used=0;
            } else if (scene_sink && !vpli_enabled_bridge && !s_sub_active &&
                       (header&~0x6000u)==pc_scene_marker(PC_SCENE_SIGNAL,1)) {
                s_pend.method=PC_SCENE_SIGNAL+((header>>13)&3);
                s_pend.subch=8;
                s_pend.count=s_pend.noninc=1;
                scene_used=0;
                /* Second argument is the verified header position, never
                 * a second stream read. Keep it across a split publication. */
                scene_args[1]=at;
            } else if (!(header&0xa0030003u)) {
                s_pend.count=(header>>18)&2047;
                s_pend.method=header&0x1ffc;
                s_pend.subch=(header>>13)&7;
                s_pend.noninc=(header>>30)&1;
                s_hdrs[s_hdrs_n%24].va=at;
                s_hdrs[s_hdrs_n++%24].word=header;
            }
        }
        uint32_t available=(end-va)/4;
        if (available>s_pend.count) available=s_pend.count;
#ifdef XBOXRECOMP_VISUAL_EXPORT
        if (s_tag_enabled) nv2a_pb_tag_packet(at,va+available*4,resume,s_sub_active);
#endif
        if (!resume) {
            g_pb_live_va=at;
            if (!(++g_pb_words&255u) && !match_copy) {
                extern void xbox_Nv2aReleasePump(int);
                xbox_Nv2aReleasePump(0);
            }
            if (!(match_headers++ & 0xfffffu))
                fprintf(stderr,"[MATCH-FIFO] headers=%llu bulk_words=%llu scalar=%llu unknown=%u\n",
                        (unsigned long long)match_headers,(unsigned long long)match_blocks,
                        (unsigned long long)match_scalars,s_tot_unknown);
            if ((header&0xa0030003u) && !(s_pend.count && s_pend.subch==8)) {
                const uint32_t target=header&0x0ffffffcu;
                int call=(header&3)==2;
                if ((header&0xffff0003u)==0x20000u) {
                    if (!s_sub_active) { ++s_tot_unknown; continue; }
                    s_sub_active=0;
                    *jump=s_sub_return;
                } else if (call || (header&3)==1 || (header&0xe0000003u)==0x20000000u) {
                    if (call && s_no_call) continue;
                    if (target>=XBOX_CONTIG_WINDOW || (call && s_sub_active)) {
                        ++s_tot_unknown;
                        if (call) continue;
                        break;
                    }
                    if (call) { s_sub_return=va; s_sub_active=1; }
                    *jump=XBOX_CONTIG_BASE|target;
                } else { ++s_tot_unknown; continue; }
                note_xfer(at,header,*jump);
                ++s_tot_jumps;
                break;
            }
        }
        /* A publication can end after any word. Commit a scene record
         * only once all its data belongs to this exact cursor. */
        const uint32_t *data=words ? words+(va-begin)/4 : NULL;
        if (copy && available) {
            if (available>PC_SCENE_CAP || !copy(va,packet_data,available)) {
                ++s_tot_unknown;
                break;
            }
            data=packet_data;
        }
        if (s_pend.subch==8 && s_pend.count) {
            for (uint32_t i=0;i<available;++i) {
                const uint32_t addr=va+4*i;
                scene_args[scene_used++]=data ? data[i] : vpli_enabled_bridge ?
                    vpli_read_argument_impl(addr,nv2a_pb_read) : nv2a_pb_read(addr);
            }
            if (available==s_pend.count) {
                uint32_t args=s_pend.method>=PC_SCENE_SIGNAL &&
                              s_pend.method<PC_SCENE_BARRIER ? 2 : scene_used;
                if (!scene_sink || !scene_sink(s_pend.method,scene_args,args)) ++s_tot_unknown;
            }
        } else {
            /* Validate against the entire remaining packet before batching. */
            uint32_t n=vpli_enabled_bridge ? 0 : consume_span(data,va,end,s_pend.subch,
                                            s_pend.method,s_pend.count,s_pend.noninc);
            match_blocks+=n;
            match_scalars+=available-n;
            uint32_t step=s_pend.noninc ? 0 : 4;
            for (uint32_t i=n;i<available;++i) {
                uint32_t addr=va+4*i, reg=s_pend.method+step*i;
                note(s_pend.subch,reg);
                match_sink(s_pend.subch,reg,data ? data[i] : vpli_enabled_bridge ?
                           vpli_read_argument_impl(addr,nv2a_pb_read) : nv2a_pb_read(addr));
            }
            s_pend.method+=step*available;
        }
        va+=4*available;
        s_pend.va=va;
        s_pend.count-=available;
        if (!s_pend.count && s_stall_request) {
            s_stall_request=0;
            s_stalled=1;
            break;
        }
    }
    s_tot_words+=(va-begin)/4;
    ++s_tot_segments;
    return va;
}
