#include "check.h"
#include "mr_internal.h"

static unsigned g_tracks = 4;
static unsigned tracks_cb(void *ctx) { (void)ctx; return g_tracks; }
static int send_cb(void *ctx, uint8_t s, uint8_t n, uint8_t v) { (void)ctx; (void)s; (void)n; (void)v; return 0; }

static void setup(struct mr_instance *m, int with_tracks) {
    struct mr_host h = {0};
    h.send = send_cb;
    if (with_tracks) h.track_count = tracks_cb;
    g_tracks = 4;
    mr_init(m, &h, 1);
}

static struct mr_params P(const struct mr_instance *m) { struct mr_params p; mr_get_params(m, &p); return p; }

static void t_pages(void) {
    struct mr_instance m; setup(&m, 1);
    struct mr_impl *s = (struct mr_impl *)&m;
    CHECK_EQ(s->page, 0);
    mr_next_page(&m); CHECK_EQ(s->page, 1);
    mr_next_page(&m); CHECK_EQ(s->page, 2);
    mr_next_page(&m); CHECK_EQ(s->page, 0);
}

static void t_rain_page(void) {
    struct mr_instance m; setup(&m, 1);
    struct mr_field f[4];
    mr_ui_fields(&m, 0, f);
    CHECK_STR(f[0].label, "Density"); CHECK_STR(f[0].value, "30 %");
    CHECK_STR(f[1].label, "Fall");    CHECK_STR(f[1].value, "40 %");
    CHECK_STR(f[2].label, "Wind");    CHECK_STR(f[2].value, "10");
    CHECK_STR(f[3].label, "Distance"); CHECK_STR(f[3].value, "50 %");
    for (int i = 0; i < 4; ++i) CHECK_EQ(f[i].dim, 0);

    mr_knob(&m, 0, 5);  CHECK_EQ(P(&m).density, 35);
    mr_knob(&m, 0, -40); CHECK_EQ(P(&m).density, 0);
    mr_knob(&m, 0, 1000); CHECK_EQ(P(&m).density, 100);
    mr_knob(&m, 1, -1); CHECK_EQ(P(&m).fall, 39);
    mr_knob(&m, 1, 100); CHECK_EQ(P(&m).fall, 100);
    mr_knob(&m, 2, -45); CHECK_EQ(P(&m).wind, -35);
    mr_ui_fields(&m, 0, f); CHECK_STR(f[2].value, "-35");
    mr_knob(&m, 2, -500); CHECK_EQ(P(&m).wind, -100);
    mr_knob(&m, 2, 500); CHECK_EQ(P(&m).wind, 100);
    mr_knob(&m, 3, -1); CHECK_EQ(P(&m).distance, 49);
    mr_knob(&m, 3, -100); CHECK_EQ(P(&m).distance, 0);
    mr_ui_fields(&m, 0, f); CHECK_STR(f[3].value, "0 %");
    mr_knob(&m, 0, -100); mr_ui_fields(&m, 0, f); CHECK_STR(f[0].value, "0 %");
    mr_knob(&m, 0, 100); mr_ui_fields(&m, 0, f); CHECK_STR(f[0].value, "100 %");
    mr_knob(&m, 2, -300); mr_ui_fields(&m, 0, f); CHECK_STR(f[2].value, "-100");
    mr_knob(&m, 4, 1);   /* out of range knob: ignored */
}

static void t_notes_page(void) {
    struct mr_instance m; setup(&m, 1);
    struct mr_field f[4];
    mr_next_page(&m);
    mr_ui_fields(&m, 1, f);
    CHECK_STR(f[0].label, "Root");  CHECK_STR(f[0].value, "C");
    CHECK_STR(f[1].label, "Scale"); CHECK_STR(f[1].value, "Minor");
    CHECK_STR(f[2].label, "Low");   CHECK_STR(f[2].value, "C2");
    CHECK_STR(f[3].label, "High");  CHECK_STR(f[3].value, "C4");
    for (int i = 0; i < 4; ++i) CHECK_EQ(f[i].dim, 0);

    mr_knob(&m, 0, 1);  mr_ui_fields(&m, 1, f); CHECK_STR(f[0].value, "C#");
    mr_knob(&m, 0, 10); CHECK_EQ(P(&m).tonic, 11);
    mr_knob(&m, 0, 1);  CHECK_EQ(P(&m).tonic, 0);        /* wraps up */
    mr_knob(&m, 0, -1); CHECK_EQ(P(&m).tonic, 11);       /* wraps down */
    mr_knob(&m, 1, -5); CHECK_EQ(P(&m).scale, 0);
    mr_knob(&m, 1, 50); CHECK_EQ(P(&m).scale, 10);
    mr_ui_fields(&m, 1, f); CHECK_STR(f[1].value, "Chromatic");
    mr_knob(&m, 2, 1);  CHECK_EQ(P(&m).low, 49);
    mr_knob(&m, 2, -100); CHECK_EQ(P(&m).low, 0);
    mr_knob(&m, 3, 100); CHECK_EQ(P(&m).high, 127);
    mr_knob(&m, 2, 127); mr_knob(&m, 3, -127);
    CHECK_EQ(P(&m).low, 127); CHECK_EQ(P(&m).high, 0);   /* independent, no swap */
}

