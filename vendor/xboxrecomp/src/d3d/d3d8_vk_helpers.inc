/* Helper threads and held-back draw commands. Own work: djultra64.
 *
 * A scene that shows something for the first time needs its shaders compiled,
 * its pipelines created and its textures decoded within one picture. On the
 * executor, one after another, that kept a picture on screen for up to half a
 * second. Helpers do these jobs side by side while the executor goes on with
 * the picture. The picture is only submitted once all of them are finished.
 * What a helper could not make is made again on the executor, and where that
 * fails too the draw gets the same substitute as without helpers.
 *
 * The draw commands cannot name a pipeline that does not exist yet. From the
 * first missing one, they are held back in a list, which is recorded into the
 * command buffer in its order when the jobs are done (draws_release). Code
 * that knows nothing of the list takes the command buffer with draw_cmd(),
 * which releases the list first. Without a missing pipeline there is no list
 * and commands are recorded directly. */

typedef struct HelpJob {
    void (*run)(struct HelpJob *);
    struct HelpJob *next;
    int done;                           /* help.lock */
} HelpJob;

enum { HELP_MOST = 6 };
static struct {
    pthread_mutex_t lock;
    pthread_cond_t work, done;
    HelpJob *head, *tail;               /* first in, first out: a job may wait for an earlier one */
    unsigned threads, running;
    int stopping;
} help = { .lock = PTHREAD_MUTEX_INITIALIZER, .work = PTHREAD_COND_INITIALIZER,
           .done = PTHREAD_COND_INITIALIZER };

/* With help.lock held. */
static HelpJob *help_take(void)
{
    HelpJob *job = help.head;
    if (job) {
        help.head = job->next;
        if (!help.head) help.tail = NULL;
        help.running++;
    }
    return job;
}

static void help_run(HelpJob *job)
{
    pthread_mutex_unlock(&help.lock);
    job->run(job);
    pthread_mutex_lock(&help.lock);
    job->done = 1;
    help.running--;
    pthread_cond_broadcast(&help.done);
}

static void *help_thread(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&help.lock);
    while (!help.stopping) {
        HelpJob *job = help_take();
        if (job) help_run(job);
        else pthread_cond_wait(&help.work, &help.lock);
    }
    pthread_mutex_unlock(&help.lock);
    return NULL;
}

/* Half of the machine at most: the title, its sound and the executor go on
 * meanwhile. TOPSPIN_HELPERS=0 keeps every job on the executor. */
static void help_start(void)
{
    const char *setting = getenv("TOPSPIN_HELPERS");
    long cpus, wanted;
    pthread_attr_t attr;
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    cpus = (long)info.dwNumberOfProcessors;
#else
    cpus = sysconf(_SC_NPROCESSORS_ONLN);
    /* Signals belong to the threads that expect them. Faults stay visible. */
    sigset_t blocked, before;
    sigfillset(&blocked);
    sigdelset(&blocked, SIGSEGV); sigdelset(&blocked, SIGBUS); sigdelset(&blocked, SIGILL);
    sigdelset(&blocked, SIGFPE); sigdelset(&blocked, SIGABRT); sigdelset(&blocked, SIGTRAP);
#endif
    wanted = setting && *setting ? strtol(setting, NULL, 10) : cpus / 2;
    if (wanted > HELP_MOST) wanted = HELP_MOST;
    if (wanted < 1 || help.threads || pthread_attr_init(&attr)) return;
    /* The shader compiler recurses; do not depend on the platform's default. */
    pthread_attr_setstacksize(&attr, 8u << 20);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
#ifndef _WIN32
    const int masked = !pthread_sigmask(SIG_SETMASK, &blocked, &before);
#endif
    while (help.threads < (unsigned)wanted) {
        pthread_t thread;
        if (pthread_create(&thread, &attr, help_thread, NULL)) break;
        help.threads++;
    }
#ifndef _WIN32
    if (masked) pthread_sigmask(SIG_SETMASK, &before, NULL);
#endif
    pthread_attr_destroy(&attr);
    LOG("%u helper threads for shaders, pipelines and textures", help.threads);
}

