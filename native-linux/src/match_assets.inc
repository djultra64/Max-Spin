/* Game USA asset loading, DEFLATE symbol loop. djultra64.
 * Consume only complete literals and matches. Leave end markers, errors
 * and short tails to the existing stream and checksum machinery. */
typedef struct { const uint8_t *next; uint32_t count, bits; } AssetBits;

static void asset_fill(AssetBits *in,unsigned need)
{
    while (in->count<need) {
        in->bits|=(uint32_t)*in->next++<<in->count;
        in->count+=8;
    }
}

static unsigned asset_take(AssetBits *in,unsigned n)
{
    unsigned value=in->bits&((1u<<n)-1);
    in->count-=n;
    in->bits>>=n;
    return value;
}

/* The table stores relative subtable indices, not native pointers. */
static int asset_symbol(AssetBits *in,const uint8_t *table,uint32_t mask,
                        uint32_t *value,unsigned *extra)
{
    uint32_t off=in->bits&mask;
    for (unsigned level=0;level<15;++level) {
        if (off>=2048) return -1;
        const uint8_t *entry=table+off*8;
        unsigned op=entry[0],used=entry[1];
        if (!used || used>in->count || used>15) return -1;
        asset_take(in,used);
        memcpy(value,entry+4,sizeof *value);
        if (!op) return 0;
        if (op&16) {
            *extra=op&15;
            return 1;
        }
        if (op>15 || op>in->count || *value>2048) return -1;
        off+=*value+(in->bits&((1u<<op)-1));
    }
    return -1;
}

int topspin_scene_unpack(PcAssetBlock *block)
{
    if (!enabled || block->available<10 || block->space<258 ||
        block->count>27 || !valid(block->state,0x38) ||
        !valid(block->input,block->available) ||
        !valid(block->literals,2048*8) || !valid(block->distances,2048*8) ||
        block->lmask>32767 || block->dmask>32767) return 0;
    const uint32_t lo=word(block->state+0x28),end=word(block->state+0x2c);
    if (end<=lo || end-lo>32768 || !valid(lo,end-lo) ||
        block->output<lo || block->output>=end || block->space>end-block->output ||
        overlap(lo,end-lo,block->input,block->available) ||
        overlap(lo,end-lo,block->state,0x38)) return 0;

    uint8_t *window=address(lo);
    const uint32_t initial=block->output;
    const uint8_t *input=address(block->input);
    const uint8_t *literals=address(block->literals);
    const uint8_t *distances=address(block->distances);
    while (block->space>=258 && block->available>=10) {
        /* At most 27 bits for the first lookup, then 22 for distance,
         * then 13 extra distance bits, all within the 10-byte guard. */
        AssetBits in={input,block->count,block->bits};
        uint32_t length,distance;
        unsigned extra;
        asset_fill(&in,20);
        int kind=asset_symbol(&in,literals,block->lmask,&length,&extra);
        unsigned out=block->output-lo;
        if (kind<0) break;
        if (!kind) {
            if (length>255) break;
            window[out]=(uint8_t)length;
            length=1;
        } else {
            if (extra>5 || extra>in.count || length<3 || length>258) break;
            length+=asset_take(&in,extra);
            if (length>258) break;
            asset_fill(&in,15);
            if (asset_symbol(&in,distances,block->dmask,&distance,&extra)!=1 ||
                extra>13 || !distance || distance>end-lo) break;
            asset_fill(&in,extra);
            distance+=asset_take(&in,extra);
            if (distance>end-lo) break;
            unsigned from=out>=distance ? out-distance : end-lo-(distance-out);
            /* Overlapping runs intentionally read bytes just written. */
            if (from+length<=out || (from>=out+length && from+length<=end-lo))
                memcpy(window+out,window+from,length);
            else if (distance==1)
                memset(window+out,window[from],length);
            else if (distance<length && distance<=out) {
                /* Double the available prefix. Each individual copy is
                 * disjoint even for a two-byte pattern repeated 129 times. */
                unsigned copied=0;
                while (copied<length) {
                    unsigned part=distance+copied;
                    if (part>length-copied) part=length-copied;
                    memcpy(window+out+copied,window+from,part);
                    copied+=part;
                }
            } else for (unsigned i=0;i<length;++i) {
                window[out+i]=window[from++];
                if (from==end-lo) from=0;
            }
            block->match=0;
        }
        block->space-=length;
        block->output+=length;
        uint32_t taken=(uint32_t)(in.next-input);
        block->available-=taken;
        block->input+=taken;
        input=in.next;
        block->count=in.count;
        block->bits=in.bits;
    }
    if (block->output==initial) return 0;
    static _Thread_local int noted;
    if (!noted++) fprintf(stderr,"[PC-ASSETS] native window=%u first=%u\n",
                         end-lo,block->output-initial);
    return 1;
}
