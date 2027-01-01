/* A picture between two of the title's, from the draws of the newer one.
 * Own work: djultra64.
 *
 * The commands that drew into the displayed target are recorded once more,
 * into images that belong only to this file. They are a submission of their
 * own, after the title's picture and before its slot is used again: pipelines,
 * vertices, textures and descriptor sets are still alive. Only the offset of
 * the vertex constants changes. Nothing of the title's is written: not its
 * surfaces, not the canvas with its next picture, not the state that the
 * renderer tracks for them. The window gets the second picture straight from
 * its own image.
 *
 * Some other surfaces are drawn again too, each into a twin of its own and in
 * the same order. Those that show the picture itself, as a blur of it does:
 * the title's one would show the title's picture. And those that are drawn
 * into again after a draw had sampled them, as one shadow map that serves
 * every player: only the last content is left in the title's one. And every
 * shadow map, with the players where they stand in this picture: a body half a
 * step beside its own shadow map is wrongly in its own shadow.
 *
 * A draw can sample the surface it draws into, by a copy of its color or of its
 * depth. Where the title's picture makes such a copy, the second one makes its
 * own, of the twin. A blur that spares the players by their depth would
 * otherwise spare them where they stand in the title's picture.
 *
 * A twin holds nothing at first. So everything that a repeated draw reads, be
 * it color, depth or stencil, must have been written completely before it in
 * this same picture: by a clear of all of it, or by an opaque rectangle over
 * all of it. Where that is not certain there is no second picture.
 *
 * But the title never clears its displayed color: the scene covers what is
 * left of an older picture. Its twin begins as a copy of the picture that the
 * title has just finished. A pixel that no draw reaches then looks as in that
 * one, instead of undefined. The same is done for another color only if it is
 * not drawn into after it was sampled: just then the finished content is also
 * what the title sampled. */

#include "pc_between_timing.h"

enum { TWINS = 160, TWIN_FRAMES = 512, TWIN_SETS = 1024,
       TWIN_REDONE = 96,                /* surfaces drawn again beside the displayed one: every spectator of a replay */
       TWIN_REST = 120,                 /* pictures without twins after the title's targets took their memory */
       TWIN_IDLE = 3600 };              /* pictures that they stay without being used */
typedef struct {
    VkImage title;                      /* the image it stands for in this picture */
    VkImage img;
    VkDeviceMemory mem;
    VkImageView view, sample, stencil;  /* sample: of the depth alone, or `view` */
    VkImageLayout layout;
    VkFormat format;
    VkImageAspectFlags aspect;
    uint32_t w, h;
    uint64_t used;                      /* rt_presents of its last picture */
    VkDeviceSize charge;                /* counted with the render targets */
    int fresh;                          /* made ahead and not used yet */
} Twin;
/* A surface of the title that a kept draw names, by one of its images. */
typedef struct { RtAgain *again; RtColor *color; RtDepth *depth; const char *what; } BetweenOwner;
/* Only allocation requirements survive the failed attempt. No title images,
 * descriptors or command pointers are carried over to the wait. */
typedef struct { uint32_t w, h; VkFormat format; VkImageAspectFlags aspect; } TwinShape;
typedef struct { VkImage title; TwinShape shape; } TwinNeed;
static struct {
    Twin twin[TWINS];
    /* One-based links. Build separate lists in order for requested images,
     * free shapes and, only after all allocations, the title's images. */
    uint16_t head[256], next[TWINS];
    uint16_t frame_head[256], frame_next[TWIN_FRAMES]; /* until between_frames_drop */
    struct { VkRenderPass pass; VkImageView color, depth; uint32_t w, h; VkFramebuffer fb; } frame[TWIN_FRAMES];
    unsigned twins, frames, look;       /* look: through the commands, for RtAgain */
    VkDeviceSize bytes;                 /* of all twins */
    unsigned redone;                    /* surfaces drawn again beside the displayed one */
    BetweenOwner (*owner)[STAGES];      /* of the images in each of kept.uses */
    VkDescriptorSet *set;               /* for each of kept.uses, or none yet */
    uint32_t set_cap;
    VkDescriptorPool sets;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkFence fence;
    VkSemaphore acquired;
    const Twin *shown;                  /* finished and not presented yet, or NULL */
    unsigned delayed;                   /* times that the title's work had to wait for this file's */
    uint32_t share;                     /* GPU time expected for 256 of the title's picture */
    unsigned idle;                      /* pictures since the draws were last kept */
    uint64_t rest;                      /* rt_presents from when twins may be made again */
    int refused_room;                   /* said once, until there is room again */
    uint64_t make_ns;                   /* the longest time that one twin took lately */
    uint64_t keep;                      /* the title's next picture is for then, or 0 for at once */
    uint64_t before;                    /* number of the title's last picture */
    uint64_t early;                     /* the recording that pc_vk_between_submit gave to the GPU */
    struct {
        uint64_t frame, serial, presents, display;
        size_t commands;
        unsigned count;
        TwinShape shape[TWINS];         /* missing in this submission only */
    } pending;
    const char *off;                    /* what about the window or device rules it out, as last logged */
    int log;
    char detail[200];                   /* for the log: the draw that spoke against it */
    char also[600];                     /* and one for each kind of reason */
    const char *refusal;
    int took;                           /* the last present showed the second picture first */
} between = { .share = 256, .make_ns = 500000 };

/* The title's picture that is shown later than asked: complete in an image of
 * the window, and given to it when its time comes. If the next one has its turn
 * before, it is left out. Its image of the window is then drawn over by the
 * next picture that needs one, which waits for the signal that nobody took. */
static struct {
    int waiting, spare;
    uint32_t image, spare_image;
    uint64_t due, present_id;
    int told;                           /* out has not been asked for yet */
    PcVkKept out;
} later;
static int between_pairs;               /* pc_vk_between_pairs */
static int later_present(void);
/* Asked in all longer work of this file: it is not to be late for that. */
static void later_poll(void) { if (later.waiting && clock_ns() >= later.due) (void)later_present(); }

const char *pc_vk_between_refusal(void) { return between.refusal ? between.refusal : "none"; }
unsigned pc_vk_between_redone(void) { return between.redone; }
unsigned pc_vk_between_delayed(void) { return between.delayed; }

/* ── Memory ────────────────────────────────────────────────────────────── */

static void between_frames_drop(void)
{
    for (unsigned i = 0; i < between.frames; ++i) vkDestroyFramebuffer(vk.dev, between.frame[i].fb, NULL);
    between.frames = 0;
    memset(between.frame_head, 0, sizeof between.frame_head);
}

/* Its framebuffers are gone already. */
static int twin_drop(Twin *t)
{
    if (!last_picture_release(t->img)) return 0;
    if (display_effect && display_effect == t->img) {
        display_effect = VK_NULL_HANDLE;
        vk.canvas_present_submission = 0; /* the receipt cannot name the canvas underneath */
    }
    for (unsigned i = 0; i < 2 * FRAME_SLOTS; ++i)
        if (reduce.slot[i].source == t->view) reduce.slot[i].source = VK_NULL_HANDLE;
    if (t->sample && t->sample != t->view) vkDestroyImageView(vk.dev, t->sample, NULL);
    if (t->stencil) vkDestroyImageView(vk.dev, t->stencil, NULL);
    if (t->img) rt_image_destroy(t->img, t->mem, t->view);
    rt_gpu_bytes -= t->charge;
    between.bytes -= t->charge;
    *t = between.twin[--between.twins];
    memset(&between.twin[between.twins], 0, sizeof *t);
    return 1;
}

/* Nothing of the second picture may be in flight. */
static void between_drop(void)
{
    between.pending.count = 0;
    between.shown = NULL;
    between_frames_drop();
    while (between.twins)
        if (!twin_drop(&between.twin[between.twins - 1])) break;
}

/* Only VK_NOT_READY means a later poll might succeed. A device error
 * closes admission, even when all we asked for was the current status. */
static int between_fence_ready(VkFence fence)
{
    if (vk.device_failed) return 0;
    const VkResult r = vkGetFenceStatus(vk.dev, fence);
    return r != VK_NOT_READY && device_ok(r, "query a second picture fence");
}

static void between_retired(void)
{
    pthread_mutex_lock(&submit_lock);
    submit_fences[FRAME_SLOTS] = VK_NULL_HANDLE;
    pthread_mutex_unlock(&submit_lock);
    between_slot = NULL;
}

/* The title can need the slot or one of its images. A poll never waits.
 * Leave a failed submission in the inventory for device shutdown. */
static int between_settle(int wait)
{
    if (vk.device_failed) return 0;
    if (!between_slot) return 1;
    if (!between_fence_ready(between.fence)) {
        if (!wait || vk.device_failed) return 0;
        ++between.delayed;
        if (!device_ok(vkWaitForFences(vk.dev, 1, &between.fence, VK_TRUE, MAXSPIN_FENCE_TIMEOUT_NS),
                       "wait for the second picture")) return 0;
    }
    between_retired();
    return 1;
}

/* The slot of the second picture's own blit to the window is needed again. */
static int between_shown_wait(const FrameSlot *slot)
{
    if (!between_fence_ready(slot->fence)) {
        if (vk.device_failed) return 0;
        ++between.delayed;
    }
    return 1;
}

/* 1 once the GPU has finished everything that names a twin. Only that is
 * waited for, if at all, and nothing of the title's frames is retired. */
static int between_done(int wait)
{
    if (!between_settle(wait)) return 0;
    for (unsigned i = 0; i < vk.slot_count; ++i) {
        const FrameSlot *slot = &vk.slots[i];
        if (!slot->serial || (slot->serial != between_blit && slot->serial != pair_blit)) continue;
        if (!wait) {
            if (!between_fence_ready(slot->fence)) return 0;
        } else if (!device_ok(vkWaitForFences(vk.dev, 1, &slot->fence, VK_TRUE, MAXSPIN_FENCE_TIMEOUT_NS),
                              "wait for a second picture blit")) return 0;
    }
    return 1;
}

/* The title's own surfaces need memory: the twins go first, all of them and
 * whatever the setting says at this moment. */
static int between_reclaim(void)
{
    if (!between.twins || !between_done(1)) return 0;
    between_drop();
    if (between.twins) return 0;        /* a source belongs to shutdown */
    between.rest = rt_presents + TWIN_REST;
    return 1;
}

void pc_vk_between_rest(void)
{
    if (!between.twins || ++between.idle < TWIN_IDLE || !between_done(0)) return;
    /* A little in each picture. */
    between.shown = NULL;
    if (between.frames) between_frames_drop();
    else twin_drop(&between.twin[between.twins - 1]);
}

void pc_vk_keep_draws(int keep)
{
    kept.wanted = keep != 0;
    if (!keep) between.pending.count = 0;
    if (keep) {
        between.idle = 0;
        /* Also if the recording has begun but nothing was drawn in it yet. */
        if (vk.frame_open && kept.first && !kept.on && !vk.in_pass && !held.active &&
            kept.passes == gpu_work.passes) kept_start();
    } else if (kept.on) {
        kept.on = 0;
        kept.broken = "not kept";
    }
}

