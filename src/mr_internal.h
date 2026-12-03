/* midirain-core: internal declarations (not part of the public API). */
#ifndef MR_INTERNAL_H
#define MR_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "midirain.h"

#define MR_NUM_SCALES 11
#define MR_NUM_SYNCS  9
#define MR_MAX_COLS   128

/* Defaults: 30, 40, 10, 50, 150 ms, mode Scale, tonic C (0), Minor, 48..72, Free, track 0. */
void mr_params_default(struct mr_params *p);
/* Clamps every field to its range; keeps low/high independent (the column builder orders them). track is left as is
 * (its upper bound depends on the host). */
void mr_params_clamp(struct mr_params *p);

/* Writes the MIDI notes in [low, high] belonging to the scale into out; returns the count. */
unsigned mr_scale_columns(unsigned tonic, unsigned scale, unsigned low, unsigned high,
                          uint8_t out[MR_MAX_COLS]);
const char *mr_scale_name(unsigned scale);
const char *mr_sync_label(unsigned sync);
/* Grid step length in quarter notes, Q16.16 (0 for Free). */
uint32_t mr_sync_beats_q16(unsigned sync);
/* Live convention, C3 = 60. note is clamped to 0..127 (so at most "C#-2" + NUL fits).
 * out needs 6 bytes; returns out. */
const char *mr_note_name(int note, char out[6]);
/* Moves the length (ms) by `steps` notches (negative = down), saturating at 10 and 2000. */
uint16_t mr_length_step(uint16_t length_ms, int steps);

/* ---- Engine (src/mr_engine.c): fixed-point port of the plugin's Engine ---- */

#define MR_MAX_DROPS        400
#define MR_MAX_SPLASHES     160
#define MR_SPLASH_LIFE_MS   450
#define MR_FLASH_LIFE_MS    400
#define MR_MAX_DT_MS        100
#define MR_ENGINE_MAX_BYTES 5120

/* Positions: x is a Q16 fraction of the width (wraps), y a Q24 fraction of the height
 * (y grows downwards, the floor is 1 << 24). A drop keeps no y: y = v * age, exact, so no
 * rounding builds up over the fall. Its age unit is 2^-m ms with m = mr_age_shift(v)
 * (finer for faster drops, so where it spawns above the top is kept to ~5e-5 of the
 * height while age still fits 16 bits). Its x is xb + the wind's push for that y
 * (the plugin's dx = 0.6 * windN * dy, summed); xb is rebased when the wind changes. */
struct mr_drop {
    uint16_t xb;    /* Q16 */
    int16_t  age;   /* 2^-m ms of fall; starts negative (spawned above the top) */
    uint16_t v;     /* speed, Q24 heights per ms (3146..56623) */
    uint8_t  s;     /* size 0..255 */
    uint8_t  r;     /* closeness 0..255 (velocity) */
};

struct mr_splash {
    uint16_t t;     /* low 16 bits of the impact time (ms); kept < MR_SPLASH_LIFE_MS old */
    uint8_t  x;     /* x / 256 */
    uint8_t  s;
    uint8_t  seed;  /* random()*1000 in the plugin; here the top 8 bits of that draw */
    uint8_t  pad_;
};

struct mr_queued { uint8_t pitch, velocity; };

struct mr_note { uint8_t pitch, velocity; uint32_t t; };

struct mr_engine {
    struct mr_params p;             /* clamped copy; length_ms and track unused here */
    uint32_t rng;                   /* LCG state */
    uint32_t spawn_acc;             /* 1e7 = one drop */
    uint32_t last_t;                /* t_ms of the last step */
    uint16_t n_drops;
    uint8_t  n_splashes, n_cols, n_queue, pad_;
    uint8_t  held[16];              /* bit per MIDI note held at the input */
    uint8_t  cols[MR_MAX_COLS];     /* column pitches, ascending */
    uint8_t  flash_v[128];          /* last velocity per pitch, 0 = no flash */
    uint16_t flash_t[128];          /* low 16 bits of its time (ms) */
    struct mr_queued queue[MR_MAX_COLS];
    struct mr_drop drops[MR_MAX_DROPS];
    struct mr_splash splashes[MR_MAX_SPLASHES];
};

_Static_assert(sizeof(struct mr_engine) <= MR_ENGINE_MAX_BYTES, "engine exceeds its RAM budget");

/* Defaults, columns built, no drops. Same LCG as the plugin: state*1664525 + 1013904223. */
void mr_engine_init(struct mr_engine *e, uint32_t seed);
/* Applies (a clamped copy of) p. Columns rebuilt if mode/tonic/scale/low/high changed;
 * switching to Free drops the queue (flush first to keep it). */
void mr_engine_set(struct mr_engine *e, const struct mr_params *p);
/* MR_NO_GLOW leaves out the glow of the floor under a column that just played (less Flash).
 * MR_NO_HELD builds midirain without Held mode, for firmwares short of Flash: mode is always
 * 0 (Scale), there is no note input and the Mode field is hidden. */
#ifdef MR_NO_HELD
#define MR_HELD(p) 0
#else
#define MR_HELD(p) ((p)->mode == 1)
/* A note at the input (Held mode); velocity 0 = note off. */
void mr_engine_note_input(struct mr_engine *e, unsigned pitch, unsigned velocity);
/* Forgets every held input note (columns rebuilt in Held mode). */
void mr_engine_held_clear(struct mr_engine *e);
#endif
/* Advances by dt_ms (capped at MR_MAX_DT_MS); t_ms is the clock at the end of the step.
 * Free: impacts are written to out, at most cap: the loudest cap of them (the others only
 * flash). Sync: queued. Returns the number of notes written. */
unsigned mr_engine_step(struct mr_engine *e, uint32_t dt_ms, uint32_t t_ms,
                        struct mr_note *out, unsigned cap);
