/* Exercise Game's real producers on a private, synthetic memory image.
 * Reference pixels come from the immediate triangle in this same process.
 * Own work: djultra64. */
static void rig_word(uint32_t offset,uint32_t value) { memcpy(backing+offset,&value,4); }
static uint32_t rig_read(uint32_t offset) { uint32_t v; memcpy(&v,backing+offset,4); return v; }
static void rig_matrix(uint32_t offset,float x,float y,float z)
{
    const float matrix[]={1,0,0,0,0,1,0,0,0,0,1,0,x,y,z,1};
    memcpy(backing+offset,matrix,64);
}

static void rig_vertices(uint32_t base,const PcSceneState *state)
{
    const char *file=getenv("MAXSPIN_TEST_GAME_IMAGE");
    if (!file || !*file) return;
    const unsigned initial=generated_programs();
    FILE *game=fopen(file,"rb");
    if (!game) abort();
    /* Load three private programs by offset. Never link them into a test. */
    static const long offsets[]={0x2c2470,0x2c6880,0x2cb688};
    uint32_t columns[]={0,12,24,32,44};
    for (unsigned i=0;i<16;++i) {
        backing[0x12400+i]=(uint8_t)i;
        rig_word(0x12600+16*i+0x14,0);
        rig_word(0x12600+16*i+0x18,i<5?columns[i]:0);
        rig_word(0x12600+16*i+0x1c,i>=5?2:i==4?0x42:i==2?0x22:0x32);
    }
    rig_word(0x1bb8d0,60);
    rig_word(0x1bb8d4,4);
    rig_word(0x1bb8d8,0x12a00);
    rig_word(0x12a04,0x13fc0);
    for (unsigned i=0;i<3;++i) {
        float vertex[15]={0};
        memcpy(vertex,positions[i],12);
        vertex[8]=vertex[9]=vertex[10]=0.25f;
        for (unsigned k=0;k<4;++k) vertex[11+k]=(float)(8+3*k);
        memcpy(backing+0x14000+60*i,vertex,60);
    }
    uint32_t tail=0;
    uint32_t next=topspin_scene_streams(base+0x20000,0x12600,0x12400,1,1,&tail);
    if (!next || tail!=0x12600) abort();
    scene_run(0x20000,next-base);
    const float ones[]={1,1,1,1},zero[]={0,0,0,0};
    nv2a_vsh_set_constant(58,ones);
    nv2a_vsh_set_constant(59,zero);
    nv2a_vsh_set_constant(96,ones);
    for (unsigned i=0;i<4;++i) {
        float basis[]={0,0,0,0};
        basis[i]=1;
        nv2a_vsh_set_constant(97+i,basis);
    }
    method(NV097_SET_TRANSFORM_EXECUTION_MODE,2);
    const unsigned short idx[]={0,1,2};
    memcpy(backing+0x12000,idx,sizeof idx);
    for (unsigned count=2;count<=4;++count) {
        uint32_t header;
        if (fseek(game,offsets[count-2],SEEK_SET) || fread(&header,4,1,game)!=1 ||
            (header&65535)!=0x2078 || header>>16!=13+5*count) abort();
        const unsigned words=(header>>16)*4;
        if (fread(backing+0x18000,4,words,game)!=words) abort();
        unsigned encoded=0;
        for (unsigned j=0;j<words;) {
            const unsigned block=words-j>32?32:words-j;
            rig_word(0x19000+4*encoded++,(block<<18)|0xb00);
            memcpy(backing+0x19000+4*encoded,backing+0x18000+j*4,4*block);
            encoded+=block;
            j+=block;
        }
        if (topspin_scene_program(base+0x20000,0,0x19000,encoded-1,1)) SCENE_FAIL();
        uint32_t slot=count==3?4:0;
        next=topspin_scene_program(base+0x20000,slot,count==3?0x19000:0x18000,
                                   count==3?encoded:words,count==3);
        if (!next || !topspin_scene_select(next,slot)) abort();
        memset(backing+0x18000,0,0x2000);
        const unsigned bound=rig_read(0x20000)==pc_scene_marker(PC_SCENE_BIND,2);
        if (getenv("MAXSPIN_TEST_PREPARED_MATCH") && !bound) SCENE_FAIL();
        if (next!=base+0x2000c || (!bound && rig_read(0x20000)!=pc_scene_marker(PC_SCENE_KEY,2))) SCENE_FAIL();
        scene_run(0x20000,0x20008);
        if (!fixture_stream_pending()) SCENE_FAIL();
        scene_run(0x20008,next-base+8);
        unsigned before=draw_count(),cpu=evaluated,meshes=mesh_draws;
        if (!pc_vk_clear(NULL,PC_VK_CLEAR_COLOR,0xff000000,1,0)) abort();
        PcSceneState stream=*state;
        stream.stream=0x12a00;
        stream.stride=60;
        next=topspin_scene_draw(base+0x20000,5,3,0x12000,&stream,PC_SCENE_RESERVE);
        uint8_t saved_vertices[180];
        memcpy(saved_vertices,backing+0x14000,sizeof saved_vertices);
        memset(backing+0x14000,0,sizeof saved_vertices);
        if (next!=base+0x2000c || rig_read(0x20000)!=pc_scene_marker(PC_SCENE_KEY,2)) abort();
        memset(backing+0x12000,0,sizeof idx);
        memset(backing+0x2000c,0xcc,128);
        scene_run(0x20000,0x20004);
        scene_run(0x20004,0x20008);
        if (!fixture_stream_pending() || draw_count()!=before) SCENE_FAIL();
        scene_run(0x20008,next-base);
        memcpy(backing+0x12000,idx,sizeof idx);
        memcpy(backing+0x14000,saved_vertices,sizeof saved_vertices);
        if (evaluated!=cpu || mesh_draws!=meshes+1) SCENE_FAIL();
        image("GPU weighted triangle",before);
    }
    method(NV097_SET_TRANSFORM_EXECUTION_MODE,0);
    fclose(game);
    const unsigned compiled=generated_programs()-initial;
    printf("GPU weighted triangles vertex translations=%u\n",compiled);
    if (getenv("MAXSPIN_TEST_PREPARED_MATCH") && compiled) SCENE_FAIL();
}

