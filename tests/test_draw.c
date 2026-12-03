#include "check.h"
#include "mr_internal.h"

enum { W = MR_SCREEN_W, H = MR_SCREEN_H };

static uint16_t g_img[H * W], g_img2[H * W];
static const char *g_name = "T1 \xC2\xB7 DX7";

static int send_cb(void *ctx, uint8_t s, uint8_t n, uint8_t v) { (void)ctx; (void)s; (void)n; (void)v; return 0; }
static unsigned tracks_cb(void *ctx) { (void)ctx; return 4; }
static void name_cb(void *ctx, unsigned track, char out[16]) {
    (void)ctx; (void)track;
    strncpy(out, g_name, 15); out[15] = '\0';
}

static void setup(struct mr_instance *m, int with_name) {
    struct mr_host h = {0};
    h.send = send_cb;
    h.track_count = tracks_cb;
    if (with_name) h.track_name = name_cb;
    mr_init(m, &h, 7);
}

/* Rain on for `ms` of simulated time in 10 ms steps, starting at t0; returns the end time. */
static uint32_t rain_for(struct mr_instance *m, uint32_t t0, uint32_t ms) {
    uint32_t t;
    if (!mr_raining(m)) mr_toggle(m);
    for (t = t0; t - t0 < ms; t += 10) mr_process(m, t, 0);
    mr_process(m, t, 0);
    return t;
}

static void render(const struct mr_instance *m, uint16_t *img, unsigned band, uint32_t now) {
    unsigned y;
    for (y = 0; y < H; y += band) {
        unsigned rows = H - y < band ? H - y : band;
        mr_draw_rows(m, y, rows, img + y * W, W, now);
    }
}

static unsigned grey(uint16_t p) { return (p >> 5) & 63u; }  /* green, 6 bits */

static int any_lit(const uint16_t *img, unsigned x0, unsigned x1, unsigned y0, unsigned y1) {
    for (unsigned y = y0; y < y1; ++y)
        for (unsigned x = x0; x < x1; ++x)
            if (img[y * W + x]) return 1;
    return 0;
}

/* Clusters of lit columns in rows [y0, y1); gaps under `gap` px join. Returns the count,
 * centres in c[]. */
static unsigned clusters(const uint16_t *img, unsigned y0, unsigned y1, unsigned gap, unsigned c[8]) {
    unsigned n = 0, x, start = 0, last = 0;
    int open = 0;
    for (x = 0; x < W; ++x) {
        if (!any_lit(img, x, x + 1, y0, y1)) continue;
        if (open && x - last <= gap) { last = x; continue; }
        if (open && n < 8) c[n++] = (start + last) / 2;
        open = 1; start = last = x;
    }
    if (open && n < 8) c[n++] = (start + last) / 2;
    return n;
}

static void t_layout(void) {
    static struct mr_instance m;
    unsigned c[8], n, p, x, y;
    setup(&m, 0);
    render(&m, g_img, 16, 0);

    /* background: black corners, and the whole rain area while it is dry */
    CHECK_EQ(g_img[0], 0);
    CHECK_EQ(g_img[239 * W + 239], 0);
    CHECK(!any_lit(g_img, 0, W, 26, 192));

    /* wordmark: only in x 10..100 (left of the dots), and present */
    CHECK(any_lit(g_img, 10, 101, 0, 25));
    CHECK(!any_lit(g_img, 0, 10, 0, 25));
    CHECK(!any_lit(g_img, 101, 134, 0, 25));
    CHECK(!any_lit(g_img, 157, W, 0, 25));   /* no track name without the callback */

    /* lines at y 25 and 214 */
    for (x = 0; x < W; x += 37) { CHECK(g_img[25 * W + x] != 0); CHECK(g_img[214 * W + x] != 0); }
    CHECK(grey(g_img[25 * W + 5]) < 16);    /* faint: alpha 31 */

    /* footer: four clusters centred near 30/90/150/210 */
    n = clusters(g_img, 215, H, 8, c);
    CHECK_EQ(n, 4);
    for (unsigned i = 0; i < 4 && i < n; ++i) CHECK(c[i] + 8 >= 30u + 60u * i && c[i] <= 30u + 60u * i + 8);

    /* status line on page 0 */
    CHECK(any_lit(g_img, 0, W, 201, 213));

    /* page dots */
    for (p = 0; p < 3; ++p) {
        unsigned a = grey(g_img[13 * W + 138 + 7 * p]);
        for (unsigned q = 0; q < 3; ++q)
            if (q != p) CHECK(a > grey(g_img[13 * W + 138 + 7 * q]));
        CHECK(grey(g_img[13 * W + 138 + 7 * ((p + 1) % 3)]) > 0);
        mr_next_page(&m);
        render(&m, g_img, 16, 0);
    }

    /* every lit pixel is a grey (r == b, g consistent) */
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x) {
            uint16_t v = g_img[y * W + x];
            if ((v >> 11) != (v & 31u)) { CHECK(0); y = H; break; }
        }
}

