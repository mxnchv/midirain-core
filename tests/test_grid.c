#include "check.h"
#include "mr_internal.h"

enum { SYNC_32 = 1, SYNC_16T = 2, SYNC_16 = 3, SYNC_8T = 4, SYNC_8 = 5, SYNC_4 = 7 };

static struct mr_host_time stopped(unsigned bpm) {
    struct mr_host_time t = {0};
    t.bpm = (uint16_t)bpm;
    return t;
}

/* Polls once per ms from start to start+n_ms inclusive; fills lines[] with the ms of each
 * line, returns the count. */
static unsigned run(struct mr_grid *g, unsigned sync, const struct mr_host_time *t, uint32_t start,
                    uint32_t n_ms, unsigned queued, uint32_t *lines, unsigned cap) {
    unsigned n = 0;
    for (uint32_t i = 0; i <= n_ms; ++i) {
        uint32_t now = start + i;
        if (mr_grid_poll(g, sync, t, now, queued) && n < cap) lines[n++] = now;
    }
    return n;
}

static void test_free_running(void) {
    struct mr_grid g;
    uint32_t lines[64];
    struct mr_host_time t = stopped(120);

    mr_grid_reset(&g, 0);
    unsigned n = run(&g, SYNC_16, &t, 0, 2000, 0, lines, 64);
    CHECK_EQ(n, 16);
    for (unsigned i = 1; i < n; ++i) {
        long d = (long)(lines[i] - lines[i - 1]);
        CHECK(d >= 124 && d <= 126);
    }

    mr_grid_reset(&g, 0);
    n = run(&g, SYNC_8T, &t, 0, 2000, 0, lines, 64);
    CHECK_EQ(n, 12);
    for (unsigned i = 1; i < n; ++i) {
        long d = (long)(lines[i] - lines[i - 1]);
        CHECK(d >= 166 && d <= 167);
    }

    /* 1/2 note at the lowest tempo must not overflow: 2 beats at 1 bpm = 120 s */
    struct mr_host_time slow = stopped(1);
    mr_grid_reset(&g, 0);
    CHECK_EQ(mr_grid_poll(&g, 8, &slow, 119999, 0), 0);
    CHECK_EQ(mr_grid_poll(&g, 8, &slow, 120000, 0), 1);

    /* sync 0 never fires, not even with notes queued */
    mr_grid_reset(&g, 0);
    n = run(&g, 0, &t, 0, 5000, 3, lines, 64);
    CHECK_EQ(n, 0);
}

static unsigned count_lines(unsigned sync, unsigned bpm, uint32_t start, uint32_t n_ms) {
    struct mr_grid g;
    struct mr_host_time t = stopped(bpm);
    unsigned n = 0;
    mr_grid_reset(&g, start);
    for (uint32_t i = 0; i <= n_ms; ++i) n += (unsigned)mr_grid_poll(&g, sync, &t, start + i, 0);
    return n;
}

static void test_no_drift(void) {
    /* 1/8T at 120 bpm: 60000 / 166.667 = 360 lines in 60 s */
    unsigned n = count_lines(SYNC_8T, 120, 0, 60000);
    CHECK(n >= 359 && n <= 361);
    /* 1/16T at 137 bpm: 60000 * 137 / (60000 / 6) ... = 60 s / (60000/137/6 ms) = 822 */
    n = count_lines(SYNC_16T, 137, 0, 60000);
    CHECK(n >= 821 && n <= 823);
    /* long run: 10 minutes of 1/8T */
    n = count_lines(SYNC_8T, 120, 0, 600000);
    CHECK(n >= 3599 && n <= 3601);
}

static void test_wrap(void) {
    uint32_t start = 0xFFFFFFFFu - 1000u;
    unsigned n = count_lines(SYNC_16, 120, start, 2000);
    CHECK_EQ(n, 16);
    n = count_lines(SYNC_8T, 120, 0xFFFFFFFFu - 30000u, 60000);
    CHECK(n >= 359 && n <= 361);
}

