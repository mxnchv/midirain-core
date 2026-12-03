#include <string.h>

#include "check.h"
#include "mr_internal.h"

#define CAP 256

static struct mr_engine g_e, g_e2;  /* too big for comfortable stacks */
static struct mr_note g_out[CAP];

static void set(struct mr_engine *e, void (*edit)(struct mr_params *)) {
    struct mr_params p = e->p;
    edit(&p);
    mr_engine_set(e, &p);
}

/* Runs ms of 10 ms steps starting after t0; returns the notes produced, checks each with fn. */
static unsigned run(struct mr_engine *e, uint32_t t0, unsigned ms,
                    void (*each)(const struct mr_engine *, const struct mr_note *)) {
    unsigned el, i, n, total = 0;
    for (el = 10; el <= ms; el += 10) {
        n = mr_engine_step(e, 10, t0 + el, g_out, CAP);
        for (i = 0; i < n; ++i)
            if (each) each(e, &g_out[i]);
        total += n;
    }
    return total;
}

static void ed_dist0(struct mr_params *p) { p->distance = 0; }
static void ed_dist100(struct mr_params *p) { p->distance = 100; }
static void ed_dense(struct mr_params *p) { p->density = 100; }
static void ed_dense_slow(struct mr_params *p) { p->density = 100; p->fall = 0; }
static void ed_density0(struct mr_params *p) { p->density = 0; }
#ifndef MR_NO_HELD
static void ed_held(struct mr_params *p) { p->mode = 1; p->density = 80; }
#endif
static void ed_sync(struct mr_params *p) { p->sync = 3; p->density = 90; }
static void ed_empty_scale(struct mr_params *p) { p->scale = 0; p->low = 1; p->high = 1; p->density = 90; }

static void check_in_window(const struct mr_engine *e, const struct mr_note *n) {
    unsigned i, found = 0;
    for (i = 0; i < e->n_cols; ++i)
        if (e->cols[i] == n->pitch) found = 1;
    CHECK(found);
    CHECK(n->velocity >= 20 && n->velocity <= 108); /* distance 50 */
}

static void test_velocity(void) {
    mr_engine_init(&g_e, 1);
    CHECK_EQ(mr_velocity_for(&g_e, 0), 20);
    CHECK_EQ(mr_velocity_for(&g_e, 255), 108);
    set(&g_e, ed_dist0);
    CHECK_EQ(mr_velocity_for(&g_e, 0), 39);
    CHECK_EQ(mr_velocity_for(&g_e, 255), 127);
    set(&g_e, ed_dist100);
    CHECK_EQ(mr_velocity_for(&g_e, 0), 1);
    CHECK_EQ(mr_velocity_for(&g_e, 255), 89);
}

static void test_density(void) {
    unsigned notes;
    mr_engine_init(&g_e, 42);
    set(&g_e, ed_dense);
    notes = run(&g_e, 0, 10000, NULL);
    /* every impact plays (Scale mode, columns present): spawned = played + still falling */
    CHECK(notes + g_e.n_drops >= 570 && notes + g_e.n_drops <= 630);

    mr_engine_init(&g_e, 42);
    set(&g_e, ed_density0);
    CHECK_EQ(run(&g_e, 0, 10000, NULL), 0);
    CHECK_EQ(g_e.n_drops, 0);
}

/* Notes leave a glow on their pitch, or none at all with MR_NO_GLOW. */
static void test_glow(void) {
    unsigned i, lit = 0;
    mr_engine_init(&g_e, 42);
    set(&g_e, ed_dense);
    CHECK(run(&g_e, 0, 2000, NULL) > 0);
    for (i = 0; i < 128u; ++i) lit += g_e.flash_v[i] != 0;
#ifdef MR_NO_GLOW
    CHECK_EQ(lit, 0);
#else
    CHECK(lit > 0);
#endif
}

