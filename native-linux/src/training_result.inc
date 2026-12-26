/* USA Training, the two end-of-lesson cinematics. Included by training_pan.c.
 * Only local observations. No guest pointer is published to another thread.
 * djultra64. */

typedef struct {
    uint32_t app, loop, outer, stack;
} TrainingTick;

typedef struct {
    TrainingTick tick;
    uint32_t manager, head, group_id, group, group_step, shot, step, duration;
    uint32_t camera, director, players, team_size, arena;
} TrainingShot;

typedef struct {
    uint32_t caster, count, light[8][3];
} TrainingCast;

typedef struct {
    uint32_t body, visits;
    TrainingCast cast[2];
} TrainingActor;

static _Thread_local struct {
    TrainingTick tick;
    TrainingShot at;
    TrainingActor actor[4], previous[4];
    uint32_t site, index, cast_stack;
} result;

static int result_loop(const TrainingTick *t)
{
    return application(t->app) && ram(0x405ba4, 4) &&
           word(0x3eb154) == t->app && word(0x312890) == t->outer &&
           ram(t->loop, 0xc74) && word(t->loop) == 0x22e42c && word(t->loop + 0xc70) == t->outer &&
           ram(t->outer, 0x178) && word(t->outer) == 0x22f164 && word(t->outer + 0x174) == t->app &&
           word(t->outer + 4) == t->loop && word(t->app + 4) == t->loop;
}

/* 7AF40 delivers events inside the tick. Only look for interval 2 and the
 * active cut after that dispatch. A group may have indefinite duration. */
static int result_shot(TrainingShot *out)
{
    const uint32_t app = result.tick.app;
    if (!result_loop(&result.tick) || word(0x1c54ac) != 2 || !*address(app + 0x11c) ||
        *address(app + 0x11d) || *address(app + 0x63e0) || *address(app + 0x6428) ||
        word(0x1c5548) != 0x1c5550) return 0;
    const uint32_t m = word(app + 0x6414), e = m + 0x10, replay = word(app + 0x6418);
    if (!ram(m, 0x11f4) || word(m) != 0x2330f0 || word(m + 4) != 0x2330ec ||
        word(m + 0x11f0) != 2 || !*address(m + 0x11ec) || !*address(m + 0x10b4) ||
        !*address(m + 0x10b5) || *address(m + 0x10d6) || *address(m + 0x10bc) ||
        word(m + 0x10b0) != app + 0x120 || word(0x313224) != app + 0x120 ||
        word(e) != 0x24ff70 || word(e + 0xbc) != app ||
        !ram(replay, 0xb01) || word(m + 0x10c4) != replay ||
        *address(replay + 0xb00) || word(replay + 0xaa0) == 2) return 0;

    const uint32_t h = word(m + 0x11e0), tail = word(m + 0x11e4);
    const uint32_t q = m + 0x10e0 + (h & 15) * 16, id = word(e + 0x74);
    if (tail > INT32_MAX || h >= tail || tail - h > 16 || word(q) != 1 ||
        (id != 0x16 && id != 0x17) || word(q + 4) != id || word(q + 8) != UINT32_MAX ||
        *address(q + 12) != 1 || *address(q + 13)) return 0;

    const uint32_t group = word(e + 0x70), groups = word(e + 0x8c), shot = word(e + 0x78);
    const uint32_t first = word(e + 0x7c), count = word(e + 0x80), camera = word(e + 0xb8);
    if (!ram(groups, 4 * (id + 1)) || word(groups + 4 * id) != group ||
        !ram(group, 0x11) || word(group) != 0x24fcec || !*address(group + 4) || !*address(group + 0x10) ||
        !count || count > UINT32_MAX / 0x164 || !ram(first, count * 0x164) ||
        shot < first || (shot - first) % 0x164 || (shot - first) / 0x164 >= count ||
        word(shot) != 0x24fc60 || word(shot + 0x14) != e || !*address(shot + 4) || !*address(shot + 0x10) ||
        *address(shot + 0x130) || !*address(shot + 0x160) ||
        !ram(camera, 0x21) || word(camera) != 0x24fcd4 || word(camera + 0x14) != e ||
        word(camera + 8) != e + 0x2f0 || *address(camera + 0x20)) return 0;
    const uint32_t step = word(shot + 12), duration = word(shot + 8), elapsed = word(group + 12);
    if (duration <= 1 || duration > INT32_MAX || !step || step >= duration || elapsed > INT32_MAX) return 0;
    const uint32_t menu = word(app + 0x6424), director = word(app + 0x499c), wipe = word(app + 0x6400);
    const uint32_t players = word(app + 0x6408), size = word(0x405ba4), arena = word(app + 0x6404);
    if (!ram(menu, 16) || word(menu) != 0x232390 ||
        (!*address(0x313240) && (*address(menu + 4) || word(menu + 12))) ||
        !ram(director, 0xad) || word(director) != 0x232dcc || *address(director + 0xac) ||
        !ram(wipe, 0x241) || word(wipe) != 0x236f8c || *address(wipe + 0x240) ||
        !ram(arena, 4) || word(arena) != 0x234218 || !size || size > 2 ||
        !ram(players, 0x1e8) || word(players) != 0x232d50 ||
        word(players + 0x10) != app + 0x144 || word(players + 0x18) != app) return 0;
    *out = (TrainingShot){result.tick, m, h, id, group, elapsed, shot, step, duration,
                          camera, director, players, size, arena};
    return 1;
}

