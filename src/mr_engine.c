/* midirain-core: the rain engine. A fixed-point port of the plugin's Engine
 * (ref-midirain-plugin/src/engine/Engine.cpp): same physics, same LCG, same order of
 * random draws, so with the same seed it plays the same notes (tests/test_parity.c).
 *
 * Units: time in integer ms (uint32_t, wraps; only differences are used). See struct
 * mr_drop in mr_internal.h for how a drop's position is kept. */
#include <string.h>

#include "mr_internal.h"
#include "mr_pow.inc"

#define FLOOR_Q24     (1 << 24)
#define AGE_K         750u       /* 2^m <= v / AGE_K keeps |age| < 32768 up to y = 1.34 */
#define DROP_UNIT     10000000u  /* spawn_acc units per drop: rate 60*d^2/1e4 per s, dt in ms */

static uint32_t rnd(struct mr_engine *e) {
    e->rng = e->rng * 1664525u + 1013904223u;
    return e->rng;
}

/* The compact tables of mr_pow.inc: a full value every 16, then the steps between. */
static uint32_t size_exp(unsigned d) {
    uint32_t v = kSizeExpBase[d >> 4];
    unsigned k;
    for (k = d & ~15u; k < d; ++k) v += kSizeExp_LEAST + kSizeExpStep[k];
    return v;
}
static uint32_t log2_mant(unsigned i) {
    uint32_t v = kLog2MantBase[i >> 4];
    unsigned k;
    for (k = i & ~15u; k < i; ++k) v += kLog2Mant_LEAST + kLog2MantStep[k];
    return v;
}
static uint32_t exp2_neg(unsigned j) {
    uint32_t v = kExp2NegBase[j >> 4];
    unsigned k;
    for (k = j & ~15u; k < j; ++k) v -= kExp2Neg_LEAST + kExp2NegStep[k];
    return v;
}

/* r^e for r = r32 / 2^32 and e in Q16, as Q16: 2^(-e * -log2(r)) from the tables. */
static uint32_t pow_q16(uint32_t r32, uint32_t e_q16) {
    uint32_t p = 31, frac, idx, lo, a, b, lm, neglog, t, ip, fr, j;
    if (r32 == 0) return 0;
    while (!(r32 & (1u << p))) --p;
    frac = (p >= 15u ? r32 >> (p - 15u) : r32 << (15u - p)) & 0x7FFFu; /* mantissa, Q15 */
    idx = frac >> 7;
    lo = frac & 127u;
    a = log2_mant(idx);
    b = idx < 255u ? log2_mant(idx + 1u) : 65536u;
    lm = a + ((b - a) * lo + 64u) / 128u;
    neglog = ((32u - p) << 16) - lm;                 /* -log2(r), Q16, < 2^21 */
    t = ((e_q16 * (neglog >> 8)) >> 8) + ((e_q16 * (neglog & 255u)) >> 16); /* -log2(s), Q16 */
    ip = t >> 16;
    if (ip >= 16u) return 0;
    fr = t & 0xFFFFu;
    j = fr >> 8;
    a = exp2_neg(j);
    b = exp2_neg(j + 1u);
    return (a - ((a - b) * (fr & 255u) + 128u) / 256u) >> ip;
}

/* The wind's push for a fall of y: 0.6 * (wind / 100) * y, Q16 (y in Q24). */
static int32_t wind_dx(int wind, int32_t y_q24) {
    return (int32_t)wind * (y_q24 / 16) * 3 / 8000;
}

/* Age unit of a drop of speed v: 2^-m ms, the finest that keeps age in 16 bits. */
static unsigned age_shift(uint32_t v) {
    unsigned m = 0;
    while (m < 6u && (AGE_K << (m + 1u)) <= v) ++m;
    return m;
}

int32_t mr_drop_y(const struct mr_drop *d) {
    int32_t p = (int32_t)d->v * d->age;
    unsigned m = age_shift(d->v);
    return p >= 0 ? p >> m : -((-p) >> m);
}

uint16_t mr_drop_x(const struct mr_engine *e, const struct mr_drop *d) {
    return (uint16_t)((int32_t)d->xb + wind_dx(e->p.wind, mr_drop_y(d)));
}

unsigned mr_velocity_for(const struct mr_engine *e, unsigned r255) {
    /* round(lo + 88 * r), lo = 1 + 38 * (1 - distance / 100), r = r255 / 255 */
    uint32_t r = r255 > 255u ? 255u : r255;
    uint32_t num = 25500u + 9690u * (100u - e->p.distance) + 8800u * r;
    uint32_t v = (num + 12750u) / 25500u;
    return v < 1u ? 1u : (v > 127u ? 127u : v);
}