static void t_play_page(void) {
    struct mr_instance m; setup(&m, 1);
    struct mr_field f[4];
    mr_ui_fields(&m, 2, f);
#ifdef MR_NO_HELD
    CHECK_STR(f[0].label, "");       CHECK_STR(f[0].value, "");   /* no Mode */
#else
    CHECK_STR(f[0].label, "Mode");   CHECK_STR(f[0].value, "Scale");
#endif
    CHECK_STR(f[1].label, "Length"); CHECK_STR(f[1].value, "150 ms");
    CHECK_STR(f[2].label, "Sync");   CHECK_STR(f[2].value, "Free");
    CHECK_STR(f[3].label, "Track");  CHECK_STR(f[3].value, "T1");
    mr_next_page(&m); mr_next_page(&m);

#ifdef MR_NO_HELD
    mr_knob(&m, 0, 1);  CHECK_EQ(P(&m).mode, 0);      /* K1 does nothing */
    mr_knob(&m, 0, -1); CHECK_EQ(P(&m).mode, 0);
#else
    mr_knob(&m, 0, 1);  CHECK_EQ(P(&m).mode, 1);
    mr_knob(&m, 0, 7);  CHECK_EQ(P(&m).mode, 1);
    mr_ui_fields(&m, 2, f); CHECK_STR(f[0].value, "Held");
    mr_knob(&m, 0, 0);  CHECK_EQ(P(&m).mode, 1);
    mr_knob(&m, 0, -1); CHECK_EQ(P(&m).mode, 0);
#endif

    {
        uint16_t l = P(&m).length_ms;
        mr_knob(&m, 1, 1); CHECK_EQ(P(&m).length_ms, mr_length_step(l, 1));
        CHECK(P(&m).length_ms > l);
        mr_knob(&m, 1, -3); CHECK_EQ(P(&m).length_ms, mr_length_step(mr_length_step(l, 1), -3));
        mr_knob(&m, 1, -1000); CHECK_EQ(P(&m).length_ms, 10);
        mr_ui_fields(&m, 2, f); CHECK_STR(f[1].value, "10 ms");
        mr_knob(&m, 1, 1000); CHECK_EQ(P(&m).length_ms, 2000);
    }

    mr_knob(&m, 2, 3);  CHECK_EQ(P(&m).sync, 3);
    mr_ui_fields(&m, 2, f); CHECK_STR(f[2].value, "1/16");
    mr_knob(&m, 2, 100); CHECK_EQ(P(&m).sync, 8);
    mr_knob(&m, 2, -100); CHECK_EQ(P(&m).sync, 0);

    mr_knob(&m, 3, 1);  CHECK_EQ(P(&m).track, 1);
    mr_ui_fields(&m, 2, f); CHECK_STR(f[3].value, "T2");
    mr_knob(&m, 3, 100); CHECK_EQ(P(&m).track, 3);
    mr_ui_fields(&m, 2, f); CHECK_STR(f[3].value, "T4");
    mr_knob(&m, 3, -100); CHECK_EQ(P(&m).track, 0);
}

static void t_track_hidden(void) {
    struct mr_instance m; struct mr_field f[4];
    setup(&m, 0);
    mr_next_page(&m); mr_next_page(&m);
    mr_ui_fields(&m, 2, f);
    CHECK_STR(f[3].label, ""); CHECK_STR(f[3].value, "");
    mr_knob(&m, 3, 1); CHECK_EQ(P(&m).track, 0);
    setup(&m, 1); g_tracks = 0;
    mr_next_page(&m); mr_next_page(&m);
    mr_ui_fields(&m, 2, f);
    CHECK_STR(f[3].label, ""); CHECK_STR(f[3].value, "");
    mr_knob(&m, 3, 1); CHECK_EQ(P(&m).track, 0);
    mr_ui_fields(&m, 2, f); CHECK_STR(f[3].value, "");
}

static void t_dim(void) {
    struct mr_instance m; struct mr_field f[4];
    setup(&m, 1);
    mr_next_page(&m); mr_next_page(&m);
    mr_knob(&m, 0, 1);            /* Held */
    mr_ui_fields(&m, 1, f);
#ifdef MR_NO_HELD
    for (int i = 0; i < 4; ++i) CHECK_EQ(f[i].dim, 0);   /* nothing to dim without Held */
#else
    for (int i = 0; i < 4; ++i) CHECK_EQ(f[i].dim, 1);
#endif
    mr_ui_fields(&m, 0, f);
    for (int i = 0; i < 4; ++i) CHECK_EQ(f[i].dim, 0);
    mr_ui_fields(&m, 2, f);
    for (int i = 0; i < 4; ++i) CHECK_EQ(f[i].dim, 0);
    mr_knob(&m, 0, -1);           /* Scale again */
    mr_ui_fields(&m, 1, f);
    for (int i = 0; i < 4; ++i) CHECK_EQ(f[i].dim, 0);
}

