/* midirain-core: the midirain page (240 x 240) and its dirty tracking.
 *
 * Layout follows the approved mockup (pantalla-midirain-paginas.html, option A):
 * header 0..25 (wordmark, page dots, track name, line at 25), rain 26..floor (floor 192,
 * 186 on Notes with the note letters under it), status line at baseline 210 (not on Notes),
 * line at 214, footer 214..239 (four label/value pairs centred on 30/90/150/210).
 *
 * Colour: white over black only. Every element gives an alpha 0..255 (times its coverage);
 * a pixel keeps the largest one, packed to RGB565 grey. Taking the max in the packed form
 * (its 6-bit green) needs no line buffer and gives the same result for any band size,
 * because each pixel sees the same elements in the same order.
 * Geometry is in Q4 pixels (1/16 px). No floats, no 64-bit maths, no state changes. */
#include <string.h>

#include "mr_internal.h"

#ifndef MR_HOST_FONT
struct mr_glyph { uint16_t off; uint8_t adv; int8_t x0, y0; uint8_t w, h; };

#include "mr_font.inc"

_Static_assert(MR_FONT_INC_FACES == MR_FONT_FACES, "mr_font.inc faces differ from mr_internal.h");
_Static_assert(MR_FONT_INC_GLYPHS == 96, "mr_font.inc: ASCII 32..126 plus U+00B7");
#endif

enum {
    SW = MR_SCREEN_W, SH = MR_SCREEN_H,
    RAIN_TOP = 26, FLOOR = 192, FLOOR_NOTES = 186,
    RAIN_ROWS_END = 201,        /* rows 26..200 change while it rains */
    STATUS_END = 214,           /* status line rows end before the footer line */
    A_LINE = 31, A_MID = 140, A_DIM = 71, A_DIM_LABEL = 46,
    FRAME_MS = 33,
    NAME_LEFT = 160,            /* the track name never reaches the page dots (134..156) */
    MAX_LETTERED = 30
};

static const struct mr_impl *cimpl(const struct mr_instance *m) { return (const struct mr_impl *)m; }
static struct mr_impl *impl(struct mr_instance *m) { return (struct mr_impl *)m; }

/* ---------------------------------------------------------------- pixels */

struct band { uint16_t *buf; unsigned stride; int y0, y1; };   /* rows [y0, y1) */

static uint16_t pack(unsigned a) {
    return (uint16_t)(((a >> 3) << 11) | ((a >> 2) << 5) | (a >> 3));
}

static void plot(const struct band *b, int x, int y, unsigned a) {
    uint16_t *p;
    if (a == 0 || x < 0 || x >= SW || y < b->y0 || y >= b->y1) return;
    if (a > 255u) a = 255u;
    p = &b->buf[(unsigned)(y - b->y0) * b->stride + (unsigned)x];
    if ((a >> 2) > ((*p >> 5) & 63u)) *p = pack(a);
}

/* Row y from x0 to x1 (Q4), alpha a times vertical coverage vcov (0..16). */
static void hspan(const struct band *b, int y, int x0, int x1, unsigned a, unsigned vcov) {
    int px;
    if (y < b->y0 || y >= b->y1) return;
    if (x0 < 0) x0 = 0;
    if (x1 > SW * 16) x1 = SW * 16;
    for (px = x0 / 16; px * 16 < x1; ++px) {
        int l = px * 16 > x0 ? px * 16 : x0;
        int r = px * 16 + 16 < x1 ? px * 16 + 16 : x1;
        if (r > l) plot(b, px, y, a * (unsigned)(r - l) * vcov / 256u);
    }
}

static int rows_hit(const struct band *b, int y0, int y1) { return y1 > b->y0 && y0 < b->y1; }

/* ---------------------------------------------------------------- text */