static void t_track_name(void) {
    static struct mr_instance m;
    setup(&m, 1);
    render(&m, g_img, 16, 0);
    CHECK(any_lit(g_img, 180, 231, 0, 25));
    CHECK(!any_lit(g_img, 231, W, 0, 25));
    CHECK(!any_lit(g_img, 101, 134, 0, 25));

    /* a long name is cut before it reaches the dots */
    g_name = "Track 12 \xC2\xB7 Electric Piano";
    render(&m, g_img, 16, 0);
    CHECK(any_lit(g_img, 180, 231, 0, 25));
    CHECK(!any_lit(g_img, 101, 134, 0, 25));   /* dots sit in 136..153 */
    CHECK(!any_lit(g_img, 155, 160, 0, 25));
    g_name = "T1 \xC2\xB7 DX7";

    /* the middle dot is decoded (C2 B7) and has a glyph; stray high bytes draw nothing */
    CHECK(mr_text_width(MR_FONT_REG_10_5, "\xC2\xB7", 0) > 0);
    CHECK_EQ(mr_text_width(MR_FONT_REG_10_5, "\xC2", 0), 0);
    CHECK_EQ(mr_text_width(MR_FONT_REG_10_5, "\xC3\xA9", 0), 0);
    CHECK_EQ(mr_text_width(MR_FONT_REG_10_5, "T1 \xC2\xB7 DX7", 0),
             mr_text_width(MR_FONT_REG_10_5, "T1 ", 0) + mr_text_width(MR_FONT_REG_10_5, "\xC2\xB7", 0)
             + mr_text_width(MR_FONT_REG_10_5, " DX7", 0));
    /* tabular digits */
    CHECK_EQ(mr_text_width(MR_FONT_REG_10_5, "11", 0), mr_text_width(MR_FONT_REG_10_5, "80", 0));
    /* tracking adds between characters */
    CHECK_EQ(mr_text_width(MR_FONT_LIGHT_11, "ab", 16), mr_text_width(MR_FONT_LIGHT_11, "ab", 0) + 16);
}

static void t_rain_and_bands(void) {
    static struct mr_instance m, copy;
    uint32_t now;
    unsigned p;
    setup(&m, 1);
    now = rain_for(&m, 1000, 3000);
    for (p = 0; p < 3; ++p) {
        render(&m, g_img, 16, now);
        CHECK(any_lit(g_img, 0, W, 26, 186));     /* drops */
        memcpy(&copy, &m, sizeof m);
        render(&m, g_img2, 7, now);
        CHECK(memcmp(g_img, g_img2, sizeof g_img) == 0);
        render(&m, g_img2, 240, now);
        CHECK(memcmp(g_img, g_img2, sizeof g_img) == 0);
        render(&m, g_img2, 1, now);
        CHECK(memcmp(g_img, g_img2, sizeof g_img) == 0);
        CHECK(memcmp(&copy, &m, sizeof m) == 0);  /* drawing never mutates */
        if (p == 1) {
            CHECK(any_lit(g_img, 0, W, 188, 200));  /* note letters under the floor */
            CHECK(!any_lit(g_img, 0, W, 201, 213)); /* no status line on Notes */
        }
        mr_next_page(&m);
    }

    /* a stride wider than the screen leaves the extra pixels alone */
    {
        static uint16_t wide[16 * 256];
        for (unsigned i = 0; i < 16 * 256; ++i) wide[i] = 0xBEEF;
        mr_draw_rows(&m, 200, 16, wide, 256, now);
        CHECK_EQ(wide[240], 0xBEEF);
        CHECK_EQ(wide[15 * 256 + 255], 0xBEEF);
        CHECK(wide[14 * 256 + 0] != 0xBEEF);   /* row 214: the line */
    }
}