#ifndef MR_NO_HELD
static void test_held(void) {
    mr_engine_init(&g_e, 3);
    set(&g_e, ed_held);
    CHECK_EQ(g_e.n_cols, 0);
    mr_engine_note_input(&g_e, 64, 90);
    mr_engine_note_input(&g_e, 60, 100);
    CHECK_EQ(g_e.n_cols, 2);
    CHECK_EQ(g_e.cols[0], 60);
    CHECK_EQ(g_e.cols[1], 64);
    mr_engine_note_input(&g_e, 64, 0);
    CHECK_EQ(g_e.n_cols, 1);
    CHECK_EQ(g_e.cols[0], 60);
    mr_engine_note_input(&g_e, 200, 100); /* out of range: ignored */
    CHECK_EQ(g_e.n_cols, 1);
    mr_engine_note_input(&g_e, 60, 0);
    CHECK_EQ(g_e.n_cols, 0);
    CHECK_EQ(run(&g_e, 0, 5000, NULL), 0);
    CHECK(g_e.n_drops > 0); /* it rains in silence */
    CHECK(g_e.n_splashes > 0);
}
#endif

static void test_free_notes(void) {
    unsigned n;
    mr_engine_init(&g_e, 77);
    n = run(&g_e, 0, 10000, check_in_window);
    CHECK(n > 30);
    CHECK_EQ(mr_engine_queued(&g_e), 0);
}

static void test_sync(void) {
    unsigned n, i, j, dup = 0;
    mr_engine_init(&g_e, 9);
    set(&g_e, ed_sync);
    CHECK_EQ(run(&g_e, 0, 3000, NULL), 0);
    CHECK(mr_engine_queued(&g_e) > 1);
    n = mr_engine_flush(&g_e, 3000, g_out, CAP);
    CHECK(n > 1);
    for (i = 0; i < n; ++i) {
        CHECK_EQ(g_out[i].t, 3000);
        for (j = i + 1; j < n; ++j)
            if (g_out[i].pitch == g_out[j].pitch) dup = 1;
    }
    CHECK_EQ(dup, 0);
    CHECK_EQ(mr_engine_queued(&g_e), 0);
    /* back to Free drops what is queued */
    run(&g_e, 3000, 500, NULL);
    CHECK(mr_engine_queued(&g_e) > 0);
    {
        struct mr_params p = g_e.p;
        p.sync = 0;
        mr_engine_set(&g_e, &p);
    }
    CHECK_EQ(mr_engine_queued(&g_e), 0);
}

static void test_dt_cap(void) {
    mr_engine_init(&g_e, 5);
    run(&g_e, 0, 2000, NULL);
    memcpy(&g_e2, &g_e, sizeof g_e);
    mr_engine_step(&g_e, 5000, 7000, g_out, CAP);
    mr_engine_step(&g_e2, 100, 7000, g_out, CAP);
    CHECK(memcmp(&g_e, &g_e2, sizeof g_e) == 0);
}

static void test_max_drops(void) {
    unsigned el, over = 0;
    mr_engine_init(&g_e, 8);
    set(&g_e, ed_dense_slow);
    for (el = 10; el <= 30000; el += 10) {
        mr_engine_step(&g_e, 10, el, g_out, CAP);
        if (g_e.n_drops > MR_MAX_DROPS || g_e.n_splashes > MR_MAX_SPLASHES) over = 1;
    }
    CHECK_EQ(over, 0);
    CHECK(g_e.n_drops > 200);
}

static void test_wrap(void) {
    /* the same run from t = 0 and across the 32-bit wrap gives the same notes */
    static struct mr_note a[4096], b[4096];
    unsigned el, na = 0, nb = 0, n, i, same = 1;
    const uint32_t t0 = 0xFFFFF000u;
    mr_engine_init(&g_e, 21);
    mr_engine_init(&g_e2, 21);
    for (el = 10; el <= 10000; el += 10) {
        n = mr_engine_step(&g_e, 10, el, g_out, CAP);
        for (i = 0; i < n && na < 4096; ++i) a[na++] = g_out[i];
        n = mr_engine_step(&g_e2, 10, t0 + el, g_out, CAP);
        for (i = 0; i < n && nb < 4096; ++i) b[nb++] = g_out[i];
        if (g_e.n_splashes != g_e2.n_splashes) same = 0;
    }
    CHECK(na > 30);
    CHECK_EQ(na, nb);
    for (i = 0; i < na && i < nb; ++i)
        if (a[i].pitch != b[i].pitch || a[i].velocity != b[i].velocity || (uint32_t)(b[i].t - t0) != a[i].t)
            same = 0;
    CHECK(same);
}