/* Next glyph index from UTF-8 text: 0..95, -1 to skip a byte, -2 at the end. */
static int next_glyph(const unsigned char **ps) {
    const unsigned char *s = *ps;
    unsigned c = *s;
    if (!c) return -2;
    if (c == 0xC2u && s[1] == 0xB7u) { *ps = s + 2; return 95; }
    *ps = s + 1;
    return (c >= 32u && c <= 126u) ? (int)(c - 32u) : -1;
}

#ifdef MR_HOST_FONT
/* The host's 5 x 7 font (see midirain.h): every face uses it, 6 px per character, sitting on
 * the baseline. The middle dot is ours, as the small fonts of devices rarely have it. */
enum { HOST_ADV_Q4 = 6 * 16 };
static const uint8_t kMiddleDot[5] = {0, 0, 0x08, 0, 0};

int mr_text_width(unsigned face, const char *s, int track_q4) {
    const unsigned char *p = (const unsigned char *)s;
    int w = 0, n = 0, g;
    if (face >= MR_FONT_FACES || !s) return 0;
    while ((g = next_glyph(&p)) != -2) {
        if (g < 0) continue;
        w += HOST_ADV_Q4 + (n ? track_q4 : 0);
        ++n;
    }
    return w;
}
#else
int mr_text_width(unsigned face, const char *s, int track_q4) {
    const unsigned char *p = (const unsigned char *)s;
    int w = 0, n = 0, g;
    if (face >= MR_FONT_FACES || !s) return 0;
    while ((g = next_glyph(&p)) != -2) {
        if (g < 0) continue;
        w += kFont[face][g].adv + (n ? track_q4 : 0);
        ++n;
    }
    return w;
}
#endif

enum { LEFT, CENTER, RIGHT };

#ifdef MR_HOST_FONT
static void text(const struct band *b, unsigned face, const char *s, int x, int baseline,
                 unsigned a, int track_q4, int align) {
    const unsigned char *p = (const unsigned char *)s;
    int pen = x * 16, g, n = 0, row, col;
    if (!rows_hit(b, baseline - 7, baseline)) return;
    if (align == CENTER) pen -= mr_text_width(face, s, track_q4) / 2;
    else if (align == RIGHT) pen -= mr_text_width(face, s, track_q4);
    while ((g = next_glyph(&p)) != -2) {
        const uint8_t *shape;
        int gx;
        if (g < 0) continue;
        if (n++) pen += track_q4;
        shape = g == 95 ? kMiddleDot : mr_host_glyph((unsigned char)(g + 32));
        gx = (pen + 8) / 16;
        if (shape)
            for (col = 0; col < 5; ++col)
                for (row = 0; row < 7; ++row)
                    if (shape[col] & (1u << row)) plot(b, gx + col, baseline - 7 + row, a);
        pen += HOST_ADV_Q4;
    }
}
#else
static void text(const struct band *b, unsigned face, const char *s, int x, int baseline,
                 unsigned a, int track_q4, int align) {
    const unsigned char *p = (const unsigned char *)s;
    int pen = x * 16, g, n = 0;
    if (!rows_hit(b, baseline - 16, baseline + 8)) return;
    if (align == CENTER) pen -= mr_text_width(face, s, track_q4) / 2;
    else if (align == RIGHT) pen -= mr_text_width(face, s, track_q4);
    while ((g = next_glyph(&p)) != -2) {
        const struct mr_glyph *gl;
        int gx, gy, yy, xx;
        if (g < 0) continue;
        gl = &kFont[face][g];
        if (n++) pen += track_q4;
        gx = (pen + 8) / 16 + gl->x0;
        gy = baseline + gl->y0;
        for (yy = 0; yy < gl->h; ++yy) {
            if (gy + yy < b->y0 || gy + yy >= b->y1) continue;
            for (xx = 0; xx < gl->w; ++xx) {
                unsigned i = (unsigned)(yy * gl->w + xx);
                unsigned v = kFontBits[gl->off + i / 2u];
                v = (i & 1u) ? (v & 15u) : (v >> 4);
                if (v) plot(b, gx + xx, gy + yy, a * v / 15u);
            }
        }
        pen += gl->adv;
    }
}
#endif

