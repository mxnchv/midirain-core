#include "check.h"
#include "mr_internal.h"

struct rec {
    unsigned n;
    struct { uint8_t status, note, vel; } ev[512];
    unsigned tracks;
};

static int rec_send(void *ctx, uint8_t status, uint8_t note, uint8_t vel) {
    struct rec *r = ctx;
    if (r->n < 512) {
        r->ev[r->n].status = status; r->ev[r->n].note = note; r->ev[r->n].vel = vel;
        ++r->n;
    }
    return 0;
}

static unsigned rec_tracks(void *ctx) { return ((struct rec *)ctx)->tracks; }

static unsigned count(const struct rec *r, uint8_t status) {
    unsigned c = 0;
    for (unsigned i = 0; i < r->n; ++i) c += r->ev[i].status == status;
    return c;
}

static struct mr_host mk(struct rec *r) {
    struct mr_host h = {0};
    memset(r, 0, sizeof *r);
    r->tracks = 4;
    h.ctx = r; h.send = rec_send; h.track_count = rec_tracks;
    return h;
}

static int peq(const struct mr_params *a, const struct mr_params *b) {
    return a->density == b->density && a->fall == b->fall && a->wind == b->wind &&
           a->distance == b->distance && a->length_ms == b->length_ms && a->mode == b->mode &&
           a->tonic == b->tonic && a->scale == b->scale && a->low == b->low &&
           a->high == b->high && a->sync == b->sync && a->track == b->track;
}

static const struct mr_host_time T0 = {0};

/* Runs process every 10 ms from t0 for `ms`; returns the final clock. */
static uint32_t run(struct mr_instance *m, uint32_t t0, uint32_t ms, const struct mr_host_time *t) {
    uint32_t now = t0;
    for (uint32_t i = 0; i <= ms; i += 10) { now = t0 + i; mr_process(m, now, t); }
    return now;
}

static void t_init(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p, d;
    mr_init(&m, &h, 1);
    mr_get_params(&m, &p); mr_params_default(&d);
    CHECK(peq(&p, &d));
    CHECK_EQ(mr_raining(&m), 0);
    CHECK(sizeof(struct mr_instance) <= 6144);
    CHECK(sizeof(struct mr_impl) <= MR_INSTANCE_BYTES);
    CHECK_EQ(((struct mr_impl *)&m)->page, 0);
}

static void t_rain_free(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    mr_init(&m, &h, 7);
    run(&m, 1000, 3000, &T0);
    CHECK_EQ(r.n, 0);              /* rain off: nothing */
    mr_toggle(&m);
    CHECK_EQ(mr_raining(&m), 1);
    run(&m, 5000, 5000, &T0);
    CHECK(count(&r, 0x90) > 0);
    for (unsigned i = 0; i < r.n; ++i) CHECK(r.ev[i].status == 0x90 || r.ev[i].status == 0x80);
    CHECK(count(&r, 0x80) > 0);    /* offs follow after length_ms */
}

static void t_mute(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_host_time mute = {0};
    mr_init(&m, &h, 7);
    mr_toggle(&m);
    run(&m, 0, 3000, &T0);
    CHECK(count(&r, 0x90) > 0);
    unsigned ons = count(&r, 0x90);
    mute.mute_new_notes = 1;
    mr_process(&m, 3005, &mute);   /* offs due so far still go out */
    run(&m, 3010, 3000, &mute);
    CHECK_EQ(count(&r, 0x90), ons);
    CHECK_EQ(count(&r, 0x80), ons);  /* every open note got closed */
}

