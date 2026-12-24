/* A picture between two of the title's, from the draws of the newer one.
 * Own work: djultra64.
 *
 * The commands that drew into the displayed target are recorded once more,
 * into a color and a depth image that belong only to this file. They are a
 * submission of their own, after the title's picture and before its slot is
 * used again: pipelines, vertices, textures and descriptor sets are still
 * alive. Only the offset of the vertex constants changes. Nothing the title
 * can read back is written.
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
 * otherwise spare them where they stand in the title's picture. */

/* TWIN_COLOR and TWIN_DEPTH stand for the displayed target, the others for
 * whatever the picture asks. */
enum { TWIN_COLOR, TWIN_DEPTH, TWIN_OTHERS, TWINS = 96, TWIN_FRAMES = 96, TWIN_SETS = 1024 };
typedef struct {
    VkImage title;                      /* the image it stands for in this picture */
    VkImage img;
    VkDeviceMemory mem;
    VkImageView view, sample, stencil;  /* sample: of the depth alone, or `view` */
    int copy;                           /* made anew in the picture, so it needs no beginning */
    VkImageLayout layout;
    VkFormat format;
    VkImageAspectFlags aspect;
    uint32_t w, h;
    VkDeviceSize charge;                /* counted with the render targets */
} Twin;
static struct {
    Twin twin[TWINS];
    struct { VkRenderPass pass; VkImageView color, depth; uint32_t w, h; VkFramebuffer fb; } frame[TWIN_FRAMES];
    unsigned twins, frames, look;       /* look: through the commands, for RtAgain */
    int full;                           /* the tables above: they begin again */
    unsigned redone;                    /* surfaces drawn again beside the displayed one */
    VkDescriptorPool sets;
    VkDescriptorSet *set;               /* for each of kept.uses, or none yet */
    uint32_t set_cap;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkFence fence;                      /* never pending outside pc_vk_draw_between */
    uint32_t share;                     /* GPU time expected for 256 of the title's picture */
    unsigned idle;                      /* pictures since the draws were last kept */
    int failed;
    const char *refusal;
} between = { .share = 256 };

const char *pc_vk_between_refusal(void) { return between.refusal ? between.refusal : "none"; }

static void twin_drop(Twin *t)
{
    if (t->sample && t->sample != t->view) vkDestroyImageView(vk.dev, t->sample, NULL);
    if (t->stencil) vkDestroyImageView(vk.dev, t->stencil, NULL);
    if (t->img) rt_image_destroy(t->img, t->mem, t->view);
    rt_gpu_bytes -= t->charge;
    memset(t, 0, sizeof *t);
}

/* Nothing of the second picture may be in flight. */
static void between_drop(void)
{
    for (unsigned i = 0; i < between.frames; ++i) vkDestroyFramebuffer(vk.dev, between.frame[i].fb, NULL);
    for (unsigned i = 0; i < between.twins; ++i) twin_drop(&between.twin[i]);
    between.frames = between.twins = 0;
    between.full = 0;
}

/* The images are as large as the canvas. They stay between one scene and the
 * next, and go when the title's own surfaces need the memory or a minute after
 * the last picture that used them. */
static int between_reclaim(void)
{
    if (!between.twins || !between.idle || !frame_flush(FLUSH_EVICT)) return 0;
    between_drop();
    return 1;
}

void pc_vk_keep_draws(int keep)
{
    kept.wanted = keep != 0;
    if (keep) between.idle = 0;
    else if (between.twins && ++between.idle == 3600) {
        frame_drain();
        if (!vk.device_failed) between_drop();
    }
}