static void t_dirty(void) {
    static struct mr_instance m;
    unsigned y0 = 99, y1 = 99;
    uint32_t now;
    setup(&m, 1);

    CHECK_EQ(mr_dirty(&m, &y0, &y1, 0), 1);         /* first call: everything */
    CHECK_EQ(y0, 0); CHECK_EQ(y1, 240);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 10), 0);        /* nothing changed, rain off */
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 500), 0);

    mr_knob(&m, 0, 1);                              /* Density: footer only */
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 510), 1);
    CHECK(y0 <= 214 && y1 >= 240);
    CHECK(y0 >= 201);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 520), 0);

    mr_next_page(&m);                               /* page change: dots and the rest */
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 530), 1);
    CHECK(y0 <= 13 && y1 >= 240);

    now = rain_for(&m, 600, 500);                   /* toggling on changes the status line */
    CHECK_EQ(mr_dirty(&m, &y0, &y1, now), 1);
    now += 10; mr_process(&m, now, 0);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, now), 0);       /* < 33 ms since the last frame */
    now += 30; mr_process(&m, now, 0);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, now), 1);       /* rain frame */
    CHECK(y0 <= 26 && y1 >= 201);
    CHECK(y0 >= 26 && y1 <= 214);

    /* rain off: status changes now; frames continue until splashes and flashes die, then stop */
    mr_toggle(&m);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, now), 1);
    CHECK(y0 <= 26 && y1 >= 213);
    {
        uint32_t t;
        int frames = 0, last = 0;
        for (t = now + 33; t < now + 2000; t += 33) {
            last = mr_dirty(&m, &y0, &y1, t);
            frames += last;
        }
        CHECK(frames <= 16);   /* at most ~450 ms of frames plus a final clear */
        CHECK_EQ(last, 0);
    }

    /* clock wrap: frames keep coming while raining across 0xFFFFFFFF */
    setup(&m, 1);
    (void)mr_dirty(&m, &y0, &y1, 0xFFFFFF00u);
    now = rain_for(&m, 0xFFFFFF00u, 200);
    (void)mr_dirty(&m, &y0, &y1, now);
    mr_process(&m, now + 40, 0);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, now + 40), 1);
}

static void t_many_columns(void) {
    static struct mr_instance m;
    struct mr_params p;
    unsigned c[8];
    setup(&m, 1);
    mr_get_params(&m, &p);
    p.scale = 10; p.low = 0; p.high = 127;          /* Chromatic, 128 columns */
    mr_set_params(&m, &p);
    mr_next_page(&m);
    render(&m, g_img, 16, 0);
    /* only the eleven C columns are lettered: separate clusters under the floor */
    CHECK_EQ(clusters(g_img, 188, 200, 4, c), 8);   /* clusters() stops counting at 8 */
    CHECK_EQ(clusters(g_img, 215, H, 8, c), 4);
}

static void t_empty_columns(void) {
    static struct mr_instance m;
    struct mr_params p;
    unsigned c[8];
    uint32_t now;
    setup(&m, 1);
    mr_get_params(&m, &p);
    p.low = 61; p.high = 61;                        /* C# is not in C minor: no columns */
    mr_set_params(&m, &p);
    mr_next_page(&m);                               /* Notes page */
    now = rain_for(&m, 0, 3000);
    render(&m, g_img, 16, now);
    CHECK(any_lit(g_img, 10, 101, 0, 25));
    CHECK_EQ(clusters(g_img, 215, H, 8, c), 4);

    /* Held with nothing held */
    p.mode = 1; p.low = 48; p.high = 72;
    mr_set_params(&m, &p);
    now = rain_for(&m, now, 1000);
    render(&m, g_img, 16, now);
    CHECK(any_lit(g_img, 10, 101, 0, 25));
    CHECK_EQ(clusters(g_img, 215, H, 8, c), 4);
}