static void t_changes_off(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    mr_init(&m, &h, 7);
    mr_get_params(&m, &p);
    p.length_ms = 2000;
    mr_set_params(&m, &p);
    mr_toggle(&m);
    run(&m, 0, 2000, &T0);
    CHECK(count(&r, 0x90) > count(&r, 0x80));
    unsigned open = count(&r, 0x90) - count(&r, 0x80);
    unsigned offs = count(&r, 0x80);
    mr_get_params(&m, &p);
    p.track = 2;
    mr_set_params(&m, &p);
    CHECK_EQ(count(&r, 0x80), offs + open);
    mr_get_params(&m, &p);
    CHECK_EQ(p.track, 2);

    run(&m, 3000, 500, &T0);
    open = count(&r, 0x90) - count(&r, 0x80);
    offs = count(&r, 0x80);
    CHECK(open > 0);
#ifndef MR_NO_HELD
    mr_get_params(&m, &p);
    p.mode = 1;
    mr_set_params(&m, &p);
    CHECK_EQ(count(&r, 0x80), offs + open);
#endif

    /* track clamped to track_count-1; forced 0 without count */
    mr_get_params(&m, &p); p.track = 9; mr_set_params(&m, &p); mr_get_params(&m, &p);
    CHECK_EQ(p.track, 3);
    r.tracks = 0;
    p.track = 3; mr_set_params(&m, &p); mr_get_params(&m, &p);
    CHECK_EQ(p.track, 0);
}

static void t_toggle_off(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    mr_init(&m, &h, 7);
    mr_get_params(&m, &p); p.length_ms = 2000; mr_set_params(&m, &p);
    mr_toggle(&m);
    run(&m, 0, 2000, &T0);
    unsigned open = count(&r, 0x90) - count(&r, 0x80);
    CHECK(open > 0);
    mr_toggle(&m);
    CHECK_EQ(mr_raining(&m), 0);
    CHECK_EQ(count(&r, 0x90), count(&r, 0x80));
    unsigned n = r.n;
    run(&m, 3000, 2000, &T0);
    CHECK_EQ(r.n, n);
}

static void t_forget(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    mr_init(&m, &h, 7);
    mr_get_params(&m, &p); p.length_ms = 2000; p.density = 100; p.fall = 100; mr_set_params(&m, &p);
    mr_toggle(&m);
    run(&m, 0, 3000, &T0);
    CHECK(count(&r, 0x90) > count(&r, 0x80));   /* notes are open */
    unsigned offs = count(&r, 0x80);
    mr_forget(&m);
    mr_toggle(&m);                              /* off: all_off finds no voices */
    CHECK_EQ(count(&r, 0x80), offs);
    run(&m, 3010, 2100, &T0);                   /* past every old note-off time (<= 5000) */
    CHECK_EQ(count(&r, 0x80), offs);
}

static void t_gap(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    mr_init(&m, &h, 3);
    mr_get_params(&m, &p); p.density = 100; p.length_ms = 100; mr_set_params(&m, &p);
    mr_toggle(&m);
    uint32_t now = 0;
    while (now < 5000 && count(&r, 0x90) <= count(&r, 0x80)) { mr_process(&m, now, &T0); now += 10; }
    CHECK(count(&r, 0x90) > count(&r, 0x80));     /* a note is open */
    unsigned offs_before = count(&r, 0x80);
    mr_process(&m, now + 300, &T0);               /* gap longer than its 100 ms length */
    CHECK(count(&r, 0x80) > offs_before);         /* that call emits its note-off */

    /* a long gap advances the simulation by one capped step only */
    {
        struct rec r1; struct mr_host h1 = mk(&r1);
        struct rec r2; struct mr_host h2 = mk(&r2);
        struct mr_instance a, b;
        mr_init(&a, &h1, 3); mr_set_params(&a, &p); mr_toggle(&a);
        mr_init(&b, &h2, 3); mr_set_params(&b, &p); mr_toggle(&b);
        mr_process(&a, 1000, &T0); mr_process(&a, 1300, &T0);
        mr_process(&b, 1000, &T0); mr_process(&b, 1100, &T0);
        CHECK_EQ(count(&r1, 0x90), count(&r2, 0x90));
    }
}

#ifndef MR_NO_HELD
static void t_held(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    mr_init(&m, &h, 5);
    mr_get_params(&m, &p); p.mode = 1; mr_set_params(&m, &p);
    mr_note_in(&m, 61, 100);
    mr_note_in(&m, 65, 100);
    mr_toggle(&m);
    run(&m, 0, 4000, &T0);
    CHECK(count(&r, 0x90) > 0);
    for (unsigned i = 0; i < r.n; ++i)
        if (r.ev[i].status == 0x90) CHECK(r.ev[i].note == 61 || r.ev[i].note == 65);
}
#endif