/* All that the twins may take: the displayed color and depth, a copy of each,
 * and the smaller surfaces. The formula is in docs/graphics.md. */
static VkDeviceSize between_limit(const RtColor *shown)
{
    return (VkDeviceSize)shown->raster_width * shown->raster_height * 20u + (VkDeviceSize)(32u << 20);
}

/* 1 made, 0 no room or the driver refused. */
static int twin_make(Twin *t, uint32_t w, uint32_t h, VkFormat format, VkImageAspectFlags aspect, VkDeviceSize limit)
{
    const VkDeviceSize left = limit > between.bytes ? limit - between.bytes : 0, free_bytes = rt_available();
    memset(t, 0, sizeof *t);
    if (!image_make_layers_budget(w, h, 1, 1, 0, format, aspect == VK_IMAGE_ASPECT_COLOR_BIT ? RT_COLOR_USAGE :
                                  RT_DEPTH_USAGE, aspect, &t->img, &t->mem, &t->view,
                                  left < free_bytes ? left : free_bytes, &t->charge)) {
        memset(t, 0, sizeof *t);
        return 0;
    }
    t->sample = t->view;
    if (aspect != VK_IMAGE_ASPECT_COLOR_BIT) {
        const VkImageViewCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = t->img,
            .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
            .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 } };
        if (vkCreateImageView(vk.dev, &ci, NULL, &t->sample) != VK_SUCCESS) {
            rt_image_destroy(t->img, t->mem, t->view);
            memset(t, 0, sizeof *t);
            return 0;
        }
    }
    t->w = w;
    t->h = h;
    t->format = format;
    t->aspect = aspect;
    rt_gpu_bytes += t->charge;
    between.bytes += t->charge;
    rt_note_peak();
    return 1;
}

static unsigned twin_bucket(uintptr_t x)
{
    return (unsigned)(x ^ (x >> 4) ^ (x >> 12) ^ (x >> 20)) & 255u;
}

/* What stands for this image in the picture, or NULL. */
static Twin *twin_of(VkImage title)
{
    if (!title) return NULL;
    for (unsigned i = between.head[twin_bucket((uintptr_t)title)]; i; i = between.next[i - 1])
        if (between.twin[i - 1].title == title) return &between.twin[i - 1];
    return NULL;
}

static PcVkBetweenResult between_refuse(const char *why)
{
    between.refusal = why;
    return PC_VK_BETWEEN_REFUSED;
}

/* A list can contain several views and thousands of draws. Protect the
 * original even while proving the list or building a secondary command
 * buffer. A change of display invalidates the work without penalizing a
 * subsequent picture for a GPU timeout. */
typedef struct {
    uint64_t latest, display;
    uint64_t checked_ns;                /* most recent deadline check on this thread */
    const char *stop;
    int expired;
} BetweenBudget;

static int between_current(BetweenBudget *budget)
{
    if (budget->stop) return 0;
    if (vk.device_failed || pc_vk_stopping()) budget->stop = "device stopping";
    else if (pc_vk_display_generation() != budget->display ||
             (vk.window_requested && (vk.must_replace_swap || vk.surface_lost || atomic_load(&scanout_hidden))))
        budget->stop = "display changed";
    else if (budget->latest) {
        budget->checked_ns = clock_ns();
        if (budget->checked_ns >= budget->latest) {
            budget->stop = "no time for commands";
            budget->expired = 1;
        }
    }
    return !budget->stop;
}

static int between_continue(BetweenBudget *budget)
{
    later_poll();
    return !budget || between_current(budget);
}

static PcVkBetweenResult between_interrupted(const BetweenBudget *budget)
{
    between_refuse(budget->stop);
    return budget->expired ? PC_VK_BETWEEN_NO_TIME : PC_VK_BETWEEN_REFUSED;
}

/* ── What the title's picture allows ───────────────────────────────────── */

/* Also checked when a retained original is due. A new clock estimate alone
 * leaves that original valid, even if it rules out the picture in between. */
static const char *between_window(void)
{
    if (!vk.swap || vk.surface_lost || vk.must_replace_swap || pc_vk_stopping()) return "window not ready";
    if (atomic_load(&scanout_hidden)) return "window hidden";
    const VkExtent2D pixels = wsi_drawable();
    if (!pixels.width || !pixels.height || pixels.width != vk.swap_drawable.width ||
        pixels.height != vk.swap_drawable.height) return "window size";
    return NULL;
}

/* What rules a second picture out whatever is drawn. The window must take the
 * newest image at each refresh: where it shows every image in turn, a late one
 * would push the title's to the next refresh. */
static const char *between_config(void)
{
    if (!vk.ready || vk.device_failed) return "no device";
    if (sn_enabled || vsj_backend_enabled() || scene_source_active()) return "observers";
    if (s_gamma_on) return "display curve in use";
    if (video.visible) return "video in the picture";
    if (s_have_overlay || s_shot_pending) return "overlay or window capture";
    if (!vk.window_requested) return NULL;
    /* MAILBOX can replace an original with its own intermediate when
     * there are fewer refreshes than pictures. Keep an existing original
     * eligible in between_window even if no new pair is possible. */
    if (atomic_load(&scanout_slow)) return "display below the 60 Hz range";
    if (vk.present_mode != VK_PRESENT_MODE_MAILBOX_KHR && vk.present_mode != VK_PRESENT_MODE_IMMEDIATE_KHR)
        return "window shows every image in turn";
    if (vk.swap_n < 3) return "too few window images";
    if (!vk.swap_ready[0]) return "window without signals";
    return between_window();
}

const char *pc_vk_between_off(void)
{
    const char *off = between_config();
    if (off != between.off) {
        if (off) LOG("[BETWEEN] only the title's pictures: %s", off);
        else LOG("[BETWEEN] possible again");
        between.off = off;
    }
    return off;
}

static RtColor *between_target(VkFramebuffer fb)
{
    for (unsigned i = 0; i < rt_color_n; ++i) if (rt_colors[i]->fb == fb) return rt_colors[i];
    return NULL;
}

static BetweenOwner between_owner(VkImage img)
{
    for (unsigned i = 0; img && i < rt_color_n; ++i) {
        RtColor *c = rt_colors[i];
        if (!c->depth_only && c->tex.img == img) return (BetweenOwner){ &c->again, c, NULL, "color" };
        if (c->feedback.img == img) return (BetweenOwner){ &c->feedback_again, c, NULL, "color copy" };
    }
    for (unsigned i = 0; img && i < rt_depth_n; ++i) {
        RtDepth *z = rt_depths[i];
        if (z->img == img) return (BetweenOwner){ &z->again, NULL, z, "depth" };
        if (z->packed && z->packed->tex.img == img) return (BetweenOwner){ &z->packed->again, NULL, z, "depth copy" };
    }
    return (BetweenOwner){0};
}

/* Resolve each pass and copy on the first walk of THIS attempt. The
 * original's targets are stable through prove and record. Never reuse
 * owners from an earlier walk, even if its list or handles survived. */
static void between_resolve(HeldCommand *k)
{
    if (k->kind == HELD_COPY) {
        k->u.copy.feedback = NULL;
        for (unsigned i = 0; i < rt_color_n; ++i)
            if (rt_colors[i]->feedback.img && rt_colors[i]->feedback.img == k->u.copy.to &&
                rt_colors[i]->tex.img == k->u.copy.from) {
                k->u.copy.feedback = rt_colors[i];
                break;
            }
    } else if (k->kind == HELD_PASS) {
        k->u.pass.packed = NULL;
        for (unsigned i = 0; i < rt_depth_n; ++i)
            if (rt_depths[i]->packed && rt_depths[i]->packed->framebuffer == k->u.pass.fb) {
                k->u.pass.packed = rt_depths[i];
                break;
            }
        k->u.pass.target = k->u.pass.packed ? NULL : between_target(k->u.pass.fb);
    }
}

/* Whether this command begins the copy of a surface that draws sample: its
 * color, or its depth as a color. Only after resolving the command. */
static int between_copied(const HeldCommand *k, RtColor **color, RtDepth **depth)
{
    *color = k->kind == HELD_COPY ? k->u.copy.feedback : NULL;
    *depth = k->kind == HELD_PASS ? k->u.pass.packed : NULL;
    return *color || *depth;
}

/* What a clear covers, and with `all` what it covers completely. */
static VkImageAspectFlags between_cleared(const RtColor *c, const HeldCommand *k, int all)
{
    const VkRect2D *r = &k->u.clear.rect.rect;
    VkImageAspectFlags aspects = 0;
    if (all && (r->offset.x > 0 || r->offset.y > 0 || r->extent.width < c->raster_width ||
                r->extent.height < c->raster_height)) return 0;
    for (uint32_t a = 0; a < k->u.clear.count; ++a) aspects |= k->u.clear.att[a].aspectMask;
    return aspects;
}

static int between_again(const RtAgain *a) { return a->recording == vk.frame; }

/* For the log: which draw into which surface, and what it lacked. */
static const char *between_against_draw(const char *why, const RtColor *c, unsigned draw, uint32_t state,
                                        const char *what, const BetweenOwner *from)
{
    if (between.log) {
        const uint32_t addr = !from ? 0 : from->color ? from->color->desc.color : from->depth->addr;
        snprintf(between.detail, sizeof between.detail,
                 "%s in draw %u into %08x/%08x %ux%u%s state=%x%s%s%s %08x", what, draw, c->desc.color,
                 c->depth ? c->depth->addr : 0, c->raster_width, c->raster_height,
                 c->displayed ? " displayed" : "", state, from ? " of the " : "", from ? from->what : "",
                 from ? "" : "", addr);
    }
    return why;
}

/* One more reason, of which the log gets each kind once a picture. */
static void between_note(const char **first, const char *why, const RtColor *c, unsigned draw, uint32_t state,
                         const char *what, const BetweenOwner *from)
{
    static uint64_t picture;
    static const char *said[8];
    static unsigned n;
    if (!*first) {
        between_against_draw(why, c, draw, state, what, from);
        *first = why;
    }
    if (!between.log) return;
    if (picture != vk.frame) picture = vk.frame, n = 0;
    for (unsigned i = 0; i < n; ++i) if (said[i] == why) return;
    if (n == 8) return;
    said[n++] = why;
    const size_t at = strlen(between.also);
    snprintf(between.also + at, sizeof between.also - at, "%s%s (%08x %ux%u draw %u state %x%s%s)", at ? "; " : "", why,
             c->desc.color ? c->desc.color : c->depth ? c->depth->addr : 0, c->raster_width, c->raster_height, draw,
             state, from ? " " : "", from ? from->what : "");
}

#define BETWEEN_DEPTH (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)

/* Marks every other surface that has to be drawn again (RtAgain.recording).
 * Each mark can ask for more, so this looks until nothing is added. */