static void help_add(HelpJob *job)
{
    job->next = NULL;
    job->done = 0;
    pthread_mutex_lock(&help.lock);
    if (help.tail) help.tail->next = job;
    else help.head = job;
    help.tail = job;
    pthread_cond_signal(&help.work);
    pthread_mutex_unlock(&help.lock);
}

/* Whoever waits does other jobs meanwhile: the executor for the picture, and
 * a helper whose pipeline needs a shader that another one is compiling. Only
 * pipelines wait, and only for shaders added before them, which some thread
 * has then taken and will finish: shaders wait for nothing. Zero once shutdown
 * has begun: no new job is started then, and this one may never be done. */
static int help_wait(HelpJob *job)
{
    pthread_mutex_lock(&help.lock);
    while (!job->done && !help.stopping) {
        HelpJob *other = help_take();
        if (other) help_run(other);
        else pthread_cond_wait(&help.done, &help.lock);
    }
    const int done = job->done;
    pthread_mutex_unlock(&help.lock);
    return done;
}

/* No helper may be inside the driver when the process goes away. Queued jobs
 * are not started any more: the picture they belong to is never submitted. */
static void help_stop(ULONGLONG deadline)
{
    if (!help.threads || !shutdown_lock_until(&help.lock, deadline)) return;
    help.stopping = 1;
    pthread_cond_broadcast(&help.work);
    pthread_cond_broadcast(&help.done);
    while (help.running && GetTickCount64() < deadline) {
        pthread_mutex_unlock(&help.lock);
        Sleep(1);
        if (!shutdown_lock_until(&help.lock, deadline)) return;
    }
    pthread_mutex_unlock(&help.lock);
}

/* ── Held-back draw commands ───────────────────────────────────────────── */

typedef enum { HELD_PASS, HELD_PASS_END, HELD_VIEWPORT, HELD_SCISSOR, HELD_PIPELINE, HELD_SET,
               HELD_BIAS, HELD_BLEND, HELD_STENCIL, HELD_VERTICES, HELD_INDICES, HELD_DRAW,
               HELD_DRAW_INDEXED, HELD_CLEAR, HELD_CLEAR_COLOR, HELD_CLEAR_DEPTH, HELD_COPY,
               HELD_BLIT, HELD_MEMORY_BARRIER, HELD_IMAGE_BARRIER, HELD_TIMESTAMP } HeldKind;
/* The pipeline of the next draws. While a helper is making one, the address of
 * its job stands for it. An improved outline can need two draws, and both only
 * replace the ordinary one together. If any part cannot be had, the first draw
 * takes `ordinary` and the second one is left out. */
typedef struct {
    VkPipeline pipe, other;             /* other: of the second draw, if there is one */
    VkRenderPass pass;                  /* what `ordinary` is made for; none: no substitute */
    PipeKey ordinary;
    uint32_t plain;                     /* fixed program if the shader of `ordinary` failed, 0: refuse */
    int second;
} HeldPipeline;
typedef struct {
    HeldKind kind;
    union {
        /* Only between_mark writes the owners in the kept list. The
         * original draw uses just the Vulkan arguments, as before. */
        struct { VkRenderPass pass; VkFramebuffer fb; VkRect2D area; RtColor *target; RtDepth *packed;
                 VkImageView color, depth; } pass;
        VkViewport viewport;
        VkRect2D scissor;
        HeldPipeline pipeline;
        struct { VkPipelineLayout layout; VkDescriptorSet set; uint32_t count, offsets[3], id, use, state; } set;
        struct { float constant, slope; } bias;
        float blend[4];
        uint32_t stencil[3];            /* reference, compare mask, write mask */
        struct { VkBuffer buf; VkDeviceSize at; } buffer;
        struct { uint32_t count, instances, tags; } draw;
        struct { uint32_t count; VkClearAttachment att[2]; VkClearRect rect; } clear;
        struct { VkImage image; VkClearColorValue value; } color;
        struct { VkImage image; VkClearDepthStencilValue value; } depth;
        struct { VkImage from, to; VkImageCopy region; RtColor *feedback; } copy;
        struct { VkImage from, to; VkImageBlit region; } blit;
        struct { VkPipelineStageFlags from, to; VkMemoryBarrier barrier; } memory;
        VkImageMemoryBarrier image;
        struct { VkQueryPool pool; uint32_t query; } stamp;
    } u;
} HeldCommand;
static struct {
    HeldCommand *list;
    size_t count, cap;
    int active;
    int skip;                           /* the pipeline last recorded has no replacement */
} held;

