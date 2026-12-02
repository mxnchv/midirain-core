#include "check.h"
#include "mr_internal.h"

struct rec {
    unsigned n;
    struct { uint8_t status, note, vel; } ev[64];
    int fail_on;    /* make note-ons fail */
    int fail_off;   /* make note-offs fail */
};

static int rec_send(void *ctx, uint8_t status, uint8_t note, uint8_t vel) {
    struct rec *r = ctx;
    if (status == 0x90 && r->fail_on) return -1;
    if (status == 0x80 && r->fail_off) return -1;
    if (r->n < 64) {
        r->ev[r->n].status = status;
        r->ev[r->n].note = note;
        r->ev[r->n].vel = vel;
        ++r->n;
    }
    return 0;
}

static struct mr_host mk(struct rec *r) {
    struct mr_host h = {0};
    memset(r, 0, sizeof *r);
    h.ctx = r;
    h.send = rec_send;
    return h;
}

static unsigned count(const struct rec *r, uint8_t status) {
    unsigned c = 0;
    for (unsigned i = 0; i < r->n; ++i) c += r->ev[i].status == status;
    return c;
}

static unsigned open_now(const struct rec *r) {
    return count(r, 0x90) - count(r, 0x80);
}

static void t_basic(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_voices v; mr_voices_reset(&v);
    mr_voices_play(&v, &h, 60, 100, 1000, 150);
    CHECK_EQ(r.n, 1);
    CHECK_EQ(r.ev[0].status, 0x90); CHECK_EQ(r.ev[0].note, 60); CHECK_EQ(r.ev[0].vel, 100);
    mr_voices_poll(&v, &h, 1149);
    CHECK_EQ(r.n, 1);
    mr_voices_poll(&v, &h, 1150);
    CHECK_EQ(r.n, 2);
    CHECK_EQ(r.ev[1].status, 0x80); CHECK_EQ(r.ev[1].note, 60); CHECK_EQ(r.ev[1].vel, 0);
    mr_voices_poll(&v, &h, 5000);
    CHECK_EQ(r.n, 2);   /* freed: no second off */
}

static void t_same_pitch(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_voices v; mr_voices_reset(&v);
    mr_voices_play(&v, &h, 60, 100, 0, 500);
    mr_voices_play(&v, &h, 60, 90, 10, 500);
    CHECK_EQ(r.n, 3);
    CHECK_EQ(r.ev[1].status, 0x80); CHECK_EQ(r.ev[1].note, 60);
    CHECK_EQ(r.ev[2].status, 0x90); CHECK_EQ(r.ev[2].vel, 90);
    mr_voices_poll(&v, &h, 509);
    CHECK_EQ(r.n, 3);   /* old off is gone, new one due at 510 */
    mr_voices_poll(&v, &h, 510);
    CHECK_EQ(r.n, 4);
    CHECK_EQ(r.ev[3].status, 0x80);
}

static void t_steal_oldest(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_voices v; mr_voices_reset(&v);
    /* first started has the latest off: stealing goes by start order, not off_at */
    mr_voices_play(&v, &h, 40, 100, 0, 2000);
    for (unsigned i = 1; i < MR_VOICES; ++i) mr_voices_play(&v, &h, (uint8_t)(40 + i), 100, i, 100);
    CHECK_EQ(r.n, 8);
    mr_voices_play(&v, &h, 90, 100, 20, 100);
    CHECK_EQ(r.n, 10);
    CHECK_EQ(r.ev[8].status, 0x80); CHECK_EQ(r.ev[8].note, 40);
    CHECK_EQ(r.ev[9].status, 0x90); CHECK_EQ(r.ev[9].note, 90);
    for (unsigned i = 0; i < 30; ++i) {
        mr_voices_play(&v, &h, (uint8_t)(10 + i), 100, 30 + i, 5000);
        CHECK(open_now(&r) <= MR_VOICES);
        if (r.n > 56) break;
    }
}

static void t_all_off_reset(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_voices v; mr_voices_reset(&v);
    for (unsigned i = 0; i < 5; ++i) mr_voices_play(&v, &h, (uint8_t)(50 + i), 100, 0, 1000);
    mr_voices_all_off(&v, &h);
    CHECK_EQ(count(&r, 0x80), 5);
    mr_voices_all_off(&v, &h);
    mr_voices_poll(&v, &h, 100000);
    CHECK_EQ(r.n, 10);

    mr_voices_play(&v, &h, 70, 100, 0, 10);
    unsigned before = r.n;
    mr_voices_reset(&v);
    mr_voices_poll(&v, &h, 100);
    mr_voices_all_off(&v, &h);
    CHECK_EQ(r.n, before);
}

static void t_wrap(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_voices v; mr_voices_reset(&v);
    mr_voices_play(&v, &h, 60, 100, 0xFFFFFFF0u, 100);
    mr_voices_poll(&v, &h, 0xFFFFFFFFu);
    CHECK_EQ(r.n, 1);
    mr_voices_poll(&v, &h, 0x53);
    CHECK_EQ(r.n, 1);
    mr_voices_poll(&v, &h, 0x54);
    CHECK_EQ(r.n, 2);
    CHECK_EQ(r.ev[1].status, 0x80);
}

static void t_zero_len(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_voices v; mr_voices_reset(&v);
    mr_voices_play(&v, &h, 60, 100, 500, 0);
    mr_voices_poll(&v, &h, 500);
    CHECK_EQ(r.n, 1);
    mr_voices_poll(&v, &h, 501);
    CHECK_EQ(r.n, 2);
}

static void t_send_failure(void) {
    struct rec r; struct mr_host h = mk(&r);
    struct mr_voices v; mr_voices_reset(&v);
    r.fail_on = 1;
    mr_voices_play(&v, &h, 60, 100, 0, 10);
    r.fail_on = 0;
    mr_voices_poll(&v, &h, 1000);
    mr_voices_all_off(&v, &h);
    CHECK_EQ(r.n, 0);   /* nothing recorded, no stray note-off */

    mr_voices_play(&v, &h, 61, 100, 0, 10);
    r.fail_off = 1;
    mr_voices_poll(&v, &h, 10);
    r.fail_off = 0;
    mr_voices_poll(&v, &h, 2000);
    CHECK_EQ(r.n, 1);   /* voice freed despite failed off, no retry */
}

void test_voices(void) {
    t_basic();
    t_same_pitch();
    t_steal_oldest();
    t_all_off_reset();
    t_wrap();
    t_zero_len();
    t_send_failure();
}