static void rig_hierarchy(void)
{
    const unsigned actor=0x60000,tree=0x61000,tracks=0x62000,map=0x63000,world=0x64000;
    const unsigned matrices=0x70000,positions_at=0x80000,rotations=0x84000,parents=0x88000;
    const unsigned figure=0x90000,bind=0x91000;
    const float axis_y[]={0,1,0,0},id[]={0,0,0,1},shift[]={1,0,0};
    rig_word(actor+0xb0,tree);rig_word(tree+0x58,parents);
    rig_word(tracks,positions_at);rig_word(tracks+8,rotations);
    rig_matrix(world,0,0,0);rig_matrix(world+64,100,2,-5);
    rig_word(actor+0x54,matrices);rig_word(actor+0xfc,figure);
    rig_word(actor+0x104,map);rig_word(figure+16,bind);
    PcPoseExit tail;
    for (unsigned j=0;j<312;++j) {
        const uint16_t slot=j==2?65535:311-j;
        memcpy(backing+map+2*j,&slot,2);
        rig_word(parents+4*j,j-1);
        memcpy(backing+positions_at+12*j,shift,12);
        memcpy(backing+rotations+16*j,j==1?axis_y:id,16);
        rig_matrix(bind+96*j,4,0,0);
    }
    rig_word(parents+4*311,311);
    if (topspin_scene_hierarchy(actor,tracks,world,312,0,&tail) || rig_read(world+128)) SCENE_FAIL();
    rig_word(parents+4*311,310);
    if (!topspin_scene_hierarchy(actor,tracks,world,312,0,&tail) ||
        !topspin_scene_remap(actor,world+64,312,0,&tail)) abort();
    for (unsigned j=0;j<312;++j) {
        const float *r=(const float *)(backing+matrices+(311-j)*64);
        if (j==2) { if (r[15]!=0) SCENE_FAIL(); continue; }
        if (r[12]!=(j?98.0f-(float)j:104.0f) || r[13]!=2 || r[14]!=-5) SCENE_FAIL();
    }
    if (!topspin_scene_remap(actor,world+64,312,1,NULL) ||
        memcmp(backing+matrices,backing+world+312*64,64)) SCENE_FAIL();
    if (!topspin_scene_rotation(0x18537c,matrices,rotations+16,0) ||
        !topspin_scene_compose(0x64563,matrices,matrices,world+64,&tail) ||
        tail.value[2][0]!=-1 || tail.value[5][0]!=100) SCENE_FAIL();
    /* Branches attached to the scene and to an earlier parent. */
    rig_word(parents+4*2,UINT32_MAX); rig_word(parents+4*3,0);
    if (!topspin_scene_hierarchy(actor,tracks,world,4,1,&tail) ||
        ((float *)(backing+world+3*64))[12]!=1 ||
        ((float *)(backing+world+4*64))[12]!=101) SCENE_FAIL();
}

