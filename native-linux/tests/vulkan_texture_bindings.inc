/* Send complete and split texture descriptions to the real Vulkan consumer.
 * All texture data and command memory are synthetic. Own work: djultra64. */
extern void fixture_bindings_begin(int mode);
extern int fixture_bindings_end(int mode, unsigned packets, unsigned words, unsigned reference);
extern void fixture_binding_baseline(void);
extern int fixture_binding_result(uint32_t offset,const uint32_t *words,unsigned n,int sequential);
extern void fixture_binding_reset(void);
static unsigned binding_scalar;

static void binding_packet(unsigned index, const uint32_t *data, unsigned count,
                           unsigned cut, int sequential)
{
    uint32_t method_id = 0x1b00 + index*4;
    uint32_t header = (sequential ? 0 : 0x40000000u) | (count<<18) | method_id;
    uint32_t start = 0x20000, mid=start+4+cut*4, end=start+4+count*4;
    memcpy(backing+start,&header,4);
    memcpy(backing+start+4,data,count*4);
    int stalled = 0;
    fixture_binding_baseline();
    if (nv2a_pb_run(start,mid,&stalled)!=mid || stalled ||
        !fixture_binding_result(method_id,data,cut,sequential) ||
        nv2a_pb_run(mid,end,&stalled)!=end || stalled ||
        !fixture_binding_result(method_id+(sequential ? cut*4 : 0),data+cut,count-cut,sequential)) {
        fprintf(stderr,"FAIL texture packet %x length=%u cut=%u sequential=%d\n",
                method_id,count,cut,sequential);
        exit(1);
    }
    ++packet_count;
    packet_words += count;
    if (!sequential && count>1) binding_scalar += count;
}

static void texture_probe(unsigned stage, uint32_t color, unsigned cut)
{
    const uint32_t offset = 0x14000 + stage*1024;
    for (unsigned i=0; i<256; ++i) memcpy(backing+offset+i*4,&color,4);
    uint32_t setup[9] = {offset,0x00011200u,0x303u,1u<<30,64u<<16,
                         0x01010000u,0,0x00100010u,0};
    binding_packet(stage*16, setup, 9, cut, 1);
    method(0x1e70,1u<<(stage*5));
    method(NV097_SET_COMBINER_SPECULAR_FOG_CW0,8+stage);
    method(NV097_SET_COMBINER_SPECULAR_FOG_CW1,(0x18+stage)<<8);
    if (!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff112233,1,0)) exit(2);
    method(NV097_SET_BEGIN_END,5);
    for(unsigned v=0;v<3;++v)
        for(unsigned c=0;c<3;++c) real_value(NV097_SET_VERTEX3F+c*4,positions[v][c]);
    method(NV097_SET_BEGIN_END,0);
    PcVkFrame frame;
    PcVkPixels img;
    if (pc_vk_present(&frame)!=PC_VK_OFFSCREEN || !pc_vk_read_rgba(&frame,&img)) exit(2);
    const uint8_t *p=img.rgba+10*img.pitch+12*4;
    uint32_t actual=((uint32_t)p[3]<<24)|(p[0]<<16)|(p[1]<<8)|p[2];
    printf("%s texture %u color=%08x expected=%08x\n",
           actual==color ? "PASS" : "FAIL", stage, actual, color);
    if (actual!=color) ++failures;
}

static int texture_images(int mode)
{
    fixture_bindings_begin(mode);
    uint32_t state=0x8badf00du, data[64];
    /* Every start register and length. Exercise all split points on four
     * real stage layouts, and order-sensitive repeats on FORMAT/IMAGE_RECT. */
    for (unsigned first=0; first<64; ++first) {
        for (unsigned n=1; n<=64-first; ++n) {
            for (unsigned i=0; i<n; ++i) {
                state=state*1664525u+1013904223u;
                data[i]=(first+i)%16==0 ? 0x10400u : state;
            }
            binding_packet(first,data,n,state%(n+1),1);
        }
    }
    data[0]=0x05510600u;
    data[1]=0x00011200u;
    data[2]=0x00021200u;
    for (unsigned stage=0;stage<4;++stage) {
        binding_packet(16*stage+1,data,3,1,0);
        for (unsigned cut=0;cut<=16;++cut) binding_packet(16*stage,data,16,cut,1);
    }
    fixture_binding_reset();
    vertex_program(3);
    static const uint32_t colors[] = {0xff1188bbu,0xff609f1cu,0xff9d3148u,0xff6464e1u};
    for (unsigned i=0;i<4;++i) texture_probe(i,colors[i],3*i);
    if (!fixture_bindings_end(mode,packet_count,packet_words,binding_scalar)) ++failures;
    return failures!=0;
}