static void test_safety_flush(void) {
    struct mr_grid g;
    uint32_t lines[16];
    struct mr_host_time t = stopped(0);

    /* no tempo, notes queued: fires after more than 400 ms, then every 400 ms */
    mr_grid_reset(&g, 1000);
    unsigned n = run(&g, SYNC_16, &t, 1000, 1500, 1, lines, 16);
    CHECK_EQ(n, 3);
    CHECK_EQ(lines[0], 1401);
    CHECK_EQ(lines[1], 1802);
    CHECK_EQ(lines[2], 2203);

    /* nothing queued: silent, and the wait starts when the queue fills */
    mr_grid_reset(&g, 0);
    n = run(&g, SYNC_16, &t, 0, 5000, 0, lines, 16);
    CHECK_EQ(n, 0);
    CHECK_EQ(mr_grid_poll(&g, SYNC_16, &t, 5200, 1), 0);
    CHECK_EQ(mr_grid_poll(&g, SYNC_16, &t, 5400, 1), 0);
    CHECK_EQ(mr_grid_poll(&g, SYNC_16, &t, 5401, 1), 1);

    /* slow grid: waits 1.5 x the interval (1/2 at 20 bpm = 6000 ms -> 9000 ms) */
    struct mr_host_time slow = stopped(0);
    slow.playing = 1;
    slow.has_step = 1;
    slow.bpm = 20;
    mr_grid_reset(&g, 0);
    (void)mr_grid_poll(&g, 8, &slow, 0, 1); /* step baseline */
    CHECK_EQ(mr_grid_poll(&g, 8, &slow, 8999, 1), 0);
    CHECK_EQ(mr_grid_poll(&g, 8, &slow, 9001, 1), 1);
}

static void test_stepped(void) {
    struct mr_grid g;
    struct mr_host_time t = stopped(120);
    t.playing = 1;
    t.has_step = 1;
    unsigned lines = 0;

    /* 1/16: one line per play_step change; steps come every 130 ms (not the free-run 125) */
    uint32_t now;
    mr_grid_reset(&g, 0);
    t.play_step = 0;
    (void)mr_grid_poll(&g, SYNC_16, &t, 0, 0); /* baseline */
    now = 0;
    for (unsigned s = 1; s <= 8; ++s) {
        for (unsigned k = 1; k < 130; ++k) lines += (unsigned)mr_grid_poll(&g, SYNC_16, &t, now + k, 0);
        now += 130;
        t.play_step = (uint16_t)s;
        int f = mr_grid_poll(&g, SYNC_16, &t, now, 0);
        CHECK_EQ(f, 1); /* fires at the change, not on the free-run clock */
        lines += (unsigned)f;
    }
    CHECK_EQ(lines, 8);
}