static const char *between_mark(RtColor *shown, BetweenBudget *budget)
{
    int added, first = 1;
#define AGAIN(surface) do { (surface)->again.recording = vk.frame; ++between.redone; added = 1;                  \
        if ((surface)->depth) (surface)->depth->again.recording = vk.frame; } while (0)
    between.redone = 0;
    for (unsigned i = 0; i < rt_color_n; ++i)
        rt_colors[i]->again.recording = rt_colors[i]->feedback_again.recording = 0;
    for (unsigned i = 0; i < rt_depth_n; ++i) {
        rt_depths[i]->again.recording = 0;
        if (rt_depths[i]->packed) rt_depths[i]->packed->again.recording = 0;
    }
    shown->again.recording = shown->depth->again.recording = vk.frame;
    do {
        const uint32_t look = ++between.look;
        RtColor *c = NULL;
        uint32_t state = 0;
        unsigned draws = 0;
        added = 0;
        for (size_t i = 0; i < kept.end; ++i) {
            if (!(i & 255u) && !between_continue(budget)) return budget->stop;
            HeldCommand *k = &kept.list[i];
            if (first && (k->kind == HELD_PASS || k->kind == HELD_COPY)) between_resolve(k);
            RtColor *color;
            RtDepth *depth;
            if (between_copied(k, &color, &depth)) {
                RtAgain *from = color ? &color->again : &depth->again;
                RtAgain *to = color ? &color->feedback_again : &depth->packed->again;
                if (between_again(from)) {
                    from->sampled = look;
                    if (!between_again(to)) to->recording = vk.frame, added = 1;
                }
                to->drawn = look;
                c = NULL;
                continue;
            }
            switch (k->kind) {
            case HELD_PASS:
                c = k->u.pass.target;
                if (!c && k->u.pass.fb != vk.fb) return "surface replaced";
                draws = 0;
                /* The other passes into a shadow map that is drawn again. */
                if (c && c->depth_only && c->depth && between_again(&c->depth->again) && !between_again(&c->again))
                    AGAIN(c);
                break;
            case HELD_PASS_END: c = NULL; break;
            case HELD_SET:
                state = k->u.set.state;
                if (!c) break;
                if (k->u.set.id && c->depth_only && c->depth) c->depth->again.light = look;
                for (unsigned st = 0; k->u.set.use && st < STAGES; ++st) {
                    const BetweenOwner *o = &between.owner[k->u.set.use - 1][st];
                    if (!o->again) continue;
                    if (between_again(&c->again)) {
                        o->again->sampled = look;
                        if (o->again->drawn == look && o->again->light == look && !between_again(o->again))
                            o->again->recording = vk.frame, added = 1;
                    } else if (between_again(o->again) && o->again->drawn == look) {
                        AGAIN(c);
                        o->again->sampled = look;
                    }
                }
                break;
            case HELD_DRAW: case HELD_DRAW_INDEXED: case HELD_CLEAR: {
                if (!c) break;
                ++draws;
                const VkImageAspectFlags clear = k->kind == HELD_CLEAR ? between_cleared(c, k, 0) : 0;
                const int into_color = !c->depth_only &&
                    (k->kind == HELD_CLEAR ? clear & VK_IMAGE_ASPECT_COLOR_BIT : state & KEPT_COLOR);
                const int into_depth = c->depth &&
                    (k->kind == HELD_CLEAR ? clear & BETWEEN_DEPTH : state & (KEPT_ZWRITE | KEPT_STENCIL));
                /* What a draw that is drawn again has sampled is lost. */
                if (!between_again(&c->again) && ((into_color && c->again.sampled == look) ||
                                                  (into_depth && c->depth->again.sampled == look))) AGAIN(c);
                if (!between_again(&c->again) && c->depth && between_again(&c->depth->again) &&
                    (into_depth || (k->kind != HELD_CLEAR && state & (KEPT_ZTEST | KEPT_STENCIL)))) {
                    /* One depth for many small surfaces, as for spectators:
                     * each of them needs it as it is at its turn. */
                    if (c->depth_only) return between_against_draw("shared depth", c, draws, state, "depth", NULL);
                    AGAIN(c);
                }
                if (into_color) c->again.drawn = look;
                if (into_depth) c->depth->again.drawn = look;
                break;
            }
            case HELD_CLEAR_COLOR: case HELD_CLEAR_DEPTH: case HELD_COPY: case HELD_BLIT: {
                /* A surface that is new, grew or moved. */
                const BetweenOwner o = between_owner(k->kind == HELD_CLEAR_COLOR ? k->u.color.image :
                    k->kind == HELD_CLEAR_DEPTH ? k->u.depth.image : k->kind == HELD_COPY ? k->u.copy.to : k->u.blit.to);
                if (!o.again) break;
                if (between_again(o.again) || o.again->sampled == look) return "new surface";
                o.again->drawn = look;
                break;
            }
            default: break;
            }
        }
        first = 0;
    } while (added);
#undef AGAIN
    return between.redone > TWIN_REDONE ? "too many surfaces" : NULL;
}

/* Whether every repeated draw finds complete what it reads. Each aspect by
 * itself: a clear of the depth says nothing about the color or the stencil.
 * Returns the first reason against it. With the log on it goes on from there
 * as if that was right, and each other reason is written to it. */
static const char *between_prove(RtColor *shown, unsigned *sets, BetweenBudget *budget)
{
    RtColor *c = NULL;
    uint32_t state = 0;
    unsigned draws = 0, passes = 0;
    const char *first = NULL;
#define AGAINST(why_, what_, from_) do {                                                                        \
        between_note(&first, why_, c ? c : shown, draws, state, what_, from_);                                  \
        if (!between.log) return first;                                                                         \
    } while (0)
    *sets = 0;
    for (unsigned i = 0; i < rt_color_n; ++i) {
        rt_colors[i]->again.ready = rt_colors[i]->feedback_again.ready = 0;
        rt_colors[i]->again.copied = rt_colors[i]->again.read = 0;
    }
    for (unsigned i = 0; i < rt_depth_n; ++i) {
        rt_depths[i]->again.ready = 0;
        if (rt_depths[i]->packed) rt_depths[i]->packed->again.ready = 0;
    }
    for (size_t i = 0; i < kept.end; ++i) {
        if (!(i & 255u) && !between_continue(budget)) return budget->stop;
        const HeldCommand *k = &kept.list[i];
        RtColor *color;
        RtDepth *depth;
        if (between_copied(k, &color, &depth)) {
            RtAgain *from = color ? &color->again : &depth->again;
            RtAgain *to = color ? &color->feedback_again : &depth->packed->again;
            const VkImageAspectFlags all = color ? VK_IMAGE_ASPECT_COLOR_BIT : BETWEEN_DEPTH;
            c = NULL;
            if (!between_again(to)) continue;
            if ((from->ready & all) != all)
                AGAINST("copy of an unfinished surface", color ? "color" : "depth or stencil", NULL);
            from->read = 1;
            to->ready = VK_IMAGE_ASPECT_COLOR_BIT;
            continue;
        }
        if (k->kind == HELD_PASS) {
            c = k->u.pass.target;
            if (c && !between_again(&c->again)) c = NULL;
            passes += c == shown;
            draws = 0;
            continue;
        }
        if (k->kind == HELD_PASS_END) c = NULL;
        if (!c) continue;
        if (k->kind == HELD_SET) {
            state = k->u.set.state;
            *sets += k->u.set.id && (c == shown || c->depth_only);
            for (unsigned st = 0; k->u.set.use && st < STAGES; ++st) {
                const BetweenOwner *o = &between.owner[k->u.set.use - 1][st];
                if (!o->again || !between_again(o->again)) continue;
                if (o->again == &c->again || (c->depth && o->again == &c->depth->again))
                    AGAINST("sampled while drawn", "surface", o);
                const VkImageAspectFlags need = o->depth && o->again == &o->depth->again ? VK_IMAGE_ASPECT_DEPTH_BIT :
                                                                                           VK_IMAGE_ASPECT_COLOR_BIT;
                if (!(o->again->ready & need)) AGAINST("sampled before written", "content", o);
                o->again->read = 1;
            }
            continue;
        }
        const int clear = k->kind == HELD_CLEAR;
        if (!clear && k->kind != HELD_DRAW && k->kind != HELD_DRAW_INDEXED) continue;
        ++draws;
        const VkImageAspectFlags all = clear ? between_cleared(c, k, 1) : state & KEPT_WHOLE ? VK_IMAGE_ASPECT_COLOR_BIT : 0;
        if (!clear && state & KEPT_ZTEST && !(c->depth && c->depth->again.ready & VK_IMAGE_ASPECT_DEPTH_BIT))
            AGAINST("depth not cleared", "depth", NULL);
        if (!clear && state & KEPT_STENCIL && !(c->depth && c->depth->again.ready & VK_IMAGE_ASPECT_STENCIL_BIT))
            AGAINST("stencil not cleared", "stencil", NULL);
        if (c->depth) c->depth->again.ready |= all & BETWEEN_DEPTH;
        if (c->depth_only || !(clear ? between_cleared(c, k, 0) & VK_IMAGE_ASPECT_COLOR_BIT : state & KEPT_COLOR)) continue;
        if (c != shown && c->again.copied && c->again.read) AGAINST("written in parts", "color", NULL);
        if (!((all | c->again.ready) & VK_IMAGE_ASPECT_COLOR_BIT)) c->again.copied = 1;
        c->again.ready |= VK_IMAGE_ASPECT_COLOR_BIT;
    }
#undef AGAINST
    if (first) return first;
    if (!passes || !*sets) return "no draws";
    return shown->again.ready & VK_IMAGE_ASPECT_COLOR_BIT ? NULL : "color not written";
}

/* Everything the title did after it had finished the picture. What it only
 * read does not matter. */
static const char *between_later(BetweenBudget *budget)
{
    if (!kept.staged) return "not staged";
    for (size_t i = kept.staged; i < kept.count; ++i) {
        if (!(i & 255u) && !between_continue(budget)) return budget->stop;
        switch (kept.list[i].kind) {
        case HELD_DRAW: case HELD_DRAW_INDEXED: case HELD_CLEAR: case HELD_CLEAR_COLOR: case HELD_CLEAR_DEPTH:
        case HELD_COPY: case HELD_BLIT: return "changed after it was finished";
        default: break;
        }
    }
    return NULL;
}

/* The tables for each of kept.uses. */
static int between_uses(BetweenBudget *budget)
{
    if (between.set_cap < kept.uses_n) {
        VkDescriptorSet *set = realloc(between.set, kept.uses_cap * sizeof *set);
        if (set) between.set = set;
        BetweenOwner (*owner)[STAGES] = realloc(between.owner, kept.uses_cap * sizeof *owner);
        if (owner) between.owner = owner;
        if (!set || !owner) return 0;
        between.set_cap = kept.uses_cap;
    }
    for (uint32_t i = 0; i < kept.uses_n; ++i) {
        if (!(i & 63u) && !between_continue(budget)) return 0;
        for (unsigned st = 0; st < STAGES; ++st) between.owner[i][st] = between_owner(kept.uses[i].img[st]);
    }
    return 1;
}

