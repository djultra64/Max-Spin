/* Game register mapping. Scalar commands and typed spans write the same
 * material/texture tables and submit to the same Vulkan device. Unknown
 * registers remain observable and never enter the compatibility decoder.
 * Own work: djultra64. */
#include "pc_match_commands.h"
#include "pc_scene.h"

/* The host timeline already resolved scheduling and cancellation. Only
 * mirror the required effects for clients still reading the device page. */
int pc_scene_sync(unsigned op,uint32_t value)
{
    if (op>PC_SYNC_IDLE) return 0;
    init_command_state();
    if (op!=PC_SYNC_IDLE && !command_boundary()) return 0;
    switch (op) {
    case PC_SYNC_POSITION: case PC_SYNC_RELEASE: sync_marker(op,value); break;
    case PC_SYNC_WAIT: break;
    case PC_SYNC_WAKE:
        notify_owner(0,5);
        break;
    case PC_SYNC_IDLE:
        s_gpu.clear_color=0;
        break;
    }
    return 1;
}

uint32_t pc_scene_source(uint32_t offset)
{
    return dma_resolve(offset);
}

int pc_scene_execute_vertices(const uint32_t *data,uint32_t words,PcSceneVertices *span)
{
    if (scene_vertices || !span || !span->bytes) return 0;
    scene_vertices=span;
    int result=pc_scene_execute(PC_SCENE_DRAW,data,words);
    scene_vertices=NULL;
    return result;
}

/* Same resource lifetime, vertex input and render targets as neighbouring
 * draws. Indices and bone rows do not visit a method decoder. */