/* Flashes are kept per pitch, so the column list is rebuilt in place and a note that stays
 * keeps its flash. */
static void rebuild_columns(struct mr_engine *e) {
    unsigned n = 0, i;
    if (MR_HELD(&e->p)) {
        for (i = 0; i < 128u; ++i)
            if ((e->held[i >> 3] >> (i & 7u)) & 1u) e->cols[n++] = (uint8_t)i;
    } else {
        n = mr_scale_columns(e->p.tonic, e->p.scale, e->p.low, e->p.high, e->cols);
    }
    e->n_cols = (uint8_t)n;
}

void mr_engine_init(struct mr_engine *e, uint32_t seed) {
    memset(e, 0, sizeof *e);
    mr_params_default(&e->p);
    e->rng = seed;
    rebuild_columns(e);
}

void mr_engine_set(struct mr_engine *e, const struct mr_params *p) {
    struct mr_params q = *p, old = e->p;
    unsigned i;
    mr_params_clamp(&q);
    e->p = q;
    if (q.wind != old.wind) {
        for (i = 0; i < e->n_drops; ++i) {
            struct mr_drop *d = &e->drops[i];
            int32_t y = mr_drop_y(d);
            d->xb = (uint16_t)((int32_t)d->xb + wind_dx(old.wind, y) - wind_dx(q.wind, y));
        }
    }
    if (q.sync == 0) e->n_queue = 0;
    if (q.mode != old.mode || q.tonic != old.tonic || q.scale != old.scale || q.low != old.low ||
        q.high != old.high)
        rebuild_columns(e);
}

#ifndef MR_NO_HELD
void mr_engine_note_input(struct mr_engine *e, unsigned pitch, unsigned velocity) {
    if (pitch > 127u) return;
    if (velocity > 0u) e->held[pitch >> 3] = (uint8_t)(e->held[pitch >> 3] | (1u << (pitch & 7u)));
    else e->held[pitch >> 3] = (uint8_t)(e->held[pitch >> 3] & ~(1u << (pitch & 7u)));
    if (e->p.mode == 1) rebuild_columns(e);
}

void mr_engine_held_clear(struct mr_engine *e) {
    memset(e->held, 0, sizeof e->held);
    if (e->p.mode == 1) rebuild_columns(e);
}
#endif

static void spawn(struct mr_engine *e) {
    struct mr_drop *d = &e->drops[e->n_drops++];
    /* same order of draws as the plugin: r, x, y */
    uint32_t r32 = rnd(e);
    uint32_t s16 = pow_q16(r32, size_exp(e->p.distance));
    uint32_t x16 = rnd(e) >> 16;
    uint32_t y0 = (rnd(e) >> 16) * 512u / 25u;             /* -y at spawn, Q24 (0..0.08) */
    /* speed = (0.25 + 2.25 fall/100) * (0.75 + 0.6 s) heights/s, as Q24 per ms */
    uint32_t v = ((100u + 9u * e->p.fall) * (245760u + 3u * s16) * 2u + 7812u) / 15625u;
    unsigned m = age_shift(v);
    d->v = (uint16_t)v;
    d->age = (int16_t)-(int32_t)(((y0 << m) + v / 2u) / v);
    d->xb = (uint16_t)((int32_t)x16 + wind_dx(e->p.wind, (int32_t)y0));
    d->s = (uint8_t)((s16 * 255u + 32768u) >> 16);
    d->r = (uint8_t)(((r32 >> 16) * 255u + 32768u) >> 16);
}

#ifdef MR_NO_GLOW
#define flash(e, pitch, velocity, t) ((void)0)
#else
static void flash(struct mr_engine *e, unsigned pitch, unsigned velocity, uint32_t t) {
    e->flash_v[pitch & 127u] = (uint8_t)velocity;
    e->flash_t[pitch & 127u] = (uint16_t)t;
}
#endif

/* Adds a note to out; when out is full (cap) it takes the place of the quietest one if it is
 * louder, so a batch keeps the loudest `cap` notes. */
