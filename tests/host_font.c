/* Test host for MR_HOST_FONT builds: a 5 x 7 font where every visible character is a
 * full block and lowercase maps to uppercase, so tests can count lit pixels. */
#ifdef MR_HOST_FONT
#include <stddef.h>
#include "midirain.h"

static const uint8_t kBlock[5] = {0x7f, 0x7f, 0x7f, 0x7f, 0x7f};
unsigned host_font_calls;
unsigned char host_font_last;

const uint8_t *mr_host_glyph(unsigned char c) {
    ++host_font_calls;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
    host_font_last = c;
    return c == ' ' ? NULL : kBlock;
}
#else
typedef int host_font_unused;
#endif
