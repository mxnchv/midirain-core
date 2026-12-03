/* UI model: three knob pages, value text and the status line. No drawing here. */
#include <string.h>

#include "mr_internal.h"

enum { MR_STATUS_CAP = 48 };

static struct mr_impl *impl(struct mr_instance *m) { return (struct mr_impl *)m; }
static const struct mr_impl *cimpl(const struct mr_instance *m) { return (const struct mr_impl *)m; }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Writes a non-negative number at out[0..]; returns the length (no NUL). */
static unsigned put_uint(char *out, unsigned v) {
    char tmp[6];
    unsigned n = 0, i;
    do { tmp[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < sizeof tmp);
    for (i = 0; i < n; ++i) out[i] = tmp[n - 1u - i];
    return n;
}

/* value is char[12]; "-100", "100 %", "2000 ms" all fit. */
static void fmt_num(char v[12], int x, const char *unit) {
    unsigned n = 0;
    if (x < 0) { v[n++] = '-'; x = -x; }
    n += put_uint(v + n, (unsigned)x);
    if (unit) while (*unit && n < 11u) v[n++] = *unit++;
    v[n] = '\0';
}

static void fmt_str(char v[12], const char *s) {
    unsigned n = 0;
    while (*s && n < 11u) v[n++] = *s++;
    v[n] = '\0';
}

static void note_letter(char v[12], unsigned tonic) {
    char full[6];
    char *p;
    (void)mr_note_name((int)(60u + tonic % 12u), full);   /* e.g. "C#3": keep the letter part */
    for (p = full; *p && *p != '-' && (*p < '0' || *p > '9'); ++p) {}
    *p = '\0';
    fmt_str(v, full);
}

static unsigned track_count(const struct mr_impl *s) {
    return s->host.track_count ? s->host.track_count(s->host.ctx) : 0;
}

void mr_ui_fields(const struct mr_instance *m, unsigned page, struct mr_field out[4]) {
    const struct mr_impl *s = cimpl(m);
    const struct mr_params *p = &s->params;
    char nm[6];
    unsigned i, tc;
    uint8_t dim;

    if (page >= MR_PAGES) page = MR_PAGES - 1u;
    for (i = 0; i < 4; ++i) { out[i].label = ""; out[i].value[0] = '\0'; out[i].dim = 0; }

    switch (page) {
    case 0:
        out[0].label = "Density";  fmt_num(out[0].value, p->density, " %");
        out[1].label = "Fall";     fmt_num(out[1].value, p->fall, " %");
        out[2].label = "Wind";     fmt_num(out[2].value, p->wind, 0);
        out[3].label = "Distance"; fmt_num(out[3].value, p->distance, " %");
        break;
    case 1:
        dim = MR_HELD(p) ? 1u : 0u;
        out[0].label = "Root";  note_letter(out[0].value, p->tonic);
        out[1].label = "Scale"; fmt_str(out[1].value, mr_scale_name(p->scale));
        out[2].label = "Low";   fmt_str(out[2].value, mr_note_name(p->low, nm));
        out[3].label = "High";  fmt_str(out[3].value, mr_note_name(p->high, nm));
        for (i = 0; i < 4; ++i) out[i].dim = dim;
        break;
    default:
#ifndef MR_NO_HELD   /* without Held there is no Mode: the field stays empty */
        out[0].label = "Mode";   fmt_str(out[0].value, MR_HELD(p) ? "Held" : "Scale");
#endif
        out[1].label = "Length"; fmt_num(out[1].value, p->length_ms, " ms");
        out[2].label = "Sync";   fmt_str(out[2].value, mr_sync_label(p->sync));
        tc = track_count(s);
        if (tc > 0) {
            out[3].label = "Track";
            out[3].value[0] = 'T';
            fmt_num(out[3].value + 1, (int)p->track + 1, 0);
        }
        break;
    }
}

unsigned mr_page(const struct mr_instance *m) { return m ? (unsigned)cimpl(m)->page % MR_PAGES : 0u; }

int mr_field(const struct mr_instance *m, unsigned k, char label[16], char value[16]) {
    struct mr_field f[4];
    unsigned i;
    if (!m || k > 3u || !label || !value) return -1;
    mr_ui_fields(m, mr_page(m), f);
    for (i = 0; f[k].label[i] && i < 15u; ++i) label[i] = f[k].label[i];
    label[i] = '\0';
    for (i = 0; f[k].value[i] && i < 15u; ++i) value[i] = f[k].value[i];
    value[i] = '\0';
    return f[k].dim ? 1 : 0;
}

void mr_next_page(struct mr_instance *m) {
    struct mr_impl *s = impl(m);
    s->page = (uint8_t)((s->page + 1u) % MR_PAGES);
}

/* Knob k of the current page moves by `delta` detents. All changes go through mr_set_params. */
void mr_knob(struct mr_instance *m, unsigned k, int delta) {
    struct mr_impl *s = impl(m);
    struct mr_params p = s->params;
    unsigned tc;

    if (k > 3u || delta == 0) return;
    delta = clampi(delta, -4096, 4096);

    switch ((unsigned)s->page % MR_PAGES) {
    case 0:
        switch (k) {
        case 0: p.density  = (uint8_t)clampi(p.density + delta, 0, 100); break;
        case 1: p.fall     = (uint8_t)clampi(p.fall + delta, 0, 100); break;
        case 2: p.wind     = (int8_t)clampi(p.wind + delta, -100, 100); break;
        default: p.distance = (uint8_t)clampi(p.distance + delta, 0, 100); break;
        }
        break;
    case 1:
        switch (k) {
        case 0: p.tonic = (uint8_t)(((int)p.tonic + delta % 12 + 12) % 12); break;
        case 1: p.scale = (uint8_t)clampi(p.scale + delta, 0, MR_NUM_SCALES - 1); break;
        case 2: p.low   = (uint8_t)clampi(p.low + delta, 0, 127); break;
        default: p.high = (uint8_t)clampi(p.high + delta, 0, 127); break;
        }
        break;
    default:
        switch (k) {
#ifdef MR_NO_HELD
        case 0: return;
#else
        case 0: p.mode = delta > 0 ? 1u : 0u; break;
#endif
        case 1: p.length_ms = mr_length_step(p.length_ms, delta); break;
        case 2: p.sync = (uint8_t)clampi(p.sync + delta, 0, MR_NUM_SYNCS - 1); break;
        default:
            tc = track_count(s);
            if (tc == 0) return;
            p.track = (uint8_t)clampi(p.track + delta, 0, (int)tc - 1);
            break;
        }
        break;
    }
    mr_set_params(m, &p);
}

/* Bounded append: always leaves room for the NUL (cap includes it). */
static void put(char *out, unsigned *n, const char *s) {
    while (*s && *n < MR_STATUS_CAP - 1u) out[(*n)++] = *s++;
    out[*n] = '\0';
}

void mr_ui_status(const struct mr_instance *m, char out[48]) {
    const struct mr_impl *s = cimpl(m);
    const char *sc = mr_scale_name(s->params.scale);
    char root[12], low[MR_STATUS_CAP];
    unsigned n = 0, i;

    note_letter(root, s->params.tonic);
#ifdef MR_HOST_FONT
    (void)i; (void)low;   /* the host font has no lowercase: the name goes as it is */
#else
    for (i = 0; sc[i] && i < sizeof low - 1u; ++i)
        low[i] = (char)((sc[i] >= 'A' && sc[i] <= 'Z') ? sc[i] + ('a' - 'A') : sc[i]);
    low[i] = '\0';
#endif

    out[0] = '\0';
    if (!s->raining) put(out, &n, "OFF \xC2\xB7 ");
    put(out, &n, root);
    put(out, &n, " ");
#ifdef MR_HOST_FONT
    put(out, &n, sc);
#else
    put(out, &n, low);
#endif
    put(out, &n, " \xC2\xB7 ");
    put(out, &n, mr_sync_label(s->params.sync));
    /* a cut may leave half of the U+00B7 pair (0xC2 without 0xB7) at the end */
    if (n > 0 && (unsigned char)out[n - 1] == 0xC2u) out[n - 1] = '\0';
}
