/* midirain-core: public API. C11, no heap, no floating point. */
#ifndef MIDIRAIN_H
#define MIDIRAIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MR_SCREEN_W 240
#define MR_SCREEN_H 240

/* Fixed size of an instance so hosts can allocate it statically.
 * The real layout is struct mr_impl (src/mr_internal.h), which must fit. */
#define MR_INSTANCE_BYTES 6144

struct mr_params {
    uint8_t  density, fall;
    int8_t   wind;
    uint8_t  distance;
    uint16_t length_ms;
    uint8_t  mode, tonic, scale, low, high, sync, track; /* mode 0 Scale, 1 Held; track is 0-based */
};

struct mr_host_time {
    uint16_t bpm;
    uint8_t  playing, mute_new_notes;
    uint16_t play_step;
    uint8_t  has_step;
};

struct mr_host {
    void *ctx;
    int  (*send)(void *ctx, uint8_t status, uint8_t note, uint8_t velocity); /* status 0x90/0x80, channel bits 0; 0 = ok */
    void (*track_name)(void *ctx, unsigned track, char out[16]);            /* optional, e.g. "T1 · DX7" */
    unsigned (*track_count)(void *ctx);                                     /* optional; 0 hides Track */
};

struct mr_instance {
    _Alignas(8) uint8_t opaque[MR_INSTANCE_BYTES];
};

void mr_init(struct mr_instance *m, const struct mr_host *host, uint32_t seed);
void mr_process(struct mr_instance *m, uint32_t now_ms, const struct mr_host_time *t);
#ifndef MR_NO_HELD   /* built with MR_NO_HELD: no Held mode, mode is always 0 (Scale) */
void mr_note_in(struct mr_instance *m, unsigned note, unsigned velocity);   /* Held input */
void mr_held_clear(struct mr_instance *m);                                  /* forget all Held input (panic, All Notes Off) */
#endif
void mr_knob(struct mr_instance *m, unsigned k, int delta);                 /* k 0..3, current page */
void mr_next_page(struct mr_instance *m);
void mr_toggle(struct mr_instance *m);                                      /* rain on/off; off -> all notes off */
int  mr_raining(const struct mr_instance *m);
void mr_forget(struct mr_instance *m);                                      /* drop voice table without sending */
void mr_get_params(const struct mr_instance *m, struct mr_params *p);
void mr_set_params(struct mr_instance *m, const struct mr_params *p);       /* clamps; track change -> all off first */
enum { MR_STATE_BYTES = 32 };
int  mr_state_save(const struct mr_instance *m, uint8_t *out, size_t cap);  /* returns bytes or -1 */
int  mr_state_load(struct mr_instance *m, const uint8_t *in, size_t n);     /* 0 ok, -1 -> defaults, rain off */
/* Current knob page (0 Rain, 1 Notes, 2 Play); NULL gives 0. */
unsigned mr_page(const struct mr_instance *m);
/* Knob k (0..3) of the current page as text: its label and value (UTF-8, NUL-terminated, at
 * most 15 bytes). Returns 1 if the field is dimmed, 0 if not, -1 for a bad k or NULL
 * (outputs untouched). A hidden Track field gives empty strings. */
int mr_field(const struct mr_instance *m, unsigned k, char label[16], char value[16]);
/* Screen: call mr_dirty, and if it returns 1 paint rows [*y0, *y1) (y1 exclusive) with
 * mr_draw_rows in bands of any height. The first call reports the whole screen; then header
 * or footer changes, and the rain rows every 33 ms while it rains or splashes/flashes fade. */
int  mr_dirty(struct mr_instance *m, unsigned *y0, unsigned *y1, uint32_t now_ms); /* 1 if rows need painting */
/* Hosts call this when they show the page after drawing something else: the next mr_dirty
 * reports the whole screen (0..240). */
void mr_invalidate(struct mr_instance *m);
/* Paints rows y0..y0+rows-1 (clipped to the screen), all 240 columns, into rgb565 (row r of
 * the band at rgb565 + r * stride_px; stride_px >= 240). Pure: depends only on the state and
 * now_ms, and calls the host's track_name. */
void mr_draw_rows(const struct mr_instance *m, unsigned y0, unsigned rows,
                  uint16_t *rgb565, unsigned stride_px, uint32_t now_ms);

/* Letters. By default the core carries Jost (about 12 KB). Built with MR_HOST_FONT defined,
 * it leaves Jost out and the host supplies a 5 x 7 font, the usual small font of devices:
 * the five columns of character c (bit 0 is the top row), or NULL for a blank. c is printable
 * ASCII; lowercase comes as is, so a font without it maps it to uppercase. */
#ifdef MR_HOST_FONT
const uint8_t *mr_host_glyph(unsigned char c);
#endif

#ifdef __cplusplus
}
#endif

#endif /* MIDIRAIN_H */
