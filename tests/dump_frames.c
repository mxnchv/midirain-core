/* Dev tool (not part of the test suite): renders the three midirain pages with rain on
 * after ~3 s of simulated time into tests/out/page{0,1,2}.ppm (binary P6).
 * Build and run: make -C tests frames; then tools/ppm2png.py tests/out/page0.ppm (and 1, 2) */
#include <stdio.h>
#include <string.h>

#include "midirain.h"

static int send_cb(void *ctx, uint8_t s, uint8_t n, uint8_t v) { (void)ctx; (void)s; (void)n; (void)v; return 0; }
static unsigned tracks_cb(void *ctx) { (void)ctx; return 8; }
static void name_cb(void *ctx, unsigned track, char out[16]) {
    (void)ctx;
    snprintf(out, 16, "T%u \xC2\xB7 DX7", track + 1u);
}

static uint16_t img[MR_SCREEN_H * MR_SCREEN_W];

static int save(const char *path) {
    FILE *f = fopen(path, "wb");
    unsigned i;
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", MR_SCREEN_W, MR_SCREEN_H);
    for (i = 0; i < MR_SCREEN_W * MR_SCREEN_H; ++i) {
        unsigned v = img[i];
        unsigned char rgb[3];
        rgb[0] = (unsigned char)(((v >> 11) & 31u) * 255u / 31u);
        rgb[1] = (unsigned char)(((v >> 5) & 63u) * 255u / 63u);
        rgb[2] = (unsigned char)((v & 31u) * 255u / 31u);
        fwrite(rgb, 1, 3, f);
    }
    return fclose(f);
}

int main(void) {
    static struct mr_instance m;
    struct mr_host h;
    unsigned page, y;
    uint32_t t;
    char path[64];

    memset(&h, 0, sizeof h);
    h.send = send_cb;
    h.track_count = tracks_cb;
    h.track_name = name_cb;
    mr_init(&m, &h, 12345);
    mr_toggle(&m);
    for (t = 0; t <= 3000; t += 16) mr_process(&m, t, 0);
    t -= 16;
    for (page = 0; page < 3; ++page) {
        for (y = 0; y < MR_SCREEN_H; y += 16) mr_draw_rows(&m, y, 16, img + y * MR_SCREEN_W, MR_SCREEN_W, t);
        snprintf(path, sizeof path, "out/page%u.ppm", page);
        if (save(path) != 0) { perror(path); return 1; }
        printf("wrote tests/%s\n", path);
        mr_next_page(&m);
    }
    return 0;
}