static int twin_make(Twin *t, uint32_t w, uint32_t h, VkFormat format, VkImageAspectFlags aspect)
{
    memset(t, 0, sizeof *t);
    if (!image_make_layers_budget(w, h, 1, 1, 0, format, aspect == VK_IMAGE_ASPECT_COLOR_BIT ? RT_COLOR_USAGE :
                                  RT_DEPTH_USAGE, aspect, &t->img, &t->mem, &t->view, rt_available(), &t->charge)) {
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
    rt_note_peak();
    return 1;
}

/* What stands for this image in the picture, or NULL. */
static Twin *twin_of(VkImage title)
{
    for (unsigned i = 0; i < between.twins; ++i)
        if (title && between.twin[i].title == title) return &between.twin[i];
    return NULL;
}

/* One that is free and fits, or a new one. */
static Twin *twin_take(VkImage title, uint32_t w, uint32_t h, VkFormat format, VkImageAspectFlags aspect)
{
    Twin *t = twin_of(title);
    if (t) return t;
    for (unsigned i = TWIN_OTHERS; i < between.twins && !t; ++i) {
        Twin *x = &between.twin[i];
        if (!x->title && x->w == w && x->h == h && x->format == format && x->aspect == aspect) t = x;
    }
    if (!t) {
        between.full |= between.twins == TWINS;
        if (between.full || !twin_make(&between.twin[between.twins], w, h, format, aspect)) return NULL;
        t = &between.twin[between.twins++];
    }
    t->title = title;
    t->copy = 0;
    t->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    return t;
}

/* A framebuffer of twins. */
static VkFramebuffer twin_frame(VkRenderPass pass, uint32_t w, uint32_t h, VkImageView color, VkImageView depth)
{
    const VkImageView views[2] = { color ? color : depth, depth };
    VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    for (unsigned i = 0; i < between.frames; ++i)
        if (between.frame[i].pass == pass && between.frame[i].color == color && between.frame[i].depth == depth &&
            between.frame[i].w == w && between.frame[i].h == h) return between.frame[i].fb;
    if (between.frames == TWIN_FRAMES) {
        between.full = 1;
        return VK_NULL_HANDLE;
    }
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
    return between.frame[between.frames++].fb = fb;
}

static int between_images(const RtColor *c)
{
    const VkImageAspectFlags za = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    const uint32_t w = c->raster_width, h = c->raster_height;
    const Twin *main = &between.twin[TWIN_COLOR];
    if (between.failed) return 0;
    if (between.twins && (main->w != w || main->h != h || main->format != c->color_format || between.full)) {
        /* Its last use may still be in flight. */
        frame_drain();
        if (vk.device_failed) return 0;
        between_drop();
    }
    if (!between.twins) {
        if (!twin_make(&between.twin[TWIN_COLOR], w, h, c->color_format, VK_IMAGE_ASPECT_COLOR_BIT) ||
            !twin_make(&between.twin[TWIN_DEPTH], w, h, vk.depth_fmt, za)) {
            twin_drop(&between.twin[TWIN_COLOR]);
            between.failed = 1;
            LOG("[BETWEEN] no room for %ux%u, only the title's pictures are shown", w, h);
            return 0;
        }
        between.twins = TWIN_OTHERS;
    }
    for (unsigned i = 0; i < between.twins; ++i) between.twin[i].title = VK_NULL_HANDLE;
    between.twin[TWIN_COLOR].title = c->tex.img;
    between.twin[TWIN_DEPTH].title = c->depth->img;
    between.twin[TWIN_COLOR].layout = between.twin[TWIN_DEPTH].layout = VK_IMAGE_LAYOUT_UNDEFINED;
    return 1;
}

static PcVkBetweenResult between_refuse(const char *why)
{
    between.refusal = why;
    return PC_VK_BETWEEN_REFUSED;
}

static RtColor *between_target(VkFramebuffer fb)
{
    for (unsigned i = 0; i < rt_color_n; ++i) if (rt_colors[i]->fb == fb) return rt_colors[i];
    return NULL;
}

static RtAgain *between_owner(VkImage img)
{
    for (unsigned i = 0; i < rt_color_n; ++i) {
        if (rt_colors[i]->tex.img == img) return &rt_colors[i]->again;
        if (rt_colors[i]->feedback.img == img) return &rt_colors[i]->feedback_again;
    }
    for (unsigned i = 0; i < rt_depth_n; ++i) {
        if (rt_depths[i]->img == img) return &rt_depths[i]->again;
        if (rt_depths[i]->packed && rt_depths[i]->packed->tex.img == img) return &rt_depths[i]->packed->again;
    }
    return NULL;
}

/* Whether this command begins the copy of a surface that draws sample: its
 * color, or its depth as a color. */
static int between_copied(const HeldCommand *k, RtColor **color, RtDepth **depth)
{
    *color = NULL;
    *depth = NULL;
    if (k->kind == HELD_COPY) {
        for (unsigned i = 0; i < rt_color_n && !*color; ++i)
            if (rt_colors[i]->feedback.img && rt_colors[i]->feedback.img == k->u.copy.to &&
                rt_colors[i]->tex.img == k->u.copy.from) *color = rt_colors[i];
    } else if (k->kind == HELD_PASS) {
        for (unsigned i = 0; i < rt_depth_n && !*depth; ++i)
            if (rt_depths[i]->packed && rt_depths[i]->packed->framebuffer == k->u.pass.fb) *depth = rt_depths[i];
    }
    return *color || *depth;
}

/* A clear of all of the target. */
static VkImageAspectFlags between_cleared(const RtColor *c, const HeldCommand *k)
{
    const VkRect2D *r = &k->u.clear.rect.rect;
    VkImageAspectFlags all = 0;
    if (r->offset.x > 0 || r->offset.y > 0 || r->extent.width < c->raster_width ||
        r->extent.height < c->raster_height) return 0;
    for (uint32_t a = 0; a < k->u.clear.count; ++a) all |= k->u.clear.att[a].aspectMask;
    return all;
}

/* Marks every other surface that has to be drawn again (RtAgain.recording).
 * Each mark can ask for more, so this looks until nothing is added. */
static const char *between_mark(RtColor *shown)
{
    int added;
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
        added = 0;
        for (size_t i = 0; i < kept.end; ++i) {
            const HeldCommand *k = &kept.list[i];
            RtColor *color;
            RtDepth *depth;
            if (between_copied(k, &color, &depth)) {
                RtAgain *from = color ? &color->again : &depth->again;
                RtAgain *to = color ? &color->feedback_again : &depth->packed->again;
                if (from->recording == vk.frame) {
                    /* What either held before this picture is gone. */
                    if (to->sampled == look) return "surface reused";
                    from->sampled = look;
                    if (from->drawn != look) from->early = look;
                    if (to->recording != vk.frame) to->recording = vk.frame, added = 1;
                }
                to->drawn = look;
                c = NULL;
            } else if (k->kind == HELD_PASS) {
                c = between_target(k->u.pass.fb);
                /* A second color surface over a depth that is drawn again. */
                if (c && c->again.recording != vk.frame && c->depth && c->depth != shown->depth &&
                    c->depth->again.recording == vk.frame) c->again.recording = vk.frame, ++between.redone;
            } else if (k->kind == HELD_PASS_END) c = NULL;
            else if (!c) continue;
            else if (k->kind == HELD_SET && !k->u.set.use) {
                if (k->u.set.id && c->depth_only && c->depth) c->depth->again.light = look;
            } else if (k->kind == HELD_SET) {
                if (k->u.set.id && c->depth_only && c->depth) c->depth->again.light = look;
                const KeptUse *use = &kept.uses[k->u.set.use - 1];
                for (unsigned st = 0; st < STAGES; ++st) {
                    RtAgain *a = use->img[st] ? between_owner(use->img[st]) : NULL;
                    if (!a) continue;
                    if (c->again.recording != vk.frame) {
                        if (a->recording != vk.frame || a->drawn != look) continue;
                        c->again.recording = vk.frame;
                        ++between.redone;
                        added = 1;
                    }
                    a->sampled = look;
                    if (a->drawn != look) a->early = look;
                    else if (a->light == look && a->recording != vk.frame) a->recording = vk.frame, added = 1;
                }
            } else if (k->kind == HELD_DRAW || k->kind == HELD_DRAW_INDEXED || k->kind == HELD_CLEAR) {
                RtAgain *own[2] = { c->depth_only ? NULL : &c->again, c->depth ? &c->depth->again : NULL };
                for (unsigned j = 0; j < 2; ++j) {
                    if (!own[j]) continue;
                    if (own[j]->sampled == look) {
                        /* What it held before this picture is gone. */
                        if (own[j]->early == look) return "surface reused";
                        if (c->again.recording != vk.frame) {
                            c->again.recording = vk.frame;
                            ++between.redone;
                            added = 1;
                        }
                    }
                    own[j]->drawn = look;
                }
            }
            if (c && c->again.recording == vk.frame && c->depth && c->depth->again.recording != vk.frame) {
                c->depth->again.recording = vk.frame;
                added = 1;
            }
        }
    } while (added);
    return between.redone > (TWINS - TWIN_OTHERS) / 2 ? "too many surfaces" : NULL;
}