/* ---------------------------------------------------------------- shapes */

static unsigned isqrt(uint32_t v) {
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return (unsigned)r;
}

/* Filled disc, centre (cx, cy) and radius r in Q4, 4 x 4 samples per pixel. */
static void disc(const struct band *b, int cx, int cy, int r, unsigned a) {
    int px, py;
    for (py = (cy - r) / 16; py <= (cy + r) / 16; ++py) {
        if (py < b->y0 || py >= b->y1) continue;
        for (px = (cx - r) / 16; px <= (cx + r) / 16; ++px) {
            unsigned hits = 0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j) {
                    int dx = px * 16 + 2 + 4 * j - cx, dy = py * 16 + 2 + 4 * i - cy;
                    if (dx * dx + dy * dy <= r * r) ++hits;
                }
            plot(b, px, py, a * hits / 16u);
        }
    }
}

/* A drop: a 1 or 1.5 px stroke from its foot (xs, ys) up `len`, leaning `lean` at the top. */
static void drop(const struct band *b, int xs, int ys, int len, int lean, int wid, unsigned a,
                 int clip_top, int clip_bottom) {
    int ytop = ys - len, y;
    int r0 = ytop / 16 - 1, r1 = ys / 16 + 1;
    if (r0 < clip_top) r0 = clip_top;
    if (r1 > clip_bottom - 1) r1 = clip_bottom - 1;
    if (!rows_hit(b, r0, r1 + 1)) return;
    for (y = r0; y <= r1; ++y) {
        int lo = y * 16 > ytop ? y * 16 : ytop;
        int hi = y * 16 + 16 < ys ? y * 16 + 16 : ys;
        int xc;
        if (hi <= lo) continue;
        xc = xs + lean * (ys - (lo + hi) / 2) / len;
        hspan(b, y, xc - wid / 2, xc + wid / 2, a, (unsigned)(hi - lo));
    }
}

/* Upper arc of radius r (Q4) around (cx, cy), from 1.1 pi to 1.9 pi, 1 px stroke. */
static void arc(const struct band *b, int cx, int cy, int r, unsigned a, int clip_top) {
    int px, py, ext = r + 16;
    int y0 = (cy - ext) / 16, y1 = (cy - 1) / 16;
    if (y0 < clip_top) y0 = clip_top;
    if (!rows_hit(b, y0, y1 + 1)) return;
    for (py = y0; py <= y1; ++py) {
        if (py < b->y0 || py >= b->y1) continue;
        for (px = (cx - ext) / 16; px <= (cx + ext) / 16; ++px) {
            int dx = px * 16 + 8 - cx, dy = py * 16 + 8 - cy, d, e;
            if (dy >= 0) continue;
            d = (int)isqrt((uint32_t)(dx * dx + dy * dy));
            if (-dy * 1000 < 309 * d) continue;           /* sin(0.1 pi) = 0.309 */
            e = d > r ? d - r : r - d;
            if (e < 16) plot(b, px, py, a * (unsigned)(16 - e) / 16u);
        }
    }
}

/* ---------------------------------------------------------------- page */

/* Elapsed ms since a stored time. A draw clock slightly behind the engine clock gives a
 * "negative" age: it counts as 0, so splashes and flashes do not vanish. */
static uint32_t elapsed32(uint32_t now, uint32_t then) {
    uint32_t d = now - then;
    return d > 0x80000000u ? 0u : d;
}
static unsigned elapsed16(uint16_t now16, uint16_t then) {
    unsigned d = (uint16_t)(now16 - then);
    return d > 0x8000u ? 0u : d;
}

static unsigned floor_y(unsigned page) { return page == 1u ? FLOOR_NOTES : FLOOR; }

/* Note name without its octave: "C#3" -> "C#", "C-1" -> "C". */
static void note_letters(unsigned pitch, char out[6]) {
    char *p;
    (void)mr_note_name((int)pitch, out);
    for (p = out; *p && *p != '-' && (*p < '0' || *p > '9'); ++p) {}
    *p = '\0';
}