#ifndef MR_NO_HELD
static unsigned max_grey(const uint16_t *img, unsigned y0, unsigned y1) {
    unsigned mx = 0;
    for (unsigned y = y0; y < y1; ++y)
        for (unsigned x = 0; x < W; ++x)
            if (grey(img[y * W + x]) > mx) mx = grey(img[y * W + x]);
    return mx;
}
#endif

static void t_invalidate_and_clock(void) {
    static struct mr_instance m;
    unsigned y0 = 99, y1 = 99;
    uint32_t now;
    struct mr_params p;

    /* mr_invalidate: the next mr_dirty reports the whole screen, once */
    setup(&m, 1);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 0), 1);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 5), 0);
    mr_invalidate(&m);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 10), 1);
    CHECK_EQ(y0, 0); CHECK_EQ(y1, 240);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, 15), 0);
    mr_invalidate(0);                               /* NULL is ignored */
    CHECK_EQ(mr_dirty(0, &y0, &y1, 0), 0);          /* and so is mr_dirty(NULL) */

    /* a draw clock a little behind the engine clock keeps the splashes */
    setup(&m, 1);
    now = rain_for(&m, 1000, 3000);
    mr_toggle(&m);                                  /* drops hidden, splashes stay */
    /* splashes reach row 190, above the flashes (191, 192) */
    render(&m, g_img, 16, now);
    CHECK(any_lit(g_img, 0, W, 170, 191));
    render(&m, g_img2, 16, now - 20);
    CHECK(any_lit(g_img2, 0, W, 170, 191));
    render(&m, g_img2, 16, now + 600);              /* long after: all gone */
    CHECK(!any_lit(g_img2, 0, W, 170, 191));
    /* and a frame is still due when asked slightly behind */
    (void)mr_dirty(&m, &y0, &y1, now);
    CHECK_EQ(mr_dirty(&m, &y0, &y1, now - 20 + 60), 1);

#ifndef MR_NO_HELD
    /* dim labels use alpha 46 (at most green 11 of 63) */
    mr_get_params(&m, &p);
    p.mode = 1;
    mr_set_params(&m, &p);
    mr_next_page(&m);                               /* Notes page, dimmed in Held */
    render(&m, g_img, 16, now + 600);
    CHECK(max_grey(g_img, 215, 227) >= 9 && max_grey(g_img, 215, 227) <= 11);   /* alpha 39 peaked at 8 */
#else
    (void)p;
#endif
}

#ifdef MR_HOST_FONT
extern unsigned host_font_calls;

/* Host font: 6 px per character, the host draws every letter, text sits on its baseline and
 * a footer value never spills into the next column. */
static void t_host_font(void) {
    struct mr_instance m;
    unsigned k, x;
    CHECK_EQ(mr_text_width(MR_FONT_REG_9, "Density", 0), 7 * 6 * 16);
    CHECK_EQ(mr_text_width(MR_FONT_LIGHT_11, "ab", 16), 2 * 6 * 16 + 16);
    CHECK_EQ(mr_text_width(MR_FONT_REG_10_5, "T1 \xC2\xB7 DX7", 0), 8 * 6 * 16);
    setup(&m, 1);
    host_font_calls = 0;
    render(&m, g_img, 240, 0);
    CHECK(host_font_calls > 0);
    /* wordmark "midirain": 8 glyphs from x 10, rows 10..16 (baseline 17), nothing on row 17 */
    CHECK(any_lit(g_img, 10, 15, 10, 17));
    CHECK(!any_lit(g_img, 0, 110, 17, 18));
    /* footer values on rows 230..236 stay inside their 60 px columns */
    for (k = 0; k < 3; ++k) {
        mr_next_page(&m);
        render(&m, g_img, 240, 0);
        for (x = 0; x < 4; ++x) {
            unsigned edge = 60 * x;
            if (x) CHECK(!any_lit(g_img, edge, edge + 1, 230, 237));
        }
    }
}
#endif

void test_draw(void) {
    t_layout();
    t_track_name();
    t_rain_and_bands();
    t_dirty();
    t_many_columns();
    t_empty_columns();
    t_invalidate_and_clock();
#ifdef MR_HOST_FONT
    t_host_font();
#endif
}
