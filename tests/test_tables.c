#include <string.h>

#include "check.h"
#include "mr_internal.h"

void test_tables(void) {
    struct mr_params p;
    uint8_t c[MR_MAX_COLS];
    char buf[6];
    unsigned n, i;
    uint16_t v;

    mr_params_default(&p);
    CHECK_EQ(p.density, 30);
    CHECK_EQ(p.fall, 40);
    CHECK_EQ(p.wind, 10);
    CHECK_EQ(p.distance, 50);
    CHECK_EQ(p.length_ms, 150);
    CHECK_EQ(p.mode, 0);
    CHECK_EQ(p.tonic, 0);
    CHECK_EQ(p.scale, 1);
    CHECK_EQ(p.low, 48);
    CHECK_EQ(p.high, 72);
    CHECK_EQ(p.sync, 0);
    CHECK_EQ(p.track, 0);

    n = mr_scale_columns(0, 1, 48, 72, c);
    CHECK_EQ(n, 15);
    CHECK_EQ(c[0], 48);
    CHECK_EQ(c[2], 51);
    CHECK_EQ(c[14], 72);
    CHECK_EQ(mr_scale_columns(0, 1, 72, 48, c), 15);
    CHECK_EQ(mr_scale_columns(0, 7, 61, 61, c), 0); /* Low = High = 61, C major pentatonic */
    CHECK_EQ(mr_scale_columns(0, 10, 24, 108, c), 85);
    CHECK_EQ(mr_scale_columns(0, 10, 0, 127, c), 128);

    CHECK_STR(mr_note_name(60, buf), "C3");
    CHECK_STR(mr_note_name(61, buf), "C#3");
    CHECK_STR(mr_note_name(0, buf), "C-2");
    CHECK_STR(mr_note_name(127, buf), "G8");
    CHECK_STR(mr_note_name(11, buf), "B-2");
    CHECK_STR(mr_note_name(12, buf), "C-1");
    CHECK_STR(mr_note_name(-1, buf), "C-2");   /* clamped to 0..127 */
    CHECK_STR(mr_note_name(200, buf), "G8");

    CHECK_STR(mr_scale_name(1), "Minor");
    CHECK_STR(mr_scale_name(10), "Chromatic");
    CHECK_STR(mr_scale_name(99), "Chromatic");
    CHECK_STR(mr_sync_label(0), "Free");
    CHECK_STR(mr_sync_label(2), "1/16T");
    CHECK_STR(mr_sync_label(8), "1/2");
    CHECK_EQ(mr_sync_beats_q16(0), 0);
    CHECK_EQ(mr_sync_beats_q16(3), 16384);
    CHECK_EQ(mr_sync_beats_q16(7), 65536);
    CHECK_EQ(mr_sync_beats_q16(8), 131072);

    mr_params_default(&p);
    p.density = 200;
    p.wind = -120;
    p.length_ms = 5;
    p.low = 90;
    p.high = 30;
    p.scale = 50;
    p.tonic = 20;
    p.sync = 30;
    p.mode = 7;
    mr_params_clamp(&p);
    CHECK_EQ(p.density, 100);
    CHECK_EQ(p.wind, -100);
    CHECK_EQ(p.length_ms, 10);
    CHECK_EQ(p.low, 90);   /* reversed range is kept as is */
    CHECK_EQ(p.high, 30);
    CHECK_EQ(p.scale, 10);
    CHECK_EQ(p.tonic, 11);
    CHECK_EQ(p.sync, 8);
#ifdef MR_NO_HELD
    CHECK_EQ(p.mode, 0);    /* without Held, mode is always Scale */
#else
    CHECK_EQ(p.mode, 1);
#endif
    p.wind = 127;
    p.length_ms = 60000;
    p.low = 255;
    mr_params_clamp(&p);
    CHECK_EQ(p.wind, 100);
    CHECK_EQ(p.length_ms, 2000);
    CHECK_EQ(p.low, 127); /* no swap: low and high are independent */
    CHECK_EQ(p.high, 30);

    CHECK_EQ(mr_length_step(10, -1), 10);
    CHECK_EQ(mr_length_step(2000, 1), 2000);
    CHECK_EQ(mr_length_step(150, 1000), 2000);
    CHECK_EQ(mr_length_step(150, -1000), 10);
    CHECK(mr_length_step(150, 1) > 150);
    CHECK(mr_length_step(150, -1) < 150);
    v = 10;
    for (i = 0; i < 100 && v < 2000; ++i) {
        uint16_t nv = mr_length_step(v, 1);
        CHECK(nv > v);
        v = nv;
    }
    CHECK(i >= 44 && i <= 52); /* ~48 notches over the range */
    CHECK_EQ(v, 2000);
}
