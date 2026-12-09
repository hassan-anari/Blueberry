/* PNG encoder for compositor frames: premultiplied BGRA8 -> straight RGBA8, filter 0 per row, zlib (level 6) IDAT,
 * IHDR/IDAT/IEND only (no time/text/gamma chunks), so the same frame always encodes to the same bytes with the same
 * pinned zlib. I-SUBTITLE, PH06-I01 (replaces the feasibility "stored blocks" writer, which made 33 MB 1080x1920 PNGs). */
#include "bbsc.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static uint32_t crc(const uint8_t *b, size_t n, uint32_t c) { return (uint32_t)crc32((uLong)c, b, (uInt)n); }
static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static size_t chunk(uint8_t *o, const char *type, const uint8_t *d, uint32_t n) {
    be32(o, n); memcpy(o + 4, type, 4); if (n) memcpy(o + 8, d, n);
    be32(o + 8 + n, crc(d ? d : (const uint8_t *)"", n, crc((const uint8_t *)type, 4, 0)));
    return 12 + (size_t)n;
}

int bbsc_png_encode(const uint8_t *bgra, int w, int h, size_t stride, uint8_t **out, size_t *out_len) {
    if (!bgra || !out || !out_len || w < 1 || h < 1 || stride < (size_t)w * 4) return BBSC_E_ARG;
    *out = NULL; *out_len = 0;
    size_t row = (size_t)w * 4 + 1, raw_n = row * (size_t)h;
    uint8_t *raw = (uint8_t *)malloc(raw_n);
    if (!raw) return BBSC_E_NOMEM;
    for (int y = 0; y < h; y++) {
        const uint8_t *s = bgra + (size_t)y * stride; uint8_t *d = raw + (size_t)y * row;
        d[0] = 0;
        for (int x = 0; x < w; x++) {
            unsigned b = s[x * 4], g = s[x * 4 + 1], r = s[x * 4 + 2], a = s[x * 4 + 3];
            if (a == 0) { r = g = b = 0; }
            else if (a < 255) { r = (r * 255 + a / 2) / a; g = (g * 255 + a / 2) / a; b = (b * 255 + a / 2) / a;
                if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; }
            d[1 + x * 4] = (uint8_t)r; d[2 + x * 4] = (uint8_t)g; d[3 + x * 4] = (uint8_t)b; d[4 + x * 4] = (uint8_t)a;
        }
    }
    uLongf zn = compressBound((uLong)raw_n);
    uint8_t *png = (uint8_t *)malloc((size_t)zn + 8 + 25 + 12 + 12);
    if (!png) { free(raw); return BBSC_E_NOMEM; }
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    memcpy(png, sig, 8);
    size_t pos = 8;
    uint8_t ih[13]; be32(ih, (uint32_t)w); be32(ih + 4, (uint32_t)h); ih[8] = 8; ih[9] = 6; ih[10] = 0; ih[11] = 0; ih[12] = 0;
    pos += chunk(png + pos, "IHDR", ih, 13);
    /* IDAT payload is compressed straight into place after the 8-byte chunk header */
    uLongf zl = zn;
    if (compress2(png + pos + 8, &zl, raw, (uLong)raw_n, 6) != Z_OK) { free(raw); free(png); return BBSC_E_NOMEM; }
    free(raw);
    be32(png + pos, (uint32_t)zl); memcpy(png + pos + 4, "IDAT", 4);
    be32(png + pos + 8 + zl, crc(png + pos + 8, zl, crc((const uint8_t *)"IDAT", 4, 0)));
    pos += 12 + (size_t)zl;
    pos += chunk(png + pos, "IEND", NULL, 0);
    *out = png; *out_len = pos;
    return BBSC_OK;
}