static void scene_rig(void)
{
    rig_hierarchy();
    const uint32_t base=0x80000000u,manager=0x30000,src=0x40000,dst=0x50000;
    const uint32_t world=0x38000,renderer=0x30200,slots=0x30400,ids=0x30600;
    const uint32_t put=base+0x20000;
    PcPoseExit tail;
    rig_word(manager+0xc0,312);rig_word(manager+0xc4,src);
    rig_word(manager+0xc8,312);rig_word(manager+0xcc,dst);
    for (unsigned i=0;i<312;++i) rig_matrix(src+64*i,(float)i,3,7);
    rig_matrix(world,-4,5,-9);
    if (!topspin_scene_pose(manager,world,PC_POSE_WORLD,&tail)) abort();
    for (unsigned i=0;i<312;++i) {
        const float *row=(const float *)(backing+dst+64*i);
        if (row[3]!=(float)i-4 || row[7]!=8 || row[11]!=-2 || row[15]!=1) SCENE_FAIL();
    }
    if (tail.value[5][0]!=307 || tail.value[5][2]!=-2) SCENE_FAIL();
    rig_word(manager+0xc8,311);
    if (topspin_scene_pose(manager,world,PC_POSE_WORLD,&tail)) SCENE_FAIL();
    rig_word(manager+0xc8,312);
    if (!topspin_scene_pose(manager,0,PC_POSE_LOCAL,&tail) ||
        !topspin_scene_pose(manager,0,PC_POSE_IN_PLACE,&tail) ||
        memcmp(backing+src,backing+dst,312*64)) SCENE_FAIL();

    /* Resolve non-consecutive joint hashes and a missing attachment. */
    rig_word(0x31020,0x31100);rig_word(0x31024,1);rig_word(0x31100,0x31200);
    rig_word(0x31200,0x31300);rig_word(0x31204,2);
    rig_word(0x31300,135);rig_word(0x31304,0x3e800000);
    rig_word(0x31308,246);rig_word(0x3130c,0x3f400000);
    rig_word(0x31400,135);rig_word(0x31414,246);
    if (!topspin_scene_points(0x31000,0x31500,src,0x31400,2) ||
        rig_read(0x31500)!=0x3f400000 ||
        topspin_scene_points(0x31000,0x31500,src,0x31400,1) ||
        rig_read(0x31500)!=0x3f400000) SCENE_FAIL();

    const uint16_t map[]={311,0,157,78};
    const int16_t registers[]={8,11,14,17};
    memcpy(backing+ids,map,8);memcpy(backing+slots,registers,8);
    for (unsigned j=0;j<4;++j) rig_matrix(src+64*map[j],j?-1:3,0,0);
    if (!topspin_scene_pose(manager,0,PC_POSE_LOCAL,&tail)) abort();
    rig_word(renderer+0x58,slots);rig_word(0x1b9440,put);rig_word(0x1b9444,put+8);
    if (topspin_scene_palette(renderer,dst,ids,4) || rig_read(0x1b9440)!=put) SCENE_FAIL();
    rig_word(0x1b9444,put+1024);
    if (topspin_scene_palette(renderer,dst,ids,4)!=dst+64*78) abort();
    const uint32_t end=rig_read(0x1b9440)-base;
    if (end!=0x20000+54*4) abort();
    memset(backing+dst,0,312*64);
    uint32_t revision,after;
    nv2a_vsh_constants(&revision);
    scene_run(0x20000,end-4);
    nv2a_vsh_constants(&after);
    if (after!=revision) SCENE_FAIL();
    scene_run(end-4,end);
    const float *rows=nv2a_vsh_constants(&after);
    if (after!=revision+48 || rows[104*4+3]!=3 || rows[113*4+3]!=-1) SCENE_FAIL();
    for (unsigned i=0;i<12;++i) if (backing[0x1bbc57+8+i]!=1) SCENE_FAIL();
    const uint32_t invalid[27]={0,104,[14]=191};
    if (pc_scene_execute(PC_SCENE_PALETTE,invalid,27)) SCENE_FAIL();
    nv2a_vsh_constants(&after);
    if (after!=revision+48) SCENE_FAIL();
    PcSceneState state={.actor=manager,.mesh=1};
    const uint32_t needed=topspin_scene_reserve(5,6000,0x40000);
    if (needed<=PC_SCENE_RESERVE || topspin_scene_reserve(5,6000,0x1000)!=PC_SCENE_RESERVE ||
        topspin_scene_draw(put,5,6000,src,&state,PC_SCENE_RESERVE) ||
        topspin_scene_draw(put,5,6000,src,&state,needed)!=put+4*needed) SCENE_FAIL();
    topspin_scene_delivery();
    rig_vertices(base,&state);
    printf("%s full rig, attachment, remap, atomic palette and 6000 indices\n",failures?"FAIL":"PASS");
}