/* Every pass into the target, and whether the first one starts empty: the
 * whole depth is cleared before the first draw, or -1. `empty`: the color as
 * well. */
static int between_usable(const RtColor *c, unsigned *sets, int *empty)
{
    int inside = 0, light = 0, passes = 0, drawn = 0;
    VkImageAspectFlags cleared = 0;
    *sets = 0;
    *empty = 0;
    for (size_t i = 0; i < kept.end; ++i) {
        const HeldCommand *k = &kept.list[i];
        if (k->kind == HELD_PASS) {
            inside = k->u.pass.fb == c->fb;
            passes += inside;
            const RtColor *other = inside ? NULL : between_target(k->u.pass.fb);
            light = other && other->depth_only;
        } else if (k->kind == HELD_PASS_END) inside = light = 0;
        else if (light) *sets += k->kind == HELD_SET && k->u.set.id;
        else if (!inside) continue;
        else if (k->kind == HELD_CLEAR) cleared |= between_cleared(c, k);
        else if (k->kind == HELD_SET) *sets += k->u.set.id != 0;
        else if (k->kind == HELD_DRAW || k->kind == HELD_DRAW_INDEXED) {
            if (!(cleared & VK_IMAGE_ASPECT_DEPTH_BIT)) return -1;
            if (!drawn++) *empty = (cleared & VK_IMAGE_ASPECT_COLOR_BIT) != 0;
        }
    }
    return passes && *sets;
}