static void emit(struct mr_note *out, unsigned cap, unsigned *nout, unsigned pitch, unsigned velocity,
                 uint32_t t) {
    unsigned i, q;
    if (*nout < cap) {
        q = (*nout)++;
    } else {
        if (cap == 0) return;
        q = 0;
        for (i = 1; i < cap; ++i)
            if (out[i].velocity < out[q].velocity) q = i;
        if (velocity <= out[q].velocity) return;
    }
    out[q].pitch = (uint8_t)pitch;
    out[q].velocity = (uint8_t)velocity;
    out[q].t = t;
}

static void impact(struct mr_engine *e, const struct mr_drop *d, uint32_t t, struct mr_note *out,
                   unsigned cap, unsigned *nout) {
    uint16_t x = mr_drop_x(e, d);
    unsigned c, v, i, pitch;
    if (e->n_splashes < MR_MAX_SPLASHES) {
        struct mr_splash *s = &e->splashes[e->n_splashes++];
        s->t = (uint16_t)t;
        s->x = (uint8_t)(x >> 8);
        s->s = d->s;
        s->seed = (uint8_t)(rnd(e) >> 24);
        s->pad_ = 0;
    }
    if (!e->n_cols) return;                             /* Held with no notes: silent rain */
    c = ((uint32_t)x * e->n_cols) >> 16;
    v = mr_velocity_for(e, d->r);
    pitch = e->cols[c];
    if (e->p.sync == 0) {
        emit(out, cap, nout, pitch, v, t);
        flash(e, pitch, v, t);
        return;
    }
    /* several drops on the same note in one grid step: one note, the loudest */
    for (i = 0; i < e->n_queue; ++i) {
        if (e->queue[i].pitch == pitch) {
            if (v > e->queue[i].velocity) e->queue[i].velocity = (uint8_t)v;
            return;
        }
    }
    if (e->n_queue < MR_MAX_COLS) {
        e->queue[e->n_queue].pitch = (uint8_t)pitch;
        e->queue[e->n_queue].velocity = (uint8_t)v;
        ++e->n_queue;
    }
}

unsigned mr_engine_step(struct mr_engine *e, uint32_t dt_ms, uint32_t t_ms, struct mr_note *out,
                        unsigned cap) {
    unsigned i, keep = 0, nout = 0;
    uint32_t since = t_ms - e->last_t;
    if (dt_ms > MR_MAX_DT_MS) dt_ms = MR_MAX_DT_MS;
    /* 16-bit stored times stay valid: nothing kept is older than its life */
    if (since >= MR_SPLASH_LIFE_MS) e->n_splashes = 0;
#ifndef MR_NO_GLOW
    if (since >= MR_FLASH_LIFE_MS) memset(e->flash_v, 0, sizeof e->flash_v);
#endif
    e->last_t = t_ms;

    for (i = 0; i < e->n_drops; ++i) {
        struct mr_drop d = e->drops[i];
        d.age = (int16_t)(d.age + (int32_t)(dt_ms << age_shift(d.v)));
        if (mr_drop_y(&d) >= FLOOR_Q24) impact(e, &d, t_ms, out, cap, &nout);
        else e->drops[keep++] = d;
    }
    e->n_drops = (uint16_t)keep;

    e->spawn_acc += 60u * e->p.density * e->p.density * dt_ms;
    while (e->spawn_acc >= DROP_UNIT) {
        e->spawn_acc -= DROP_UNIT;
        if (e->n_drops < MR_MAX_DROPS) spawn(e);
    }

    keep = 0;
    for (i = 0; i < e->n_splashes; ++i)
        if ((uint16_t)((uint16_t)t_ms - e->splashes[i].t) < MR_SPLASH_LIFE_MS) e->splashes[keep++] = e->splashes[i];
    e->n_splashes = (uint8_t)keep;
#ifndef MR_NO_GLOW
    for (i = 0; i < 128u; ++i)
        if (e->flash_v[i] && (uint16_t)((uint16_t)t_ms - e->flash_t[i]) >= MR_FLASH_LIFE_MS) e->flash_v[i] = 0;
#endif
    return nout;
}

unsigned mr_engine_flush(struct mr_engine *e, uint32_t t_ms, struct mr_note *out, unsigned cap) {
    unsigned i, nout = 0;
    for (i = 0; i < e->n_queue; ++i) {
        const struct mr_queued *q = &e->queue[i];
        emit(out, cap, &nout, q->pitch, q->velocity, t_ms);
        flash(e, q->pitch, q->velocity, t_ms);
    }
    e->n_queue = 0;
    return nout;
}

unsigned mr_engine_queued(const struct mr_engine *e) { return e->n_queue; }