/* What a draw samples, if any of it is a surface that draws write: the image
 * of each such stage, and all it takes to bind another one in its place. */
typedef struct {
    VkImage img[STAGES];
    VkImageView view[STAGES];
    VkSampler sampler[STAGES];
} KeptUse;

/* What a draw does with its target. KEPT_WHOLE: it writes the color of every
 * pixel, whatever that was before. */
enum { KEPT_COLOR = 1, KEPT_ZTEST = 2, KEPT_ZWRITE = 4, KEPT_STENCIL = 8, KEPT_WHOLE = 16 };

/* The commands of the current picture, kept for a second picture halfway to
 * the previous one (d3d8_vk_between.inc). Off unless the host asks for it. */
static struct {
    HeldCommand *list;
    KeptUse *uses;
    uint32_t uses_n, uses_cap;
    uint32_t use, state;                /* of the draw being recorded; use counts from 1, 0: none */
    int whole;                          /* it is a rectangle over all of the target */
    size_t count, cap;
    size_t end, staged;                 /* where the title's picture was finished and staged; 0: not yet */
    int wanted, begun, first, on;       /* first: nothing of this picture was submitted yet */
    uint32_t passes;                    /* gpu_work.passes when the recording began */
    const char *broken;                 /* why the list cannot be used, or NULL */
    uint32_t id;                        /* PcVkMesh.replay_id of the draw being recorded */
} kept;

/* The caller fills the active member in place. Failure abandons only the
 * optional second picture. The original can still be submitted or held. */
static HeldCommand *kept_slot(void)
{
    if (kept.count == kept.cap) {
        const size_t cap = kept.cap ? kept.cap * 2 : 8192;
        HeldCommand *grown = realloc(kept.list, cap * sizeof *grown);
        if (!grown) {
            kept.on = 0;
            kept.broken = "no memory";
            return NULL;
        }
        kept.list = grown;
        kept.cap = cap;
    }
    return &kept.list[kept.count++];
}

/* Which surfaces the draw samples, for its set command. */
static void kept_sampled(const VkImageView views[STAGES], const VkSampler samplers[STAGES])
{
    KeptUse now = {0};
    int any = 0;
    for (unsigned i = 0; i < STAGES; ++i) {
        const VkTex *t = vk.tex[i];
        now.view[i] = views[i];
        now.sampler[i] = samplers[i];
        if (!t || !t->borrowed) continue;
        now.img[i] = t->img;
        any |= t->img != VK_NULL_HANDLE;
    }
    if (!any) return;
    for (uint32_t i = kept.uses_n; i > 0 && kept.uses_n - i < 8; --i)
        if (!memcmp(&kept.uses[i - 1], &now, sizeof now)) {
            kept.use = i;
            return;
        }
    if (kept.uses_n == kept.uses_cap) {
        const uint32_t cap = kept.uses_cap ? kept.uses_cap * 2 : 256;
        KeptUse *grown = realloc(kept.uses, cap * sizeof *grown);
        if (!grown) {
            kept.on = 0;
            kept.broken = "no memory";
            return;
        }
        kept.uses = grown;
        kept.uses_cap = cap;
    }
    kept.uses[kept.uses_n++] = now;
    kept.use = kept.uses_n;
}