static int still_result(void)
{
    TrainingShot now;
    return result_shot(&now) && !memcmp(&result.at, &now, sizeof now);
}

static void finish_result(void)
{
    if (pan.phase == PC_TAG_PHASE_REACTION) {
        cut();
        if (pan.complete || pan.lost)
            fprintf(stderr, "[TRAINING-RESULT] group=%x tagged=%u lost-marks=%u\n",
                    result.at.group_id, pan.complete, pan.lost);
        pan.phase = 0;
        result.site = 0;
    } else if (pan.stage == TICK) pan.stage = IDLE;
}

void topspin_training_result_tick(uint32_t app, uint32_t esp, uint32_t site)
{
    if (!pan.adaptive || pan.app) return;
    if (pan.stage != IDLE) finish_result();
    if (site != 0x21074 || esp < 0x10040 || !ram(esp - 0x40, 0x54) ||
        word(esp) != 0x1e159 || word(esp + 16) != 0x128c4 || !ram(0x312890, 4)) {
        finish_result();
        return;
    }
    result.tick = (TrainingTick){app, word(esp + 8), word(0x312890), esp};
    pan.stage = TICK;
}

/* 413F0 -> 411D0 -> 49370 -> 49050 -> 12A8D0. Exclude 492A6 (replay)
 * and any update that did not start in this same iteration of 12770. */
static int result_stack(uint32_t manager, uint32_t entry, uint32_t p)
{
    const uint32_t app = result.tick.app;
    return manager == result.at.manager && entry == manager + 0x10e0 + (result.at.head & 15) * 16 &&
           p == result.tick.stack - 0x3c && word(p + 0x20) == 0x493af && word(p + 0x24) == entry &&
           word(p + 0x28) == app && word(p + 0x2c) == 0x4122e && word(p + 0x30) == app &&
           word(p + 0x34) == 0x4140b && word(p + 0x38) == result.tick.outer &&
           word(p + 0x3c) == 0x1e159 && word(p + 0x44) == result.tick.loop && word(p + 0x4c) == 0x128c4;
}

void topspin_training_result_before(uint32_t manager, uint32_t entry, uint32_t engine, uint32_t esp)
{
    if (pan.stage != TICK) {
        if (pan.phase == PC_TAG_PHASE_REACTION) finish_result();
        return;
    }
    TrainingShot shot;
    if (esp != result.tick.stack - 0x40 || word(esp) != result.tick.app + 0x120 ||
        engine != manager + 0x10 || !result_shot(&shot) || shot.step + 1 >= shot.duration) {
        finish_result();
        return;
    }
    if (pan.phase == PC_TAG_PHASE_REACTION && memcmp(&result.at, &shot, sizeof shot)) finish_result();
    result.at = shot;
    if (!result_stack(manager, entry, esp + 4)) {
        finish_result();
        return;
    }
    if (pan.phase != PC_TAG_PHASE_REACTION) {
        pan.phase = PC_TAG_PHASE_REACTION;
        pan.complete = pan.lost = 0;
    }
    begin_step(ADVANCING);
    if (pan.stage != ADVANCING) finish_result();
}

void topspin_training_result_after(uint32_t manager, uint32_t entry, uint32_t esp)
{
    if (pan.phase != PC_TAG_PHASE_REACTION) return;
    ++result.at.group_step;
    ++result.at.step;
    if (pan.stage != ADVANCING || !result_stack(manager, entry, esp) || !still_result()) finish_result();
    else pan.stage = ADVANCED;
}

