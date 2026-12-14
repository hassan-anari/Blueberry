/* PH03-W04-I01 test fixture helpers shared by test_ui_plan_w04 (headless) and test_ui_plan_w04_window (real Win32
 * window): a device-local image asset (generated PNG, registered on this device and recorded as the asset entity of the
 * same id). Labelled fixture writer; nothing here is product code. */
#ifndef W04_FIXTURE_H
#define W04_FIXTURE_H
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- minimal PNG writer (stored deflate blocks) for a device-local image asset */
static unsigned long crc_tab[256];
static void crc_init(void) {
    unsigned long c;
    int n, k;
    for (n = 0; n < 256; n++) { c = (unsigned long)n; for (k = 0; k < 8; k++) c = c & 1 ? 0xedb88320UL ^ (c >> 1) : c >> 1; crc_tab[n] = c; }
}
static unsigned long crc(const unsigned char *b, size_t n, unsigned long c) {
    size_t i;
    for (i = 0; i < n; i++) c = crc_tab[(c ^ b[i]) & 0xff] ^ (c >> 8);
    return c;
}
static void be32(FILE *f, unsigned long v) { fputc((int)(v >> 24) & 255, f); fputc((int)(v >> 16) & 255, f); fputc((int)(v >> 8) & 255, f); fputc((int)v & 255, f); }
static void chunk(FILE *f, const char *type, const unsigned char *d, size_t n) {
    unsigned long c;
    be32(f, (unsigned long)n);
    fwrite(type, 1, 4, f);
    if (n) fwrite(d, 1, n, f);
    c = crc((const unsigned char *)type, 4, 0xffffffffUL);
    c = crc(d, n, c) ^ 0xffffffffUL;
    be32(f, c);
}
static int write_png(const char *path, int w, int h, int seed) {
    size_t raw_n = (size_t)h * (size_t)(w * 3 + 1), z_n, i, pos = 0;
    unsigned char *raw = (unsigned char *)malloc(raw_n), *z, hdr[13];
    unsigned long a = 1, b = 0;
    int x, y;
    FILE *f = fopen(path, "wb");
    if (!raw || !f) { free(raw); if (f) fclose(f); return 0; }
    for (y = 0; y < h; y++) {   /* a dusk landscape: sky gradient, sun, dunes */
        unsigned char *row = raw + (size_t)y * (size_t)(w * 3 + 1);
        row[0] = 0;
        for (x = 0; x < w; x++) {
            int horizon = h * 6 / 10 + (int)(8.0 * ((x * (seed + 3)) % 37) / 37.0), dx = x - w * (2 + seed % 3) / 6, dy = y - h * 4 / 10;
            unsigned char r, g, bl;
            if (dx * dx + dy * dy < (h / 9) * (h / 9)) { r = 250; g = 214; bl = 150; }
            else if (y < horizon) { r = (unsigned char)(60 + 150 * y / h); g = (unsigned char)(70 + 80 * y / h); bl = (unsigned char)(120 - 40 * y / h); }
            else { r = (unsigned char)(150 - 60 * (y - horizon) / h); g = (unsigned char)(95 - 30 * (y - horizon) / h); bl = (unsigned char)(55 + seed * 10); }
            row[1 + x * 3] = r; row[2 + x * 3] = g; row[3 + x * 3] = bl;
        }
    }
    z_n = 2 + raw_n + 5 * (raw_n / 65535 + 1) + 4;
    z = (unsigned char *)malloc(z_n);
    z[pos++] = 0x78; z[pos++] = 0x01;
    for (i = 0; i < raw_n;) {
        size_t n = raw_n - i > 65535 ? 65535 : raw_n - i;
        z[pos++] = (unsigned char)(i + n == raw_n);
        z[pos++] = (unsigned char)(n & 255); z[pos++] = (unsigned char)(n >> 8);
        z[pos++] = (unsigned char)(~n & 255); z[pos++] = (unsigned char)((~n >> 8) & 255);
        memcpy(z + pos, raw + i, n); pos += n; i += n;
    }
    for (i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    z[pos++] = (unsigned char)(b >> 8); z[pos++] = (unsigned char)b; z[pos++] = (unsigned char)(a >> 8); z[pos++] = (unsigned char)a;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    hdr[0] = (unsigned char)(w >> 24); hdr[1] = (unsigned char)(w >> 16); hdr[2] = (unsigned char)(w >> 8); hdr[3] = (unsigned char)w;
    hdr[4] = (unsigned char)(h >> 24); hdr[5] = (unsigned char)(h >> 16); hdr[6] = (unsigned char)(h >> 8); hdr[7] = (unsigned char)h;
    hdr[8] = 8; hdr[9] = 2; hdr[10] = 0; hdr[11] = 0; hdr[12] = 0;
    chunk(f, "IHDR", hdr, 13);
    chunk(f, "IDAT", z, pos);
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
    return 1;
}
/* an image asset of content_id: registered on this device (path) and recorded as the asset entity of the same id */
static int add_image(bbf_store *s, const bbf_scope *sc, const char *dir, const char *content_id, int seed) {
    char path[700], aid[37], data[600], *j;
    bbf_error e;
    bbf_rev_ref ref;
    cJSON *o;
    int rc;
    snprintf(path, sizeof path, "%s/thumb-%d.png", dir, seed);
    if (!write_png(path, 320, 180, seed)) return BBF_E_IO;
    if ((rc = bbf_asset_register(s, sc, content_id, "image", path, aid, &e)) != BBF_OK) { printf("  register: %s\n", e.message); return rc; }
    j = bbf_asset_get_json(s, sc, aid, &e);
    o = j ? cJSON_Parse(j) : NULL;
    snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"kind\":\"image\",\"display_name\":\"thumb-%d.png\",\"sha256\":\"%s\",\"size\":%lld}",
             content_id, seed, cJSON_GetObjectItem(o, "sha256")->valuestring, (long long)cJSON_GetObjectItem(o, "size")->valuedouble);
    cJSON_Delete(o);
    bbf_free(j);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    {
        char out_id[37], op[37];
        rc = bbf_entity_create(s, sc, "asset", aid, data, out_id, &ref, op, &e);
        if (rc) printf("  asset entity: %s\n", e.message);
    }
    return rc;
}

/* PH03-W04-R01: the composition root's read-only workspace operations (bbf_app.c ws_list_json / ws_brands_json), so the
 * populated fixtures show the open workspace and brand by their display names exactly as the product does (BB-UX02
 * S-02). Create / open / close stay unbound (NULL = unavailable): the fixture never switches workspaces. */
#include "bbf/bbf_ui.h"
typedef struct w04_ws_ops_user { const bbf_store_config *cfg; bbf_store *ws; } w04_ws_ops_user;
static char *w04_ws_list(void *user, bbf_error *err) { return bbf_store_list_workspaces_json(((w04_ws_ops_user *)user)->cfg, err); }
static char *w04_ws_brands(void *user, bbf_error *err) { return bbf_brand_list_json(((w04_ws_ops_user *)user)->ws, err); }
static void w04_ws_ops_init(bbf_ui_workspace_ops *o, w04_ws_ops_user *u, const bbf_store_config *cfg, bbf_store *ws) {
    memset(o, 0, sizeof *o);
    BBF_STRUCT_INIT_HEADER(*o, bbf_ui_workspace_ops, 1);
    u->cfg = cfg;
    u->ws = ws;
    o->user = u;
    o->list_json = w04_ws_list;
    o->brands_json = w04_ws_brands;
}
#endif