/* The copy a draw samples of a surface that is being drawn: refreshed twice in
 * a recording, its earlier content is gone when the draws are used again. */
static void kept_copy(uint64_t *recording)
{
    if (kept.on && *recording == vk.frame) kept.broken = "surface copied twice";
    *recording = vk.frame;
}

/* A picture has to fit in one recording to be drawn again from it. */
static void kept_start(void)
{
    kept.on = 1;
    kept.count = kept.end = kept.staged = 0;
    kept.uses_n = kept.use = kept.state = 0;
    kept.whole = 0;
    kept.broken = NULL;
}

static void kept_recording(void)
{
    kept.on = 0;
    kept.broken = kept.wanted ? "picture divided" : "not kept";
    kept.first = !kept.begun;
    kept.passes = gpu_work.passes;
    if (kept.wanted && kept.first) kept_start();
    kept.begun = 1;
}

static void draws_release(void);
static VkPipeline held_pipeline(const HeldPipeline *p);

/* The draw command buffer, for everything but the functions below. */
static VkCommandBuffer draw_cmd(void)
{
    if (held.active) draws_release();
    return vk.cmd;
}

/* The next free place, or NULL if the command goes straight to vk.cmd. Out of
 * memory the list is released early, which is only slower. */
static HeldCommand *held_slot(void)
{
    if (!held.active) return NULL;
    if (held.count == held.cap) {
        const size_t cap = held.cap ? held.cap * 2 : 4096;
        HeldCommand *grown = realloc(held.list, cap * sizeof *grown);
        if (!grown) {
            draws_release();
            return NULL;
        }
        held.list = grown;
        held.cap = cap;
    }
    return &held.list[held.count++];
}

#include "pc_match_vk.inc"

