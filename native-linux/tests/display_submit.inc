/* Included by display_tick.c. Exercise both owners of the same queue.
 * The private build compares every byte with the USA request handler.
 * Only the clock thread and verified stack data are simulated. djultra64. */
#ifdef ORIGINAL_DISPLAY
void original_submit(void);
#endif
static void check_requests(void)
{
#ifndef REFERENCE_ONLY
    if (!submit) {
        const char *disabled = getenv("TOPSPIN_NATIVE_FRAME_REQUESTS");
        CHECK(disabled && !strcmp(disabled, "0"));
        return;
    }
    prepare(0, 0, 0, 0);
    for (unsigned tag=0;tag<32;tag++) {
        if (tag!=1) CHECK(!submit(CONTEXT+0x14,ISR,CONTEXT,0x10180120u+tag));
    }
    Q(0x18c) = 0x20000;
    CHECK(!submit(CONTEXT+0x14,ISR,CONTEXT,0x10180121));
    CHECK(!Q(0x1cc) && !Q(0x174) && !flips && !writes);
#endif
    unsigned requests = 0;
    const uint32_t delays[] = {0, 1, 0xfffffffeu, 0x7fffffffu, 0x80000000u};
    const uint32_t serials[] = {0, 123u, 0xffffffffu};
    for (unsigned t=0;t<3;++t)
    for (unsigned d=0;d<5;++d)
    for (uint32_t interval=0;interval<16;++interval)
    for (unsigned options=0;options<64;++options) {
        const uint32_t serial = serials[t], previous = serial + delays[d];
        const uint32_t data = ((options & 4 ? 0xfffffe00u : 0x10180000u) | (interval << 5) | 1u);
        const uint32_t cursor = options & 1 ? 0xffffffffu : 0;
        const uint32_t target = previous + (interval & 7);
        const uint32_t delta = target - serial;
        const uint32_t expected = !delta || delta >= 0x80000000u
            ? serial + ((interval & 8) == 0) : target;
        ++requests;
#ifdef ORIGINAL_DISPLAY
        Result reference;
#endif
        for (unsigned pass=0;pass<2;pass++) {
#ifndef ORIGINAL_DISPLAY
            if (!pass) continue;
#endif
#ifdef REFERENCE_ONLY
            if (pass) continue;
#endif
            prepare(options & 15, 0, serial, options);
            status = summary = 0;
            Q(0x1bc) = cursor;
            Q(0x1cc) = cursor + ((options >> 4) & 1);
            if (cursor != Q(0x1cc)) {
                unsigned slot = 0x174 + 12 * (cursor & 1);
                Q(slot) = 1;
                Q(slot+4) = options & 8 ? serial : serial+1;
                Q(slot+8) = 0x444000;
            }
            Q(0x1c8) = previous;
            if (!(options & 8)) Q(0x1d4) = 0;
#ifdef ORIGINAL_DISPLAY
            if (!pass) {
                Q(0x98) = Q(0x9c) = 0;
                advance = 0;
                g_ecx = CONTEXT;
                g_esp = STACK-8;
                memory[g_esp/4+1] = data;
                original_submit();
                CHECK(g_esp == STACK && !imports && advance == 2*flips);
                memcpy(reference.state, device, STATE);
                reference.current = memory[NOW/4];
                reference.start = start;
                reference.writes = writes;
                reference.flips = flips;
            }
#endif
#ifndef REFERENCE_ONLY
            if (pass) {
                CHECK(submit(CONTEXT+0x14,ISR,CONTEXT,data));
                CHECK(!touches && !events && !posts && !imports);
                uint8_t curve[768];
                int changed = topspin_take_display_curve(curve);
                CHECK(changed == ((options & 32) && flips));
                if (changed) CHECK(curve[0] == 11+((Q(0x1bc)-1)&1));
#ifdef ORIGINAL_DISPLAY
                CHECK(!memcmp(reference.state,device,STATE));
                CHECK(reference.current == memory[NOW/4] && reference.start == start);
                CHECK(reference.writes == writes && reference.flips == flips);
#endif
            }
#endif
            CHECK(Q(0x1c0) == serial && Q(0x1c8) == expected);
            CHECK(Q(0x1c4) == expected+(interval&7));
            CHECK(Q(0x1cc) == cursor + ((options >> 4)&1) + 1);
            CHECK(Q(0x1bc) == cursor + flips && !Q(0x98) && !Q(0x9c));
            CHECK(!status && !summary && mask == 1);
        }
    }
    printf("%s %u frame requests\n", errors ? "FAIL" : "PASS", requests);
}
