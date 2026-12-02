/* Open notes and their scheduled note-offs (fixed table, no heap). */
#include <string.h>

#include "mr_internal.h"

static void send_off(struct mr_voices *v, const struct mr_host *h, unsigned i) {
    v->v[i].used = 0;   /* freed even if the host refuses: no retry */
    if (h->send) (void)h->send(h->ctx, 0x80, v->v[i].note, 0);
}

void mr_voices_reset(struct mr_voices *v) {
    memset(v, 0, sizeof *v);
}

void mr_voices_play(struct mr_voices *v, const struct mr_host *h, uint8_t note, uint8_t vel,
                    uint32_t now, uint32_t len_ms) {
    unsigned slot = MR_VOICES, oldest = 0;
    if (len_ms == 0) len_ms = 1;

    for (unsigned i = 0; i < MR_VOICES; ++i) {
        if (v->v[i].used && v->v[i].note == note) {
            send_off(v, h, i);
            slot = i;
            break;
        }
    }
    if (slot == MR_VOICES) {
        for (unsigned i = 0; i < MR_VOICES; ++i) {
            if (!v->v[i].used) { slot = i; break; }
        }
    }
    if (slot == MR_VOICES) {
        for (unsigned i = 1; i < MR_VOICES; ++i) {
            if ((int32_t)(v->v[i].seq - v->v[oldest].seq) < 0) oldest = i;
        }
        send_off(v, h, oldest);
        slot = oldest;
    }

    if (!h->send || h->send(h->ctx, 0x90, note, vel) != 0) return;
    v->v[slot].note = note;
    v->v[slot].used = 1;
    v->v[slot].off_at = now + len_ms;
    v->v[slot].seq = v->next_seq++;
}

void mr_voices_poll(struct mr_voices *v, const struct mr_host *h, uint32_t now) {
    for (unsigned i = 0; i < MR_VOICES; ++i) {
        if (v->v[i].used && (int32_t)(now - v->v[i].off_at) >= 0) send_off(v, h, i);
    }
}

void mr_voices_all_off(struct mr_voices *v, const struct mr_host *h) {
    for (unsigned i = 0; i < MR_VOICES; ++i) {
        if (v->v[i].used) send_off(v, h, i);
    }
}
