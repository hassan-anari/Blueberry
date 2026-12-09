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

/* PH06-I02: streaming deflate (row by row) instead of one compress2() over a full RGBA copy: the IDAT bytes are identical
 * (deflate output does not depend on how Z_NO_FLUSH input is split; compress2 is deflateInit/deflate(Z_FINISH)/End at the
 * same level), peak memory no longer holds a second full frame, and poll() is called between row batches so cancellation
 * and deadlines are observed inside encoding. Sizes are computed in size_t with overflow checks. */
static void conv_row(const uint8_t *s, uint8_t *d, int w) {
    d[0] = 0;
    for (int x = 0; x < w; x++) {
        unsigned b = s[x * 4], g = s[x * 4 + 1], r = s[x * 4 + 2], a = s[x * 4 + 3];
        if (a == 0) { r = g = b = 0; }
        else if (a < 255) { r = (r * 255 + a / 2) / a; g = (g * 255 + a / 2) / a; b = (b * 255 + a / 2) / a;
            if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; }
        d[1 + x * 4] = (uint8_t)r; d[2 + x * 4] = (uint8_t)g; d[3 + x * 4] = (uint8_t)b; d[4 + x * 4] = (uint8_t)a;
    }
}
typedef struct obuf { uint8_t *p; size_t n, cap; } obuf;
static int ob_reserve(obuf *o, size_t more) {
    if (more > (size_t)-1 - o->n) return -1;
    if (o->n + more <= o->cap) return 0;
    size_t nc = o->cap ? o->cap : 65536;
    while (nc < o->n + more) { if (nc > (size_t)-1 / 2) return -1; nc *= 2; }
    uint8_t *q = (uint8_t *)realloc(o->p, nc); if (!q) return -1;
    o->p = q; o->cap = nc; return 0;
}
int bbsc_png_encode_ex(const uint8_t *bgra, int w, int h, size_t stride, uint8_t **out, size_t *out_len, bbsc_poll_fn poll, void *pctx) {
    if (!bgra || !out || !out_len || w < 1 || h < 1 || w > 65535 || h > 65535 || stride < (size_t)w * 4) return BBSC_E_ARG;
    *out = NULL; *out_len = 0;
    size_t row = (size_t)w * 4 + 1;
    if ((size_t)h > ((size_t)0xFFFFFFFFu) / row) return BBSC_E_UNSUPPORTED;   /* one IDAT chunk: length must fit 31 bits */
    uint8_t *line = (uint8_t *)malloc(row);
    obuf o = {0};
    if (!line || ob_reserve(&o, 8 + 25 + 8)) { free(line); free(o.p); return BBSC_E_NOMEM; }
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    memcpy(o.p, sig, 8); o.n = 8;
    uint8_t ih[13]; be32(ih, (uint32_t)w); be32(ih + 4, (uint32_t)h); ih[8] = 8; ih[9] = 6; ih[10] = 0; ih[11] = 0; ih[12] = 0;
    o.n += chunk(o.p + o.n, "IHDR", ih, 13);
    size_t idat_hdr = o.n; o.n += 8;   /* length + "IDAT", filled in after compression */
    z_stream z; memset(&z, 0, sizeof z);
    if (deflateInit(&z, 6) != Z_OK) { free(line); free(o.p); return BBSC_E_NOMEM; }
    int rc = BBSC_OK;
    for (int y = 0; y <= h && rc == BBSC_OK; y++) {
        int fin = y == h;
        if (!fin) {
            if (poll && (y & 63) == 0 && poll(pctx)) { rc = BBSC_CANCELLED; break; }
            conv_row(bgra + (size_t)y * stride, line, w);
            z.next_in = line; z.avail_in = (uInt)row;
        } else { z.next_in = NULL; z.avail_in = 0; }
        for (;;) {
            if (ob_reserve(&o, 65536)) { rc = BBSC_E_NOMEM; break; }
            z.next_out = o.p + o.n; z.avail_out = 65536;
            int zr = deflate(&z, fin ? Z_FINISH : Z_NO_FLUSH);
            o.n += 65536 - z.avail_out;
            if (zr == Z_STREAM_ERROR) { rc = BBSC_E_NOMEM; break; }
            if (fin ? zr == Z_STREAM_END : (z.avail_in == 0 && z.avail_out != 0)) break;
        }
    }
    deflateEnd(&z); free(line);
    if (rc) { free(o.p); return rc; }
    size_t zl = o.n - idat_hdr - 8;
    if (zl > 0x7FFFFFFFu || ob_reserve(&o, 4 + 12)) { free(o.p); return zl > 0x7FFFFFFFu ? BBSC_E_UNSUPPORTED : BBSC_E_NOMEM; }
    be32(o.p + idat_hdr, (uint32_t)zl); memcpy(o.p + idat_hdr + 4, "IDAT", 4);
    { uint32_t c = crc((const uint8_t *)"IDAT", 4, 0); size_t off = 0;   /* crc32() takes uInt lengths: feed in pieces */
      while (off < zl) { size_t n = zl - off > (1u << 30) ? (1u << 30) : zl - off; c = crc(o.p + idat_hdr + 8 + off, n, c); off += n; }
      be32(o.p + o.n, c); o.n += 4; }
    o.n += chunk(o.p + o.n, "IEND", NULL, 0);
    *out = o.p; *out_len = o.n;
    return BBSC_OK;
}
int bbsc_png_encode(const uint8_t *bgra, int w, int h, size_t stride, uint8_t **out, size_t *out_len) {
    return bbsc_png_encode_ex(bgra, w, h, stride, out, out_len, NULL, NULL);
}