/* Cuts UTF-8 text from the end (whole characters) until it is at most max_q4 wide. */
static void fit(char *s, unsigned face, int max_q4) {
    size_t n = 0;
    while (s[n]) ++n;
    while (n > 0 && mr_text_width(face, s, 0) > max_q4) {
        --n;
        if (n > 0 && (unsigned char)s[n] == 0xB7u && (unsigned char)s[n - 1] == 0xC2u) --n;
        s[n] = '\0';
    }
}

static void draw_header(const struct band *b, const struct mr_impl *s) {
    char nm[16];
    unsigned k;
    if (!rows_hit(b, 0, RAIN_TOP)) return;
    text(b, MR_FONT_LIGHT_11, "midirain", 10, 17, 255u, 72, LEFT);       /* tracking 4.5 px */
    for (k = 0; k < MR_PAGES; ++k)
        disc(b, (138 + 7 * (int)k) * 16, 13 * 16, 29, k == s->page ? 255u : A_DIM);
    if (s->host.track_name) {
        memset(nm, 0, sizeof nm);
        s->host.track_name(s->host.ctx, s->params.track, nm);
        nm[15] = '\0';
        fit(nm, MR_FONT_REG_10_5, (230 - NAME_LEFT) * 16);
        text(b, MR_FONT_REG_10_5, nm, 230, 17, A_MID, 0, RIGHT);
    }
    hspan(b, 25, 0, SW * 16, A_LINE, 16u);
}

static void draw_rain(const struct band *b, const struct mr_impl *s, uint32_t now) {
    const struct mr_engine *e = &s->eng;
    int fy = (int)floor_y(s->page), h = fy - RAIN_TOP;
    unsigned i, n = e->n_cols;
    uint16_t now16 = (uint16_t)now;
    uint32_t since = elapsed32(now, e->last_t);   /* stored 16-bit times are valid only this close */

    if (!rows_hit(b, RAIN_TOP, fy + 15)) return;

    if (s->raining) {
        for (i = 0; i < e->n_drops; ++i) {
            const struct mr_drop *d = &e->drops[i];
            int32_t yq = mr_drop_y(d);
            int xs = (int)(((uint32_t)mr_drop_x(e, d) * (uint32_t)SW) >> 12);
            int ys = RAIN_TOP * 16 + (int)((yq / 256) * (h * 16) / 65536);
            int len = 80 + 176 * d->s / 255;                 /* 5 + 11 s px */
            int lean = -(int)e->p.wind * len * 6 / 1000;     /* the mockup's .06 at wind 10 */
            drop(b, xs, ys, len, lean, d->s > 153 ? 24 : 16, 64u + 153u * d->s / 255u, RAIN_TOP, fy);
        }
    }

    if (since < MR_SPLASH_LIFE_MS) {
        for (i = 0; i < e->n_splashes; ++i) {
            const struct mr_splash *sp = &e->splashes[i];
            unsigned age = elapsed16(now16, sp->t);
            int r;
            if (age >= MR_SPLASH_LIFE_MS) continue;
            r = 32 + (int)age * (64 + 96 * sp->s / 255) / MR_SPLASH_LIFE_MS;
            arc(b, sp->x * 15, fy * 16, r, 153u * (MR_SPLASH_LIFE_MS - age) / MR_SPLASH_LIFE_MS, RAIN_TOP);
        }
    }

    hspan(b, fy, 0, SW * 16, A_LINE, 16u);

    if (n && since < MR_FLASH_LIFE_MS && n <= 120u) {   /* columns under 2 px leave no room */
        for (i = 0; i < n; ++i) {
            unsigned p = e->cols[i], age = elapsed16(now16, e->flash_t[p]), a;
            int x0, x1;
            if (!e->flash_v[p] || age >= MR_FLASH_LIFE_MS) continue;
            a = 38u + 217u * (MR_FLASH_LIFE_MS - age) / MR_FLASH_LIFE_MS;
            x0 = (int)(i * SW * 16u / n) + 16;
            x1 = (int)((i + 1u) * SW * 16u / n) - 16;
            hspan(b, fy - 1, x0, x1, a, 16u);
            hspan(b, fy, x0, x1, a, 16u);
        }
    }

    if (s->page == 1u && n && rows_hit(b, fy + 1, fy + 14)) {
        char nm[6];
        for (i = 0; i < n; ++i) {
            unsigned pitch = e->cols[i];
            int cx = (int)((2u * i + 1u) * SW * 8u / n);
            /* past 30 columns the letters would touch: only the roots keep theirs */
            if (n > MAX_LETTERED && pitch % 12u != s->params.tonic) continue;
            note_letters(pitch, nm);
            /* text() takes whole px; centre from the Q4 column centre */
            text(b, MR_FONT_REG_7_5, nm, (cx + 8) / 16, fy + 10,
                 pitch % 12u == s->params.tonic ? 255u : A_MID, 0, CENTER);
        }
    }
}

