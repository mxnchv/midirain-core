/* midirain-core browser simulator: the core compiled to WebAssembly (WASI SDK, reactor).
 * One static instance, a 240 x 240 RGB565 framebuffer and a ring of the notes sent to the
 * "synth"; index.html reads them after each process() call. Statics are fine here (sim/ only). */
#include <string.h>

#include "midirain.h"

#define EXPORT(n) __attribute__((export_name(n)))
#define RING 256u   /* power of two */

static struct mr_instance g_m;
static uint16_t g_fb[MR_SCREEN_W * MR_SCREEN_H];
static uint32_t g_ring[RING];                  /* status << 16 | note << 8 | velocity */
static uint32_t g_head, g_tail;                /* free-running counters */
static char g_label[4][16], g_value[4][16];

enum { TRACKS = 8 };

static int host_send(void *ctx, uint8_t status, uint8_t note, uint8_t vel) {
    (void)ctx;
    if (g_head - g_tail >= RING) ++g_tail;     /* full: the oldest is lost */
    g_ring[g_head++ & (RING - 1u)] = ((uint32_t)status << 16) | ((uint32_t)note << 8) | vel;
    return 0;
}

static unsigned host_track_count(void *ctx) { (void)ctx; return TRACKS; }

/* "T<n> · Sine" */
static void host_track_name(void *ctx, unsigned track, char out[16]) {
    static const char tail[] = " \xC2\xB7 Sine";
    unsigned n = 0, i;
    (void)ctx;
    out[n++] = 'T';
    out[n++] = (char)('1' + track % 9u);
    for (i = 0; i < sizeof tail; ++i) out[n++] = tail[i];   /* includes the NUL */
}

EXPORT("init") void sim_init(uint32_t seed) {
    struct mr_host h;
    memset(&h, 0, sizeof h);
    h.send = host_send;
    h.track_name = host_track_name;
    h.track_count = host_track_count;
    g_head = g_tail = 0;
    mr_init(&g_m, &h, seed);
}

/* The main loop: call it as often as you like (>= every 10 ms). */
EXPORT("process") void sim_process(uint32_t now_ms) {
    static const struct mr_host_time t = { 120, 0, 0, 0, 0 };   /* 120 bpm, free-running grid */
    mr_process(&g_m, now_ms, &t);
}

EXPORT("knob") void sim_knob(unsigned k, int delta) { mr_knob(&g_m, k, delta); }
EXPORT("next_page") void sim_next_page(void) { mr_next_page(&g_m); }
EXPORT("toggle") void sim_toggle(void) { mr_toggle(&g_m); }
EXPORT("raining") int sim_raining(void) { return mr_raining(&g_m); }
EXPORT("note_in") void sim_note_in(unsigned note, unsigned vel) { mr_note_in(&g_m, note, vel); }

/* Repaints what changed. Returns 0, or y0 | y1 << 16 (rows [y0, y1) of the framebuffer). */
EXPORT("draw") uint32_t sim_draw(uint32_t now_ms) {
    unsigned y0 = 0, y1 = 0;
    if (!mr_dirty(&g_m, &y0, &y1, now_ms)) return 0;
    mr_draw_rows(&g_m, y0, y1 - y0, g_fb + y0 * MR_SCREEN_W, MR_SCREEN_W, now_ms);
    return y0 | (y1 << 16);
}
EXPORT("invalidate") void sim_invalidate(void) { mr_invalidate(&g_m); }
EXPORT("fb_ptr") const uint16_t *sim_fb_ptr(void) { return g_fb; }

/* Notes sent since the last ev_clear(). */
EXPORT("ev_count") unsigned sim_ev_count(void) { return g_head - g_tail; }
EXPORT("ev_get") uint32_t sim_ev_get(unsigned i) { return g_ring[(g_tail + i) & (RING - 1u)]; }
EXPORT("ev_clear") void sim_ev_clear(void) { g_tail = g_head; }

/* Knob captions of the current page, and a 0..1000 position for each knob's arc. */
EXPORT("page") unsigned sim_page(void) { return mr_page(&g_m); }
EXPORT("label_ptr") const char *sim_label_ptr(unsigned k) {
    k &= 3u;
    (void)mr_field(&g_m, k, g_label[k], g_value[k]);
    return g_label[k];
}
EXPORT("value_ptr") const char *sim_value_ptr(unsigned k) {
    k &= 3u;
    (void)mr_field(&g_m, k, g_label[k], g_value[k]);
    return g_value[k];
}

static unsigned frac(unsigned v, unsigned lo, unsigned hi) { return hi > lo ? (v - lo) * 1000u / (hi - lo) : 0u; }

/* Ranges mirror the core's (mr_knob): Density/Fall/Distance 0..100, Wind -100..100, Root 0..11,
 * Scale 0..10 (MR_NUM_SCALES 11), Low/High 0..127, Length 10..2000 ms, Sync 0..8 (9 steps),
 * Track 0..TRACKS-1. Keep them in step with src/mr_ui.c. */
EXPORT("knob_pos") unsigned sim_knob_pos(unsigned k) {
    struct mr_params p;
    mr_get_params(&g_m, &p);
    switch (sim_page()) {
    case 0:
        return k == 0 ? frac(p.density, 0, 100) : k == 1 ? frac(p.fall, 0, 100)
             : k == 2 ? frac((unsigned)(p.wind + 100), 0, 200) : frac(p.distance, 0, 100);
    case 1:
        return k == 0 ? frac(p.tonic, 0, 11) : k == 1 ? frac(p.scale, 0, 10)
             : k == 2 ? frac(p.low, 0, 127) : frac(p.high, 0, 127);
    default:
        return k == 0 ? (p.mode ? 1000u : 0u)
             : k == 1 ? frac(p.length_ms < 10u ? 10u : p.length_ms, 10, 2000)
             : k == 2 ? frac(p.sync, 0, 8) : frac(p.track, 0, TRACKS - 1);
    }
}