/* What of the title's picture stops a second one, or NULL. Changes nothing. */
static const char *between_against(RtColor *c, unsigned *sets, BetweenBudget *budget)
{
    between.detail[0] = between.also[0] = 0;
    if (!vk.ready || vk.device_failed || (!vk.frame_open && between.early != vk.frame) ||
        !rt_display_resolved || !c || !c->depth || c->depth_only) return "no picture";
    if (sn_enabled || vsj_backend_enabled()) return "observers";
    if (kept.broken) return kept.broken;
    if (!kept.on || held.active) return "incomplete list";
    const char *why = between_later(budget);
    if (why) return why;
    if (rt_color_reused(c)) return "surface replaced";
    if (!between_uses(budget)) return budget && budget->stop ? budget->stop : "no memory";
    for (uint32_t i = 0; i < kept.uses_n; ++i)
        for (unsigned st = 0; st < STAGES; ++st)
            if (kept.uses[i].img[st] && !between.owner[i][st].again) return "surface replaced";
    if ((why = between_mark(c, budget)) || (why = between_prove(c, sets, budget))) return why;
    if (vk.work->ubo.at + (VkDeviceSize)*sets * (192 * 16 + vk.ubo_align) > vk.work->ubo.size)
        return "no constant space";
    return NULL;
}

void pc_vk_between_log(int on) { between.log = kept_log = on; }

/* Each surface that was sampled and then drawn into, with its runs: d draws
 * into it, s and o draws that sample it in the displayed surface and in
 * another one. Kind: c color, z depth, f copy of the drawn surface, p packed
 * depth. */
static void between_runs(char *out, uint32_t size)
{
    enum { SURFACES = 24, TEXT = 72 };
    static struct { const RtAgain *a; char text[TEXT]; unsigned at, n, uses, again; char last; } seen[SURFACES];
    unsigned n = 0, used = 0;
    const RtColor *c = NULL;
#define RUN(owner_, what_) do {                                                                                 \
        const BetweenOwner w_ = (owner_);                                                                       \
        unsigned j_ = 0;                                                                                        \
        if (!w_.again) break;                                                                                   \
        while (j_ < n && seen[j_].a != w_.again) ++j_;                                                          \
        if (j_ == SURFACES) break;                                                                              \
        if (j_ == n) {                                                                                          \
            memset(&seen[n++], 0, sizeof seen[0]);                                                              \
            seen[j_].a = w_.again;                                                                              \
            seen[j_].at = (unsigned)snprintf(seen[j_].text, TEXT, "%c%08x:%ux%u:",                              \
                !strcmp(w_.what, "color") ? 'c' : !strcmp(w_.what, "depth") ? 'z' : w_.color ? 'f' : 'p',       \
                w_.color ? w_.color->desc.color : w_.depth->addr,                                               \
                w_.color ? w_.color->raster_width : w_.depth->raster_width,                                     \
                w_.color ? w_.color->raster_height : w_.depth->raster_height);                                  \
        }                                                                                                       \
        if (seen[j_].last != (what_)) {                                                                         \
            if (seen[j_].last && seen[j_].at + 8 < TEXT)                                                        \
                seen[j_].at += (unsigned)snprintf(seen[j_].text + seen[j_].at, TEXT - seen[j_].at, "%c%u",      \
                                                  seen[j_].last, seen[j_].n);                                   \
            seen[j_].again += (what_) == 'd' && seen[j_].uses;                                                  \
            seen[j_].last = (what_);                                                                            \
            seen[j_].n = 0;                                                                                     \
        }                                                                                                       \
        seen[j_].uses += (what_) != 'd';                                                                        \
        ++seen[j_].n;                                                                                           \
    } while (0)
    for (size_t i = 0; i < kept.end; ++i) {
        const HeldCommand *k = &kept.list[i];
        /* A diagnostic can follow an incomplete mark. */
        if (k->kind == HELD_PASS) c = between_target(k->u.pass.fb);
        else if (k->kind == HELD_PASS_END) c = NULL;
        else if (!c) continue;
        else if (k->kind == HELD_SET && k->u.set.use)
            for (unsigned st = 0; st < STAGES; ++st)
                RUN(between.owner[k->u.set.use - 1][st], c->displayed ? 's' : 'o');
        else if (k->kind == HELD_DRAW || k->kind == HELD_DRAW_INDEXED || k->kind == HELD_CLEAR) {
            if (!c->depth_only) RUN(between_owner(c->tex.img), 'd');
            if (c->depth) RUN(between_owner(c->depth->img), 'd');
        }
    }
#undef RUN
    for (unsigned j = 0; j < n && used + TEXT + 16 < size; ++j)
        if (seen[j].again) used += (unsigned)snprintf(out + used, size - used, "%s%s%c%u", used ? "," : "",
                                                      seen[j].text, seen[j].last, seen[j].n);
}

const char *pc_vk_between_check(char *surfaces, uint32_t size)
{
    unsigned sets;
    if (!size) return "no space";
    *surfaces = 0;
    const char *why = between_against(rt_presented, &sets, NULL);
    if (kept.on && between_uses(NULL)) between_runs(surfaces, size);
    return why ? why : "ok";
}
const char *pc_vk_between_detail(void) { return between.also[0] ? between.also : between.detail; }

/* ── Drawing it ────────────────────────────────────────────────────────── */

/* Its commands, sets, and a fence of its own. */
static int between_commands(void)
{
    const VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                         .queueFamilyIndex = vk.qfam };
    const VkFenceCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    const VkSemaphoreCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    const VkDescriptorPoolSize size[3] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 3 * TWIN_SETS },
                                           { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, STAGES * TWIN_SETS },
                                           { VK_DESCRIPTOR_TYPE_SAMPLER, STAGES * TWIN_SETS } };
    const VkDescriptorPoolCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                            .maxSets = TWIN_SETS, .poolSizeCount = 3, .pPoolSizes = size };
    if (between.fence) return 1;
    if (!between.sets && vkCreateDescriptorPool(vk.dev, &di, NULL, &between.sets) != VK_SUCCESS) {
        between.sets = VK_NULL_HANDLE;
        return 0;
    }
    if (!between.pool && vkCreateCommandPool(vk.dev, &pi, NULL, &between.pool) != VK_SUCCESS) {
        between.pool = VK_NULL_HANDLE;
        return 0;
    }
    const VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = between.pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    if (!between.cmd && vkAllocateCommandBuffers(vk.dev, &ai, &between.cmd) != VK_SUCCESS) {
        between.cmd = VK_NULL_HANDLE;
        return 0;
    }
    if (!between.acquired && vkCreateSemaphore(vk.dev, &si, NULL, &between.acquired) != VK_SUCCESS) {
        between.acquired = VK_NULL_HANDLE;
        return 0;
    }
    if (vkCreateFence(vk.dev, &fi, NULL, &between.fence) != VK_SUCCESS) between.fence = VK_NULL_HANDLE;
    return between.fence != VK_NULL_HANDLE;
}

/* A framebuffer of twins. */
static VkFramebuffer twin_frame(VkRenderPass pass, uint32_t w, uint32_t h, VkImageView color, VkImageView depth)
{
    const VkImageView views[2] = { color ? color : depth, depth };
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    /* Many small color surfaces share one depth. Start with the color
     * where present, then compare the whole framebuffer description. */
    const unsigned bucket = twin_bucket((uintptr_t)views[0]);
    for (unsigned link = between.frame_head[bucket]; link; link = between.frame_next[link - 1]) {
        const unsigned i = link - 1;
        if (between.frame[i].pass == pass && between.frame[i].color == color && between.frame[i].depth == depth &&
            between.frame[i].w == w && between.frame[i].h == h) return between.frame[i].fb;
    }
    if (between.frames == TWIN_FRAMES) return VK_NULL_HANDLE;
    fi.renderPass = pass;
    fi.attachmentCount = color && depth ? 2 : 1;
    fi.pAttachments = views;
    fi.width = w;
    fi.height = h;
    fi.layers = 1;
    VkFramebuffer fb;
    if (vkCreateFramebuffer(vk.dev, &fi, NULL, &fb) != VK_SUCCESS) return VK_NULL_HANDLE;
    between.frame[between.frames].pass = pass;
    between.frame[between.frames].color = color;
    between.frame[between.frames].depth = depth;
    between.frame[between.frames].w = w;
    between.frame[between.frames].h = h;
    between.frame[between.frames].fb = fb;
    between.frame_next[between.frames] = between.frame_head[bucket];
    between.frame_head[bucket] = (uint16_t)++between.frames;
    return fb;
}

static unsigned need_add(TwinNeed *need, unsigned n, VkImage title, uint32_t w, uint32_t h, VkFormat format,
                         VkImageAspectFlags aspect)
{
    if (n > TWINS) return n;            /* too many already: the list ends at TWINS */
    const unsigned bucket = twin_bucket((uintptr_t)title);
    for (unsigned i = between.head[bucket]; i; i = between.next[i - 1])
        if (need[i - 1].title == title) return n;
    if (n < TWINS) {
        need[n] = (TwinNeed){ title, { w, h, format, aspect } };
        between.next[n] = between.head[bucket];
        between.head[bucket] = (uint16_t)(n + 1);
    }
    return n + 1;
}

/* The twins of every surface that is drawn again and of the copies of them.
 * How many, or TWINS + 1 if that is more than the list holds. */
static unsigned twin_needs(const RtColor *shown, TwinNeed need[TWINS])
{
    unsigned n = 0;
    memset(between.head, 0, sizeof between.head);
    for (unsigned i = 0; i < rt_color_n; ++i) {
        const RtColor *c = rt_colors[i];
        if (between_again(&c->again)) {
            if (!c->depth_only) n = need_add(need, n, c->tex.img, c->raster_width, c->raster_height, c->color_format,
                                             VK_IMAGE_ASPECT_COLOR_BIT);
            if (c->depth) n = need_add(need, n, c->depth->img, c->depth->raster_width, c->depth->raster_height,
                                       vk.depth_fmt, BETWEEN_DEPTH);
        }
        if (between_again(&c->feedback_again)) n = need_add(need, n, c->feedback.img, c->raster_width,
                                                            c->raster_height, c->color_format, VK_IMAGE_ASPECT_COLOR_BIT);
    }
    for (unsigned i = 0; i < rt_depth_n; ++i) {
        const RtDepth *z = rt_depths[i];
        if (between_again(&z->again)) n = need_add(need, n, z->img, z->raster_width, z->raster_height, vk.depth_fmt,
                                                   BETWEEN_DEPTH);
        if (z->packed && between_again(&z->packed->again))
            n = need_add(need, n, z->packed->tex.img, z->raster_width, z->raster_height, VK_FORMAT_R8G8B8A8_UNORM,
                         VK_IMAGE_ASPECT_COLOR_BIT);
    }
    /* The window reads an image of the canvas's size. */
    if (shown->raster_width != vk.tw || shown->raster_height != vk.th || shown->color_format != VK_FORMAT_R8G8B8A8_UNORM)
        n = need_add(need, n, vk.color, vk.tw, vk.th, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT);
    return n;
}