/* What of the title's picture stops a second one, or NULL. */
static const char *between_against(RtColor *c, unsigned *sets, int *empty)
{
    if (!vk.ready || vk.device_failed || !vk.frame_open || !rt_display_resolved || !c || !c->depth || c->depth_only)
        return "no picture";
    if (sn_enabled || vsj_backend_enabled()) return "observers";
    if (kept.broken) return kept.broken;
    if (!kept.on || held.active) return "incomplete list";
    const int usable = between_usable(c, sets, empty);
    if (usable <= 0) return usable ? "depth not cleared" : "no draws";
    if (vk.work->ubo.at + (VkDeviceSize)*sets * (192 * 16 + vk.ubo_align) > vk.work->ubo.size)
        return "no constant space";
    return between_mark(c);
}

void pc_vk_between_log(int on) { seen.wanted = on; }
unsigned pc_vk_between_redone(void) { return between.redone; }

/* Each surface that was drawn into after a draw had sampled it, with its runs:
 * d draws into it, s and o draws that sample it in the displayed surface and in
 * another one. Kind: c color, z depth, f copy of the drawn surface, p packed
 * depth. */
const char *pc_vk_between_check(char *surfaces, uint32_t size)
{
    unsigned sets, used = 0;
    int empty;
    if (!size) return "no space";
    *surfaces = 0;
    for (unsigned i = 0; i < seen.n && used + 80 < size; ++i) {
        unsigned first = 0, uses = 0, again = 0;
        while (seen.run[first].img != seen.run[i].img) ++first;
        if (first != i) continue;
        for (unsigned j = i; j < seen.n; ++j) {
            if (seen.run[j].img != seen.run[i].img) continue;
            again += uses && seen.run[j].what == SEEN_INTO;
            uses += seen.run[j].what != SEEN_INTO;
        }
        if (!again && !(uses > 1 && seen.run[i].depth > 1)) continue;
        used += (unsigned)snprintf(surfaces + used, size - used, "%s%c%08x:%ux%u:", used ? "," : "",
                                   "czfp"[seen.run[i].depth & 3], seen.run[i].addr, seen.run[i].w, seen.run[i].h);
        for (unsigned j = i; j < seen.n && used + 16 < size; ++j)
            if (seen.run[j].img == seen.run[i].img)
                used += (unsigned)snprintf(surfaces + used, size - used, "%c%u", "dso"[seen.run[j].what],
                                           seen.run[j].count);
    }
    const char *why = between_against(rt_presented, &sets, &empty);
    return why ? why : "ok";
}