static void t_sync_free_flush(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    struct mr_host_time t = {0};
    t.bpm = 120;
    mr_init(&m, &h, 5);
    mr_get_params(&m, &p); p.density = 100; p.sync = 4; mr_set_params(&m, &p);
    mr_toggle(&m);
    struct mr_impl *s = (struct mr_impl *)&m;
    unsigned ons;
    uint32_t now = 0;
    mr_process(&m, now, &t);
    while (mr_engine_queued(&s->eng) == 0 && now < 2000) { now += 10; mr_process(&m, now, &t); }
    CHECK(mr_engine_queued(&s->eng) > 0);
    ons = count(&r, 0x90);
    p.sync = 0; mr_set_params(&m, &p);
    CHECK(count(&r, 0x90) > ons);
    CHECK_EQ(mr_engine_queued(&s->eng), 0);
}

static void t_state_load_off_drops_queue(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    uint8_t blob[MR_STATE_BYTES];
    mr_init(&m, &h, 9);
    mr_get_params(&m, &p); p.sync = 7; p.density = 100; p.fall = 100; mr_set_params(&m, &p);   /* 1/4, no tempo */
    mr_toggle(&m);
    for (uint32_t t = 0; t < 390 || mr_engine_queued(&((struct mr_impl *)&m)->eng) == 0; t += 10) {
        mr_process(&m, t, &T0);            /* queue fills before the 400 ms safety line */
        if (mr_engine_queued(&((struct mr_impl *)&m)->eng) > 0) break;
        if (t > 20000) break;
    }
    CHECK(mr_state_save(&m, blob, sizeof blob) == MR_STATE_BYTES);
    {
        /* build a blob: same params but Free and raining 0 */
        struct mr_instance m2; struct rec r2; struct mr_host h2 = mk(&r2);
        mr_init(&m2, &h2, 1);
        p.sync = 0; mr_set_params(&m2, &p);
        CHECK(mr_state_save(&m2, blob, sizeof blob) == MR_STATE_BYTES);   /* raining 0 */
    }
    unsigned ons = count(&r, 0x90);
    CHECK(mr_engine_queued(&((struct mr_impl *)&m)->eng) > 0);
    CHECK_EQ(mr_state_load(&m, blob, sizeof blob), 0);
    CHECK_EQ(mr_raining(&m), 0);
    CHECK_EQ(count(&r, 0x90), ons);        /* no spurious note-on for the dropped queue */
    CHECK_EQ(count(&r, 0x90), count(&r, 0x80));
}

