/* Instance, process loop and state blob: ties engine, grid and voices together. */
#include <string.h>

#include "mr_internal.h"

#define STATE_VERSION 1u
#define STATE_CRC_AT  (MR_STATE_BYTES - 2)

static struct mr_impl *impl(struct mr_instance *m) { return (struct mr_impl *)m; }
static const struct mr_impl *cimpl(const struct mr_instance *m) { return (const struct mr_impl *)m; }

static uint16_t crc16(const uint8_t *d, size_t n) {   /* CCITT-FALSE: poly 0x1021, init 0xFFFF */
    unsigned crc = 0xFFFFu;
    for (size_t i = 0; i < n; ++i) {
        crc ^= (unsigned)d[i] << 8;
        for (int b = 0; b < 8; ++b)
            crc = ((crc & 0x8000u) ? ((crc << 1) ^ 0x1021u) : (crc << 1)) & 0xFFFFu;
    }
    return (uint16_t)crc;
}

/* Plays notes from the engine at `now`. */
static void play_notes(struct mr_impl *s, const struct mr_note *n, unsigned cnt, uint32_t now) {
    for (unsigned i = 0; i < cnt; ++i)
        mr_voices_play(&s->voices, &s->host, n[i].pitch, n[i].velocity, now, s->params.length_ms);
}

void mr_init(struct mr_instance *m, const struct mr_host *host, uint32_t seed) {
    struct mr_impl *s = impl(m);
    memset(s, 0, sizeof *s);
    if (host) s->host = *host;
    mr_params_default(&s->params);
    mr_engine_init(&s->eng, seed);
    mr_grid_reset(&s->grid, 0);
    mr_voices_reset(&s->voices);
}

void mr_process(struct mr_instance *m, uint32_t now_ms, const struct mr_host_time *t) {
    struct mr_impl *s = impl(m);
    struct mr_host_time zero;
    struct mr_note notes[MR_VOICES];   /* a batch plays at most one note per voice */
    uint32_t dt = s->have_last ? now_ms - s->last_ms : 0;
    unsigned n;

    if (!t) { memset(&zero, 0, sizeof zero); t = &zero; }
    s->last_ms = now_ms;
    s->have_last = 1;

    mr_voices_poll(&s->voices, &s->host, now_ms);
    if (!s->raining) return;

    n = mr_engine_step(&s->eng, dt, now_ms, notes, MR_VOICES);
    if (!t->mute_new_notes) play_notes(s, notes, n, now_ms);

    if (mr_grid_poll(&s->grid, s->params.sync, t, now_ms, mr_engine_queued(&s->eng))) {
        n = mr_engine_flush(&s->eng, now_ms, notes, MR_VOICES);
        if (!t->mute_new_notes) play_notes(s, notes, n, now_ms);
    }
}

#ifndef MR_NO_HELD
void mr_note_in(struct mr_instance *m, unsigned note, unsigned velocity) {
    mr_engine_note_input(&impl(m)->eng, note, velocity);
}

void mr_held_clear(struct mr_instance *m) { mr_engine_held_clear(&impl(m)->eng); }
#endif

/* Empties the engine's queue without playing it. */
static void drop_queue(struct mr_impl *s) {
    (void)mr_engine_flush(&s->eng, s->last_ms, NULL, 0);
}

void mr_toggle(struct mr_instance *m) {
    struct mr_impl *s = impl(m);
    if (s->raining) {
        s->raining = 0;
        mr_voices_all_off(&s->voices, &s->host);
        drop_queue(s);
    } else {
        s->raining = 1;
        mr_grid_reset(&s->grid, s->last_ms);
    }
}

int mr_raining(const struct mr_instance *m) { return cimpl(m)->raining; }

void mr_forget(struct mr_instance *m) { mr_voices_reset(&impl(m)->voices); }

void mr_get_params(const struct mr_instance *m, struct mr_params *p) { *p = cimpl(m)->params; }

void mr_set_params(struct mr_instance *m, const struct mr_params *p) {
    struct mr_impl *s = impl(m);
    struct mr_params q = *p;
    unsigned tc = s->host.track_count ? s->host.track_count(s->host.ctx) : 0;

    mr_params_clamp(&q);
    if (tc > 0) { if (q.track >= tc) q.track = (uint8_t)(tc - 1u); }
    else q.track = 0;

    if (q.track != s->params.track || q.mode != s->params.mode)
        mr_voices_all_off(&s->voices, &s->host);

    if (q.sync == 0 && s->params.sync != 0 && mr_engine_queued(&s->eng) > 0) {
        struct mr_note notes[MR_VOICES];
        unsigned n = mr_engine_flush(&s->eng, s->last_ms, notes, MR_VOICES);
        play_notes(s, notes, n, s->last_ms);   /* queued notes play when switching to Free */
    }

    s->params = q;
    mr_engine_set(&s->eng, &q);
}

int mr_state_save(const struct mr_instance *m, uint8_t *out, size_t cap) {
    const struct mr_impl *s = cimpl(m);
    const struct mr_params *p = &s->params;
    uint16_t crc;
    if (!out || cap < MR_STATE_BYTES) return -1;
    memset(out, 0, MR_STATE_BYTES);
    out[0] = 'M'; out[1] = 'R'; out[2] = STATE_VERSION;
    out[3] = p->density; out[4] = p->fall; out[5] = (uint8_t)p->wind; out[6] = p->distance;
    out[7] = (uint8_t)(p->length_ms & 0xFFu); out[8] = (uint8_t)(p->length_ms >> 8);
    out[9] = p->mode; out[10] = p->tonic; out[11] = p->scale; out[12] = p->low;
    out[13] = p->high; out[14] = p->sync; out[15] = p->track;
    out[16] = s->raining ? 1 : 0;
    crc = crc16(out, STATE_CRC_AT);
    out[STATE_CRC_AT] = (uint8_t)(crc >> 8); out[STATE_CRC_AT + 1] = (uint8_t)(crc & 0xFFu);
    return MR_STATE_BYTES;
}

int mr_state_load(struct mr_instance *m, const uint8_t *in, size_t n) {
    struct mr_impl *s = impl(m);
    struct mr_params p;
    int ok = in && n >= MR_STATE_BYTES && in[0] == 'M' && in[1] == 'R' && in[2] == STATE_VERSION
             && crc16(in, STATE_CRC_AT) == (uint16_t)(((unsigned)in[STATE_CRC_AT] << 8) | in[STATE_CRC_AT + 1]);

    if (!ok) {
        mr_params_default(&p);
        drop_queue(s);                       /* rain ends below: queued notes must not play */
        mr_set_params(m, &p);
        if (s->raining) mr_toggle(m);
        return -1;
    }
    p.density = in[3]; p.fall = in[4]; p.wind = (int8_t)in[5]; p.distance = in[6];
    p.length_ms = (uint16_t)(in[7] | ((unsigned)in[8] << 8));
    p.mode = in[9]; p.tonic = in[10]; p.scale = in[11]; p.low = in[12];
    p.high = in[13]; p.sync = in[14]; p.track = in[15];
    if (in[16] == 0) drop_queue(s);          /* loading "rain off": queued notes must not play */
    mr_set_params(m, &p);
    if ((in[16] != 0) != (s->raining != 0)) mr_toggle(m);
    return 0;
}