void topspin_training_result_ready(uint32_t loop, uint32_t esp, uint32_t exiting)
{
    if (pan.phase != PC_TAG_PHASE_REACTION || pan.stage != ADVANCED || exiting == 1 ||
        esp != result.tick.stack + 0x14 || loop != result.tick.loop) finish_result();
    else pan.stage = UPDATED;
}

void topspin_training_result_frame(uint32_t app, uint32_t esp, uint32_t site)
{
    if (pan.phase != PC_TAG_PHASE_REACTION) return;
    if (pan.stage != UPDATED || site != 0x21084 || app != result.tick.app || esp != result.tick.stack + 4 ||
        word(esp) != 0x1903b || word(esp + 4) != 0x632a4 || word(esp + 8) != result.tick.loop ||
        word(esp + 12) != 0x128d0) finish_result();
    else pan.stage = DRAWING;
}

void topspin_training_result_scene(uint32_t app, uint32_t esp)
{
    if (pan.phase != PC_TAG_PHASE_REACTION) return;
    if (pan.stage != DRAWING || app != result.tick.app || esp != result.tick.stack - 4 ||
        word(esp) != 0x3f304 || word(esp + 4) != result.tick.loop || !still_result()) {
        finish_result();
        return;
    }
    memset(result.actor, 0, sizeof result.actor);
    begin_scene();
    if (pan.stage != SCENE) finish_result();
}

/* The same owner can be called again from an inset. The three vtable
 * slots belong to its caller, whereas the seven sites belong to the
 * individual visits. Neither ordinal alone identifies a tennis player. */
static int result_visit(uint32_t slot, uint32_t object, uint32_t esp, uint32_t site)
{
    const uint32_t owner = result.at.players, p = result.tick.stack - 0x10;
    const uint32_t method = word(p) == 0x3e551 ? 0x10 : word(p) == 0x3e5d2 ? 0x18 :
                            word(p) == 0x3e5e8 ? 0x14 : 0;
    if (!method || word(p + 8) != result.tick.app || word(p + 12) != 0x3f304 ||
        word(owner) != 0x232d50 || slot < owner + 0x50) return -1;
    const uint32_t offset = slot - owner - 0x50;
    if (offset % 0x58 || offset / 0x58 >= 4) return -1;
    const uint32_t i = offset / 0x58, side = i / 2, member = i % 2;
    const uint32_t who = slot - 0x1c, body = word(slot), sides = word(result.tick.app + 0x18c);
    if (member >= result.at.team_size || !ram(sides, 0x20) ||
        word(who) != 0x237104 || !ram(body, 4)) return -1;
    const uint32_t team = word(sides + side * 0x10 + 4);
    if (!ram(team, 1 + member * 0x34) || !*address(team + member * 0x34)) return -1;
    TrainingActor *actor = &result.actor[i];
    if (actor->body && actor->body != body) return -1;
    for (unsigned j = 0; j < 4; ++j)
        if (i != j && result.actor[j].body == body) return -1;

    const uint32_t target = word(0x232d50 + method);
    unsigned visit;
    if (site == 0x43188 || site == 0x431eb || site == 0x4333b) {
        if (target != 0x42fe0 || esp != p - (site == 0x431eb ? 0x48 : 0x34) ||
            object != (site == 0x431eb ? body : who)) return -1;
        visit = site == 0x43188 ? 0 : site == 0x431eb ? 1 : 2;
    } else if (site == 0x43b31 || site == 0x43b51) {
        if (target != 0x439e0 || esp != p - 0x28 || object != who) return -1;
        visit = site == 0x43b31 ? 3 : 4;
    } else if (site == 0x4446e || site == 0x4453a) {
        if (target != 0x441d0 || esp != ((p - 4) & ~15u) - 0xe4 || !ram(esp, 4) ||
            object != owner + 0x19c) return -1;
        const uint32_t caster = word(esp);
        if (site == 0x4453a && word(who + 0x24)) {
            const uint32_t model = word(who + 0x24);
            if (!ram(model, 0xbc) || !ram(word(model + 0xb8), 0x20) ||
                !ram(caster, 4) || caster != word(word(model + 0xb8) + 0x1c)) return -1;
        } else if (caster != body) return -1;
        visit = site == 0x4446e ? 5 : 6;
        actor->cast[visit - 5].caster = caster;
        result.cast_stack = esp;
    } else return -1;
    if (actor->visits & (1u << visit)) return -1;
    actor->visits |= 1u << visit;
    actor->body = body;
    result.index = i;
    result.site = site;
    return (int)visit;
}