int pc_scene_execute(uint32_t kind,const uint32_t *data,uint32_t words)
{
    static uint64_t draws, bones, rows, meshes, cameras, textured;
    if (!data || words>PC_SCENE_CAP) return 0;
    static uint64_t ranges,blocks,boundaries,targets,clears;
    if (kind>=PC_SCENE_BARRIER && kind<=PC_SCENE_PRESENT) {
        if (words!=1) return 0;
        if (kind==PC_SCENE_NOTICE && !data[0]) return 1;
        init_command_state();
        if (!command_boundary()) return 0;
        if (kind==PC_SCENE_COMPLETE) finish_frame();
        if (kind==PC_SCENE_PRESENT) present_frame();
        if (kind==PC_SCENE_NOTICE) {
            if ((data[0]&31u)==1u) {
                frame_interval=(data[0]>>5)&7u;
                frame_stage(PC_FRAME_STAGE_REQUESTED,data[0]);
            }
            notify_owner(0,data[0]);
        }
        return 1;
    }
    if (kind==PC_SCENE_CONSTANT_CURSOR) {
        if (words!=1) return 0;
        init_command_state();
        nv2a_vsh_set_constant_load(data[0]);
        return 1;
    }
    if (kind==PC_SCENE_CONSTANTS) {
        if (!words || words>32 || (words&3)) return 0;
        init_command_state();
        if (!pc_vsh_write_constants(data,words))
            for (unsigned i=0;i<words;++i) nv2a_vsh_constant_word(data[i]);
        return 1;
    }
    if (kind==PC_SCENE_CLEAR_VALUES) {
        if (words!=2) return 0;
        init_command_state();
        s_gpu.zstencil_clear=data[0];
        s_gpu.clear_color=data[1];
        pgraph_pc_clear_values(data[0],data[1]);
        return 1;
    }
    if (kind>=PC_SCENE_CLIP && kind<=PC_SCENE_CLEAR) {
        if (kind==PC_SCENE_CLEAR ? (words!=2 && words!=3) :
            words!=(kind==PC_SCENE_CLIP ? 2u : 1u)) return 0;
        init_command_state();
        pgraph_pc_geometry_stats(words,kind==PC_SCENE_CLIP || kind==PC_SCENE_TARGET ||
                                        kind==PC_SCENE_CLEAR);
        ++targets;
        switch (kind) {
        case PC_SCENE_CLIP:
            s_gpu.clip_x=data[0]&65535u; s_gpu.clip_w=data[0]>>16;
            s_gpu.clip_y=data[1]&65535u; s_gpu.clip_h=data[1]>>16;
            pgraph_pc_clip(data[0],data[1]);
            break;
        case PC_SCENE_TARGET:
            s_gpu.format=data[0];
            pgraph_pc_depth_range(((data[0]>>4)&15u)==1);
            break;
        case PC_SCENE_PITCH:
            s_gpu.pitch=data[0]&65535u;
            s_gpu.zeta_pitch=data[0]>>16;
            break;
        case PC_SCENE_COLOR:
            scene_color_offset(data[0]);
            break;
        case PC_SCENE_DEPTH:
            s_gpu.zeta_offset=data[0];
            break;
        case PC_SCENE_CLEAR:
            if (words==2) {
                s_gpu.clear_rect_h=data[0]; s_gpu.clear_rect_v=data[1];
                s_gpu.clear_rect_known=3;
                pgraph_pc_clear_area(data[0],data[1]);
            } else {
                s_gpu.zstencil_clear=data[0];
                pgraph_pc_clear_values(data[0],data[1]);
                const int ok=route_guest_surface();
                history_record(PB_HISTORY_CLEAR,NV097_CLEAR_SURFACE,data[2],ok);
                if (ok) pgraph_pc_clear(data[2]);
                ++s_gpu.clears;
                ++pgraph_replay_counters()->count[PB_CLEARS];
                ++clears;
            }
            return 1;
        }
        history_record(PB_HISTORY_TARGET,kind,data[0],1);
        return 1;
    }
    if (kind==PC_SCENE_RANGE) {
        if (words!=3 || !data[0] || data[0]>10 || !data[2] ||
            data[2]>NV_MAX_INDICES || data[1]>0x1000000u-data[2]) return 0;
        init_command_state();
        if (s_gpu.prim) return 0;
        submit_primitive(data[0]);
        s_draw_arrays=1;
        for (uint32_t i=0;i<data[2];++i) s_gpu.idx[i]=data[1]+i;
        s_gpu.idx_count=data[2];
        submit_primitive(0);
        ++ranges;
        return 1;
    }
    if (kind==PC_SCENE_PRIMITIVE) {
        if (words!=1 || data[0]>10) return 0;
        init_command_state();
        submit_primitive(data[0]);
        ++boundaries;
        return 1;
    }
    if (kind==PC_SCENE_VERTICES) {
        if (!words || words>2047) return 0;
        init_command_state();
        if (!pc_geometry_execute(PC_GEOMETRY_VERTICES,data,words)) return 0;
        ++blocks;
        return 1;
    }
    static uint64_t surfaces,layers,samplers;
    if (kind==PC_SCENE_SURFACE) {
        if (words!=54) return 0;
        init_command_state();
        apply_material_state(PC_MATERIAL_STATE_ALPHA_INPUTS,0,data,8);
        apply_material_state(PC_MATERIAL_STATE_STAGES,0,data+8,32);
        s_gpu.clip_plane_mode=data[40];
        apply_material_state(PC_MATERIAL_STATE_FINAL_CONSTANTS,0,data+41,2);
        apply_material_state(PC_MATERIAL_STATE_OUTPUTS,0,data+43,9);
        s_cmb_c[13]=data[52];
        s_cmb_c[14]=data[53];
        s_cmb_c_known|=0x6000;
        pgraph_pc_sampling(data[52],data[53]);
        pgraph_pc_geometry_stats(2,1);
        pgraph_pc_geometry_stats(1,pgraph_pc_register_known(0x17f8));
        ++surfaces;
        return 1;
    }
    if (kind==PC_SCENE_LAYERS) {
        if (words!=33) return 0;
        init_command_state();
        apply_material_state(PC_MATERIAL_STATE_OUTPUTS,8,data,1);
        apply_material_state(PC_MATERIAL_STATE_STAGES,24,data+1,8);
        apply_material_state(PC_MATERIAL_STATE_OUTPUTS,0,data+9,8);
        apply_material_state(PC_MATERIAL_STATE_ALPHA_INPUTS,0,data+17,8);
        apply_material_state(PC_MATERIAL_STATE_STAGES,16,data+25,8);
        ++layers;
        return 1;
    }
    if (kind==PC_SCENE_SAMPLING || kind==PC_SCENE_FINAL) {
        if (words!=(kind==PC_SCENE_FINAL?2u:1u)) return 0;
        init_command_state();
        return apply_material_state(kind==PC_SCENE_FINAL ? PC_MATERIAL_STATE_FINAL_INPUTS :
                                    PC_MATERIAL_STATE_PROGRAM,0,data,words);
    }
    if (kind>=PC_SCENE_SAMPLER && kind<PC_SCENE_SAMPLER+4) {
        if (words!=4 || data[2]) return 0;
        const unsigned first=(kind-PC_SCENE_SAMPLER)*PC_TEXTURE_STRIDE;
        init_command_state();
        ++samplers;
        return apply_textures(first+2,data,2) && apply_textures(first+5,data+3,1);
    }
    if (kind==PC_SCENE_MODE) {
        if (words!=1 && words!=2) return 0;
        init_command_state();
        s_gpu.xf_mode=data[0];
        if (words==2) nv2a_vsh_set_cxt_write(data[1]);
        return 1;
    }
    static uint64_t binds,uploads;
    if (kind==PC_SCENE_BIND) {
        if (words!=2) return 0;
        init_command_state();
        if (!pc_program_bind(data[1],data[0])) return 0;
        ++binds;
        return 1;
    }
    if (kind==PC_SCENE_PROGRAM) {
        if (words<5 || ((words-1)&3) || words>1+4*PC_SCENE_CODE_ROWS ||
            data[0]>PC_SCENE_CODE_ROWS-(words-1)/4) return 0;
        init_command_state();
        nv2a_vsh_set_load_slot(data[0]);
        if (!pc_vsh_write_program(data+1,words-1)) return 0;
        ++uploads;
        return 1;
    }
    if (kind==PC_SCENE_SELECT) {
        if (words!=1 || data[0]>=PC_SCENE_CODE_ROWS) return 0;
        init_command_state();
        nv2a_vsh_set_start_slot(data[0]);
        return 1;
    }
    if (kind==PC_SCENE_LAYOUT) {
        if (words!=NV_VERTEX_ATTRS) return 0;
        init_command_state();
        for (unsigned i=0;i<NV_VERTEX_ATTRS;++i) {
            VertexAttr *a=s_gpu.attr+i;
            a->type=data[i]&15;
            a->size=(data[i]>>4)&15;
            a->stride=(data[i]>>8)&255;
        }
        return 1;
    }
    if (kind==PC_SCENE_STREAMS) {
        if (words<2 || words>17 || (data[0]&~0xffffu)) return 0;
        unsigned needed=1;
        for (unsigned i=0;i<16;++i) needed+=(data[0]>>i)&1;
        if (words!=needed) return 0;
        init_command_state();
        unsigned j=1;
        for (unsigned i=0;i<16;++i)
            if (data[0]&(1u<<i)) s_gpu.attr[i].offset=dma_resolve(data[j++]);
        return 1;
    }
    if (kind==PC_SCENE_PALETTE) {
        /* Each entry owns one slot and a complete 3x4 transform. Validate
         * the entire palette before the first write, even at a split PUT. */
        if (words<14 || words>1+13*PC_SCENE_PALETTE_LIMIT || (words-1)%13) return 0;
        for (unsigned i=1;i<words;i+=13) if (data[i]>PC_SCENE_BANK-3) return 0;
        init_command_state();
        for (unsigned i=1;i<words;i+=13) {
            nv2a_vsh_set_constant_load(data[i]);
            if (!pc_vsh_write_constants(data+i+1,12))
                for (unsigned j=1;j<=12;++j) nv2a_vsh_constant_word(data[i+j]);
        }
        if (!bones) fprintf(stderr,"[PC-SCENE] palette mesh=%08x joints=%u\n",data[0],(words-1)/13);
        bones+=(words-1)/13;
        rows+=3*((words-1)/13);
        return 1;
    }
    if (kind>=PC_SCENE_TEXTURE && kind<PC_SCENE_TEXTURE+4) {
        const uint32_t first=(kind-PC_SCENE_TEXTURE)*PC_TEXTURE_STRIDE;
        if (words!=1 && words!=2 && words!=6) return 0;
        if ((words==1 && data[0]) || (words==6 && !data[2])) return 0;
        init_command_state();
        if (words==1) return apply_textures(first+3,data,1);
        if (!apply_textures(first,data,2)) return 0;
        if (words==2) return 1;
        /* A linear view carries the source size descriptor. Convert its
         * dimensions and pitch once, at the resource binding boundary. */
        const uint32_t size=data[2];
        const uint32_t pitch=(((size>>24)+1)<<6)<<16;
        const uint32_t extent=(((size&4095)+1)<<16)|(((size>>12)&4095)+1);
        return apply_textures(first+4,&pitch,1) && apply_textures(first+7,&extent,1);
    }
    if (kind==PC_SCENE_DRAW) {
        PcSceneDraw draw;
        if (words<PC_SCENE_FIXED) return 0;
        memcpy(&draw,data,sizeof draw);
        if (!pc_scene_valid_draw(draw.primitive,draw.count) ||
            words!=PC_SCENE_FIXED+(draw.count+1)/2 || draw.count>NV_MAX_INDICES) return 0;
        init_command_state();
        if (s_gpu.prim) return 0;
        submit_primitive(draw.primitive);
        for (uint32_t i=0;i<draw.count;++i)
            s_gpu.idx[i]=(uint16_t)(data[PC_SCENE_FIXED+i/2]>>((i&1)*16));
        s_gpu.idx_count=draw.count;
        submit_primitive(0);
        meshes+=draw.state.mesh!=0;
        cameras+=draw.state.camera!=0;
        textured+=!!(draw.state.texture[0]|draw.state.texture[1]|
                     draw.state.texture[2]|draw.state.texture[3]);
        if (!(draws++ & 8191u) || (draw.state.mesh && meshes==1) || (draw.state.camera && cameras==1))
            fprintf(stderr,"[PC-SCENE] draws=%llu mesh=%llu camera=%llu textured=%llu bones=%llu rows=%llu ranges=%llu blocks=%llu boundaries=%llu ids=%llu uploads=%llu surfaces=%llu layers=%llu samplers=%llu attachments=%llu clears=%llu\n",
                    (unsigned long long)draws,(unsigned long long)meshes,(unsigned long long)cameras,
                    (unsigned long long)textured,(unsigned long long)bones,(unsigned long long)rows,(unsigned long long)ranges,
                    (unsigned long long)blocks,(unsigned long long)boundaries,
                    (unsigned long long)binds,(unsigned long long)uploads,
                    (unsigned long long)surfaces,(unsigned long long)layers,(unsigned long long)samplers,
                    (unsigned long long)targets,(unsigned long long)clears);
        return 1;
    }
    if (words<2 || !pc_scene_valid_rows(kind,data[0],words-2)) return 0;
    init_command_state();
    nv2a_vsh_set_constant_load(data[0]);
    if (!pc_vsh_write_constants(data+2,words-2))
        for (uint32_t i=2;i<words;++i) nv2a_vsh_constant_word(data[i]);
    if (kind==PC_SCENE_BONE && !bones++)
        fprintf(stderr,"[PC-SCENE] first bone slot=%u matrix=%08x\n",data[0],data[1]);
    rows+=(words-2)/4;
    return 1;
}

