/* midirain-core: internal declarations (not part of the public API). */
#ifndef MR_INTERNAL_H
#define MR_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "midirain.h"

#define MR_NUM_SCALES 11
#define MR_NUM_SYNCS  9
#define MR_MAX_COLS   128

/* struct mr_impl (the real instance layout, cast from struct mr_instance *)
 * is added by later tasks. It must fit in MR_INSTANCE_BYTES. */

/* Defaults: 30, 40, 10, 50, 150 ms, mode Scale, tonic C (0), Minor, 48..72, Free, track 0. */
void mr_params_default(struct mr_params *p);
/* Clamps every field to its range; swaps low/high if reversed. track is left as is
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

#endif /* MR_INTERNAL_H */