static void draw_bottom(const struct band *b, const struct mr_instance *m, const struct mr_impl *s) {
    struct mr_field f[4];
    char st[48];
    unsigned k;
    if (s->page != 1u && rows_hit(b, 200, STATUS_END)) {
        mr_ui_status(m, st);
        text(b, MR_FONT_REG_9, st, 10, 210, A_DIM, 16, LEFT);
    }
    if (!rows_hit(b, STATUS_END, SH)) return;
    hspan(b, STATUS_END, 0, SW * 16, A_LINE, 16u);
    mr_ui_fields(m, s->page, f);
    for (k = 0; k < 4; ++k) {
        int x = 30 + 60 * (int)k;
        text(b, MR_FONT_REG_9, f[k].label, x, 226, f[k].dim ? A_DIM_LABEL : A_MID, 0, CENTER);
        fit(f[k].value, MR_FONT_REG_10_5, 58 * 16);
        text(b, MR_FONT_REG_10_5, f[k].value, x, 237, f[k].dim ? A_DIM : 255u, 0, CENTER);
    }
}

void mr_draw_rows(const struct mr_instance *m, unsigned y0, unsigned rows,
                  uint16_t *rgb565, unsigned stride_px, uint32_t now_ms) {
    const struct mr_impl *s = cimpl(m);
    struct band b;
    unsigned y;
    if (!m || !rgb565 || y0 >= SH || rows == 0 || stride_px < SW) return;
    if (rows > SH - y0) rows = SH - y0;
    for (y = 0; y < rows; ++y) memset(rgb565 + y * stride_px, 0, SW * sizeof *rgb565);
    b.buf = rgb565;
    b.stride = stride_px;
    b.y0 = (int)y0;
    b.y1 = (int)(y0 + rows);
    draw_header(&b, s);
    draw_rain(&b, s, now_ms);
    draw_bottom(&b, m, s);
}

/* ---------------------------------------------------------------- dirty tracking */

/* ui[] use: flags, header hash, middle hash (rain area + status), footer hash, last frame ms. */
enum { UI_FLAGS, UI_HEAD, UI_MID, UI_FOOT, UI_FRAME };
enum { F_VALID = 1u, F_ALIVE = 2u };

static uint32_t fnv(uint32_t h, const void *p, size_t n) {
    const unsigned char *c = (const unsigned char *)p;
    while (n--) { h ^= *c++; h *= 16777619u; }
    return h;
}

static uint32_t fnv_str(uint32_t h, const char *s) {   /* includes the NUL */
    do { h ^= (unsigned char)*s; h *= 16777619u; } while (*s++);
    return h;
}