static void test_stepped_finer_and_coarser(void) {
    struct mr_grid g;
    struct mr_host_time t = stopped(120);
    t.playing = 1;
    t.has_step = 1;

    /* 1/32: one at each step change plus one half-way (steps 130 ms apart) */
    mr_grid_reset(&g, 0);
    t.play_step = 0;
    (void)mr_grid_poll(&g, SYNC_32, &t, 0, 0);
    uint32_t now = 0;
    unsigned total = 0;
    for (unsigned s = 1; s <= 6; ++s) {
        unsigned in_step = 0;
        for (unsigned k = 1; k <= 130; ++k) {
            if (k == 130) t.play_step = (uint16_t)s;
            int f = mr_grid_poll(&g, SYNC_32, &t, now + k, 0);
            in_step += (unsigned)f;
            if (f && k != 130 && s >= 2) CHECK(k >= 64 && k <= 66); /* half-way of the measured 130 */
        }
        if (s >= 2) CHECK_EQ(in_step, 2);
        if (s == 1) CHECK_EQ(in_step, 1);
        total += in_step;
        now += 130;
    }
    CHECK_EQ(total, 11);

    /* 1/8: only on even steps */
    mr_grid_reset(&g, 0);
    t.play_step = 0;
    (void)mr_grid_poll(&g, SYNC_8, &t, 0, 0);
    now = 0;
    for (unsigned s = 1; s <= 8; ++s) {
        now += 125;
        t.play_step = (uint16_t)s;
        int f = mr_grid_poll(&g, SYNC_8, &t, now, 0);
        CHECK_EQ(f, (s % 2) == 0);
        CHECK_EQ(mr_grid_poll(&g, SYNC_8, &t, now + 60, 0), 0);
    }

    /* 1/4: every fourth step */
    mr_grid_reset(&g, 0);
    t.play_step = 0;
    (void)mr_grid_poll(&g, SYNC_4, &t, 0, 0);
    now = 0;
    total = 0;
    for (unsigned s = 1; s <= 16; ++s) {
        now += 125;
        t.play_step = (uint16_t)s;
        int f = mr_grid_poll(&g, SYNC_4, &t, now, 0);
        CHECK_EQ(f, (s % 4) == 0);
        total += (unsigned)f;
    }
    CHECK_EQ(total, 4);

    /* 1/8T: 3 lines per 4 steps (lines at 0, 4/3, 8/3, 4 steps) */
    mr_grid_reset(&g, 0);
    t.play_step = 0;
    (void)mr_grid_poll(&g, SYNC_8T, &t, 0, 0);
    now = 0;
    total = 0;
    for (unsigned s = 1; s <= 16; ++s) {
        for (unsigned k = 1; k <= 125; ++k) {
            if (k == 125) t.play_step = (uint16_t)s;
            total += (unsigned)mr_grid_poll(&g, SYNC_8T, &t, now + k, 0);
        }
        now += 125;
    }
    CHECK_EQ(total, 12);

    /* 1/16T: lines at 0, 2/3, 4/3, 2 steps ... 3 per 2 steps */
    mr_grid_reset(&g, 0);
    t.play_step = 0;
    (void)mr_grid_poll(&g, SYNC_16T, &t, 0, 0);
    now = 0;
    total = 0;
    for (unsigned s = 1; s <= 16; ++s) {
        for (unsigned k = 1; k <= 125; ++k) {
            if (k == 125) t.play_step = (uint16_t)s;
            total += (unsigned)mr_grid_poll(&g, SYNC_16T, &t, now + k, 0);
        }
        now += 125;
    }
    CHECK_EQ(total, 23); /* the line inside the baseline step (2/3) is not known */
}

static void test_stepped_transitions(void) {
    struct mr_grid g;
    struct mr_host_time t = stopped(120);
    uint32_t lines[64];

    /* stopped -> playing with steps -> stopped: lines stay on one phase-continuous clock */
    mr_grid_reset(&g, 0);
    unsigned n = run(&g, SYNC_16, &t, 0, 1000, 0, lines, 64);
    CHECK_EQ(n, 8);
    t.playing = 1;
    t.has_step = 1;
    t.play_step = 3;
    CHECK_EQ(mr_grid_poll(&g, SYNC_16, &t, 1001, 0), 0); /* baseline, free clock off */
    CHECK_EQ(mr_grid_poll(&g, SYNC_16, &t, 1100, 0), 0);
    t.play_step = 4;
    CHECK_EQ(mr_grid_poll(&g, SYNC_16, &t, 1130, 0), 1);
    t.playing = 0;
    t.has_step = 0;
    n = run(&g, SYNC_16, &t, 1131, 500, 0, lines, 64);
    CHECK_EQ(n, 4);
    CHECK_EQ(lines[0], 1255); /* 1130 + 125 */

    /* playing without a step position is free-running from bpm */
    t.playing = 1;
    mr_grid_reset(&g, 0);
    n = run(&g, SYNC_16, &t, 0, 2000, 0, lines, 64);
    CHECK_EQ(n, 16);

    /* a changed step through a jump (loop) is still a change */
    t.has_step = 1;
    mr_grid_reset(&g, 0);
    t.play_step = 15;
    (void)mr_grid_poll(&g, SYNC_16, &t, 0, 0);
    t.play_step = 0;
    CHECK_EQ(mr_grid_poll(&g, SYNC_16, &t, 125, 0), 1);
}

void test_grid(void) {
    test_free_running();
    test_no_drift();
    test_wrap();
    test_safety_flush();
    test_stepped();
    test_stepped_finer_and_coarser();
    test_stepped_transitions();
}
