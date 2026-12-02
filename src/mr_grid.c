/* Sync grid clock: integer maths, wrap-safe ms time, no 64-bit values. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mr_internal.h"

#define MR_GRID_SAFETY_MS 400u
#define MR_GRID_MAX_CATCHUP 64u
#define MR_STEP_MAX_MS 2000u

/* True when `now` is at or after `t` (wrap-safe, for spans under 2^31 ms). */
static int reached(uint32_t now, uint32_t t) { return (uint32_t)(now - t) < 0x80000000u; }

/* Grid interval = 60000 * beats / bpm ms, as whole ms plus a Q16 fraction (rounded).
 * 60000 * beats_q16 / (65536 * bpm) = 1875 * beats_q16 / (2048 * bpm): the numerator
 * (<= 1875 * 2 * 65536) and the denominator fit 32 bits; the fraction comes from a
 * 16-step long division. bpm must be > 0. */
static void interval(uint32_t beats_q16, unsigned bpm, uint32_t *ms, uint32_t *fr) {
    uint32_t num = 1875u * beats_q16;
    uint32_t den = 2048u * (uint32_t)bpm;
    uint32_t rem = num % den;
    uint32_t f = 0;
    *ms = num / den;
    for (unsigned i = 0; i < 16; ++i) {
        rem <<= 1;
        f <<= 1;
        if (rem >= den) {
            rem -= den;
            f |= 1u;
        }
    }
    if (rem * 2u >= den) ++f;
    if (f >= 0x10000u) {
        f = 0;
        *ms += 1u;
    }
    *fr = f;
}

void mr_grid_reset(struct mr_grid *g, uint32_t now) {
    memset(g, 0, sizeof *g);
    g->last_line = now;
    g->last_step_ms = now;
    g->last_pulse = now;
}

int mr_grid_poll(struct mr_grid *g, unsigned sync, const struct mr_host_time *t, uint32_t now,
                 unsigned queued) {
    int fire = 0;
    uint32_t beats = mr_sync_beats_q16(sync);
    uint32_t ims = 0, ifr = 0;
    unsigned bpm = t->bpm;

    if (sync == 0 || sync >= MR_NUM_SYNCS) {   /* Free: no grid, no clock */
        g->have_step = 0;
        g->sub_on = 0;
        g->last_line = now;
        g->frac = 0;
        g->last_pulse = now;
        return 0;
    }
    if (bpm) interval(beats, bpm, &ims, &ifr);
    if (sync != g->last_sync) {
        g->last_sync = (uint8_t)sync;
        g->sub_on = 0;
    }

    if (t->playing && t->has_step) {
        if (!g->have_step) {            /* first step seen: only a baseline, position inside it unknown */
            g->have_step = 1;
            g->last_step = t->play_step;
            g->last_step_ms = now;
            g->step_len = 0;
            g->sub_on = 0;
        } else {
            if (g->sub_on && reached(now, g->sub_due)) {
                g->sub_on = 0;
                fire = 1;
            }
            if (t->play_step != g->last_step) {
                /* grid step in sixths of a sixteenth: 1/32 = 3, 1/16T = 4, 1/16 = 6, ... 1/2 = 48 */
                uint32_t l6 = (beats * 3u + 4096u) / 8192u;
                uint32_t r = (6u * t->play_step) % l6;
                uint32_t k = r ? l6 - r : l6;   /* sixths until the next line after this step */
                uint32_t len;
                if (g->sub_on) {                /* overdue or early: it is this pulse */
                    g->sub_on = 0;
                    fire = 1;
                }
                if ((uint16_t)(t->play_step - g->last_step) == 1u) {
                    uint32_t d = now - g->last_step_ms;
                    g->step_len = (uint16_t)((d >= 1u && d <= MR_STEP_MAX_MS) ? d : 0u);
                }
                g->last_step = t->play_step;
                g->last_step_ms = now;
                if (r == 0) fire = 1;
                len = g->step_len;
                if (!len && bpm) {              /* tempo-derived sixteenth */
                    uint32_t sms, sfr;
                    interval(16384u, bpm, &sms, &sfr);
                    len = sms;
                }
                if (k < 6u && len) {
                    g->sub_due = now + len * k / 6u;
                    g->sub_on = 1;
                }
            }
        }
        if (fire) {
            g->last_line = now;
            g->frac = 0;
        }
    } else {
        g->have_step = 0;
        g->sub_on = 0;
        if (bpm) {
            unsigned n;
            for (n = 0; n < MR_GRID_MAX_CATCHUP; ++n) {
                uint32_t f = (uint32_t)g->frac + ifr;
                uint32_t next = g->last_line + ims + (f >> 16);
                if (!reached(now, next)) break;
                g->last_line = next;
                g->frac = (uint16_t)(f & 0xFFFFu);
                fire = 1;
            }
            if (n == MR_GRID_MAX_CATCHUP) {     /* far behind: resync instead of bursting */
                g->last_line = now;
                g->frac = 0;
            }
        } else {                                /* no tempo: the clock does not run */
            g->last_line = now;
            g->frac = 0;
        }
    }

    if (!queued) {
        g->last_pulse = now;
    } else if (!fire) {
        uint32_t limit = MR_GRID_SAFETY_MS;
        if (bpm && ims + ims / 2u > limit) limit = ims + ims / 2u;
        if ((uint32_t)(now - g->last_pulse) > limit) fire = 1;
    }
    if (fire) g->last_pulse = now;
    return fire;
}