/* Anything still moving or fading in the rain area at `now`. */
static int alive(const struct mr_impl *s, uint32_t now) {
    const struct mr_engine *e = &s->eng;
    uint32_t since = elapsed32(now, e->last_t);
    uint16_t now16 = (uint16_t)now;
    unsigned i;
    if (s->raining) return 1;
    if (since < MR_SPLASH_LIFE_MS)
        for (i = 0; i < e->n_splashes; ++i)
            if (elapsed16(now16, e->splashes[i].t) < MR_SPLASH_LIFE_MS) return 1;
    if (since < MR_FLASH_LIFE_MS)
        for (i = 0; i < e->n_cols; ++i)
            if (e->flash_v[e->cols[i]] && elapsed16(now16, e->flash_t[e->cols[i]]) < MR_FLASH_LIFE_MS) return 1;
    return 0;
}

int mr_dirty(struct mr_instance *m, unsigned *y0, unsigned *y1, uint32_t now_ms) {
    struct mr_impl *s;
    const uint32_t seed = 2166136261u;
    uint32_t hh, hm, hf;
    unsigned lo = SH, hi = 0, k;
    struct mr_field f[4];
    char buf[48];
    int live;

    if (!m) return 0;
    s = impl(m);
    /* header: page dots and the track name */
    hh = fnv(seed, &s->page, 1);
    if (s->host.track_name) {
        memset(buf, 0, 16);
        s->host.track_name(s->host.ctx, s->params.track, buf);
        buf[15] = '\0';
        hh = fnv_str(hh ^ 1u, buf);
    }
    /* middle: floor height, drops shown or not, columns and their letters, status line */
    hm = fnv(seed, &s->page, 1);
    hm = fnv(hm, &s->raining, 1);
    hm = fnv(hm, &s->params.tonic, 1);
    hm = fnv(hm, &s->eng.n_cols, 1);
    hm = fnv(hm, s->eng.cols, s->eng.n_cols);
    mr_ui_status(m, buf);
    hm = fnv_str(hm, buf);
    /* footer: the four fields */
    mr_ui_fields(m, s->page, f);
    hf = seed;
    for (k = 0; k < 4; ++k) {
        hf = fnv_str(hf, f[k].label);
        hf = fnv_str(hf, f[k].value);
        hf = fnv(hf, &f[k].dim, 1);
    }

    if (!(s->ui[UI_FLAGS] & F_VALID)) { lo = 0; hi = SH; s->ui[UI_FRAME] = now_ms; }
    if (hh != s->ui[UI_HEAD]) { lo = 0; if (hi < RAIN_TOP) hi = RAIN_TOP; }
    if (hm != s->ui[UI_MID]) { if (lo > RAIN_TOP) lo = RAIN_TOP; if (hi < STATUS_END) hi = STATUS_END; }
    if (hf != s->ui[UI_FOOT]) { if (lo > STATUS_END) lo = STATUS_END; hi = SH; }
    s->ui[UI_FLAGS] |= F_VALID;
    s->ui[UI_HEAD] = hh;
    s->ui[UI_MID] = hm;
    s->ui[UI_FOOT] = hf;

    /* rain frames every 33 ms while something moves, plus one to clear the last of it */
    live = alive(s, now_ms);
    if ((live || (s->ui[UI_FLAGS] & F_ALIVE)) && now_ms - s->ui[UI_FRAME] >= FRAME_MS) {
        if (lo > RAIN_TOP) lo = RAIN_TOP;
        if (hi < RAIN_ROWS_END) hi = RAIN_ROWS_END;
        s->ui[UI_FRAME] = now_ms;
        if (live) s->ui[UI_FLAGS] |= F_ALIVE;
        else s->ui[UI_FLAGS] &= ~(uint32_t)F_ALIVE;
    } else if (live) {
        s->ui[UI_FLAGS] |= F_ALIVE;
    }

    if (hi <= lo) return 0;
    if (y0) *y0 = lo;
    if (y1) *y1 = hi;
    return 1;
}

void mr_invalidate(struct mr_instance *m) {
    if (m) impl(m)->ui[UI_FLAGS] &= ~(uint32_t)F_VALID;
}