/* Its commands, sets, and a fence of its own. */
static int between_commands(void)
{
    const VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                         .queueFamilyIndex = vk.qfam };
    const VkFenceCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    const VkDescriptorPoolSize size[3] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 3 * TWIN_SETS },
                                           { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, STAGES * TWIN_SETS },
                                           { VK_DESCRIPTOR_TYPE_SAMPLER, STAGES * TWIN_SETS } };
    const VkDescriptorPoolCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                            .maxSets = TWIN_SETS, .poolSizeCount = 3, .pPoolSizes = size };
    if (between.set_cap < kept.uses_n) {
        VkDescriptorSet *grown = realloc(between.set, kept.uses_cap * sizeof *grown);
        if (!grown) return 0;
        between.set = grown;
        between.set_cap = kept.uses_cap;
    }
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
    if (vkCreateFence(vk.dev, &fi, NULL, &between.fence) != VK_SUCCESS) between.fence = VK_NULL_HANDLE;
    return between.fence != VK_NULL_HANDLE;
}

static void twin_layout(Twin *t, VkImageLayout to)
{
    if (t->layout == to) return;
    image_layout(vk.cmd, t->img, t->aspect, t->layout, to);
    t->layout = to;
}

/* The twins of every surface that is drawn again. */
static int between_twins(const RtColor *shown)
{
    const VkImageAspectFlags za = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    for (unsigned i = 0; i < rt_color_n; ++i) {
        const RtColor *c = rt_colors[i];
        const RtDepth *z = c->depth;
        if (c == shown || c->again.recording != vk.frame) continue;
        if ((!c->depth_only && !twin_take(c->tex.img, c->raster_width, c->raster_height, c->color_format,
                                          VK_IMAGE_ASPECT_COLOR_BIT)) ||
            (z && !twin_take(z->img, z->raster_width, z->raster_height, vk.depth_fmt, za))) return 0;
    }
    /* And of the copies of them. */
    for (unsigned i = 0; i < rt_color_n; ++i) {
        const RtColor *c = rt_colors[i];
        if (c->feedback_again.recording != vk.frame) continue;
        Twin *t = twin_take(c->feedback.img, c->raster_width, c->raster_height, c->color_format,
                            VK_IMAGE_ASPECT_COLOR_BIT);
        if (!t) return 0;
        t->copy = 1;
    }
    for (unsigned i = 0; i < rt_depth_n; ++i) {
        const RtDepth *z = rt_depths[i];
        if (!z->packed || z->packed->again.recording != vk.frame) continue;
        Twin *t = twin_take(z->packed->tex.img, z->raster_width, z->raster_height, VK_FORMAT_R8G8B8A8_UNORM,
                            VK_IMAGE_ASPECT_COLOR_BIT);
        if (!t) return 0;
        t->copy = 1;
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
    packed_depth_pass(fb, set, to->w, to->h);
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
static VkFramebuffer between_pass(size_t i, const RtColor *c)
{
    Twin *color = c->depth_only ? NULL : twin_of(c->tex.img), *depth = c->depth ? twin_of(c->depth->img) : NULL;
    if ((!color && !c->depth_only) || (!depth && c->depth)) return VK_NULL_HANDLE;
    for (; ++i < kept.end && kept.list[i].kind != HELD_PASS_END; ) {
        if (kept.list[i].kind != HELD_SET || !kept.list[i].u.set.use) continue;
        const KeptUse *u = &kept.uses[kept.list[i].u.set.use - 1];
        for (unsigned st = 0; st < STAGES; ++st) {
            Twin *t = twin_of(u->img[st]);
            if (t && t != color && t != depth) twin_layout(t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    }
    if (color) twin_layout(color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (depth) twin_layout(depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    return twin_frame(c->pass, c->raster_width, c->raster_height, color ? color->view : VK_NULL_HANDLE, depth ? depth->view : VK_NULL_HANDLE);
}

/* A twin begins with what the title's surface holds at the end: draws need
 * not cover all of it. */
static void twin_begin(Twin *t)
{
    twin_layout(t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    rt_copy(t->title, t->img, t->aspect, t->w, t->h);
}

/* The draws once more, into vk.cmd. How many got another bank, or -1. */
static int between_record(const RtColor *c, int empty, PcVkBetweenBank bank)
{
    Twin *color = &between.twin[TWIN_COLOR];
    int moved = 0;
    /* After everything of the title's picture, which is another submission. */
    const VkMemoryBarrier after = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    vkCmdPipelineBarrier(vk.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 1, &after, 0, NULL, 0, NULL);
    /* What the draws leave uncovered shows the title's picture, not the
     * remains of an older one. */
    if (!empty) twin_begin(color);
    for (unsigned i = TWIN_OTHERS; i < between.twins; ++i)
        if (between.twin[i].title && !between.twin[i].copy) twin_begin(&between.twin[i]);
    memset(between.set, 0, kept.uses_n * sizeof *between.set);
    if (kept.uses_n && vkResetDescriptorPool(vk.dev, between.sets, 0) != VK_SUCCESS) return -1;
    const RtColor *target = NULL;
    int inside = 0, again = 0;           /* inside: the displayed target */
    uint32_t place = 0;
    for (size_t i = 0; i < kept.end; ++i) {
        HeldCommand k = kept.list[i];
        RtColor *color_of;
        RtDepth *depth_of;
        if (between_copied(&k, &color_of, &depth_of)) {
            if (!between_copy(color_of, depth_of)) return -1;
            /* The rest of the title's own pass is not for the second picture. */
            target = NULL;
            inside = 0;
            continue;
        }
        switch (k.kind) {
        case HELD_PASS:
            target = between_target(k.u.pass.fb);
            if (target && target->again.recording != vk.frame) target = NULL;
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
            k.u.pass.fb = between_pass(i, target);
            if (!k.u.pass.fb) return -1;
            break;
        case HELD_SET: {
            if (!target) continue;
            k.u.set.set = between_set(k.u.set.use, k.u.set.set);
            if (!k.u.set.set) {
                vkCmdEndRenderPass(vk.cmd);
                return -1;
            }
            /* Another surface has a view of its own: its draws stay as they
             * are, but for those into a shadow map. */
            const float *rows = NULL;
            const int light = target->depth_only;
            const int how = (inside || light) && k.u.set.id ? bank(k.u.set.id, light, &rows) : 0;
            if (how == 1 && rows) {
                const VkDeviceSize at = ring_take(&vk.work->ubo, 192 * 16, vk.ubo_align);
                memcpy(vk.work->ubo.map + at, rows, 192 * 16);
                place = (uint32_t)at;
            }
            if (how && place) {
                k.u.set.offsets[1] = place;
                ++moved;
            }
            break;
        }
        case HELD_COPY: case HELD_BLIT: case HELD_CLEAR_COLOR: case HELD_CLEAR_DEPTH:
        case HELD_MEMORY_BARRIER: case HELD_IMAGE_BARRIER: case HELD_TIMESTAMP:
            continue;
        default:
            if (!target) continue;
        }
        held_record(&k);
        if (k.kind == HELD_PASS_END) target = NULL, inside = 0;
    }

    /* The way of rt_present_copy, from the second picture. */
    twin_layout(color, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    image_layout(vk.cmd, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    if (color->w == vk.tw && color->h == vk.th && color->format == VK_FORMAT_R8G8B8A8_UNORM) {
        rt_copy(color->img, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, vk.tw, vk.th);
    } else {
        VkImageBlit b = {0};
        b.srcSubresource.aspectMask = b.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        b.srcSubresource.layerCount = b.dstSubresource.layerCount = 1;
        b.srcOffsets[1] = (VkOffset3D){ (int32_t)color->w, (int32_t)color->h, 1 };
        b.dstOffsets[1] = (VkOffset3D){ (int32_t)vk.tw, (int32_t)vk.th, 1 };
        put_blit(color->img, vk.color, &b);
    }
    image_layout(vk.cmd, vk.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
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
    return now - slot->submitted_ns;    /* with the wait: never too short */
}

/* 1 submitted, 0 not. Shutdown waits for this fence like for the others. */
static int between_submit(void)
{
    const VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1,
                              .pCommandBuffers = &between.cmd };
    pthread_mutex_lock(&submit_lock);
    if (submit_closed || pc_vk_stopping()) {
        pthread_mutex_unlock(&submit_lock);
        return 0;
    }
    VkResult result = vkResetFences(vk.dev, 1, &between.fence);
    if (result == VK_SUCCESS) result = vkQueueSubmit(vk.queue, 1, &si, between.fence);
    if (result == VK_SUCCESS) submit_fences[FRAME_SLOTS] = between.fence;
    pthread_mutex_unlock(&submit_lock);
    return device_ok(result, "submit the second picture");
}

/* The title's picture is submitted first, on its own. While the GPU draws it,
 * the second one is recorded. Then the time that the first one really took
 * tells whether the second can be ready in time. If not, it is not submitted
 * and nothing of it is left to wait for. */
PcVkBetweenResult pc_vk_draw_between(PcVkBetweenBank bank, uint64_t latest_ns, PcVkBetweenCost *cost)
{
    RtColor *c = rt_presented;
    unsigned sets;
    int moved;
    int empty;
    *cost = (PcVkBetweenCost){ PC_VK_NS_UNKNOWN, PC_VK_NS_UNKNOWN };
    const char *against = between_against(c, &sets, &empty);
    if (against) return between_refuse(against);
    if (!between_images(c) || !between_commands() || !between_twins(c)) return between_refuse("no memory");
    kept.on = 0;
    pass_end();
    /* Part of the title's submission: the layouts hold with and without a
     * second picture. */
    for (unsigned i = 0; i < rt_color_n; ++i)
        if (rt_colors[i]->sampled == vk.frame && rt_colors[i] != c)
            rt_layout(rt_colors[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    for (unsigned i = 0; i < rt_depth_n; ++i)
        if (rt_depths[i]->sampled == vk.frame && rt_depths[i] != c->depth)
            rt_depth_layout(rt_depths[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    /* Of these, only the twins are sampled again. */
    if (!empty) rt_layout(c, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    for (unsigned i = 0; i < rt_color_n; ++i) {
        RtColor *o = rt_colors[i];
        if (o == c || o->again.recording != vk.frame) continue;
        if (!o->depth_only) rt_layout(o, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        if (o->depth && o->depth != c->depth) rt_depth_layout(o->depth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    }

    FrameSlot *slot = vk.work;
    frame_enqueue(VK_NULL_HANDLE, VK_NULL_HANDLE);
    if (vk.device_failed || !slot->serial) return between_refuse("title's picture not submitted");
    const VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                          .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    if (!device_ok(vkResetCommandPool(vk.dev, between.pool, 0), "reset second picture") ||
        !device_ok(vkBeginCommandBuffer(between.cmd, &bi), "begin second picture"))
        return between_refuse("commands");
    const VkCommandBuffer title = vk.cmd;
    vk.cmd = between.cmd;
    moved = between_record(c, empty, bank);
    vk.cmd = title;
    vk.bound_pipe = VK_NULL_HANDLE;
    vk.bound_set = VK_NULL_HANDLE;
    if (!device_ok(vkEndCommandBuffer(between.cmd), "end second picture") ||
        !device_ok(vkWaitForFences(vk.dev, 1, &slot->fence, VK_TRUE, MAXSPIN_FENCE_TIMEOUT_NS),
                   "wait for the title's picture")) return between_refuse("commands");
    cost->title_ns = between_title_ns(slot);
    if (moved < 0) return between_refuse("no memory");
    if (!moved) return between_refuse("nothing moved");

    /* Half a millisecond for the submission and the wake-up. */
    const uint64_t begun = clock_ns();
    if (latest_ns && begun + cost->title_ns * between.share / 256u + 500000u > latest_ns) {
        between_refuse("no time left");
        return PC_VK_BETWEEN_NO_TIME;
    }
    if (!between_submit()) return between_refuse("commands");
    const int finished = device_ok(vkWaitForFences(vk.dev, 1, &between.fence, VK_TRUE, MAXSPIN_FENCE_TIMEOUT_NS),
                                   "wait for the second picture");
    pthread_mutex_lock(&submit_lock);
    submit_fences[FRAME_SLOTS] = VK_NULL_HANDLE;
    pthread_mutex_unlock(&submit_lock);
    if (!finished) return between_refuse("commands");
    const uint64_t done = clock_ns();
    cost->second_ns = done - begun;
    /* Its time for 256 of the title's. Rises at once, falls slowly. */
    const uint64_t share = cost->second_ns * 256u / (cost->title_ns ? cost->title_ns : 1u);
    const uint32_t bounded = share < 64u ? 64u : share > 1024u ? 1024u : (uint32_t)share;
    between.share = bounded > between.share ? bounded : (between.share * 7u + bounded) / 8u;
    kept.canvas = 1;
    if (latest_ns && done > latest_ns) {
        between_refuse("finished late");
        return PC_VK_BETWEEN_LATE;
    }
    return PC_VK_BETWEEN_DRAWN;
}

uint64_t pc_vk_recent_gpu_ns(void) { return atomic_load_explicit(&gpu_recent_ns, memory_order_relaxed); }