/* Grid pulse: plays the queue (one note per pitch, the loudest), empties it. At most cap
 * notes are written, the loudest ones; every queued pitch flashes. cap 0 (out may be NULL)
 * just drops the queue. */
unsigned mr_engine_flush(struct mr_engine *e, uint32_t t_ms, struct mr_note *out, unsigned cap);
unsigned mr_engine_queued(const struct mr_engine *e);
/* Velocity for closeness r255/255 at the current Distance (window of 88 inside 1..127). */
unsigned mr_velocity_for(const struct mr_engine *e, unsigned r255);
/* Current drop position (for drawing): x Q16, y Q24 (negative above the top). */
uint16_t mr_drop_x(const struct mr_engine *e, const struct mr_drop *d);
int32_t  mr_drop_y(const struct mr_drop *d);

/* ---- Sync grid (src/mr_grid.c): says when a grid line passes ---- */

/* Time is uint32 ms and wraps; every comparison is wrap-safe. Free-running lines keep a
 * Q16 sub-millisecond phase (frac), so they do not drift. With the host playing and giving
 * a step position (a sixteenth note), lines are re-phased on each step change and finer or
 * triplet lines are interpolated in time. */
struct mr_grid {
    uint32_t last_line;     /* ms of the last line (free-running reference) */
    uint32_t last_step_ms;  /* ms of the last step change */
    uint32_t last_pulse;    /* ms of the last line, or of the last poll with nothing queued */
    uint32_t sub_due;       /* ms of the pending line inside the current step */
    uint16_t last_step;
    uint16_t frac;          /* Q16 ms phase added to last_line */
    uint16_t step_len;      /* measured ms between the last two consecutive steps, 0 = unknown */
    uint8_t  have_step, sub_on, last_sync, pad_;
};

void mr_grid_reset(struct mr_grid *g, uint32_t now);
/* Returns 1 if a grid line passed since the previous poll (several collapse into one), else 0.
 * sync 0 (Free) never fires. With `queued` > 0, a safety line fires after max(400 ms,
 * 1.5 x the grid interval) without any (also when there is no tempo). */
int mr_grid_poll(struct mr_grid *g, unsigned sync, const struct mr_host_time *t, uint32_t now,
                 unsigned queued);

/* ---- Voices (src/mr_voices.c): open notes and their scheduled note-offs ---- */

enum { MR_VOICES = 8 };

/* seq is the start order (wrap-safe), so a full table steals the oldest started voice. */
struct mr_voices {
    struct { uint8_t note, used; uint32_t off_at; uint32_t seq; } v[MR_VOICES];
    uint32_t next_seq;
};

_Static_assert(sizeof(struct mr_voices) <= 128, "voice table grew");

/* Forgets every voice without sending anything. */
void mr_voices_reset(struct mr_voices *v);
/* Note on now, off at now + len_ms (0 counts as 1). The same pitch still sounding gets its
 * note-off first; with all MR_VOICES busy the oldest is closed first. If send fails for the
 * note-on, nothing is recorded. */
void mr_voices_play(struct mr_voices *v, const struct mr_host *h, uint8_t note, uint8_t vel,
                    uint32_t now, uint32_t len_ms);
/* Sends the note-offs that are due (wrap-safe). A failed send still frees the voice. */
void mr_voices_poll(struct mr_voices *v, const struct mr_host *h, uint32_t now);
/* Note-off for every open voice. */
void mr_voices_all_off(struct mr_voices *v, const struct mr_host *h);

/* ---- Instance (src/mr_instance.c): the real layout behind struct mr_instance ---- */

struct mr_impl {
    struct mr_host   host;      /* copy of the host's callbacks */
    struct mr_params params;    /* clamped, as last set */
    struct mr_engine eng;
    struct mr_grid   grid;
    struct mr_voices voices;
    uint32_t last_ms;           /* clock of the previous mr_process (or init/reset) */
    uint8_t  have_last;         /* 0 until the first mr_process call */
    uint8_t  raining;
    uint8_t  page;              /* knob page, used by the UI */
    uint8_t  pad_;
    uint32_t ui[8];             /* dirty tracking (mr_draw.c): flags, three hashes, last frame */
};

/* ---- UI model (src/mr_ui.c): pages, knob fields and value text ---- */

#define MR_PAGES 3   /* 0 Rain, 1 Notes, 2 Play */

struct mr_field { const char *label; char value[12]; uint8_t dim; };

/* The four fields of `page` (clamped to 0..2). A hidden Track field has label "" and value "". */
void mr_ui_fields(const struct mr_instance *m, unsigned page, struct mr_field out[4]);
/* "C minor \xC2\xB7 1/16"; prefix "OFF \xC2\xB7 " when not raining. Never overflows 48 bytes: the
 * tail is cut (on a character boundary) if it would not fit. */
void mr_ui_status(const struct mr_instance *m, char out[48]);

/* ---- Drawing (src/mr_draw.c, font in src/mr_font.inc) ---- */

/* Jost bitmap faces (tools/jost_font.py generates them in this order). */
enum { MR_FONT_LIGHT_11, MR_FONT_REG_7_5, MR_FONT_REG_9, MR_FONT_REG_10_5, MR_FONT_MED_11, MR_FONT_FACES };

/* Width of UTF-8 text in Q4 px (1/16 px): advances plus `track_q4` between characters.
 * Only ASCII 32..126 and U+00B7 have glyphs; any other byte or sequence is skipped. */
int mr_text_width(unsigned face, const char *s, int track_q4);

_Static_assert(sizeof(struct mr_impl) <= MR_INSTANCE_BYTES, "instance exceeds MR_INSTANCE_BYTES");

#endif /* MR_INTERNAL_H */