static void mark_player(uint32_t pass)
{
    PcFrameTag tag = pan.tag;
    tag.valid |= PC_TAG_HAS_ACTOR;
    tag.actor = result.index + 1;
    tag.pass = pass;
    if (!mark(cursor(), &tag)) finish_result();
}

void topspin_training_result_actor(uint32_t slot, uint32_t object, uint32_t esp, uint32_t site)
{
    if (pan.phase != PC_TAG_PHASE_REACTION || pan.stage != SCENE) return;
    const int visit = result.site ? -1 : result_visit(slot, object, esp, site);
    if (visit < 0) finish_result();
    else if (visit < 5) mark_player(PC_TAG_PASS_TRAINING_MODEL + visit);
    else mark_player(PC_TAG_PASS_TRAINING_CAST + 9 * (visit - 5));
}

/* 77340 sorts lights by distance from each caster. Confirm the position
 * after sorting, before the model is submitted. With no lights 76E50
 * draws once through 76EB2 and uses the base visit instead. */
void topspin_training_result_light(uint32_t esp)
{
    if (pan.phase != PC_TAG_PHASE_REACTION || pan.stage != SCENE) return;
    if ((result.site != 0x4446e && result.site != 0x4453a) || esp != result.cast_stack - 0x78 ||
        !ram(esp, 0x7c) || word(esp + 0x74) != result.site) {
        finish_result();
        return;
    }
    const unsigned role = result.site == 0x4453a;
    TrainingCast *cast = &result.actor[result.index].cast[role];
    const uint32_t projector = result.at.players + 0x19c, i = word(esp + 0x14);
    const uint32_t array = word(projector + 8), record = word(esp + 0x18);
    if (word(esp + 0x78) != cast->caster || word(esp + 0x1c) != projector ||
        i != cast->count || i >= 8 || i >= word(projector + 4) ||
        word(esp + 0x10) != i * 28 || !ram(array, (i + 1) * 28) || record != array + i * 28) {
        finish_result();
        return;
    }
    for (unsigned j = 0; j < 3; ++j) {
        const uint32_t v = word(record + j * 4);
        if ((v & 0x7f800000u) == 0x7f800000u) {
            finish_result();
            return;
        }
        cast->light[i][j] = v;
    }
    ++cast->count;
    mark_player(PC_TAG_PASS_TRAINING_CAST + role * 9 + 1 + i);
}

void topspin_training_result_restore(uint32_t site)
{
    if (pan.phase != PC_TAG_PHASE_REACTION || pan.stage != SCENE) return;
    if (result.site != site || !mark(cursor(), &pan.tag)) finish_result();
    else result.site = 0;
}

void topspin_training_result_overlay(uint32_t app, uint32_t esp)
{
    if (pan.phase != PC_TAG_PHASE_REACTION) return;
    unsigned visible = 0;
    for (unsigned i = 0; i < 4; ++i) visible |= result.actor[i].visits & 31;
    if (pan.stage != SCENE || app != result.tick.app || esp != result.tick.stack - 12 ||
        word(esp + 4) != app || word(esp + 8) != 0x3f304 || word(esp + 12) != result.tick.loop ||
        result.site || !visible || !still_result() ||
        (pan.complete && memcmp(result.previous, result.actor, sizeof result.actor))) {
        /* Without an overlay mark the executor discards this whole pose. */
        finish_result();
        return;
    }
    memcpy(result.previous, result.actor, sizeof result.actor);
    begin_overlay();
    if (pan.stage != OVERLAY) finish_result();
}

void topspin_training_result_end(uint32_t app, uint32_t esp)
{
    if (pan.phase != PC_TAG_PHASE_REACTION) return;
    if (pan.stage != OVERLAY || app != result.tick.app || esp != result.tick.stack ||
        word(esp) != result.tick.loop || *address(app + 0x11d)) {
        finish_result();
        return;
    }
    end_step();
    /* 49470 can retire the group while drawing the caption. On the last
     * moving step retire here too, before 12C7E0 starts repeating it. */
    if (!pan.tag.sequence || result.at.step + 1 == result.at.duration || !still_result()) finish_result();
}