static unsigned twin_shape_bucket(uint32_t w, uint32_t h, VkFormat format, VkImageAspectFlags aspect)
{
    return twin_bucket((w * 31u + h) * 31u + (uint32_t)format * 7u + aspect);
}

/* Give each request the first free match, just as in a forward search.
 * Build in reverse so equal shapes come out in the original order. */
static unsigned twin_match(TwinNeed *need, unsigned n, TwinShape missing[TWINS])
{
    memset(between.head, 0, sizeof between.head);
    for (unsigned i = between.twins; i-- > 0; ) {
        Twin *t = &between.twin[i];
        t->title = VK_NULL_HANDLE;
        const unsigned bucket = twin_shape_bucket(t->w, t->h, t->format, t->aspect);
        between.next[i] = between.head[bucket];
        between.head[bucket] = (uint16_t)(i + 1);
    }
    unsigned count = 0;
    for (unsigned j = 0; j < n; ++j) {
        const TwinShape *shape = &need[j].shape;
        uint16_t *link = &between.head[twin_shape_bucket(shape->w, shape->h, shape->format, shape->aspect)];
        while (*link) {
            const Twin *t = &between.twin[*link - 1];
            if (t->w == shape->w && t->h == shape->h && t->format == shape->format && t->aspect == shape->aspect)
                break;
            link = &between.next[*link - 1];
        }
        if (!*link) missing[count++] = *shape;
        else if (need[j].title) {
            const unsigned i = *link - 1;
            *link = between.next[i];
            between.twin[i].title = need[j].title;
            need[j].title = VK_NULL_HANDLE;
        }
    }
    return count;
}

static void twin_refused(const TwinShape *need, const RtColor *shown)
{
    const uint64_t left = rt_available();
    between.rest = rt_presents + TWIN_REST;
    if (!between.refused_room) LOG("[BETWEEN] no room for %ux%u beside %llu MiB of at most %llu MiB and with "
        "%llu MiB left of %llu MiB for surfaces: only the title's pictures are shown", need->w, need->h,
        (unsigned long long)(between.bytes >> 20), (unsigned long long)(between_limit(shown) >> 20),
        (unsigned long long)(left >> 20), (unsigned long long)(rt_budget >> 20));
    between.refused_room = 1;
}

/* Of other sizes, not used for a while. Its framebuffers are gone already. */
static void twins_drop_old(void)
{
    for (unsigned i = between.twins; i-- > 0; )
        if (!between.twin[i].title && between.twin[i].used + TWIN_REST < rt_presents) twin_drop(&between.twin[i]);
}

static int twin_add(const TwinShape *need, const RtColor *shown)
{
    if (between.twins == TWINS) return 0;
    const uint64_t begun = clock_ns();
    if (!twin_make(&between.twin[between.twins], need->w, need->h, need->format, need->aspect, between_limit(shown)))
        return 0;
    const uint64_t took = clock_ns() - begun;
    between.make_ns = took > between.make_ns ? took : (between.make_ns * 7u + took) / 8u;
    ++between.twins;
    return 1;
}

/* Made ahead and never drawn into: nothing of the GPU's names them, so they can
 * go at any time. */
static void twins_drop_fresh(void)
{
    for (unsigned i = between.twins; i-- > 0; ) if (between.twin[i].fresh) twin_drop(&between.twin[i]);
}

/* NULL if all twins are there. Nothing waits here for the GPU, and with a time
 * limit not for the driver either: then pc_vk_between_prepare makes what is
 * missing. Without a limit it is made here, all or nothing. */
static const char *between_twins(const RtColor *shown, const BetweenBudget *budget, int *surfaces)
{
    static TwinNeed need[TWINS];
    if (rt_presents < between.rest) return "graphics memory needed elsewhere";
    const unsigned n = twin_needs(shown, need);
    if (n > TWINS) return "too many surfaces";
    const unsigned missing = twin_match(need, n, between.pending.shape);
    /* A picture needs a framebuffer for each surface at most, and one for each
     * of its uses with another depth. They pile up while the title's change
     * places. */
    if (missing || between.frames + 2 * n > TWIN_FRAMES) {
        if (missing && budget->latest) {
            between.pending.frame = vk.frame;
            between.pending.serial = vk.work->serial;
            between.pending.presents = rt_presents;
            between.pending.display = budget->display;
            between.pending.commands = kept.count;
            between.pending.count = missing;
            *surfaces = 1;
            return "no time for new surfaces";
        }
        if (!between_done(0)) return "surfaces still in use";
        between_frames_drop();
    }
    if (missing) twins_drop_old();
    const unsigned had = between.twins;
    for (unsigned j = 0; j < n; ++j) {
        if (!need[j].title) continue;
        if (!twin_add(&need[j].shape, shown)) {
            while (between.twins > had)
                if (!twin_drop(&between.twin[between.twins - 1])) break;
            twins_drop_fresh();
            twin_refused(&need[j].shape, shown);
            return "no room for its surfaces";
        }
        between.twin[between.twins - 1].title = need[j].title;
    }
    between.refused_room = 0;
    /* Allocation can reorder twins. Index only the final assignment, keeping
     * the original lookup order when two handles share a bucket. */
    memset(between.head, 0, sizeof between.head);
    for (unsigned i = between.twins; i-- > 0; ) {
        Twin *t = &between.twin[i];
        t->layout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (!t->title) continue;
        t->used = rt_presents;
        t->fresh = 0;
        const unsigned bucket = twin_bucket((uintptr_t)t->title);
        between.next[i] = between.head[bucket];
        between.head[bucket] = (uint16_t)(i + 1);
    }
    return NULL;
}

/* While the title's picture waits for its turn, with all its work at the GPU:
 * what the following ones need, one surface after the other for as long as
 * there is time. What is not made now is made in the next wait. If the memory
 * does not suffice for all of it, none of it stays. A call to the driver cannot
 * be cut short, so each is only begun with twice the time of the longest one of
 * late to spare, and half a millisecond. One long call is forgotten little by
 * little when it stops the others, or it would stop them for good. */
static int between_time_for(uint64_t before_ns)
{
    if (clock_ns() + 2u * between.make_ns + 500000u <= before_ns) return 1;
    between.make_ns -= between.make_ns / 8u;
    return 0;
}

int pc_vk_between_prepare(uint64_t before_ns)
{
    static TwinNeed need[TWINS];
    RtColor *c = rt_presented;
    unsigned missing = 0, made = 0;
    if (!between_time_for(before_ns) || vk.frame_open || between.early != vk.frame) return 0;
    BetweenBudget budget = { .latest = before_ns, .display = pc_vk_display_generation() };
    if (pc_vk_between_off() || rt_presents < between.rest || between.shown || !between_continue(&budget)) return 0;
    const uint64_t begun = clock_ns();
    /* Only this wait can consume the allocation list from between_twins.
     * A draw, even on this same frame, always proves the full list again. */
    const int matched = between.pending.count && between.pending.frame == vk.frame;
    if (matched) {
        missing = between.pending.count;
        between.pending.count = 0;
        if (!c || !rt_display_resolved || !kept.on || kept.broken || held.active ||
            between.pending.serial != vk.work->serial || between.pending.presents != rt_presents ||
            between.pending.commands != kept.count || between.pending.display != budget.display) return 0;
    } else {
        /* Independent preparation without a preceding timed draw. */
        unsigned sets;
        between.pending.count = 0;
        if (between_against(c, &sets, &budget)) return 0;
        const unsigned n = twin_needs(c, need);
        if (n > TWINS || !(missing = twin_match(need, n, between.pending.shape))) return 0;
    }
    if (!between_continue(&budget) || !between_time_for(before_ns) || !between_commands()) return 0;
    int stale = 0;
    for (unsigned i = 0; i < between.twins; ++i)
        stale |= !between.twin[i].title && between.twin[i].used + TWIN_REST < rt_presents;
    if (stale && between_time_for(before_ns) && between_done(0)) {
        between_frames_drop();
        twins_drop_old();
    }
    for (unsigned j = 0; j < missing && !vk.device_failed; ++j) {
        if (!between_continue(&budget) || !between_time_for(before_ns)) break;
        if (!twin_add(&between.pending.shape[j], c)) {
            twins_drop_fresh();
            twin_refused(&between.pending.shape[j], c);
            return -1;
        }
        Twin *t = &between.twin[between.twins - 1];
        /* The next draw assigns the image by shape after its own proof. */
        t->fresh = 1;
        t->used = rt_presents;
        ++made;
    }
    /* The executor includes this in its step report. A separate stderr
     * write here can block the original well past the preparation budget. */
    if (between.log && made)
        snprintf(between.detail, sizeof between.detail, "%s requirements, prepared %u/%u in %llu us, longest %llu us",
                 matched ? "matched" : "independent", made, missing, (unsigned long long)(clock_ns() - begun) / 1000,
                 (unsigned long long)between.make_ns / 1000);
    return (int)made;
}

static void twin_layout(Twin *t, VkImageLayout to)
{
    if (t->layout == to) return;
    image_layout(vk.cmd, t->img, t->aspect, t->layout, to);
    t->layout = to;
}

/* The title's own surfaces that repeated draws sample, ready for that, and
 * with `back` as they were. The layouts that the renderer tracks do not
 * change: they stay true with this picture and without it. */
static void between_borrow(int back)
{
#define BORROW(image, aspects, layout) do {                                                                      \
        if ((layout) != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)                                                \
            image_layout(vk.cmd, image, aspects, back ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : (layout),     \
                         back ? (layout) : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);                            \
    } while (0)
    for (unsigned i = 0; i < rt_color_n; ++i) {
        const RtColor *c = rt_colors[i];
        if (c->again.sampled == between.look && !between_again(&c->again) && !c->depth_only)
            BORROW(c->tex.img, VK_IMAGE_ASPECT_COLOR_BIT, c->layout);
    }
    for (unsigned i = 0; i < rt_depth_n; ++i) {
        const RtDepth *z = rt_depths[i];
        if (z->again.sampled == between.look && !between_again(&z->again)) BORROW(z->img, BETWEEN_DEPTH, z->layout);
    }
#undef BORROW
}