static void held_record(const HeldCommand *c)
{
    /* Transfer, synchronization and timing commands are shared. All
     * graphics commands, including deferred and replay draws, go together. */
    if (match_vk.enabled && c->kind <= HELD_CLEAR) {
        match_record(c);
        return;
    }
    switch (c->kind) {
    case HELD_PASS: {
        VkRenderPassBeginInfo rp = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
        rp.renderPass = c->u.pass.pass;
        rp.framebuffer = c->u.pass.fb;
        rp.renderArea = c->u.pass.area;
        vkCmdBeginRenderPass(vk.cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
        break;
    }
    case HELD_PASS_END: vkCmdEndRenderPass(vk.cmd); break;
    case HELD_VIEWPORT: vkCmdSetViewport(vk.cmd, 0, 1, &c->u.viewport); break;
    case HELD_SCISSOR: vkCmdSetScissor(vk.cmd, 0, 1, &c->u.scissor); break;
    case HELD_PIPELINE: {
        const VkPipeline pipe = held_pipeline(&c->u.pipeline);
        held.skip = !pipe;
        if (pipe) vkCmdBindPipeline(vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        break;
    }
    case HELD_SET:
        vkCmdBindDescriptorSets(vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, c->u.set.layout, 0, 1, &c->u.set.set,
                                c->u.set.count, c->u.set.count ? c->u.set.offsets : NULL);
        break;
    case HELD_BIAS: vkCmdSetDepthBias(vk.cmd, c->u.bias.constant, 0.0f, c->u.bias.slope); break;
    case HELD_BLEND: vkCmdSetBlendConstants(vk.cmd, c->u.blend); break;
    case HELD_STENCIL:
        vkCmdSetStencilReference(vk.cmd, VK_STENCIL_FACE_FRONT_AND_BACK, c->u.stencil[0]);
        vkCmdSetStencilCompareMask(vk.cmd, VK_STENCIL_FACE_FRONT_AND_BACK, c->u.stencil[1]);
        vkCmdSetStencilWriteMask(vk.cmd, VK_STENCIL_FACE_FRONT_AND_BACK, c->u.stencil[2]);
        break;
    case HELD_VERTICES: vkCmdBindVertexBuffers(vk.cmd, 0, 1, &c->u.buffer.buf, &c->u.buffer.at); break;
    case HELD_INDICES: vkCmdBindIndexBuffer(vk.cmd, c->u.buffer.buf, c->u.buffer.at, VK_INDEX_TYPE_UINT16); break;
    case HELD_DRAW: if (!held.skip) vkCmdDraw(vk.cmd, c->u.draw.count, c->u.draw.instances, 0, 0); break;
    case HELD_DRAW_INDEXED: if (!held.skip) vkCmdDrawIndexed(vk.cmd, c->u.draw.count, 1, 0, 0, 0); break;
    case HELD_CLEAR: vkCmdClearAttachments(vk.cmd, c->u.clear.count, c->u.clear.att, 1, &c->u.clear.rect); break;
    case HELD_CLEAR_COLOR: {
        const VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        /* As rt_clear_new, the only caller: no earlier content is replaced. */
        (vkCmdClearColorImage)(vk.cmd, c->u.color.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               &c->u.color.value, 1, &all);
        break;
    }
    case HELD_CLEAR_DEPTH: {
        const VkImageSubresourceRange all = { VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1, 0, 1 };
        vkCmdClearDepthStencilImage(vk.cmd, c->u.depth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    &c->u.depth.value, 1, &all);
        break;
    }
    case HELD_COPY:
        vkCmdCopyImage(vk.cmd, c->u.copy.from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       c->u.copy.to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c->u.copy.region);
        break;
    case HELD_BLIT:
        vkCmdBlitImage(vk.cmd, c->u.blit.from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       c->u.blit.to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c->u.blit.region, VK_FILTER_LINEAR);
        break;
    case HELD_MEMORY_BARRIER:
        vkCmdPipelineBarrier(vk.cmd, c->u.memory.from, c->u.memory.to, 0, 1, &c->u.memory.barrier, 0, NULL, 0, NULL);
        break;
    case HELD_IMAGE_BARRIER:
        vkCmdPipelineBarrier(vk.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             0, 0, NULL, 0, NULL, 1, &c->u.image);
        break;
    case HELD_TIMESTAMP:
        vkCmdWriteTimestamp(vk.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, c->u.stamp.pool, c->u.stamp.query);
        break;
    }
}

/* Write once, directly into the destination when possible. Only commands
 * awaiting a pipeline and also needed for replay require two owned copies.
 * The arguments are already evaluated by the put_* functions. */
#define DRAW_PUT(name, ...) do {                                    \
        HeldCommand now_, *held_ = held_slot();                     \
        HeldCommand *keep_ = kept.on ? kept_slot() : NULL;          \
        HeldCommand *c_ = held_ ? held_ : keep_ ? keep_ : &now_;    \
        c_->kind = name;                                            \
        __VA_ARGS__                                                 \
        if (keep_) {                                                \
            if (held_) *keep_ = *held_;                             \
            if (name == HELD_SET) {                                 \
                keep_->u.set.use = kept.use;                        \
                keep_->u.set.state = kept.state;                    \
                kept.use = kept.state = 0;                          \
            }                                                       \
        }                                                           \
        if (!held_) held_record(c_);                                \
    } while (0)

static void put_pass(VkRenderPass pass, VkFramebuffer fb, VkRect2D area, VkImageView color, VkImageView depth)
{
    DRAW_PUT(HELD_PASS, c_->u.pass.pass = pass; c_->u.pass.fb = fb; c_->u.pass.area = area;
             c_->u.pass.color = color; c_->u.pass.depth = depth;);
}
static void put_pass_end(void) { DRAW_PUT(HELD_PASS_END, ); }
static void put_viewport(const VkViewport *v) { DRAW_PUT(HELD_VIEWPORT, c_->u.viewport = *v;); }
static void put_scissor(const VkRect2D *r) { DRAW_PUT(HELD_SCISSOR, c_->u.scissor = *r;); }
static void put_draw_pipeline(const HeldPipeline *p) { DRAW_PUT(HELD_PIPELINE, c_->u.pipeline = *p;); }
static void put_pipeline(VkPipeline p) { put_draw_pipeline(&(HeldPipeline){ .pipe = p }); }
static void put_set(VkPipelineLayout layout, VkDescriptorSet set, uint32_t count, const uint32_t *offsets)
{
    DRAW_PUT(HELD_SET, c_->u.set.layout = layout; c_->u.set.set = set; c_->u.set.count = count; c_->u.set.id = kept.id;
             for (uint32_t i = 0; i < count; ++i) c_->u.set.offsets[i] = offsets[i];);
}
static void put_bias(float constant, float slope)
{ DRAW_PUT(HELD_BIAS, c_->u.bias.constant = constant; c_->u.bias.slope = slope;); }
static void put_blend(const float color[4]) { DRAW_PUT(HELD_BLEND, memcpy(c_->u.blend, color, sizeof c_->u.blend);); }
static void put_stencil(const uint32_t state[3])
{ DRAW_PUT(HELD_STENCIL, memcpy(c_->u.stencil, state, sizeof c_->u.stencil);); }
static void put_vertices(VkBuffer buf, VkDeviceSize at)
{ DRAW_PUT(HELD_VERTICES, c_->u.buffer.buf = buf; c_->u.buffer.at = at;); }
static void put_indices(VkBuffer buf, VkDeviceSize at)
{ DRAW_PUT(HELD_INDICES, c_->u.buffer.buf = buf; c_->u.buffer.at = at;); }
static void put_draw(uint32_t vertices, uint32_t instances)
{ DRAW_PUT(HELD_DRAW, c_->u.draw.count = vertices; c_->u.draw.instances = instances; c_->u.draw.tags = match_tags(vk.rs[D3DRS_ALPHATESTENABLE]!=0);); }
static void put_draw_indexed(uint32_t indices) { DRAW_PUT(HELD_DRAW_INDEXED, c_->u.draw.count = indices; c_->u.draw.tags = match_tags(vk.rs[D3DRS_ALPHATESTENABLE]!=0);); }
static void put_clear(uint32_t count, const VkClearAttachment *att, const VkClearRect *rect)
{
    DRAW_PUT(HELD_CLEAR, c_->u.clear.count = count; c_->u.clear.rect = *rect;
             for (uint32_t i = 0; i < count; ++i) c_->u.clear.att[i] = att[i];);
}
static void put_clear_color(VkImage image, const VkClearColorValue *value)
{ DRAW_PUT(HELD_CLEAR_COLOR, c_->u.color.image = image; c_->u.color.value = *value;); }
static void put_clear_depth(VkImage image, const VkClearDepthStencilValue *value)
{ DRAW_PUT(HELD_CLEAR_DEPTH, c_->u.depth.image = image; c_->u.depth.value = *value;); }
static void put_copy(VkImage from, VkImage to, const VkImageCopy *region)
{ DRAW_PUT(HELD_COPY, c_->u.copy.from = from; c_->u.copy.to = to; c_->u.copy.region = *region;); }
static void put_blit(VkImage from, VkImage to, const VkImageBlit *region)
{ DRAW_PUT(HELD_BLIT, c_->u.blit.from = from; c_->u.blit.to = to; c_->u.blit.region = *region;); }
static void put_barrier(VkPipelineStageFlags from, VkPipelineStageFlags to, const VkMemoryBarrier *barrier)
{ DRAW_PUT(HELD_MEMORY_BARRIER, c_->u.memory.from = from; c_->u.memory.to = to; c_->u.memory.barrier = *barrier;); }
static void put_image_barrier(const VkImageMemoryBarrier *barrier)
{ DRAW_PUT(HELD_IMAGE_BARRIER, c_->u.image = *barrier;); }
static void put_timestamp(VkQueryPool pool, uint32_t query)
{ DRAW_PUT(HELD_TIMESTAMP, c_->u.stamp.pool = pool; c_->u.stamp.query = query;); }