/* The status line lowercases the scale name, except with the host font (no lowercase). */
#ifdef MR_HOST_FONT
#define SC_MINOR "Minor"
#define SC_MAJOR "Major"
#else
#define SC_MINOR "minor"
#define SC_MAJOR "major"
#endif

static void t_status(void) {
    struct mr_instance m; char s[32];
    struct mr_params p;
    setup(&m, 1);
    mr_get_params(&m, &p); p.sync = 3; mr_set_params(&m, &p);
    mr_ui_status(&m, s); CHECK_STR(s, "OFF \xC2\xB7 C " SC_MINOR " \xC2\xB7 1/16");
    mr_toggle(&m);
    mr_ui_status(&m, s); CHECK_STR(s, "C " SC_MINOR " \xC2\xB7 1/16");
    mr_get_params(&m, &p); p.tonic = 1; p.scale = 0; p.sync = 0; mr_set_params(&m, &p);
    mr_ui_status(&m, s); CHECK_STR(s, "C# " SC_MAJOR " \xC2\xB7 Free");

    /* every root x scale x sync, raining or not: fits in 48 bytes without truncation */
    for (int rain = 0; rain < 2; ++rain) {
        if (mr_raining(&m) != rain) mr_toggle(&m);
        for (unsigned t = 0; t < 12; ++t)
            for (unsigned sc = 0; sc < MR_NUM_SCALES; ++sc)
                for (unsigned sy = 0; sy < MR_NUM_SYNCS; ++sy) {
                    char buf[56]; size_t n, ln;
                    const char *lab = mr_sync_label(sy);
                    memset(buf, 'Z', sizeof buf);
                    mr_get_params(&m, &p); p.tonic = (uint8_t)t; p.scale = (uint8_t)sc; p.sync = (uint8_t)sy;
                    mr_set_params(&m, &p);
                    mr_ui_status(&m, buf);
                    n = strlen(buf); ln = strlen(lab);
                    CHECK(n < 48);
                    CHECK(buf[48] == 'Z');           /* nothing written past 48 bytes */
                    CHECK(n >= ln && strcmp(buf + n - ln, lab) == 0);
                    CHECK((rain == 0) == (strncmp(buf, "OFF \xC2\xB7 ", 7) == 0));
                }
    }
}

static void t_low_high_independent(void) {
    struct mr_instance m; struct mr_params p; uint8_t cols[MR_MAX_COLS];
    setup(&m, 1);
    mr_get_params(&m, &p); p.low = 72; p.high = 72; mr_set_params(&m, &p);
    mr_next_page(&m);
    mr_knob(&m, 2, 5);
    CHECK_EQ(P(&m).low, 77); CHECK_EQ(P(&m).high, 72);
    CHECK(mr_scale_columns(P(&m).tonic, P(&m).scale, P(&m).low, P(&m).high, cols) > 0);
    {   /* the engine builds columns from the swapped range */
        struct mr_engine *e = &((struct mr_impl *)&m)->eng;
        CHECK(e->n_cols > 0);
        CHECK(e->cols[0] >= 72 && e->cols[e->n_cols - 1] <= 77);
    }
}

static void t_public_page_field(void) {
    struct mr_instance m; setup(&m, 1);
    char l[16], v[16];
    struct mr_params p;
    CHECK_EQ(mr_page(0), 0);
    CHECK_EQ(mr_field(0, 0, l, v), -1);
    CHECK_EQ(mr_field(&m, 4, l, v), -1);
    CHECK_EQ(mr_page(&m), 0);
    CHECK_EQ(mr_field(&m, 0, l, v), 0); CHECK_STR(l, "Density"); CHECK_STR(v, "30 %");
    CHECK_EQ(mr_field(&m, 3, l, v), 0); CHECK_STR(l, "Distance");
    mr_next_page(&m);
    CHECK_EQ(mr_page(&m), 1);
    CHECK_EQ(mr_field(&m, 0, l, v), 0); CHECK_STR(l, "Root"); CHECK_STR(v, "C");
    mr_next_page(&m);
    CHECK_EQ(mr_page(&m), 2);
    CHECK_EQ(mr_field(&m, 3, l, v), 0); CHECK_STR(l, "Track"); CHECK_STR(v, "T1");
#ifndef MR_NO_HELD
    mr_get_params(&m, &p); p.mode = 1; mr_set_params(&m, &p);
    CHECK_EQ(mr_field(&m, 0, l, v), 0); CHECK_STR(v, "Held");
    mr_next_page(&m); mr_next_page(&m);             /* Notes, dimmed in Held */
    CHECK_EQ(mr_field(&m, 2, l, v), 1); CHECK_STR(l, "Low");
#else
    (void)p;
#endif
    /* no tracks: hidden Track field */
    setup(&m, 0);
    mr_next_page(&m); mr_next_page(&m);
    CHECK_EQ(mr_field(&m, 3, l, v), 0); CHECK_STR(l, ""); CHECK_STR(v, "");
}

void test_ui(void) {
    t_public_page_field();
    t_pages();
    t_rain_page();
    t_notes_page();
    t_play_page();
    t_track_hidden();
    t_dim();
    t_status();
    t_low_high_independent();
}
