/* Native Vulkan exhibition pass. Does not touch the title's graphics state.
 * Own work by djultra64. */
#include "pc_selector.h"
#include "pc_selector_shaders.h"

static pthread_mutex_t selector_lock=PTHREAD_MUTEX_INITIALIZER;
static PcSelector selector_snapshot;
static enum { LIST_OFF, LIST_PICKING, LIST_LEAVING, LIST_WAIT_TEAMS } selector_phase;
static _Atomic int selector_menu, selector_ready;
int pc_selector_ready(void) {return atomic_load(&selector_ready);}

void pc_selector_publish(const PcSelector *s)
{
    pthread_mutex_lock(&selector_lock);
    selector_phase=s?LIST_PICKING:LIST_OFF;
    if (s) selector_snapshot=*s;
    pthread_mutex_unlock(&selector_lock);
    atomic_store(&selector_menu,1);
}

/* Focus already belongs to the matchup when the final selection picture
 * is presented. The following picture initializes the controller panels
 * before the models arrive. Keep the last list and its original background
 * across that picture so neither the legacy grid nor unassigned pads flash. */
void pc_selector_faceoff(void)
{
    pthread_mutex_lock(&selector_lock);
    if (selector_phase==LIST_PICKING) selector_phase=LIST_LEAVING;
    pthread_mutex_unlock(&selector_lock);
}

typedef struct {
    PcVkTexture *image;
    VkDescriptorSet set;
} SelectorImage;

/* Layout shared with native-linux/tools/selector/lists.py. */
typedef struct {
    uint16_t x, y, width;
    int16_t bearing;
    uint16_t advance;
} SelectorGlyph;
typedef struct {
    char full[64], short_name[40], code[4];
    uint8_t score[4][4], flag;
} SelectorPlayer;
typedef struct {
    uint32_t magic, mask;
    SelectorGlyph glyph[256];
    SelectorPlayer player[PC_CUSTOM];
    char language[3][13][24];
} SelectorIndex;
_Static_assert(sizeof(SelectorIndex)==9504,"Unexpected player list format");
typedef struct {
    int last, step;
    uint64_t moved;
} SelectorScroll;

static struct {
    int initialized, failed, clipping, locale, has_background;
    SelectorScroll scroll[2];
    SelectorIndex data;
    unsigned flag_top[PC_CUSTOM], flag_rows[PC_CUSTOM];
    SelectorImage art;
    VkDescriptorSet bound;
    VkImage original;
    VkImageView view;
    VkDeviceMemory memory;
    VkDescriptorSet current;
    VkDescriptorSetLayout layout;
    VkDescriptorPool descriptors;
    VkSampler sampler;
    VkPipelineLayout pl;
    VkPipeline pipeline;
} selector;