/* What the title's picture left in the surfaces that are not cleared. */
static int between_begin(void)
{
    for (unsigned i = 0; i < rt_color_n; ++i) {
        const RtColor *c = rt_colors[i];
        Twin *to;
        if (!between_again(&c->again) || !c->again.copied) continue;
        if (!(to = twin_of(c->tex.img))) return 0;
        if (c->layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
            image_layout(vk.cmd, c->tex.img, VK_IMAGE_ASPECT_COLOR_BIT, c->layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        twin_layout(to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        rt_copy(c->tex.img, to->img, VK_IMAGE_ASPECT_COLOR_BIT, to->w, to->h);
        if (c->layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
            image_layout(vk.cmd, c->tex.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, c->layout);
    }
    return 1;
}

/* The same copy, of the twin. 0 if it cannot be made. */
static int between_copy(const RtColor *color, const RtDepth *depth)
{
    Twin *from = twin_of(color ? color->tex.img : depth->img);
    Twin *to = twin_of(color ? color->feedback.img : depth->packed->tex.img);
    if (!to) return 1;                  /* of a surface that is not drawn again */
    if (!from) return 0;
    if (color) {
        twin_layout(from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        twin_layout(to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        rt_copy(from->img, to->img, VK_IMAGE_ASPECT_COLOR_BIT, to->w, to->h);
        return 1;
    }
    const VkImageViewCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = from->img,
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = from->format,
        .subresourceRange = { VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1, 0, 1 } };
    const VkDescriptorSetAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = between.sets, .descriptorSetCount = 1, .pSetLayouts = &vk.packed_depth_dsl };
    VkDescriptorSet set;
    if (!from->stencil && vkCreateImageView(vk.dev, &ci, NULL, &from->stencil) != VK_SUCCESS) {
        from->stencil = VK_NULL_HANDLE;
        return 0;
    }
    const VkFramebuffer fb = twin_frame(vk.packed_depth_pass, to->w, to->h, to->view, VK_NULL_HANDLE);
    if (!fb || vkAllocateDescriptorSets(vk.dev, &ai, &set) != VK_SUCCESS) return 0;
    packed_depth_set(set, from->sample, from->stencil);
    twin_layout(from, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    twin_layout(to, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    packed_depth_pass(fb, to->view, set, to->w, to->h);
    return 1;
}

/* The set of a draw that samples a surface with a twin; without one, `own`. */
static VkDescriptorSet between_set(uint32_t use, VkDescriptorSet own)
{
    if (!use || between.set[use - 1]) return use ? between.set[use - 1] : own;
    const KeptUse *u = &kept.uses[use - 1];
    VkImageView views[STAGES];
    int other = 0;
    for (unsigned st = 0; st < STAGES; ++st) {
        const Twin *t = twin_of(u->img[st]);
        views[st] = t ? t->sample : u->view[st];
        other |= t != NULL;
    }
    return between.set[use - 1] = other ? set_make(between.sets, views, u->sampler) : own;
}

/* Before the pass that begins at `i`: what it samples can be sampled, and
 * what it draws into is ready for it. 0 if there is no framebuffer. */
static VkFramebuffer between_pass(size_t i, const RtColor *c, BetweenBudget *budget, HeldCommand *out)
{
    Twin *color = c->depth_only ? NULL : twin_of(c->tex.img), *depth = c->depth ? twin_of(c->depth->img) : NULL;
    if ((!color && !c->depth_only) || (!depth && c->depth)) return VK_NULL_HANDLE;
    for (; ++i < kept.end && kept.list[i].kind != HELD_PASS_END; ) {
        if (!(i & 255u) && !between_continue(budget)) return VK_NULL_HANDLE;
        if (kept.list[i].kind != HELD_SET || !kept.list[i].u.set.use) continue;
        const KeptUse *u = &kept.uses[kept.list[i].u.set.use - 1];
        for (unsigned st = 0; st < STAGES; ++st) {
            Twin *t = twin_of(u->img[st]);
            if (t) twin_layout(t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    }
    if (color) twin_layout(color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (depth) twin_layout(depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    out->u.pass.color = color ? color->view : VK_NULL_HANDLE;
    out->u.pass.depth = depth ? depth->view : VK_NULL_HANDLE;
    return twin_frame(c->pass, c->raster_width, c->raster_height, out->u.pass.color, out->u.pass.depth);
}

/* The draws once more, into vk.cmd. How many got another bank, or -1. */
static int between_record(const RtColor *c, PcVkBetweenBank bank, const Twin **shown, BetweenBudget *budget)
{
    Twin *color = twin_of(c->tex.img), *canvas = twin_of(vk.color);
    int moved = 0;
    /* After everything of the title's picture, which is another submission. */
    const VkMemoryBarrier after = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    if (!color || vkResetDescriptorPool(vk.dev, between.sets, 0) != VK_SUCCESS) return -1;
    if (kept.uses_n) memset(between.set, 0, kept.uses_n * sizeof *between.set);
    vkCmdPipelineBarrier(vk.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 1, &after, 0, NULL, 0, NULL);
    between_borrow(0);
    if (!between_begin()) return -1;
    const RtColor *target = NULL;
    int inside = 0, again = 0;           /* inside: the displayed target */
    uint32_t place = 0;
    for (size_t i = 0; i < kept.end; ++i) {
        if (!(i & 63u) && !between_continue(budget)) {
            if (target) scene_pass_end();
            return -1;
        }
        /* Capture is off for this entire recording. Reuse the immutable
         * command unless the second picture needs a different binding. */
        const HeldCommand *k = &kept.list[i];
        HeldCommand changed;
        RtColor *color_of;
        RtDepth *depth_of;
        if (between_copied(k, &color_of, &depth_of)) {
            if (!between_copy(color_of, depth_of)) return -1;
            /* The rest of the title's own pass is not for the second picture. */
            target = NULL;
            inside = 0;
            continue;
        }
        switch (k->kind) {
        case HELD_PASS:
            target = k->u.pass.target;
            if (target && !between_again(&target->again)) target = NULL;
            if (!target) continue;
            inside = target == c;
            if (again++) {
                VkMemoryBarrier b = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER };
                b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                b.dstAccessMask = b.srcAccessMask | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                  VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
                vkCmdPipelineBarrier(vk.cmd, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,
                                     0, 1, &b, 0, NULL, 0, NULL);
            }
            changed.kind = HELD_PASS;
            changed.u.pass.pass = k->u.pass.pass;
            changed.u.pass.area = k->u.pass.area;
            changed.u.pass.fb = between_pass(i, target, budget, &changed);
            if (!changed.u.pass.fb) return -1;
            k = &changed;
            break;
        case HELD_SET: {
            if (!target) continue;
            const VkDescriptorSet set = between_set(k->u.set.use, k->u.set.set);
            if (!set) {
                scene_pass_end();
                return -1;
            }
            /* Another surface has a view of its own: its draws stay as they
             * are, but for those into a shadow map. */
            const float *rows = NULL;
            const int light = target->depth_only;
            const int how = (inside || light) && k->u.set.id ? bank(k->u.set.id, light, &rows) : 0;
            if (how == 1 && rows) {
                const VkDeviceSize at = ring_take(&vk.work->ubo, 192 * 16, vk.ubo_align);
                memcpy(vk.work->ubo.map + at, rows, 192 * 16);
                place = (uint32_t)at;
            }
            if (set == k->u.set.set && !(how && place)) break;
            changed.kind = HELD_SET;
            changed.u.set = k->u.set;
            changed.u.set.set = set;
            if (how && place) {
                changed.u.set.offsets[1] = place;
                ++moved;
            }
            k = &changed;
            break;
        }
        case HELD_COPY: case HELD_BLIT: case HELD_CLEAR_COLOR: case HELD_CLEAR_DEPTH:
        case HELD_MEMORY_BARRIER: case HELD_IMAGE_BARRIER: case HELD_TIMESTAMP:
            continue;
        default:
            if (!target) continue;
        }
        held_record(k);
        if (k->kind == HELD_PASS_END) target = NULL, inside = 0;
    }

    /* As the title's picture reaches the canvas, if they differ. */
    twin_layout(color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (canvas) {
        VkImageBlit b = {0};
        b.srcSubresource.aspectMask = b.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        b.srcSubresource.layerCount = b.dstSubresource.layerCount = 1;
        b.srcOffsets[1] = (VkOffset3D){ (int32_t)color->w, (int32_t)color->h, 1 };
        b.dstOffsets[1] = (VkOffset3D){ (int32_t)vk.tw, (int32_t)vk.th, 1 };
        twin_layout(canvas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        put_blit(color->img, canvas->img, &b);
        twin_layout(canvas, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    }
    between_borrow(1);
    vkCmdPipelineBarrier(vk.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 1, &after, 0, NULL, 0, NULL);
    *shown = canvas ? canvas : color;
    return moved;
}

/* GPU time of the title's picture, whose fence has signaled. Its slot is not
 * retired here: the second picture still uses what belongs to it. */
static uint64_t between_title_ns(const FrameSlot *slot)
{
    uint64_t at[GPU_QUERIES], total, stage[PC_VK_GPU_STAGES];
    const uint64_t now = clock_ns();
    if (slot->stamped &&
        vkGetQueryPoolResults(vk.dev, slot->queries, 0, GPU_STAMPS + 2u * slot->spans, sizeof at, at,
                              sizeof at[0], VK_QUERY_RESULT_64_BIT) == VK_SUCCESS &&
        gpu_slot_times(slot, at, now, &total, stage)) return total;
    return pc_between_title_fallback(now, slot->submitted_ns, slot->parts ? pc_vk_recent_gpu_ns() : 0);
}

/* No polling, logging or Vulkan calls here: the final check is made
 * holding submit_lock, before even resetting the fence. */
static int between_fits(BetweenBudget *budget, PcVkBetweenCost *cost, uint64_t at, uint64_t need)
{
    cost->shortfall_ns = pc_between_shortfall(at, budget->latest, need);
    if (!cost->shortfall_ns) return 1;
    /* A veto without submission must not prevent all future measurements. */
    between.share = (between.share * 7u + 64u) / 8u;
    budget->stop = "no time left";
    budget->expired = 1;
    return 0;
}

/* 1 submitted, 0 not. Shutdown waits for this fence like for the others. */
static int between_submit(BetweenBudget *budget, PcVkBetweenCost *cost, uint64_t need)
{
    const VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1,
                              .pCommandBuffers = &between.cmd };
    pthread_mutex_lock(&submit_lock);
    if (submit_closed || !between_current(budget) || !between_fits(budget, cost, budget->checked_ns, need)) {
        pthread_mutex_unlock(&submit_lock);
        return 0;
    }
    VkResult result = vkResetFences(vk.dev, 1, &between.fence);
    if (result == VK_SUCCESS) result = vkQueueSubmit(vk.queue, 1, &si, between.fence);
    if (result == VK_SUCCESS) {
        submit_fences[FRAME_SLOTS] = between.fence;
        last_picture_overwritten();     /* the window can have shown a twin last */
    }
    pthread_mutex_unlock(&submit_lock);
    return device_ok(result, "submit the second picture");
}

#define BETWEEN_COARSE_NS 3000000u

/* 1 when it has signaled, 0 when it has not by then, -1 on an error. The time
 * of a title's picture that is still to be shown can come meanwhile. */
static int between_wait(VkFence fence, uint64_t latest_ns)
{
    VkResult r;
    for (;;) {
        if (vk.device_failed) return -1;
        uint64_t left = MAXSPIN_FENCE_TIMEOUT_NS;
        const uint64_t now = clock_ns();
        if (latest_ns) left = latest_ns > now ? latest_ns - now : 0;
        const int turn = later.waiting && (!latest_ns || later.due < latest_ns);
        /* A wait of the driver can end 3 ms after its time. So the last of the
         * way to a turn is taken in short steps. */
        if (turn) left = later.due > now + BETWEEN_COARSE_NS ? later.due - now - BETWEEN_COARSE_NS : 0;
        r = vkWaitForFences(vk.dev, 1, &fence, VK_TRUE, left);
        if (!turn || r != VK_TIMEOUT) break;
        if (clock_ns() >= later.due) (void)later_present();
        else if (!left) {
#ifdef _WIN32
            SwitchToThread();
#else
            nanosleep(&(struct timespec){ .tv_nsec = 50000 }, NULL);
#endif
        }
    }
    if (r == VK_TIMEOUT && latest_ns) return 0;
    return device_ok(r, "wait for the second picture") ? 1 : -1;
}

/* The title's picture is submitted first, on its own. While the GPU draws it,
 * the second one is recorded. Then the time that the first one really took
 * tells whether the second can be ready in time. If not, it is not submitted
 * and nothing of it is left to wait for. */
void pc_vk_between_parts(int on) { frame_parts = on && !sn_enabled && !vsj_backend_enabled(); }

/* After a replay, give the GPU the live original's draws and canvas copy
 * during an existing wait. A flush can reuse the same slot and a new pass
 * can reuse the same color between the copy and the stall. Neither is ours.
 * No texture waits, window images or fence changes on this path. Each
 * frame slot owns its spare command buffers. frame_begin already waits
 * for this slot and orders its uploads after the other slot's writes. */
int pc_vk_live_part(uint32_t color, uint64_t latest_ns, uint64_t display)
{
    if (!latest_ns || !vk.ready || vk.device_failed || pc_vk_stopping() || !vk.frame_open || !vk.work ||
        vk.work->serial || vk.work->parts || vk.work->capture || vk.in_pass || texture_jobs ||
        frame_parts || kept.on || kept.wanted || later.waiting || between_slot || between.shown ||
        !color || !rt_display_resolved || !rt_presented || rt_presented->desc.color != color ||
        rt_display_recording != vk.frame || rt_display_draws != gpu_work.draws || between_config()) return 0;
    return frame_part(latest_ns, display);
}

/* The rest of the title's picture goes to the GPU now, and what was kept of it
 * stays good for a second one. */
void pc_vk_between_submit(void)
{
    if (!vk.ready || vk.device_failed || !vk.frame_open || !rt_display_resolved || pc_vk_between_off()) return;
    frame_enqueue(VK_NULL_HANDLE, VK_NULL_HANDLE);
    if (!vk.device_failed && vk.work->serial) between.early = vk.frame;
}

uint64_t pc_vk_between_title(uint64_t latest_ns)
{
    FrameSlot *slot = vk.work;
    if (vk.device_failed || vk.frame_open || !slot->serial || between_wait(slot->fence, latest_ns) != 1) return 0;
    return clock_ns() - slot->submitted_ns;
}

PcVkBetweenResult pc_vk_draw_between(PcVkBetweenBank bank, uint64_t latest_ns, PcVkBetweenCost *cost)
{
    RtColor *c = rt_presented;
    unsigned sets;
    BetweenBudget budget = { .latest = latest_ns, .display = pc_vk_display_generation() };
    *cost = (PcVkBetweenCost){ .title_ns = PC_VK_NS_UNKNOWN, .second_ns = PC_VK_NS_UNKNOWN,
                               .left_ns = PC_VK_NS_UNKNOWN, .record_ns = PC_VK_NS_UNKNOWN };
    between.shown = NULL;
    between.pending.count = 0;
    between.redone = 0;
    between.detail[0] = between.also[0] = 0;
    const char *against = pc_vk_between_off();
    if (against) return between_refuse(against);
    /* What an earlier one left in flight. */
    if (between_slot && !between_done(0)) return between_refuse("the last one is not finished");
    if (between_continue(&budget)) against = between_against(c, &sets, &budget);
    if (budget.stop) {
        /* Draws of the next frame may follow immediately, even before
         * present. Close the original recording just as on a late fence. */
        pc_vk_between_submit();
        return between_interrupted(&budget);
    }
    if (against) return between_refuse(against);
    cost->checked = 1;
    /* First of all the title's work. Nothing of this holds it back. */
    FrameSlot *slot = vk.work;
    pc_vk_between_submit();
    if (vk.device_failed || !slot->serial) return between_refuse("title's picture not submitted");
    if (!between_continue(&budget)) return between_interrupted(&budget);
    if (!between_commands()) return between_refuse("no memory");
    if (!between_continue(&budget)) return between_interrupted(&budget);
    if ((against = between_twins(c, &budget, &cost->surfaces))) return between_refuse(against);
    if (!between_continue(&budget)) return between_interrupted(&budget);
    const uint64_t record_at = budget.checked_ns;
    kept.on = 0;
    between.early = 0;                  /* its list is used up */
    const VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                          .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (!device_ok(vkResetCommandPool(vk.dev, between.pool, 0), "reset second picture") ||
        !device_ok(vkBeginCommandBuffer(between.cmd, &bi), "begin second picture"))
        return between_refuse("commands");
    const VkCommandBuffer title = vk.cmd;
    const Twin *shown = NULL;
    const VkDeviceSize at = slot->ubo.at;
    vk.cmd = between.cmd;
    match_vk.second = 1;
    const int moved = between_record(c, bank, &shown, &budget);
    match_vk.second = 0;
    vk.cmd = title;
    vk.bound_pipe = VK_NULL_HANDLE;
    vk.bound_set = VK_NULL_HANDLE;
    if (budget.stop || !between_continue(&budget)) {
        /* No command referencing these constants will be submitted. The
         * private command pool is reset before its next recording. */
        slot->ubo.at = at;
        return between_interrupted(&budget);
    }
    if (moved < 0) return between_refuse("no memory");
    if (!device_ok(vkEndCommandBuffer(between.cmd), "end second picture")) return between_refuse("commands");
    if (!moved) return between_refuse("nothing moved");
    if (!between_continue(&budget)) return between_interrupted(&budget);
    if (latest_ns && budget.checked_ns >= record_at) cost->record_ns = budget.checked_ns - record_at;
    const int ended = between_wait(slot->fence, latest_ns);
    if (ended < 0) return between_refuse("commands");
    if (!ended) {
        between_refuse("title's picture took too long");
        return PC_VK_BETWEEN_NO_TIME;
    }
    cost->title_ns = between_title_ns(slot);
    cost->left_ns = clock_ns() - slot->submitted_ns;
    if (!between_continue(&budget)) return between_interrupted(&budget);
    if ((against = pc_vk_between_off())) return between_refuse(against);

    /* Check the same estimate both before and after waiting for the queue. */
    const uint64_t begun = clock_ns();
    const uint64_t need = pc_between_need(cost->title_ns, between.share);
    if (!between_fits(&budget, cost, begun, need) || !between_submit(&budget, cost, need))
        return budget.stop ? between_interrupted(&budget) : between_refuse("commands");
    between_slot = slot;
    const int finished = between_wait(between.fence, latest_ns);
    if (finished < 0) return between_refuse("commands");
    const uint64_t done = clock_ns();
    if (done >= begun && done != PC_VK_NS_UNKNOWN)
        between.share = pc_between_share(between.share, cost->title_ns, done - begun, finished);
    if (!finished) {
        /* Left to the GPU. Nobody waits for it before the slot is used again. */
        between_refuse("not finished in time");
        return PC_VK_BETWEEN_LATE;
    }
    if (done >= begun && done != PC_VK_NS_UNKNOWN) cost->second_ns = done - begun;
    between_retired();                  /* between_wait already proved completion */
    between.shown = shown;
    if (latest_ns && done > latest_ns) {
        between.shown = NULL;
        between_refuse("finished late");
        return PC_VK_BETWEEN_LATE;
    }
    return PC_VK_BETWEEN_DRAWN;
}

uint64_t pc_vk_recent_gpu_ns(void) { return atomic_load_explicit(&gpu_recent_ns, memory_order_relaxed); }

/* ── Showing it ────────────────────────────────────────────────────────── */

static PcVkResult between_skip(const char *why)
{
    between.shown = NULL;
    between.refusal = why;
    return vk.device_failed ? PC_VK_FAILED : PC_VK_SKIPPED;
}

/* Reported under its own kind, with the number of the title's picture before
 * it. Its GPU work stays in the sums of the title's next one: nobody waits here
 * to measure it. So how long it was ready before its refresh is not known, and
 * the display clock is not moved for it. What became of it is read together
 * with the title's next picture. */
static void between_told(const ScanoutRequest *asked, uint64_t queued_ns)
{
    PcVkFrameEvent event = { .version = PC_VK_FRAME_EVENT_VERSION, .kind = PC_VK_EVENT_QUEUED, .result = PC_VK_QUEUED,
                             .picture = PC_VK_PICTURE_BETWEEN, .source_id = gpu_source_id, .time_ns = queued_ns,
                             .fence_ns = PC_VK_NS_UNKNOWN, .gpu_ns = PC_VK_NS_UNKNOWN };
    for (unsigned i = 0; i < PC_VK_GPU_STAGES; ++i) event.gpu_stage_ns[i] = PC_VK_NS_UNKNOWN;
    scanout_queued(asked, queued_ns, PC_VK_NS_UNKNOWN, 0);
    pthread_mutex_lock(&gpu_lock);
    gpu_event(&event);
    pthread_mutex_unlock(&gpu_lock);
}

/* ── Two pictures at once ──────────────────────────────────────────────── */

void pc_vk_between_pairs(int on)
{
    /* A request made after startup can use the existing capacity. Only
     * a normal window change may replace a smaller working chain. */
    between_pairs = on != 0;
}

int pc_vk_can_keep(void) { return between_pairs && vk.window_requested && vk.swap_n >= 4 && !pc_vk_between_off(); }
void pc_vk_between_keep(uint64_t due_ns) { between.keep = due_ns; }

static int between_keep_begin(int have)
{
    if (!between.keep) return 0;
    if (have && pc_vk_can_keep() && !later.waiting) return 1;
    between.keep = 0;
    between.refusal = have ? "the window cannot keep one" : "no image of the window free";
    return 0;
}

/* Only the title may allocate the area filter or drain for a new size.
 * Once reduce_make or reduce_image has remembered a failure, window_blit
 * already uses a linear blit for that output. Both pictures can use it. */
static int between_output_ready(void)
{
    VkOffset3D to[2];
    present_rect(vk.swap_ext.width, vk.swap_ext.height, to);
    const uint32_t width = (uint32_t)(to[1].x - to[0].x), height = (uint32_t)(to[1].y - to[0].y);
    if (!width || !height || vk.device_failed) return 0;
    if (output_choose(width, height) != OUTPUT_AREA) return 1;
    if (!reduce.ready) return reduce.tried;
    return (reduce.width == width && reduce.height == height) ||
           (reduce.refused_width == width && reduce.refused_height == height);
}

/* Whether the window can take the picture in between as well. The title's has
 * an image already. The other one waits for nothing. */
static int between_pair_begin(uint32_t *image)
{
    if (!between.shown) return 0;
    if (between_slot || !between_done(0)) {
        between.refusal = "the last one is not finished";
        return 0;
    }
    if (!between_output_ready()) {
        between.refusal = "window size";
        return 0;
    }
    const VkResult r = vkAcquireNextImageKHR(vk.dev, vk.swap, 0, between.acquired, VK_NULL_HANDLE, image);
    if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
        if (*image < vk.swap_n) return 1;
        device_ok(VK_ERROR_INITIALIZATION_FAILED, "acquired image index outside chain");
    } else if (r == VK_ERROR_OUT_OF_DATE_KHR) vk.must_replace_swap = 1;
    else if (r != VK_TIMEOUT && r != VK_NOT_READY) wsi_error("acquire", r);
    between.refusal = "no image of the window free";
    return 0;
}

/* Into the open recording, before the title's own. */
static int between_pair_draw(uint32_t image, WindowPicture *picture)
{
    const Twin *t = between.shown;
    image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    reduce.other = 1;
    const int drawn = window_blit(t->img, t->view, image, picture);
    reduce.other = 0;
    if (!drawn) return 0;
    image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    return 1;
}

/* An image whose content is submitted already, with the given names. 1 if the
 * window accepted it. */
static int window_give(uint32_t image, uint64_t present_id, uint64_t source_id, uint32_t kind, uint64_t *queued_ns,
                       ScanoutRequest *asked)
{
    const uint64_t was_present = gpu_present_id, was_source = gpu_source_id;
    const uint32_t was_picture = gpu_picture;
    VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &vk.swap_ready[image],
        .swapchainCount = 1, .pSwapchains = &vk.swap, .pImageIndices = &image };
    pi.pNext = scanout_request(asked);
    const VkResult r = vkQueuePresentKHR(vk.queue, &pi);
    LARGE_INTEGER q;
    const int timed = QueryPerformanceCounter(&q);
    const int queued = r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
    *queued_ns = timed ? ticks_ns(q.QuadPart) : clock_ns();
    if (r == VK_ERROR_DEVICE_LOST) device_ok(r, "present");
    gpu_present_id = present_id;
    gpu_source_id = source_id;
    gpu_picture = kind;
    if (queued && kind == PC_VK_PICTURE_BETWEEN) between_told(asked, *queued_ns);
    else if (queued) scanout_queued(asked, *queued_ns, PC_VK_NS_UNKNOWN, 0);
    else if (asked->id && !vk.device_failed && r != VK_ERROR_OUT_OF_DATE_KHR && r != VK_ERROR_SURFACE_LOST_KHR)
        scanout_refuse("an image was refused", (int)r);
    gpu_present_id = was_present;
    gpu_source_id = was_source;
    gpu_picture = was_picture;
    pc_present_observe(&g_queue_stats, queued, timed ? q.QuadPart : 0);
    if (!queued) {
        /* The title's next present replaces the chain. */
        vk.must_replace_swap = 1;
        if (r != VK_ERROR_OUT_OF_DATE_KHR) wsi_error("present", r);
    }
    return queued;
}

/* Both are submitted, and the picture in between goes to the window. 0 if that
 * refused it, and then the title's goes at once. The two can share the image
 * that they are reduced into: the title's is in it now. */
static int between_pair_present(uint32_t image, const WindowPicture *picture, const WindowPicture *title)
{
    ScanoutRequest asked = {0};
    uint64_t queued_ns;
    between.shown = NULL;
    pair_blit = vk.work->serial;
    if (!window_give(image, 0, between.before, PC_VK_PICTURE_BETWEEN, &queued_ns, &asked)) {
        between.refusal = "window refused it";
        return 0;
    }
    between.took = 1;
    if (picture->from == title->from) last_picture_overwritten();
    else last_picture_shown(picture);
    return 1;
}

static void later_keep(uint32_t image, const WindowPicture *picture)
{
    later.waiting = 1;
    later.image = image;
    later.due = between.keep;
    later.present_id = gpu_present_id;
    last_picture_kept(picture);
}

/* It is told of once, now that it is certain what became of it. */
static void later_told(PcVkResult result, uint64_t queued_ns)
{
    later.waiting = 0;
    later.told = 1;
    later.out = (PcVkKept){ later.present_id, later.due, result == PC_VK_QUEUED ? queued_ns : PC_VK_NS_UNKNOWN, result };
    title_queued_ns = later.out.queued_ns;
    gpu_present_kept(result, result == PC_VK_QUEUED ? queued_ns : clock_ns());
}

static int later_present(void)
{
    ScanoutRequest asked = {0};
    uint64_t queued_ns;
    if (!later.waiting) return 0;
    /* The host can be closing, and then nothing uses the queue any more. */
    if (vk.device_failed || !vk.swap || !queue_client_enter()) {
        later_told(PC_VK_SKIPPED, 0);
        last_picture_kept(NULL);
        return -1;
    }
    if (between_window()) {
        /* Keep the acquired image and its unconsumed signal together. The next
         * original reuses both, or later_forget retires them with the chain. */
        pc_vk_drop_later();
        queue_client_leave();
        return -1;
    }
    const int queued = window_give(later.image, later.present_id, later.present_id, PC_VK_PICTURE_TITLE, &queued_ns,
                                   &asked);
    if (queued) last_picture_kept_shown();
    else last_picture_kept(NULL);
    queue_client_leave();
    later_told(queued ? PC_VK_QUEUED : PC_VK_SKIPPED, queued_ns);
    return queued ? 1 : -1;
}

void pc_vk_drop_later(void)
{
    if (!later.waiting) return;
    later.spare = 1;
    later.spare_image = later.image;
    last_picture_kept(NULL);
    later_told(PC_VK_SKIPPED, 0);
}

/* The image of one that was left out, and what its new content has to wait for. */
static int later_spare(uint32_t *image, VkSemaphore *ready)
{
    if (!later.spare) return 0;
    later.spare = 0;
    *image = later.spare_image;
    *ready = vk.swap_ready[*image];
    return 1;
}

/* The chain is replaced. */
static void later_forget(void)
{
    pc_vk_drop_later();
    later.spare = 0;
}

int pc_vk_between_took(void) { return between.took; }
void pc_vk_between_forget(void) { between.shown = NULL; }
uint64_t pc_vk_later_due(void) { return later.waiting ? later.due : 0; }
int pc_vk_show_later(void) { return later_present(); }
int pc_vk_kept_outcome(PcVkKept *out)
{
    if (!later.told) return 0;
    later.told = 0;
    *out = later.out;
    return 1;
}

static PcVkResult between_present(PcVkFrame *frame)
{
    const Twin *t = between.shown;
    uint32_t image = 0;
    if (frame) *frame = (PcVkFrame){ .result = PC_VK_SKIPPED };
    if (!t || vk.device_failed) return between_skip("nothing to show");
    if (vk.frame_open || between_slot) return between_skip("surfaces still in use");
    if (!vk.window_requested) {
        between.shown = NULL;
        display_effect = t->img;
        vk.canvas_present_submission = vk.frame;
        ++read_receipt;
        if (frame) *frame = (PcVkFrame){ read_receipt, vk.tw, vk.th, PC_VK_OFFSCREEN };
        return PC_VK_OFFSCREEN;
    }
    const char *off = pc_vk_between_off();
    if (off) return between_skip(off);
    /* As frame_begin will choose it. */
    const FrameSlot *slot = vk.slot_count == 2 && vk.work->serial ? &vk.slots[vk.work == vk.slots] : vk.work;
    if (slot->serial && !between_fence_ready(slot->fence)) return between_skip("slot in use");
    if (!between_done(0)) return between_skip("the last one is not finished");
    if (!between_output_ready()) return between_skip("window size");
    VkResult r = vkAcquireNextImageKHR(vk.dev, vk.swap, 0, between.acquired, VK_NULL_HANDLE, &image);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        if (r == VK_ERROR_OUT_OF_DATE_KHR) vk.must_replace_swap = 1;
        else if (r != VK_TIMEOUT && r != VK_NOT_READY) wsi_error("acquire", r);
        return between_skip("no image of the window free");
    }
    if (image >= vk.swap_n) {
        device_ok(VK_ERROR_INITIALIZATION_FAILED, "acquired image index outside chain");
        return between_skip("window image");
    }
    frame_begin();
    if (!vk.frame_open) return between_skip("commands");
    image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    gpu_span_begin(PC_VK_GPU_OUTPUT);
    const OutputKind kind = output_kind;
    WindowPicture picture;
    if (!window_blit(t->img, t->view, image, &picture)) return between_skip("commands");
    output_kind = kind;
    image_layout(draw_cmd(), vk.swap_img[image], VK_IMAGE_ASPECT_COLOR_BIT,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    gpu_span_end();
    const VkSemaphore ready = vk.swap_ready[image];
    frame_enqueue(between.acquired, ready);
    if (vk.device_failed || !vk.work->serial) return between_skip("commands");
    between_blit = vk.work->serial;
    VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &ready,
        .swapchainCount = 1, .pSwapchains = &vk.swap, .pImageIndices = &image };
    ScanoutRequest asked = {0};
    pi.pNext = scanout_request(&asked);
    r = vkQueuePresentKHR(vk.queue, &pi);
    LARGE_INTEGER q;
    const int timed = QueryPerformanceCounter(&q);
    const int queued = r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
    if (r == VK_ERROR_DEVICE_LOST) device_ok(r, "present");
    if (queued) between_told(&asked, timed ? ticks_ns(q.QuadPart) : clock_ns());
    else if (asked.id && !vk.device_failed && r != VK_ERROR_OUT_OF_DATE_KHR && r != VK_ERROR_SURFACE_LOST_KHR)
        scanout_refuse("an image was refused", (int)r);
    pc_present_observe(&g_queue_stats, queued, timed ? q.QuadPart : 0);
    if (!queued) {
        /* As in canvas_present, but the title's next present replaces the chain. */
        vk.must_replace_swap = 1;
        if (r != VK_ERROR_OUT_OF_DATE_KHR) wsi_error("present", r);
        return between_skip("window refused it");
    }
    last_picture_shown(&picture);
    between.shown = NULL;
    ++read_receipt;
    if (frame) *frame = (PcVkFrame){ read_receipt, vk.tw, vk.th, PC_VK_QUEUED };
    return PC_VK_QUEUED;
}

/* The window gets it if it can have it at once. This waits for nothing: not
 * for a slot, not for an image of the window, and a window that needs another
 * swap chain gets it with the title's picture. */
PcVkResult pc_vk_present_between(PcVkFrame *frame)
{
    const PcVkResult result = between_present(frame);
    pc_vk_identify_present(0);          /* the name was for this one */
    return result;
}