static int match_geometry(uint32_t reg,uint32_t word)
{
    PcGeometryKind kind;
    switch (reg) {
    case NV097_INLINE_ARRAY: kind=PC_GEOMETRY_VERTICES; break;
    case NV097_ARRAY_ELEMENT16: kind=PC_GEOMETRY_PAIRS; break;
    case NV097_ARRAY_ELEMENT32: kind=PC_GEOMETRY_INDICES; break;
    case NV097_DRAW_ARRAYS: kind=PC_GEOMETRY_RANGES; break;
    default: return 0;
    }
    if (pc_geometry_execute(kind,&word,1)) return 1;
    pgraph_pc_geometry_stats(1,kind==PC_GEOMETRY_VERTICES);
    if (s_gpu.prim && kind==PC_GEOMETRY_RANGES) {
        /* A full index buffer can accept just the prefix of the final range. */
        uint32_t first=word&0xffffffu, count=(word>>24)+1;
        s_draw_arrays=1;
        while (count-- && s_gpu.idx_count<NV_MAX_INDICES) s_gpu.idx[s_gpu.idx_count++]=first++;
    }
    return 1;
}

void pc_match_execute(uint32_t ch,uint32_t reg,uint32_t word)
{
    init_command_state();
    if (!command_order(ch,reg,word)) return;
    if (ch) {
        pgraph_pc_geometry_stats(1,pgraph_pc_register_known(reg));
        if (!blit_method(ch,reg,word)) note_unhandled(reg,word);
        return;
    }
    if (reg&3u) { note_unhandled(reg,word); return; }
    if (reg>=NV_TEX_FIRST && reg<=NV_TEX_LAST) {
        apply_textures((reg-NV_TEX_FIRST)/4,&word,1);
        return;
    }
    uint32_t group=pc_material_state_group(reg);
    if (group<PC_MATERIAL_STATE_GROUPS) {
        apply_material_state((PcMaterialStateGroup)group,
                             (reg-pc_material_state_ranges[group].method)/4,&word,1);
        return;
    }
    if (reg-0xb00u<256u) {
        if (reg<0xb80) nv2a_vsh_program_word(word);
        else nv2a_vsh_constant_word(word);
        pgraph_pc_geometry_stats(1,reg>=0xb80);
        return;
    }
    if (reg-NV097_SET_VERTEX_DATA_ARRAY_OFFSET<4u*NV_VERTEX_ATTRS) {
        pgraph_pc_geometry_stats(1,1);
        s_gpu.attr[(reg-NV097_SET_VERTEX_DATA_ARRAY_OFFSET)/4].offset=dma_resolve(word);
        return;
    }
    if (reg-NV097_SET_VERTEX_DATA_ARRAY_FORMAT<4u*NV_VERTEX_ATTRS) {
        pgraph_pc_geometry_stats(1,1);
        VertexAttr *a=s_gpu.attr+(reg-NV097_SET_VERTEX_DATA_ARRAY_FORMAT)/4;
        a->type=word&15;
        a->size=(word>>4)&15;
        a->stride=(word>>8)&255;
        return;
    }
    if (match_geometry(reg,word)) return;
    int raster=pgraph_pc_raster(0,reg,word);
    pgraph_pc_geometry_stats(1,raster || reg==NV097_SET_BEGIN_END ||
                                 reg==NV097_CLEAR_SURFACE || pgraph_pc_register_known(reg));
    if (reg>=NV097_SET_SURFACE_CLIP_HORIZONTAL && reg<=0x214) {
        set_surface(reg,word);
        history_record(PB_HISTORY_TARGET,reg,word,1);
        return;
    }
    if (fixed_transform_method(reg,word)) return;
    if (reg-0x300u<256u) RS(reg)=word;
    if (reg-0x1e40u<64u) {
        unsigned slot=(reg-0x1e40)/4;
        s_cmb_c[slot]=word;
        s_cmb_c_known|=(uint16_t)(1u<<slot);
    }
    if (reg-0xae0u<16u) {
        unsigned slot=(reg-0xae0)/4;
        s_gpu.texture_key[slot]=word;
        s_gpu.texture_key_known[slot]=1;
        return;
    }
    if (reg-0xa20u<16u || reg-0xaf0u<16u) {
        nv2a_vsh_constant_component(reg<0xaf0?59:58,(reg&15)/4,word);
        return;
    }
    switch (reg) {
    case NV097_SET_BEGIN_END: submit_primitive(word); break;
    case NV097_CLEAR_SURFACE: {
        int ok=route_guest_surface();
        history_record(PB_HISTORY_CLEAR,reg,word,ok);
        if (ok) pgraph_pc_clear(word);
        ++s_gpu.clears;
        ++pgraph_replay_counters()->count[PB_CLEARS];
        break;
    }
    case NV097_SET_FLIP_READ:
        s_gpu.flip_read=word;
        if (nv2a_flip_enabled()) nv2a_flip_set_read(word);
        break;
    case NV097_SET_FLIP_WRITE:
        s_gpu.flip_write=word;
        if (nv2a_flip_enabled()) nv2a_flip_set_write(word);
        break;
    case NV097_SET_FLIP_MODULO:
        s_gpu.flip_modulo=word;
        if (nv2a_flip_enabled()) nv2a_flip_set_modulo(word);
        break;
    case NV097_FLIP_INCREMENT_WRITE: finish_frame(); break;
    case NV097_FLIP_STALL: present_frame(); break;
    case NV097_SET_COLOR_CLEAR_VALUE: s_gpu.clear_color=word; break;
    case NV097_SET_BLEND_ENABLE: s_gpu.blend_enable=word; break;
    case NV097_SET_BLEND_EQUATION: s_gpu.blend_equation=word; break;
    case NV097_SET_BLEND_COLOR: s_gpu.blend_color=word; break;
    case NV097_SET_BLEND_FUNC_SFACTOR: s_gpu.blend_sfactor=word; break;
    case NV097_SET_BLEND_FUNC_DFACTOR: s_gpu.blend_dfactor=word; break;
    case NV097_SET_CONTROL0: s_gpu.control0=word; break;
    case 0x029c: s_gpu.fog_mode=word; break;
    case 0x02a0: s_gpu.fog_gen=word; break;
    case 0x02a4: s_gpu.fog_enable=word; break;
    case 0x02a8: s_gpu.fog_color=word; break;
    case 0x0300: s_gpu.alpha_test=word; break;
    case 0x030c: s_gpu.depth_test=word; break;
    case 0x033c: s_gpu.alpha_func=word; break;
    case 0x0340: s_gpu.alpha_ref=word; break;
    case 0x0354: s_gpu.depth_func=word; break;
    case 0x0358: s_gpu.color_mask=word; break;
    case 0x035c: s_gpu.depth_mask=word; break;
    case 0x09c0: case 0x09c4: memcpy(&s_gpu.fog_param[(reg-0x9c0)/4],&word,4); break;
    case 0x17c8: s_gpu.zpass_count=0; break;
    case 0x17cc: s_gpu.zpass_enable=word; break;
    case 0x17d0: write_report(word); break;
    case 0x17f8: s_gpu.clip_plane_mode=word; break;
    case 0x1d8c: s_gpu.zstencil_clear=word; break;
    case 0x1d98: s_gpu.clear_rect_h=word; s_gpu.clear_rect_known|=1; break;
    case 0x1d9c: s_gpu.clear_rect_v=word; s_gpu.clear_rect_known|=2; break;
    case 0x1e94: s_gpu.xf_mode=word; break;
    case 0x1e98: nv2a_vsh_set_cxt_write(word); break;
    case 0x1e9c: nv2a_vsh_set_load_slot(word); break;
    case 0x1ea0: nv2a_vsh_set_start_slot(word); break;
    case 0x1ea4: nv2a_vsh_set_constant_load(word); break;
    default:
        /* The survey counts registers outside the mesh tables even when
         * raster state (for example shadow comparison) consumed the word. */
        if (!imm_vertex_method(reg,word)) note_unhandled(reg,word);
    }
}