static void test_empty_columns(void) {
    mr_engine_init(&g_e, 4);
    set(&g_e, ed_empty_scale);
    CHECK_EQ(g_e.n_cols, 0);
    CHECK_EQ(run(&g_e, 0, 5000, NULL), 0);
    CHECK_EQ(mr_engine_flush(&g_e, 5000, g_out, CAP), 0);
}

static void test_wind_rebase(void) {
    /* changing the wind keeps every drop where it is */
    unsigned i, moved = 0;
    uint16_t x[MR_MAX_DROPS];
    struct mr_params p;
    mr_engine_init(&g_e, 6);
    run(&g_e, 0, 2000, NULL);
    for (i = 0; i < g_e.n_drops; ++i) x[i] = mr_drop_x(&g_e, &g_e.drops[i]);
    p = g_e.p;
    p.wind = -90;
    mr_engine_set(&g_e, &p);
    for (i = 0; i < g_e.n_drops; ++i) {
        int d = (int)mr_drop_x(&g_e, &g_e.drops[i]) - (int)x[i];
        if (d > 2 || d < -2) moved = 1;
    }
    CHECK(g_e.n_drops > 0);
    CHECK_EQ(moved, 0);
}

static void ed_flood(struct mr_params *p) {
    p->sync = 8; p->density = 100; p->fall = 100; p->scale = 10; p->low = 0; p->high = 127;
}

static void test_flush_cap(void) {
    /* a capped flush keeps the loudest queued notes, and still empties the queue */
    static struct mr_engine copy;
    unsigned n, q, i, j, k, beaten;
    mr_engine_init(&g_e, 33);
    set(&g_e, ed_flood);
    run(&g_e, 0, 2000, NULL);
    q = mr_engine_queued(&g_e);
    CHECK(q > 8);
    memcpy(&copy, &g_e, sizeof g_e);
    n = mr_engine_flush(&copy, 2000, g_out, CAP);
    CHECK_EQ(n, q);
    {
        struct mr_note all[MR_MAX_COLS];
        memcpy(all, g_out, n * sizeof all[0]);
        k = mr_engine_flush(&g_e, 2000, g_out, 8);
        CHECK_EQ(k, 8);
        CHECK_EQ(mr_engine_queued(&g_e), 0);
        /* no note left out is louder than a note kept */
        for (i = 0; i < k; ++i) {
            beaten = 0;
            for (j = 0; j < n; ++j) {
                unsigned kept = 0, m;
                for (m = 0; m < k; ++m) kept |= g_out[m].pitch == all[j].pitch;
                if (!kept && all[j].velocity > g_out[i].velocity) beaten = 1;
            }
            CHECK_EQ(beaten, 0);
        }
    }
    CHECK_EQ(mr_engine_flush(&g_e, 2000, NULL, 0), 0);
}

#ifndef MR_NO_HELD
static void test_held_clear(void) {
    mr_engine_init(&g_e, 3);
    set(&g_e, ed_held);
    mr_engine_note_input(&g_e, 60, 100);
    mr_engine_note_input(&g_e, 64, 100);
    CHECK_EQ(g_e.n_cols, 2);
    mr_engine_held_clear(&g_e);
    CHECK_EQ(g_e.n_cols, 0);
    CHECK_EQ(run(&g_e, 0, 3000, NULL), 0);
}
#endif

void test_engine(void) {
    CHECK(sizeof(struct mr_engine) <= MR_ENGINE_MAX_BYTES);
    test_velocity();
    test_density();
    test_glow();
#ifndef MR_NO_HELD
    test_held();
#endif
    test_free_notes();
    test_sync();
    test_dt_cap();
    test_max_drops();
    test_wrap();
    test_empty_columns();
    test_wind_rebase();
    test_flush_cap();
#ifndef MR_NO_HELD
    test_held_clear();
#endif
}
