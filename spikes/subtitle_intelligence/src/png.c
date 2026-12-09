/* Minimal PNG writer/reader for golden frames and previews: RGBA8, zlib "stored" (uncompressed) deflate blocks for
 * writing; reading supports only files written by this writer (stored blocks, filter 0). No external dependency. */
#include "bb_platform.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t crc_tab[256]; static int crc_init;
static uint32_t crc(const uint8_t *b, size_t n, uint32_t c) {
    if (!crc_init) { for (uint32_t i = 0; i < 256; i++) { uint32_t x = i; for (int k = 0; k < 8; k++) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1; crc_tab[i] = x; } crc_init = 1; }
    c = ~c; for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ b[i]) & 0xFF] ^ (c >> 8); return ~c;
}
static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n) {
    uint8_t h[8]; be32(h, n); memcpy(h + 4, type, 4); fwrite(h, 1, 8, f);
    if (n) fwrite(d, 1, n, f);
    uint32_t c = crc((const uint8_t *)type, 4, 0); c = crc(d, n, c); uint8_t t[4]; be32(t, c); fwrite(t, 1, 4, f);
}
/* premultiplied=1: un-premultiply before writing (PNG stores straight alpha) */
int bbsi_png_write(const char *path, const uint8_t *rgba, int w, int h, int stride, int premultiplied) {
    FILE *f = bb_fopen(path, "wb"); if (!f) return -1;
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10}; fwrite(sig, 1, 8, f);
    uint8_t ih[13]; be32(ih, (uint32_t)w); be32(ih + 4, (uint32_t)h); ih[8] = 8; ih[9] = 6; ih[10] = 0; ih[11] = 0; ih[12] = 0; chunk(f, "IHDR", ih, 13);
    size_t raw = (size_t)h * (size_t)(w * 4 + 1);
    size_t nblk = (raw + 65534) / 65535; size_t zl = 2 + raw + nblk * 5 + 4;
    uint8_t *z = (uint8_t *)malloc(zl); if (!z) { fclose(f); return -1; }
    uint8_t *line = (uint8_t *)malloc((size_t)w * 4 + 1);
    size_t zp = 0; z[zp++] = 0x78; z[zp++] = 0x01;
    uint32_t a1 = 1, a2 = 0; size_t left = raw, blk_left = 0; size_t ln_pos = 0; int y = 0;
    /* stream rows into stored blocks */
    while (left) {
        if (!blk_left) { blk_left = left > 65535 ? 65535 : left; z[zp++] = left == blk_left ? 1 : 0; z[zp++] = (uint8_t)(blk_left & 0xFF); z[zp++] = (uint8_t)(blk_left >> 8);
            z[zp++] = (uint8_t)(~blk_left & 0xFF); z[zp++] = (uint8_t)((~blk_left >> 8) & 0xFF); }
        if (ln_pos == 0) {
            line[0] = 0; const uint8_t *s = rgba + (size_t)y * stride;
            for (int x = 0; x < w; x++) {
                uint8_t r = s[x * 4], g = s[x * 4 + 1], b = s[x * 4 + 2], a = s[x * 4 + 3];
                if (premultiplied && a && a < 255) { r = (uint8_t)((r * 255 + a / 2) / a); g = (uint8_t)((g * 255 + a / 2) / a); b = (uint8_t)((b * 255 + a / 2) / a); }
                line[1 + x * 4] = r; line[2 + x * 4] = g; line[3 + x * 4] = b; line[4 + x * 4] = a;
            }
        }
        size_t take = (size_t)w * 4 + 1 - ln_pos; if (take > blk_left) take = blk_left;
        memcpy(z + zp, line + ln_pos, take);
        for (size_t i = 0; i < take; i++) { a1 = (a1 + line[ln_pos + i]) % 65521; a2 = (a2 + a1) % 65521; }
        zp += take; ln_pos += take; blk_left -= take; left -= take;
        if (ln_pos == (size_t)w * 4 + 1) { ln_pos = 0; y++; }
    }
    be32(z + zp, (a2 << 16) | a1); zp += 4;
    chunk(f, "IDAT", z, (uint32_t)zp); chunk(f, "IEND", NULL, 0);
    free(z); free(line);
    return fclose(f);
}

#include "bbsi.h"
uint8_t *bbsi_pgm_read(const char *path, int *w, int *h, bbsi_err *e) {
    FILE *f = bb_fopen(path, "rb"); int mx = 0; *w = *h = 0;
    if (!f) { bbsi_seterr(e, BBSI_EIO, "cannot open mask %s", path); return NULL; }
    char mg[3] = {0};
    if (fread(mg, 1, 2, f) != 2 || mg[0] != 'P' || mg[1] != '5' || fscanf(f, "%d %d %d", w, h, &mx) != 3) { fclose(f); bbsi_seterr(e, BBSI_ESCHEMA, "mask is not a binary PGM (P5)"); return NULL; }
    if (*w <= 0 || *h <= 0 || *w > BBSI_MAX_MASK_DIM || *h > BBSI_MAX_MASK_DIM || mx <= 0 || mx > 255) { fclose(f); bbsi_seterr(e, BBSI_ELIMIT, "mask dimensions/maxval out of range (%dx%d, %d)", *w, *h, mx); *w = *h = 0; return NULL; }
    fgetc(f);
    size_t n = (size_t)*w * (size_t)*h; uint8_t *m = (uint8_t *)malloc(n);
    if (!m || fread(m, 1, n, f) != n) { free(m); fclose(f); bbsi_seterr(e, BBSI_ESCHEMA, "mask truncated"); *w = *h = 0; return NULL; }
    fclose(f); return m;
}
