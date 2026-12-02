/* midirain-core: constant tables and small pure helpers. Port of Engine.cpp tables. */
#include "mr_internal.h"

#define LEN_MIN 10
#define LEN_MAX 2000

/* Scale steps as 12-bit pitch-class masks (bit n = n semitones above the tonic). */
static const uint16_t kScaleMask[MR_NUM_SCALES] = {
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 11),  /* Major */
    (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10),  /* Minor */
    (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 10),  /* Dorian */
    (1u << 0) | (1u << 1) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10),  /* Phrygian */
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 6) | (1u << 7) | (1u << 9) | (1u << 11),  /* Lydian */
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 10),  /* Mixolydian */
    (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 11),  /* Harmonic minor */
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 7) | (1u << 9),                           /* Major pentatonic */
    (1u << 0) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 10),                          /* Minor pentatonic */
    (1u << 0) | (1u << 3) | (1u << 5) | (1u << 6) | (1u << 7) | (1u << 10),              /* Blues */
    0xFFFu,                                                                              /* Chromatic */
};

static const char *const kScaleNames[MR_NUM_SCALES] = {
    "Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Harmonic minor",
    "Major pentatonic", "Minor pentatonic", "Blues", "Chromatic",
};

static const char *const kSyncLabels[MR_NUM_SYNCS] = {
    "Free", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4T", "1/4", "1/2",
};

/* beats * 65536, rounded: 0, 1/8, 1/6, 1/4, 1/3, 1/2, 2/3, 1, 2 */
static const uint32_t kSyncBeatsQ16[MR_NUM_SYNCS] = {
    0, 8192, 10923, 16384, 21845, 32768, 43691, 65536, 131072,
};

static const char *const kNoteNames[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B",
};

static unsigned clampu(unsigned v, unsigned hi) { return v > hi ? hi : v; }

void mr_params_default(struct mr_params *p) {
    p->density = 30;
    p->fall = 40;
    p->wind = 10;
    p->distance = 50;
    p->length_ms = 150;
    p->mode = 0;
    p->tonic = 0;
    p->scale = 1; /* Minor */
    p->low = 48;
    p->high = 72;
    p->sync = 0;
    p->track = 0;
}

void mr_params_clamp(struct mr_params *p) {
    uint8_t t;
    p->density = (uint8_t)clampu(p->density, 100);
    p->fall = (uint8_t)clampu(p->fall, 100);
    p->wind = p->wind < -100 ? (int8_t)-100 : (p->wind > 100 ? (int8_t)100 : p->wind);
    p->distance = (uint8_t)clampu(p->distance, 100);
    p->length_ms = p->length_ms < LEN_MIN ? (uint16_t)LEN_MIN
                 : (p->length_ms > LEN_MAX ? (uint16_t)LEN_MAX : p->length_ms);
    p->mode = p->mode ? 1 : 0;
    p->tonic = (uint8_t)clampu(p->tonic, 11);
    p->scale = (uint8_t)clampu(p->scale, MR_NUM_SCALES - 1);
    p->low = (uint8_t)clampu(p->low, 127);
    p->high = (uint8_t)clampu(p->high, 127);
    if (p->low > p->high) {
        t = p->low;
        p->low = p->high;
        p->high = t;
    }
    p->sync = (uint8_t)clampu(p->sync, MR_NUM_SYNCS - 1);
}

unsigned mr_scale_columns(unsigned tonic, unsigned scale, unsigned low, unsigned high,
                          uint8_t out[MR_MAX_COLS]) {
    unsigned n, count = 0, t, hi_, lo_;
    uint16_t mask = kScaleMask[clampu(scale, MR_NUM_SCALES - 1)];
    t = clampu(tonic, 11);
    lo_ = clampu(low, 127);
    hi_ = clampu(high, 127);
    if (lo_ > hi_) {
        n = lo_;
        lo_ = hi_;
        hi_ = n;
    }
    for (n = lo_; n <= hi_; ++n) {
        unsigned pc = (n + 12 - t) % 12;
        if ((mask >> pc) & 1u) out[count++] = (uint8_t)n;
    }
    return count;
}

const char *mr_scale_name(unsigned scale) { return kScaleNames[clampu(scale, MR_NUM_SCALES - 1)]; }
const char *mr_sync_label(unsigned sync) { return kSyncLabels[clampu(sync, MR_NUM_SYNCS - 1)]; }
uint32_t mr_sync_beats_q16(unsigned sync) { return kSyncBeatsQ16[clampu(sync, MR_NUM_SYNCS - 1)]; }

const char *mr_note_name(int note, char out[6]) {
    int pc = ((note % 12) + 12) % 12;
    int oct = (note - pc) / 12 - 2; /* floor(note / 12) - 2 */
    const char *s = kNoteNames[pc];
    unsigned i = 0;
    while (*s) out[i++] = *s++;
    if (oct < 0) {
        out[i++] = '-';
        oct = -oct;
    }
    if (oct >= 10) out[i++] = (char)('0' + oct / 10);
    out[i++] = (char)('0' + oct % 10);
    out[i] = '\0';
    return out;
}

/* Length knob: exponential steps. One notch multiplies (or divides) by 143/128 = 1.1172,
 * so 10 -> 2000 ms takes ~48 notches (200^(1/48) = 1.1166). Integer maths only, rounded to
 * nearest; where rounding would leave the value unchanged (small values) it moves by 1 ms.
 * Saturates at 10 and 2000. */
uint16_t mr_length_step(uint16_t length_ms, int steps) {
    uint32_t v = length_ms;
    if (v < LEN_MIN) v = LEN_MIN;
    if (v > LEN_MAX) v = LEN_MAX;
    while (steps > 0 && v < LEN_MAX) {
        uint32_t n = (v * 143u + 64u) / 128u;
        if (n == v) n = v + 1;
        v = n > LEN_MAX ? LEN_MAX : n;
        --steps;
    }
    while (steps < 0 && v > LEN_MIN) {
        uint32_t n = (v * 128u + 71u) / 143u;
        if (n == v) n = v - 1;
        v = n < LEN_MIN ? LEN_MIN : n;
        ++steps;
    }
    return (uint16_t)v;
}