static void selector_stop(void)
{
    atomic_store(&selector_ready,0);
    if (!selector.initialized) return;
    vkDestroyPipeline(vk.dev,selector.pipeline,NULL);
    vkDestroyPipelineLayout(vk.dev,selector.pl,NULL);
    vkDestroyDescriptorPool(vk.dev,selector.descriptors,NULL);
    vkDestroyDescriptorSetLayout(vk.dev,selector.layout,NULL);
    vkDestroySampler(vk.dev,selector.sampler,NULL);
    vkDestroyImageView(vk.dev,selector.view,NULL);
    if (selector.original) sn_destroy_image(vk.dev,selector.original,NULL);
    if (selector.memory) texture_memory_release(selector.memory);
    if (selector.art.image) pc_vk_texture_release(selector.art.image);
    memset(&selector,0,sizeof selector);
}
static int selector_set(VkImageView view,VkDescriptorSet *set)
{
    VkDescriptorSetAllocateInfo ai={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool=selector.descriptors; ai.descriptorSetCount=1; ai.pSetLayouts=&selector.layout;
    if (vkAllocateDescriptorSets(vk.dev,&ai,set)!=VK_SUCCESS) return 0;
    VkDescriptorImageInfo tex={selector.sampler,view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet=*set; write.descriptorCount=1; write.pImageInfo=&tex;
    write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    vkUpdateDescriptorSets(vk.dev,1,&write,0,NULL);
    return 1;
}
static int selector_resources(void)
{
#ifdef _WIN32
    const wchar_t *dir=_wgetenv(L"MAXSPIN_SELECTOR_A");
    wchar_t path[32768];
    if (!dir || !*dir || swprintf(path,32768,L"%ls/lists.bin",dir)<0) return 0;
    FILE *file=_wfopen(path,L"rb");
#else
    const char *dir=getenv("MAXSPIN_SELECTOR_A");
    char path[4096];
    if (!dir || !*dir || snprintf(path,sizeof path,"%s/lists.bin",dir)>=(int)sizeof path) return 0;
    FILE *file=fopen(path,"rb");
#endif
    if (!file) return 0;
    size_t size=1024u*1024*4;
    SelectorIndex *data=&selector.data;
    uint8_t *pixels=malloc(size);
    int ok=pixels && fread(data,sizeof *data,1,file)==1 && data->magic==0x3241534d &&
        data->mask<=65535 && fread(pixels,size,1,file)==1 && fgetc(file)==EOF && !ferror(file);
    fclose(file);
    for (int i=0;ok && i<PC_CUSTOM;i++) {
        const SelectorPlayer *p=&data->player[i];
        if (p->full[63] || p->short_name[39] || p->code[3]) ok=0;
        // The flags in the original atlas include different amounts of
        // transparent padding. Measure the content once, before uploading.
        if (p->flag==1) {
            int base=512+i%8*64+(512+(i/8+(i>=PC_WOMEN))*64)*1024;
            int top=64, bottom=-1;
            for (int y=0;y<64;y++) for (int x=0;x<64;x++)
                if (pixels[4*(base+y*1024+x)+3]>=128) {
                    if (y<top) top=y;
                    bottom=y;
                    break;
                }
            if (bottom<top) { ok=0; break; }
            selector.flag_top[i]=top;
            selector.flag_rows[i]=bottom+1-top;
        }
    }
    for (int i=0;i<3;i++) for (int j=0;j<13;j++)
        if (data->language[i][j][23]) ok=0;
    if (ok) {
        selector.art.image=pc_vk_texture_create(1024,1024,0x12,1);
        ok=selector.art.image && pc_vk_texture_update(selector.art.image,pixels,size,1)==1 &&
            selector_set(selector.art.image->view,&selector.art.set);
    }
    free(pixels);
    return ok;
}
static VkShaderModule selector_module(shaderc_shader_kind stage,const char *source)
{
    VkShaderModule result=VK_NULL_HANDLE;
    shaderc_compilation_result_t code=shaderc_compile_into_spv(vk.sc,source,strlen(source),
        stage,"player-select","main",NULL);
    if (code && shaderc_result_get_compilation_status(code)==shaderc_compilation_status_success) {
        VkShaderModuleCreateInfo ci={VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize=shaderc_result_get_length(code);
        ci.pCode=(const uint32_t*)shaderc_result_get_bytes(code);
        if (vkCreateShaderModule(vk.dev,&ci,NULL,&result)!=VK_SUCCESS) result=VK_NULL_HANDLE;
    } else if (code) LOG("selector shader: %s",shaderc_result_get_error_message(code));
    if (code) shaderc_result_release(code);
    return result;
}
#define SELECTOR_STAGES (VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT)
static int selector_start(void)
{
    selector.initialized=1;
    selector.scroll[0].last=selector.scroll[1].last=-1;
    const char *lang=getenv("RECOMP_LANGUAGE");
    selector.locale=lang && !strcmp(lang,"4") ? 1 : lang && !strcmp(lang,"3") ? 2 : 0;
    if (!vk.sc) return 0;
    VkSamplerCreateInfo si={VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter=si.minFilter=VK_FILTER_LINEAR;
    si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(vk.dev,&si,NULL,&selector.sampler)!=VK_SUCCESS) return 0;
    VkDescriptorSetLayoutBinding binding={0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL};
    VkDescriptorSetLayoutCreateInfo li={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount=1; li.pBindings=&binding;
    if (vkCreateDescriptorSetLayout(vk.dev,&li,NULL,&selector.layout)!=VK_SUCCESS) return 0;
    VkDescriptorPoolSize ps={VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,2};
    VkDescriptorPoolCreateInfo pool={VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets=2;pool.poolSizeCount=1;pool.pPoolSizes=&ps;
    if (vkCreateDescriptorPool(vk.dev,&pool,NULL,&selector.descriptors)!=VK_SUCCESS) return 0;
    VkPushConstantRange range={SELECTOR_STAGES,0,64};
    VkPipelineLayoutCreateInfo pi={VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pi.setLayoutCount=1;pi.pSetLayouts=&selector.layout;pi.pushConstantRangeCount=1;pi.pPushConstantRanges=&range;
    if (vkCreatePipelineLayout(vk.dev,&pi,NULL,&selector.pl)!=VK_SUCCESS) return 0;
    VkPipelineShaderStageCreateInfo shaders[2]={
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_VERTEX_BIT,
         .module=selector_module(shaderc_vertex_shader,selector_vert),.pName="main"},
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_FRAGMENT_BIT,
         .module=selector_module(shaderc_fragment_shader,selector_frag),.pName="main"}};
    VkPipelineVertexInputStateCreateInfo vi={VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia={VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    VkViewport vp={0,0,vk.tw,vk.th,0,1};
    VkRect2D sc={{0,0},{vk.tw,vk.th}};
    VkPipelineViewportStateCreateInfo viewport={VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount=viewport.scissorCount=1;viewport.pViewports=&vp;viewport.pScissors=&sc;
    VkPipelineRasterizationStateCreateInfo raster={VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.lineWidth=1;
    VkPipelineMultisampleStateCreateInfo ms={VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth={VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState attachment={.blendEnable=VK_TRUE,
        .srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA,.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE,.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorWriteMask=15};
    VkPipelineColorBlendStateCreateInfo blend={VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount=1;blend.pAttachments=&attachment;
    VkGraphicsPipelineCreateInfo ci={VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.stageCount=2;ci.pStages=shaders;ci.pVertexInputState=&vi;ci.pInputAssemblyState=&ia;
    ci.pViewportState=&viewport;ci.pRasterizationState=&raster;ci.pMultisampleState=&ms;
    ci.pDepthStencilState=&depth;ci.pColorBlendState=&blend;ci.layout=selector.pl;ci.renderPass=vk.pass;
    int ok=shaders[0].module && shaders[1].module &&
        vkCreateGraphicsPipelines(vk.dev,VK_NULL_HANDLE,1,&ci,NULL,&selector.pipeline)==VK_SUCCESS;
    for (unsigned i=0;i<2;i++) vkDestroyShaderModule(vk.dev,shaders[i].module,NULL);
    if (!ok || !image_make(vk.tw,vk.th,VK_FORMAT_R8G8B8A8_UNORM,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT,
        &selector.original,&selector.memory,&selector.view) ||
        !selector_set(selector.view,&selector.current) ||
        !selector_resources()) return 0;
    atomic_store(&selector_ready,1);
    LOG("[SELECTOR-A] Vulkan lists ready, mask=%04x locale=%d",selector.data.mask,selector.locale);
    return 1;
}

static void selector_quad(VkDescriptorSet set,float kind,float skew,float style,
                          float x,float y,float w,float h,float u,float v,float sw,float sh,
                          uint32_t argb)
{
    float p[16]={x,y,w,h,u,v,sw,sh,
        ((argb>>16)&255)/255.f,((argb>>8)&255)/255.f,(argb&255)/255.f,
        (argb>>24)/255.f,kind,skew,style,(float)selector.clipping};
    if (selector.bound!=set) {
        vkCmdBindDescriptorSets(vk.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,selector.pl,0,1,&set,0,NULL);
        selector.bound=set;
    }
    vkCmdPushConstants(vk.cmd,selector.pl,SELECTOR_STAGES,0,sizeof p,p);
    vkCmdDraw(vk.cmd,4,1,0,0);
}
enum {
    SEL_SOLID=2, SEL_RED, SEL_BLUE, SEL_METAL, SEL_IMAGE, SEL_GLYPH, SEL_ARROW
};
#define SEL_WHITE 0xffffffffu
#define SEL_GOLD  0xffffdf17u
static const char *selector_string(unsigned index)
{
    return selector.data.language[selector.locale][index];
}

static void selector_panel(int kind,float x,float y,float w,float h,float skew,uint32_t tint)
{
    selector_quad(selector.art.set,kind,skew,0,x+skew*.5f,y,w,h,0,0,0,0,tint);
}

static void selector_text(const char *label,float x,float y,float height,float max_width,
                          int centered,uint32_t color)
{
    const unsigned char *s=(const unsigned char *)label;
    float width=0;
    for (unsigned i=0;s[i];i++) width+=selector.data.glyph[s[i]].advance;
    if (width<=0) return;
    float sy=height/35.f, sx=fminf(sy,max_width/width);
    if (centered) x-=width*sx*.5f;
    for (;*s;s++) {
        const SelectorGlyph *g=&selector.data.glyph[*s];
        if (*s!=' ') {
            selector_quad(selector.art.set,SEL_GLYPH,sy*12,0,
                x+sx*g->bearing,y-29*sy,sx*g->width,sy*58,g->x,g->y,g->width,58,color);
        }
        x+=sx*g->advance;
    }
}

static const char *selector_name(const PcSelector *s,unsigned id,int full)
{
    if (id>=PC_CUSTOM)
        return selector_string(id==PC_CUSTOM && full && !s->mask?3:id-PC_CUSTOM);
    SelectorPlayer *p=&selector.data.player[id];
    return full?p->full:p->short_name;
}

static void selector_badge(unsigned id,float x,float y,float w)
{
    if (id==PC_CUSTOM) {
        selector_panel(SEL_SOLID,x+.32f*w,y-.14f*w,.34f*w,.95f*w,0,0xbb000000);
        selector_panel(SEL_SOLID,x,y+.17f*w,.97f*w,.32f*w,0,0xbb000000);
        selector_panel(SEL_SOLID,x+.38f*w,y-.09f*w,.22f*w,.84f*w,0,SEL_WHITE);
        selector_panel(SEL_SOLID,x+.06f*w,y+.22f*w,.86f*w,.21f*w,0,SEL_WHITE);
    } else if (id>=PC_CAREER) {
        selector_quad(selector.art.set,SEL_IMAGE,0,0,x,y-w*.19f,w,w,
                      id==PC_CAREER?576:640,768,64,64,SEL_WHITE);
    } else {
        float h=w*.6389f;
        const SelectorPlayer *p=&selector.data.player[id];
        if (!p->flag) {
            selector_text(p->code,x+w/2,y+h/2,12,w,1,SEL_WHITE);
            return;
        }
        if (p->flag==1) {
            float ratio=selector.flag_rows[id]/64.f;
            float fitted=fminf(w,h/ratio);
            x+=(w-fitted)*.5f;
            y+=(h-fitted*ratio)*.5f;
            w=fitted;
            h=fitted*ratio;
        }
        selector_panel(SEL_SOLID,x-1,y-1,w+2,h+2,0,0xaa000000);
        if (p->flag==2) {
            selector_panel(SEL_SOLID,x,y,w,h,0,SEL_WHITE);
            selector_panel(SEL_SOLID,x,y,w,h*2/3,0,0xff233965);
            selector_panel(SEL_SOLID,x,y,w,h/3,0,0xffbd1929);
        } else {
            selector_quad(selector.art.set,SEL_IMAGE,0,0,x,y,w,h,512+id%8*64,
                          512+(id/8+(id>=PC_WOMEN))*64+selector.flag_top[id],64,selector.flag_rows[id],SEL_WHITE);
        }
    }
}

static void selector_arrow(float x,float y,float size,int direction)
{
    selector_quad(selector.art.set,SEL_ARROW,0,direction,x-size/2,y-size/2,size,size,
                  0,0,0,0,SEL_GOLD);
}

/* A single comparison with shared row labels. The four columns of ratings
 * are read from each athlete's actual database record, in half-star units. */
static void selector_comparison(const PcSelector *s)
{
    selector_text("VS",638,193,35,98,1,SEL_WHITE);
    selector_panel(SEL_METAL,404,265,465,43,11,SEL_WHITE);
    selector_text(selector_string(5+s->category),641,286,24,376,1,SEL_WHITE);
    for (unsigned k=0;k<2;k++) {
        unsigned id=s->id[s->focus[k]];
        if (id<PC_CUSTOM)
            selector_text(selector.data.player[id].code,k?803:478,241,17,84,1,SEL_WHITE);
    }
    for (unsigned i=0;i<4;i++) {
        float x=404-2*i,y=310+45*i;
        selector_panel(SEL_SOLID,x,y,466,43,9,0xef110f16);
        selector_panel(SEL_RED,x,y,162,43,9,0x78ffffff);
        selector_panel(SEL_BLUE,x+304,y,162,43,9,0x78ffffff);
        selector_text(selector_string(9+i),x+237,y+21,19,129,1,SEL_WHITE);
        for (unsigned k=0;k<2;k++) {
            unsigned id=s->id[s->focus[k]];
            if (id>=PC_CUSTOM) {
                selector_text("-",x+85+k*304,y+20,21,28,1,0xafffffff);
                continue;
            }
            int value=selector.data.player[id].score[s->category][i];
            for (int j=0;j<5;j++,value-=2)
                selector_quad(selector.art.set,SEL_IMAGE,0,value==1,
                              x+14+k*304+j*29,y+7,28,28,512,768,16,16,
                              value>0?SEL_WHITE:0x49ffffff);
        }
    }
}

static void selector_column(const PcSelector *s,unsigned k,uint64_t now)
{
    unsigned id=s->id[k];
    int blue=k!=0, paint=blue?SEL_BLUE:SEL_RED;
    float x=blue?886:61;
    selector_panel(SEL_SOLID,x+3,174,305,51,14,0x99000000);
    selector_panel(paint,x,170,305,51,14,SEL_WHITE);
    selector_panel(SEL_SOLID,x+14,170,305,2,0,0xeefff1d2);
    selector_panel(SEL_SOLID,x+1,144,96,26,14,blue?0xff0a4892:0xff951607);
    const char *tag=s->human[k]?(k && s->human[0]?"2P":"1P"):"COM";
    selector_text(tag,x+55,157,20,77,1,SEL_WHITE);
    if (s->locked[k]) {
        selector_panel(SEL_SOLID,x+100,144,134,26,14,0xea111012);
        selector_text(selector_string(4),x+174,157,17,114,1,SEL_GOLD);
    }
    selector_badge(id,x+21,183,38);
    selector_text(selector_name(s,id,1),x+184,195,25,224,1,SEL_WHITE);

    int n=(int)s->count, focus=0;
    for (int i=0;i<n;i++) if (s->roster[i]==id) focus=i;
    SelectorScroll *scroll=&selector.scroll[k];
    if (focus!=scroll->last) {
        int d=focus-scroll->last;
        if (d==n-1) d=-1;
        if (d==1-n) d=1;
        scroll->step=scroll->last>=0 && (d==1 || d==-1)?d:0;
        scroll->moved=now;
        scroll->last=focus;
    }
    // Each controller has an independent scroll clock. Use the latest ID
    // for the header and stars even if several inputs arrive in one frame.
    float t=fminf(1.f,(float)(now-scroll->moved)/105.f);
    float offset=scroll->step*(1-t)*(1-t)*(1+2*t);
    int anchor=blue?1:4;
    float base=blue?895:48;
    selector_panel(SEL_SOLID,base,247,294,305,22,blue?0xb50a1a31:0xad46110b);
    selector_arrow(base+167,233,16,2);
    selector_arrow(base+141,566,16,3);
    selector.clipping=1;
    for (int i=-1;i<=8;i++) {
        unsigned entry=s->roster[(focus+n+i-anchor)%n];
        int selected=i==anchor;
        float r=i+offset;
        float left=base+19.6f-r*2.76f, top=247+38.27f*r;
        if (top+39<244 || top>555) continue;
        if (selected) {
            selector_panel(SEL_SOLID,left-8,top,311,39,7,0xa0000000);
            selector_panel(paint,left-11,top-2,311,39,7,SEL_WHITE);
            selector_panel(SEL_SOLID,left-4,top-2,311,1.6f,0,0xeefff1d2);
            selector_arrow(blue?left+325:left-27,top+17,25,blue);
        } else {
            selector_panel(SEL_SOLID,left+8,top+36,274,1,0,0x3affffff);
        }
        selector_badge(entry,left+18,top+9,28);
        selector_text(selector_name(s,entry,0),left+65,top+17.8f,selected?21.6f:18,
                      221,0,selected?SEL_GOLD:(i==7?0xbbffffff:0xeaffffff));
    }
    selector.clipping=0;
}
/* Two compact independent lists per team. Always show each partner's
 * selection, including when two local controllers move at the same time.
 * Ratings follow the most recent active player on each team. */
static void selector_doubles(const PcSelector *s)
{
    unsigned human=0;
    for (unsigned i=0;i<4;i++) {
        unsigned team=i/2, id=s->id[i], focus=0;
        int paint=team?SEL_BLUE:SEL_RED;
        float x=team?895:58, y=145+(i%2)*216;
        char tag[8]="COM";
        if (s->human[i]) snprintf(tag,sizeof tag,"%uP",++human);
        int active=s->focus[team]==i;
        selector_panel(SEL_SOLID,x,y+27,301,160,12,team?0xd4091c39:0xd44d110a);
        selector_panel(paint,x+5,y,292,34,10,active?SEL_WHITE:0xb0ffffff);
        selector_text(tag,x+52,y+16,18,64,1,SEL_WHITE);
        if (s->locked[i]) selector_text(selector_string(4),x+211,y+16,17,135,1,SEL_GOLD);
        for (unsigned j=0;j<s->count;j++) if (s->roster[j]==id) focus=j;
        for (int j=-1;j<=1;j++) {
            unsigned entry=s->roster[(focus+s->count+j)%s->count];
            float top=y+87+j*46;
            if (!j) {
                selector_panel(paint,x-2,top,311,45,9,SEL_WHITE);
                if (active) selector_arrow(team?x+329:x-19,top+22,22,team);
            }
            selector_badge(entry,x+18,top+13,29);
            selector_text(selector_name(s,entry,!j),x+61,top+21,j?18:21,229,0,
                          j?0xcaffffff:active?SEL_GOLD:SEL_WHITE);
        }
    }
}
#undef SEL_WHITE
#undef SEL_GOLD

static void selector_draw(void)
{
    if (!atomic_load(&selector_menu) || selector.failed || !vk.frame_open || held.active) return;
    if (!selector.initialized && !selector_start()) {
        LOG("[SELECTOR] unavailable library or Vulkan resources");
        selector.failed=1;
        return;
    }
    PcSelector state;
    pthread_mutex_lock(&selector_lock);
    state=selector_snapshot;
    int visible=selector_phase!=LIST_OFF;
    int reuse=selector_phase==LIST_WAIT_TEAMS;
    if (selector_phase==LIST_LEAVING) selector_phase=LIST_WAIT_TEAMS;
    else if (reuse) selector_phase=LIST_OFF;
    pthread_mutex_unlock(&selector_lock);
    if (reuse && getenv("TOPSPIN_SCENE_TRACE"))
        LOG("[SELECTOR] last list presentation=%llu",(unsigned long long)(rt_presents+1));
    int valid=visible && (!reuse || selector.has_background) && (state.sides==2 || state.sides==4) &&
        state.mask==(state.women?0:selector.data.mask) && state.count>=19 && state.count<=35;
    for (unsigned i=0;valid && i<state.sides;i++) valid=state.id[i]<=PC_RANDOM;
    for (unsigned i=0;valid && i<2;i++) valid=state.focus[i]<state.sides;
    if (!valid) {
        selector.has_background=0;
        selector.scroll[0].last=selector.scroll[1].last=-1;
        return;
    }
    pass_end();
    if (!reuse) {
        VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT;
        image_layout(vk.cmd,vk.color,aspect,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        image_layout(vk.cmd,selector.original,aspect,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy region={.srcSubresource={aspect,0,0,1},.dstSubresource={aspect,0,0,1},.extent={vk.tw,vk.th,1}};
        vkCmdCopyImage(vk.cmd,vk.color,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,selector.original,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
        image_layout(vk.cmd,selector.original,aspect,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        image_layout(vk.cmd,vk.color,aspect,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        selector.has_background=1;
    }
    VkRenderPassBeginInfo pass={VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass=vk.pass; pass.framebuffer=vk.fb; pass.renderArea.extent=(VkExtent2D){vk.tw,vk.th};
    vkCmdBeginRenderPass(vk.cmd,&pass,VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(vk.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,selector.pipeline);
    selector.bound=VK_NULL_HANDLE;
    selector_quad(selector.current,0,0,0,0,0,1280,720,0,0,0,0,0xffffffff);
    selector_quad(selector.art.set,1,0,0,0,0,1280,720,0,0,0,0,0xffffffff);
    if (state.sides==4) {
        selector_doubles(&state);
    } else {
        uint64_t now=GetTickCount64();
        selector_column(&state,0,now);
        selector_column(&state,1,now);
    }
    selector_comparison(&state);
    vkCmdEndRenderPass(vk.cmd);
    vk.bound_pipe=VK_NULL_HANDLE;vk.bound_set=VK_NULL_HANDLE;vk.scissor_dirty=1;
}
#undef SELECTOR_STAGES