static void t_state(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m, m2;
    struct mr_params p, q, d;
    uint8_t b[MR_STATE_BYTES], c[MR_STATE_BYTES + 4];
    mr_init(&m, &h, 1);
    mr_get_params(&m, &p);
    p.density = 77; p.wind = -5; p.length_ms = 1234; p.mode = 1; p.tonic = 3; p.scale = 4;
    p.low = 40; p.high = 80; p.sync = 3; p.track = 2; p.distance = 61; p.fall = 22;
    mr_set_params(&m, &p);
    mr_toggle(&m);
    CHECK_EQ(mr_state_save(&m, b, sizeof b), MR_STATE_BYTES);
    CHECK_EQ(mr_state_save(&m, b, MR_STATE_BYTES - 1), -1);
    CHECK_EQ(b[0], 'M'); CHECK_EQ(b[1], 'R'); CHECK_EQ(b[2], 1);

    mr_init(&m2, &h, 2);
    CHECK_EQ(mr_state_load(&m2, b, sizeof b), 0);
    mr_get_params(&m2, &q); mr_get_params(&m, &p);
    CHECK(peq(&p, &q));
    CHECK_EQ(q.length_ms, 1234);
    CHECK_EQ(mr_raining(&m2), 1);
    CHECK_EQ(mr_state_load(&m2, b, sizeof b + 0), 0);

    mr_params_default(&d);
    /* wrong version */
    memcpy(c, b, sizeof b); c[2] = 2;
    CHECK_EQ(mr_state_load(&m2, c, sizeof b), -1);
    mr_get_params(&m2, &q); CHECK(peq(&q, &d)); CHECK_EQ(mr_raining(&m2), 0);
    /* bad CRC */
    CHECK_EQ(mr_state_load(&m2, b, sizeof b), 0);
    memcpy(c, b, sizeof b); c[5] ^= 1;
    CHECK_EQ(mr_state_load(&m2, c, sizeof b), -1);
    mr_get_params(&m2, &q); CHECK(peq(&q, &d)); CHECK_EQ(mr_raining(&m2), 0);
    /* short */
    CHECK_EQ(mr_state_load(&m2, b, sizeof b), 0);
    CHECK_EQ(mr_state_load(&m2, b, sizeof b - 1), -1);
    mr_get_params(&m2, &q); CHECK(peq(&q, &d)); CHECK_EQ(mr_raining(&m2), 0);
    /* bad magic */
    CHECK_EQ(mr_state_load(&m2, b, sizeof b), 0);
    memcpy(c, b, sizeof b); c[0] = 'X';
    CHECK_EQ(mr_state_load(&m2, c, sizeof b), -1);
    CHECK_EQ(mr_raining(&m2), 0);
    /* longer blob is fine */
    memcpy(c, b, sizeof b);
    CHECK_EQ(mr_state_load(&m2, c, sizeof c), 0);
}

static void t_flood_cap(void) {
    /* Sync 1/2, Density 100, Chromatic 0..127: one grid line queues dozens of pitches, but
     * a poll sends at most 8 offs + 8 ons */
    static struct rec r;
    struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    struct mr_host_time t = {0};
    unsigned worst = 0, lines = 0;
    t.bpm = 120;
    mr_init(&m, &h, 11);
    mr_get_params(&m, &p);
    p.sync = 8; p.density = 100; p.fall = 100; p.scale = 10; p.low = 0; p.high = 127; p.length_ms = 2000;
    mr_set_params(&m, &p);
    mr_toggle(&m);
    for (uint32_t now = 0; now <= 30000; now += 10) {
        unsigned q = mr_engine_queued(&((struct mr_impl *)&m)->eng);
        r.n = 0;                /* count what this poll sends */
        mr_process(&m, now, &t);
        if (r.n > worst) worst = r.n;
        if (q > 8 && mr_engine_queued(&((struct mr_impl *)&m)->eng) == 0) ++lines;
    }
    CHECK(lines > 10);          /* the scenario really floods */
    CHECK(worst > 8);
    CHECK(worst <= 16);
}

#ifndef MR_NO_HELD
static void t_held_clear(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_instance m;
    struct mr_params p;
    mr_init(&m, &h, 5);
    mr_get_params(&m, &p); p.mode = 1; p.density = 100; mr_set_params(&m, &p);
    mr_note_in(&m, 61, 100);
    mr_toggle(&m);
    run(&m, 0, 2000, &T0);
    CHECK(count(&r, 0x90) > 0);
    mr_held_clear(&m);
    CHECK_EQ(((struct mr_impl *)&m)->eng.n_cols, 0);
    run(&m, 3000, 3000, &T0);   /* voices end; nothing new starts */
    {
        unsigned ons = count(&r, 0x90);
        run(&m, 6010, 3000, &T0);
        CHECK_EQ(count(&r, 0x90), ons);
    }
}
#endif

void test_instance(void) {
    t_init();
    t_rain_free();
    t_mute();
    t_changes_off();
    t_toggle_off();
    t_forget();
    t_gap();
#ifndef MR_NO_HELD
    t_held();
#endif
    t_sync_free_flush();
    t_state();
    t_state_load_off_drops_queue();
    t_flood_cap();
#ifndef MR_NO_HELD
    t_held_clear();
#endif
}
